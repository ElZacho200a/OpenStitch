// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "openstitch/commands/command.hpp"
#include "openstitch/commands/satin_guide_follow.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/image/ops.hpp"
#include "openstitch/segmentation/color_merge.hpp"
#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::commands {

// Ajoute une opération de prétraitement à la pile du projet.
// Invalide la segmentation (l'image de travail change) et la restaure à
// l'annulation.
class AppendImageOpCommand final : public ICommand {
public:
    explicit AppendImageOpCommand(image::ImageOp op) : op_(std::move(op)) {}

    void apply(document::Project& project) override {
        project.imageSource().ops.push_back(op_);
        stashedSegmentation_ = std::move(project.imageSource().segmentation);
        project.imageSource().segmentation.reset();
    }
    void revert(document::Project& project) override {
        project.imageSource().ops.pop_back();
        project.imageSource().segmentation = std::move(stashedSegmentation_);
        stashedSegmentation_.reset();
    }
    [[nodiscard]] std::string name() const override { return image::op_name(op_); }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    image::ImageOp op_;
    std::optional<segmentation::Segmentation> stashedSegmentation_;
};

// Remplace la segmentation du projet (résultat d'un calcul déjà effectué —
// le calcul, qui peut échouer, a lieu AVANT la création de la commande).
class SetSegmentationCommand final : public ICommand {
public:
    explicit SetSegmentationCommand(std::optional<segmentation::Segmentation> next,
                                    std::optional<ObjectId> source = std::nullopt)
        : stored_(std::move(next)), source_(source) {}

    // Échange par déplacement dans les deux sens : l'historique ne garde
    // qu'UN exemplaire de chaque segmentation (carte de labels de 4 octets
    // par pixel), jamais une copie de celle qui est active dans le projet
    // (audit perf 2026-09, docs/performance-audit.md).
    void apply(document::Project& project) override {
        std::swap(target(project).segmentation, stored_);
    }
    void revert(document::Project& project) override { apply(project); }
    [[nodiscard]] std::string name() const override { return "Segmenter l'image"; }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    document::ImageSource& target(document::Project& project) const {
        if (!source_) {
            return project.imageSource();
        }
        if (!source_->valid()) {
            return project;
        }
        const auto entry =
            std::ranges::find(project.image_sources, *source_, &document::ImageSourceLayer::calque);
        if (entry == project.image_sources.end()) {
            throw std::logic_error("Source de segmentation absente");
        }
        return entry->source;
    }

    std::optional<segmentation::Segmentation> stored_;
    std::optional<ObjectId> source_;
};

// SEG-PALETTE-01 : palette épinglée de la segmentation appliquée. À composer avec
// `SetSegmentationCommand` (une seule étape d'annulation).
class SetSegmentationPaletteCommand final : public ICommand {
public:
    explicit SetSegmentationPaletteCommand(std::optional<segmentation::SegmentationPalette> next,
                                           std::optional<ObjectId> source = std::nullopt)
        : stored_(std::move(next)), source_(source) {}

    void apply(document::Project& project) override { std::swap(target(project).palette, stored_); }
    void revert(document::Project& project) override { apply(project); }
    [[nodiscard]] std::string name() const override { return "Palette de segmentation"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    document::ImageSource& target(document::Project& project) const {
        if (!source_) {
            return project.imageSource();
        }
        if (!source_->valid()) {
            return project;
        }
        const auto entry =
            std::ranges::find(project.image_sources, *source_, &document::ImageSourceLayer::calque);
        if (entry == project.image_sources.end()) {
            throw std::logic_error("Source de segmentation absente");
        }
        return entry->source;
    }

    std::optional<segmentation::SegmentationPalette> stored_;
    std::optional<ObjectId> source_;
};

// Un trait de pinceau « zones de détail » (suite de disques peints ou effacés). Ne touche ni la
// segmentation ni les objets : le masque n'agit qu'à la prochaine segmentation. L'annulation
// rétablit les pixels modifiés (indices + anciennes valeurs, pas de copie du masque entier).
class PaintDetailMaskCommand final : public ICommand {
public:
    PaintDetailMaskCommand(int width, int height, std::vector<std::pair<int, int>> centers,
                           int radius_px, bool erase, double hardness,
                           document::MaskKind kind = document::MaskKind::Detail)
        : width_(width), height_(height), centers_(std::move(centers)), radius_(radius_px),
          erase_(erase), hardness_(hardness), kind_(kind) {}

    void apply(document::Project& project) override {
        wasEmpty_ = project.imageSource().mask(kind_).empty();
        changes_.clear();
        for (const auto& [cx, cy] : centers_) {
            auto step =
                segmentation::paint_detail_disc(project.imageSource().mask(kind_), width_, height_,
                                                cx, cy, radius_, erase_ ? 0 : 255, hardness_);
            changes_.insert(changes_.end(), step.begin(), step.end());
        }
    }
    void revert(document::Project& project) override {
        // Ordre inverse : un pixel touché par plusieurs disques retrouve sa valeur d'origine.
        for (auto it = changes_.rbegin(); it != changes_.rend(); ++it) {
            project.imageSource().mask(kind_).weights[it->index] = it->before;
        }
        if (wasEmpty_) {
            project.imageSource().mask(kind_) = {}; // créé par ce trait : on le retire
        }
    }
    [[nodiscard]] std::string name() const override {
        if (kind_ == document::MaskKind::Linework) {
            return erase_ ? "Effacer une zone de traits fins" : "Peindre une zone de traits fins";
        }
        return erase_ ? "Effacer une zone de détail" : "Peindre une zone de détail";
    }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    int width_;
    int height_;
    std::vector<std::pair<int, int>> centers_;
    int radius_;
    bool erase_;
    double hardness_;
    document::MaskKind kind_;
    bool wasEmpty_{false};
    std::vector<segmentation::DetailMaskChange> changes_;
};

// Efface toutes les zones de détail (annulable : le masque est restitué tel quel).
class ClearDetailMaskCommand final : public ICommand {
public:
    explicit ClearDetailMaskCommand(document::MaskKind kind = document::MaskKind::Detail)
        : kind_(kind) {}
    void apply(document::Project& project) override {
        previous_ = std::move(project.imageSource().mask(kind_));
        project.imageSource().mask(kind_) = {};
    }
    void revert(document::Project& project) override {
        project.imageSource().mask(kind_) = std::move(previous_);
        previous_ = {};
    }
    [[nodiscard]] std::string name() const override {
        return kind_ == document::MaskKind::Linework ? "Effacer les zones de traits fins"
                                                     : "Effacer les zones de détail";
    }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    document::MaskKind kind_;
    segmentation::DetailMask previous_;
};

// Active ou désactive « Préserver les traits fins » sur l'image active (AUTO-LINEWORK-01).
// Réglage seul : aucune forme ni aucun point n'est recalculé ici.
class SetPreserveLineworkCommand final : public ICommand {
public:
    explicit SetPreserveLineworkCommand(bool enabled) : enabled_(enabled) {}
    void apply(document::Project& project) override {
        previous_ = project.imageSource().preserve_linework;
        project.imageSource().preserve_linework = enabled_;
    }
    void revert(document::Project& project) override {
        project.imageSource().preserve_linework = previous_;
    }
    [[nodiscard]] std::string name() const override {
        return enabled_ ? "Préserver les traits fins" : "Ne plus préserver les traits fins";
    }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    bool enabled_;
    bool previous_{false};
};

// Fusionne une région dans une autre. L'annulation restaure les pixels
// réétiquetés (stockés par indices, pas par copie de la carte entière).
class MergeRegionsCommand final : public ICommand {
public:
    MergeRegionsCommand(RegionId keep, RegionId absorb) : keep_(keep), absorb_(absorb) {}

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        absorbedRegion_ = *seg.find(absorb_);
        auto changed = segmentation::merge_regions(seg, keep_, absorb_);
        changed_ = changed ? std::move(*changed) : std::vector<std::uint32_t>{};
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (const std::uint32_t idx : changed_) {
            seg.labels[idx] = static_cast<std::uint32_t>(absorb_.value);
        }
        seg.region_slots[absorb_.value - 1] = absorbedRegion_;
        seg.find(keep_)->pixel_count -= changed_.size();
    }
    [[nodiscard]] std::string name() const override { return "Fusionner des régions"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    RegionId keep_;
    RegionId absorb_;
    std::vector<std::uint32_t> changed_;
    segmentation::Region absorbedRegion_;
};

// Sépare une région en ses composantes connexes (`segmentation::split_region`). Comme
// `CleanIslandsCommand`/`MergeColorsCommand`, l'annulation restaure les étiquettes modifiées et
// les emplacements de régions (copie des seuls emplacements, peu volumineuse).
class SplitRegionCommand final : public ICommand {
public:
    explicit SplitRegionCommand(RegionId id) : id_(id) {}

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        const std::vector<std::uint32_t> before = seg.labels;
        slots_ = seg.region_slots;
        auto result = segmentation::split_region(seg, id_);
        createdIds_ = result ? *result : std::vector<RegionId>{};
        changed_.clear();
        oldLabels_.clear();
        for (std::size_t i = 0; i < before.size(); ++i) {
            if (before[i] != seg.labels[i]) {
                changed_.push_back(static_cast<std::uint32_t>(i));
                oldLabels_.push_back(before[i]);
            }
        }
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (std::size_t k = 0; k < changed_.size(); ++k) {
            seg.labels[changed_[k]] = oldLabels_[k];
        }
        seg.region_slots = slots_;
    }
    [[nodiscard]] std::string name() const override { return "Séparer une région"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    // Identifiants après séparation (vide si le dernier `apply` a refusé).
    [[nodiscard]] const std::vector<RegionId>& createdIds() const { return createdIds_; }

private:
    RegionId id_;
    std::vector<RegionId> createdIds_;
    std::vector<std::uint32_t> changed_;
    std::vector<std::uint32_t> oldLabels_;
    std::vector<std::optional<segmentation::Region>> slots_;
};

// Supprime une région (absorbée par sa voisine majoritaire ou par le fond).
class RemoveRegionCommand final : public ICommand {
public:
    explicit RemoveRegionCommand(RegionId id) : id_(id) {}

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        removedRegion_ = *seg.find(id_);
        auto result = segmentation::remove_region(seg, id_);
        if (result) {
            absorber_ = result->first;
            changed_ = std::move(result->second);
        }
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (const std::uint32_t idx : changed_) {
            seg.labels[idx] = static_cast<std::uint32_t>(id_.value);
        }
        seg.region_slots[id_.value - 1] = removedRegion_;
        if (absorber_.valid()) {
            seg.find(absorber_)->pixel_count -= changed_.size();
        }
    }
    [[nodiscard]] std::string name() const override { return "Supprimer une région"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    RegionId id_;
    RegionId absorber_;
    std::vector<std::uint32_t> changed_;
    segmentation::Region removedRegion_;
};

// Nettoyage des îlots : chaque région de moins de `min_px` pixels est fusionnée dans la voisine
// de couleur la plus proche (`segmentation::merge_small_regions`, `ClosestColour`). L'annulation
// restaure les étiquettes modifiées et les régions fusionnées (copie des emplacements de régions,
// peu volumineuse ; les étiquettes ne sont retenues que pour les pixels réaffectés).
class CleanIslandsCommand final : public ICommand {
public:
    CleanIslandsCommand(std::size_t min_px, std::optional<std::array<std::uint8_t, 3>> excluded,
                        double max_delta_e, double boundary_weight = 0.0)
        : minPx_(min_px), excluded_(excluded), maxDeltaE_(max_delta_e),
          boundaryWeight_(boundary_weight) {}

    // Nettoyage sans reste (`segmentation::clear_small_regions`) : `close_delta_e` ne fait que
    // préférer une teinte proche, et une région sans voisine est supprimée.
    [[nodiscard]] static std::unique_ptr<CleanIslandsCommand> all(std::size_t min_px,
                                                                  double close_delta_e) {
        auto command = std::make_unique<CleanIslandsCommand>(min_px, std::nullopt, close_delta_e);
        command->all_ = true;
        return command;
    }

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        const std::vector<std::uint32_t> before = seg.labels;
        slots_ = seg.region_slots;
        if (all_) {
            const auto done = segmentation::clear_small_regions(seg, minPx_, maxDeltaE_);
            merges_ = done.merged + done.removed;
        } else {
            merges_ = segmentation::merge_small_regions(seg, minPx_, excluded_, boundaryWeight_,
                                                        segmentation::MergeTarget::ClosestColour,
                                                        maxDeltaE_);
        }
        changed_.clear();
        oldLabels_.clear();
        for (std::size_t i = 0; i < before.size(); ++i) {
            if (before[i] != seg.labels[i]) {
                changed_.push_back(static_cast<std::uint32_t>(i));
                oldLabels_.push_back(before[i]);
            }
        }
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (std::size_t k = 0; k < changed_.size(); ++k) {
            seg.labels[changed_[k]] = oldLabels_[k];
        }
        seg.region_slots = slots_;
    }
    [[nodiscard]] std::string name() const override { return "Nettoyer les îlots"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    // Nombre de régions fusionnées (ou supprimées, voir `all`) par le dernier `apply`.
    [[nodiscard]] std::size_t merges() const { return merges_; }

private:
    bool all_{false};
    std::size_t minPx_;
    std::optional<std::array<std::uint8_t, 3>> excluded_;
    double maxDeltaE_;
    double boundaryWeight_;
    std::size_t merges_{0};
    std::vector<std::uint32_t> changed_;
    std::vector<std::uint32_t> oldLabels_;
    std::vector<std::optional<segmentation::Region>> slots_;
};

// Fusion de COULEURS : applique un plan (`segmentation::plan_reduce_colors` /
// `plan_merge_colors`) -- recolorations puis fusion des régions voisines devenues de même couleur
// -- en UN pas d'annulation. Comme pour `CleanIslandsCommand`, l'annulation restaure les étiquettes
// modifiées et les emplacements de régions (copie des seuls emplacements, peu volumineuse).
class MergeColorsCommand final : public ICommand {
public:
    explicit MergeColorsCommand(segmentation::ColorMergePlan plan) : plan_(std::move(plan)) {}

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        const std::vector<std::uint32_t> before = seg.labels;
        slots_ = seg.region_slots;
        applied_ = segmentation::apply_color_merge(seg, plan_).has_value();
        changed_.clear();
        oldLabels_.clear();
        for (std::size_t i = 0; i < before.size(); ++i) {
            if (before[i] != seg.labels[i]) {
                changed_.push_back(static_cast<std::uint32_t>(i));
                oldLabels_.push_back(before[i]);
            }
        }
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (std::size_t k = 0; k < changed_.size(); ++k) {
            seg.labels[changed_[k]] = oldLabels_[k];
        }
        seg.region_slots = slots_;
    }
    [[nodiscard]] std::string name() const override { return "Fusionner des couleurs"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    // Faux si le plan ne correspondait pas à la segmentation (région introuvable) au dernier
    // `apply`.
    [[nodiscard]] bool applied() const { return applied_; }

private:
    segmentation::ColorMergePlan plan_;
    bool applied_{false};
    std::vector<std::uint32_t> changed_;
    std::vector<std::uint32_t> oldLabels_;
    std::vector<std::optional<segmentation::Region>> slots_;
};

// Change la couleur représentative d'une région.
class RecolorRegionCommand final : public ICommand {
public:
    RecolorRegionCommand(RegionId id, std::array<std::uint8_t, 3> rgb) : id_(id), rgb_(rgb) {}

    void apply(document::Project& project) override {
        if (auto old =
                segmentation::recolor_region(*project.imageSource().segmentation, id_, rgb_)) {
            oldRgb_ = *old;
        }
    }
    void revert(document::Project& project) override {
        [[maybe_unused]] auto restored =
            segmentation::recolor_region(*project.imageSource().segmentation, id_, oldRgb_);
    }
    [[nodiscard]] std::string name() const override { return "Recolorer une région"; }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }

private:
    RegionId id_;
    std::array<std::uint8_t, 3> rgb_;
    std::array<std::uint8_t, 3> oldRgb_{};
};

// Ajoute un objet vectoriel (déjà construit — l'id est généré par l'appelant
// via project.object_ids AVANT la création de la commande, pour que redo
// réutilise le même id).
class AddVectorObjectCommand final : public ICommand {
public:
    explicit AddVectorObjectCommand(document::VectorObject object) : object_(std::move(object)) {}

    void apply(document::Project& project) override {
        // La forme neuve entre dans le calque actif (HP-OBJ-024), figé à la première application
        // pour qu'un redo la remette dans le même calque.
        if (!adopted_) {
            if (!object_.calque.valid()) {
                object_.calque = project.active_calque;
            }
            adopted_ = true;
        }
        project.vector_objects.push_back(object_);
    }
    void revert(document::Project& project) override { project.vector_objects.pop_back(); }
    [[nodiscard]] std::string name() const override { return "Ajouter un objet vectoriel"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    document::VectorObject object_;
    bool adopted_{false};
};

// Ajoute un objet de broderie (id généré par l'appelant, comme pour
// AddVectorObjectCommand).
class AddEmbroideryObjectCommand final : public ICommand {
public:
    explicit AddEmbroideryObjectCommand(document::EmbroideryObject object)
        : object_(std::move(object)) {}

    void apply(document::Project& project) override {
        project.embroidery_objects.push_back(object_);
    }
    void revert(document::Project& project) override { project.embroidery_objects.pop_back(); }
    [[nodiscard]] std::string name() const override { return "Ajouter un objet de broderie"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    document::EmbroideryObject object_;
};

// Supprime un objet de broderie seul (garde l'objet vectoriel source, qui
// reste convertible en un autre type). Undo réinsère à l'index d'origine.
class RemoveEmbroideryObjectCommand final : public ICommand {
public:
    explicit RemoveEmbroideryObjectCommand(ObjectId id) : id_(id) {}

    void apply(document::Project& project) override {
        applied_ = false;
        auto& objs = project.embroidery_objects;
        for (std::size_t i = 0; i < objs.size(); ++i) {
            if (objs[i].id == id_) {
                index_ = i;
                removed_ = objs[i];
                objs.erase(objs.begin() + static_cast<std::ptrdiff_t>(i));
                applied_ = true;
                return;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        const std::size_t pos = std::min(index_, project.embroidery_objects.size());
        project.embroidery_objects.insert(
            project.embroidery_objects.begin() + static_cast<std::ptrdiff_t>(pos), removed_);
        applied_ = false;
    }
    [[nodiscard]] std::string name() const override { return "Supprimer l'objet de broderie"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::size_t index_{};
    document::EmbroideryObject removed_{};
    bool applied_{false};
};

// Empile une « couche » : insère `layer` juste APRÈS l'objet de base `base_id`
// dans project.embroidery_objects (donc cousu juste après lui, par-dessus).
// layer.source_vector est forcé à celui de la base. Undo retire la couche.
// No-op (revert sans effet) si base_id est introuvable.
class AddLayerCommand final : public ICommand {
public:
    AddLayerCommand(ObjectId base_id, document::EmbroideryObject layer)
        : base_id_(base_id), layer_(std::move(layer)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        auto& objs = project.embroidery_objects;
        for (std::size_t i = 0; i < objs.size(); ++i) {
            if (objs[i].id == base_id_) {
                layer_.source_vector = objs[i].source_vector;
                objs.insert(objs.begin() + static_cast<std::ptrdiff_t>(i + 1), layer_);
                applied_ = true;
                return;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        auto& objs = project.embroidery_objects;
        for (std::size_t i = 0; i < objs.size(); ++i) {
            if (objs[i].id == layer_.id) {
                objs.erase(objs.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        applied_ = false;
    }
    [[nodiscard]] std::string name() const override { return "Ajouter une couche"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId base_id_;
    document::EmbroideryObject layer_;
    bool applied_{false};
};

// Supprime un objet vectoriel ET tout objet de broderie qui en dépend
// (source_vector == id) en une seule transaction : sans cela, un objet de
// broderie se retrouverait avec un source_vector orphelin, jamais un état
// valide dans ce document. Undo restaure les deux exactement à leurs index
// d'origine.
class RemoveVectorObjectCommand final : public ICommand {
public:
    explicit RemoveVectorObjectCommand(ObjectId id) : id_(id) {}

    void apply(document::Project& project) override {
        applied_ = false;
        removedEmbroideries_.clear();
        auto& vecs = project.vector_objects;
        std::size_t vecIndex = vecs.size();
        for (std::size_t i = 0; i < vecs.size(); ++i) {
            if (vecs[i].id == id_) {
                vecIndex = i;
                break;
            }
        }
        if (vecIndex == vecs.size()) {
            return; // introuvable : no-op
        }
        removedVector_ = vecs[vecIndex];
        vectorIndex_ = vecIndex;
        vecs.erase(vecs.begin() + static_cast<std::ptrdiff_t>(vecIndex));

        // Deux passes (defaut reel trouve le 2026-09-04 en corrigeant
        // ConvertFillGroupCommand, meme pattern) : un unique passage avant
        // qui erase() au fil de l'eau enregistre l'index COURANT
        // (post-retrait) au lieu de l'index D'ORIGINE des qu'au moins DEUX
        // broderies dependantes CONSECUTIVES partagent ce meme
        // source_vector -- exactement le cas d'un reseau satin
        // auto-genere en plusieurs sections (cf. docs/source/satin.md) --
        // inversant leur ordre a la reinsertion. Retirer en ordre
        // DECROISSANT d'index preserve la validite de tous les index
        // D'ORIGINE deja releves.
        auto& embs = project.embroidery_objects;
        std::vector<std::size_t> dependentIndices;
        for (std::size_t i = 0; i < embs.size(); ++i) {
            if (embs[i].source_vector == id_) {
                dependentIndices.push_back(i);
            }
        }
        for (auto it = dependentIndices.rbegin(); it != dependentIndices.rend(); ++it) {
            removedEmbroideries_.emplace_back(*it, embs[*it]);
            embs.erase(embs.begin() + static_cast<std::ptrdiff_t>(*it));
        }
        // Reinsertion (`revert` ci-dessous) exige l'ordre CROISSANT d'index
        // d'origine -- le retrait ci-dessus les a collectes en ordre
        // DECROISSANT.
        std::reverse(removedEmbroideries_.begin(), removedEmbroideries_.end());
        applied_ = true;
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        const std::size_t vecPos = std::min(vectorIndex_, project.vector_objects.size());
        project.vector_objects.insert(
            project.vector_objects.begin() + static_cast<std::ptrdiff_t>(vecPos), removedVector_);
        // Ordre croissant d'index d'origine : réinsérer dans cet ordre
        // reproduit exactement la disposition initiale.
        for (const auto& [index, emb] : removedEmbroideries_) {
            const std::size_t pos = std::min(index, project.embroidery_objects.size());
            project.embroidery_objects.insert(
                project.embroidery_objects.begin() + static_cast<std::ptrdiff_t>(pos), emb);
        }
        applied_ = false;
    }
    [[nodiscard]] std::string name() const override { return "Supprimer l'objet vectoriel"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::VectorObject removedVector_{};
    std::size_t vectorIndex_{};
    std::vector<std::pair<std::size_t, document::EmbroideryObject>> removedEmbroideries_;
    bool applied_{false};
};

// Remplace TOUTE la géométrie d'un objet vectoriel (instantané pour un revert exact). Sert à
// rendre à un objet le contour brut de sa région de segmentation, par exemple quand le
// recouvrement des tatamis voisins y avait été intégré et ne convient pas à un satin.
class SetVectorPathsCommand final : public ICommand {
public:
    SetVectorPathsCommand(ObjectId object, std::vector<geometry::PathSet> paths, std::string label)
        : object_(object), paths_(std::move(paths)), label_(std::move(label)) {}

    void apply(document::Project& project) override {
        guides_.begin();
        if (auto* object = project.findObject(object_)) {
            before_ = object->paths;
            object->paths = paths_;
            guides_.follow(project, object_);
        }
    }
    void revert(document::Project& project) override {
        guides_.restore(project);
        if (auto* object = project.findObject(object_)) {
            object->paths = before_;
        }
    }
    [[nodiscard]] std::string name() const override { return label_; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }
    // Barreaux de satin directionnel recollés ou invalidés par le dernier `apply`.
    [[nodiscard]] const std::vector<SatinGuideFollowReport>& satinGuideReports() const {
        return guides_.reports();
    }

private:
    ObjectId object_;
    std::vector<geometry::PathSet> paths_;
    std::string label_;
    std::vector<geometry::PathSet> before_;
    SatinGuideFollower guides_;
};

// Déplace un objet vectoriel ENTIER (tous les morceaux, tous les trous)
// d'un même delta — glisser la forme au lieu de déplacer chaque nœud un par
// un (défaut remonté en usage réel : aucune commande n'existait pour ça,
// seule l'édition nœud par nœud était possible).
class TranslateVectorObjectCommand final : public ICommand {
public:
    TranslateVectorObjectCommand(ObjectId object, Vec2um delta) : object_(object), delta_(delta) {}

    void apply(document::Project& project) override { shift(project, delta_); }
    void revert(document::Project& project) override {
        shift(project, Vec2um{-delta_.x, -delta_.y});
    }
    [[nodiscard]] std::string name() const override { return "Déplacer la forme"; }
    // Fusion : une rafale de pas aux flèches sur le même objet = un seul pas
    // (opt-in via `setCoalescable`, jamais pour un glisser souris).
    [[nodiscard]] std::string mergeKey() const override {
        return coalescable_ ? "translate:" + std::to_string(object_.value) + ":" + mergeField_
                            : std::string{};
    }
    bool mergeWith(const ICommand& newer) override {
        const auto* other = dynamic_cast<const TranslateVectorObjectCommand*>(&newer);
        if (other == nullptr || other->object_.value != object_.value) {
            return false;
        }
        delta_ = Vec2um{Micrometers{delta_.x.value + other->delta_.x.value},
                        Micrometers{delta_.y.value + other->delta_.y.value}};
        return true;
    }
    void setCoalescable(bool on) { coalescable_ = on; }
    // Les champs X et Y d'un inspecteur ne doivent pas fusionner entre eux.
    // Champ vide : comportement historique des flèches (déplacements libres).
    void setMergeField(std::string field) { mergeField_ = std::move(field); }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    void shift(document::Project& project, Vec2um delta) const {
        auto* object = project.findObject(object_);
        if (object == nullptr) {
            return;
        }
        for (auto& set : object->paths) {
            for (auto& node : set.outer.nodes) {
                node.pos = node.pos + delta;
            }
            for (auto& hole : set.holes) {
                for (auto& node : hole.nodes) {
                    node.pos = node.pos + delta;
                }
            }
        }
        // Les guides et lignes de rupture d'un remplissage directionnel sont
        // exprimés dans le repère de la forme qu'il remplit : ils la suivent
        // (translation entière, donc inverse exacte au revert).
        for (auto& emb : project.embroidery_objects) {
            if (emb.source_vector != object_) {
                continue;
            }
            if (auto* dir = std::get_if<document::DirectionalFillParams>(&emb.params)) {
                for (auto* paths : {&dir->guides, &dir->break_lines}) {
                    for (auto& path : *paths) {
                        for (auto& node : path.nodes) {
                            node.pos = node.pos + delta;
                        }
                    }
                }
                if (dir->density_gradient) {
                    dir->density_gradient->from = dir->density_gradient->from + delta;
                    dir->density_gradient->to = dir->density_gradient->to + delta;
                }
            }
            // Satin de bordure (HP-STI-004) : ses rails/barreaux suivent le contour.
            if (auto* sat = std::get_if<document::SatinParams>(&emb.params);
                sat != nullptr && sat->border) {
                for (auto* rail : {&sat->rail_a, &sat->rail_b}) {
                    for (auto& node : rail->nodes) {
                        node.pos = node.pos + delta;
                    }
                }
                for (auto& rung : sat->rungs) {
                    rung.a = rung.a + delta;
                    rung.b = rung.b + delta;
                }
                if (sat->entry_point) {
                    sat->entry_point = *sat->entry_point + delta;
                }
                if (sat->exit_point) {
                    sat->exit_point = *sat->exit_point + delta;
                }
            }
            // Idem pour les ancres de guides d'un auto-satin (et ses points
            // d'entrée/sortie), exprimées dans le repère de la région suivie.
            if (auto* sat = std::get_if<document::AutoSatinParams>(&emb.params)) {
                for (auto& guide : sat->guides) {
                    guide.anchor = guide.anchor + delta;
                    // Barreau directionnel et guide en courbe : toute la géométrie suit (une
                    // translation ne change pas l'angle).
                    if (guide.bar_end) {
                        guide.bar_end = *guide.bar_end + delta;
                    }
                    for (auto& point : guide.path) {
                        point = point + delta;
                    }
                }
                if (sat->entry_point) {
                    sat->entry_point = *sat->entry_point + delta;
                }
                if (sat->exit_point) {
                    sat->exit_point = *sat->exit_point + delta;
                }
            }
        }
    }

    ObjectId object_;
    Vec2um delta_;
    bool coalescable_{false};
    std::string mergeField_;
};

// Redimensionne un objet vectoriel ENTIER autour d'un point d'ancrage FIXE
// (le coin opposé à la poignée glissée côté apps/desktop), indépendamment
// sur chaque axe. Les tangentes Bézier (relatives au nœud) sont mises à
// l'échelle avec lui pour conserver la forme des courbes. Undo EXACT par
// instantané (pas une inversion de facteur d'échelle, qui dériverait de
// quelques µm par l'arrondi entier) — même exigence de précision que le
// reste du projet (déterminisme, DST bit-à-bit).
class ScaleVectorObjectCommand final : public ICommand {
public:
    ScaleVectorObjectCommand(ObjectId object, Vec2um anchor, double scaleX, double scaleY)
        : object_(object), anchor_(anchor), scaleX_(std::isfinite(scaleX) ? scaleX : 1.0),
          scaleY_(std::isfinite(scaleY) ? scaleY : 1.0) {}

    void apply(document::Project& project) override {
        auto* object = project.findObject(object_);
        if (object == nullptr) {
            return;
        }
        before_ = object->paths;
        for (auto& set : object->paths) {
            for (auto& node : set.outer.nodes) {
                scaleNode(node);
            }
            for (auto& hole : set.holes) {
                for (auto& node : hole.nodes) {
                    scaleNode(node);
                }
            }
        }
        // Guides/ruptures d'un remplissage directionnel : mis à l'échelle avec
        // la forme ; instantané pour un revert exact (cf. before_).
        directionalBefore_.clear();
        autoSatinBefore_.clear();
        for (auto& emb : project.embroidery_objects) {
            if (emb.source_vector != object_) {
                continue;
            }
            if (auto* dir = std::get_if<document::DirectionalFillParams>(&emb.params)) {
                directionalBefore_.emplace_back(emb.id, *dir);
                for (auto* paths : {&dir->guides, &dir->break_lines}) {
                    for (auto& path : *paths) {
                        for (auto& node : path.nodes) {
                            scaleNode(node);
                        }
                    }
                }
                if (dir->density_gradient) {
                    dir->density_gradient->from = scalePoint(dir->density_gradient->from);
                    dir->density_gradient->to = scalePoint(dir->density_gradient->to);
                }
            }
            if (auto* sat = std::get_if<document::AutoSatinParams>(&emb.params)) {
                autoSatinBefore_.emplace_back(emb.id, *sat);
                for (auto& guide : sat->guides) {
                    guide.anchor = scalePoint(guide.anchor);
                    guide.angle = scaleGuideAngle(guide.angle, guide.absolute);
                    for (auto& point : guide.path) {
                        point = scalePoint(point);
                    }
                    // Barreau directionnel : l'autre extrémité suit, et l'angle est RECALCULÉ
                    // depuis les extrémités arrondies (comme transform_ops), sinon il dériverait
                    // de la direction A → B sous une échelle non uniforme.
                    if (guide.bar_end) {
                        guide.bar_end = scalePoint(*guide.bar_end);
                        double a = std::fmod(
                            std::atan2(
                                static_cast<double>(guide.bar_end->y.value - guide.anchor.y.value),
                                static_cast<double>(guide.bar_end->x.value - guide.anchor.x.value)),
                            std::numbers::pi);
                        if (a < 0.0) {
                            a += std::numbers::pi;
                        }
                        guide.angle = Angle{a >= std::numbers::pi ? 0.0 : a};
                    }
                }
                if (sat->entry_point) {
                    sat->entry_point = scalePoint(*sat->entry_point);
                }
                if (sat->exit_point) {
                    sat->exit_point = scalePoint(*sat->exit_point);
                }
            }
        }
    }
    void revert(document::Project& project) override {
        if (auto* object = project.findObject(object_)) {
            object->paths = before_;
        }
        for (const auto& [id, params] : autoSatinBefore_) {
            if (auto* emb = project.findEmbroidery(id)) {
                if (auto* sat = std::get_if<document::AutoSatinParams>(&emb->params)) {
                    *sat = params;
                }
            }
        }
        for (const auto& [id, params] : directionalBefore_) {
            if (auto* emb = project.findEmbroidery(id)) {
                if (auto* dir = std::get_if<document::DirectionalFillParams>(&emb->params)) {
                    *dir = params;
                }
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Redimensionner la forme"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    [[nodiscard]] static std::int32_t clampToInt32(double v) {
        constexpr double kMax = static_cast<double>(std::numeric_limits<std::int32_t>::max());
        constexpr double kMin = static_cast<double>(std::numeric_limits<std::int32_t>::min());
        return static_cast<std::int32_t>(std::lround(std::clamp(v, kMin, kMax)));
    }
    [[nodiscard]] Vec2um scalePoint(Vec2um p) const {
        const double dx = static_cast<double>((p.x - anchor_.x).value);
        const double dy = static_cast<double>((p.y - anchor_.y).value);
        return Vec2um{
            Micrometers{clampToInt32(static_cast<double>(anchor_.x.value) + dx * scaleX_)},
            Micrometers{clampToInt32(static_cast<double>(anchor_.y.value) + dy * scaleY_)}};
    }
    // Angle d'un guide d'auto-satin après mise à l'échelle (éventuellement anisotrope ou en
    // miroir). Absolu : la direction (cos a, sin a) est transformée comme un vecteur.
    // Relatif (écart à la perpendiculaire de l'axe, qui suit déjà la forme) : un miroir
    // (déterminant négatif) inverse le sens de rotation, donc le signe de l'écart.
    [[nodiscard]] Angle scaleGuideAngle(Angle a, bool absolute) const {
        constexpr double kPi = 3.14159265358979323846;
        const auto wrapHalf = [&](double v) {
            v = std::fmod(v, kPi);
            return v < 0.0 ? v + kPi : v;
        };
        if (absolute) {
            const double x = std::cos(a.radians) * scaleX_;
            const double y = std::sin(a.radians) * scaleY_;
            if (x == 0.0 && y == 0.0) {
                return a;
            }
            return Angle{wrapHalf(std::atan2(y, x))};
        }
        return scaleX_ * scaleY_ < 0.0 ? Angle{wrapHalf(-a.radians)} : a;
    }
    [[nodiscard]] std::optional<Vec2um> scaleTangent(std::optional<Vec2um> t) const {
        if (!t) {
            return std::nullopt;
        }
        return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(t->x.value * scaleX_))},
                      Micrometers{static_cast<std::int32_t>(std::lround(t->y.value * scaleY_))}};
    }
    void scaleNode(geometry::PathNode& node) const {
        node.pos = scalePoint(node.pos);
        node.tan_in = scaleTangent(node.tan_in);
        node.tan_out = scaleTangent(node.tan_out);
    }

    ObjectId object_;
    Vec2um anchor_;
    double scaleX_;
    double scaleY_;
    std::vector<geometry::PathSet> before_;
    std::vector<std::pair<ObjectId, document::DirectionalFillParams>> directionalBefore_;
    std::vector<std::pair<ObjectId, document::AutoSatinParams>> autoSatinBefore_;
};

// Déplace un nœud d'un objet vectoriel.
class MoveNodeCommand final : public ICommand {
public:
    MoveNodeCommand(ObjectId object, document::NodeRef ref, Vec2um oldPos, Vec2um newPos)
        : object_(object), ref_(ref), oldPos_(oldPos), newPos_(newPos) {}

    void apply(document::Project& project) override {
        guides_.begin();
        setPos(project, newPos_);
        guides_.follow(project, object_);
    }
    void revert(document::Project& project) override {
        guides_.restore(project);
        setPos(project, oldPos_);
    }
    [[nodiscard]] std::string name() const override { return "Déplacer un nœud"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }
    [[nodiscard]] const std::vector<SatinGuideFollowReport>& satinGuideReports() const {
        return guides_.reports();
    }

private:
    SatinGuideFollower guides_;
    void setPos(document::Project& project, Vec2um pos) {
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path)) {
                if (ref_.node < path->nodes.size()) {
                    path->nodes[ref_.node].pos = pos;
                }
            }
        }
    }

    ObjectId object_;
    document::NodeRef ref_;
    Vec2um oldPos_;
    Vec2um newPos_;
};

// Déplace une poignée Bézier (tan_in ou tan_out, relative au nœud) d'un objet
// vectoriel. `std::nullopt` efface la poignée (le segment concerné redevient
// droit) — miroir de MoveSatinRailHandleCommand (rails satin), adressé par
// NodeRef comme MoveNodeCommand ci-dessus.
class SetNodeHandleCommand final : public ICommand {
public:
    SetNodeHandleCommand(ObjectId object, document::NodeRef ref, bool isOut,
                         std::optional<Vec2um> oldHandle, std::optional<Vec2um> newHandle)
        : object_(object), ref_(ref), isOut_(isOut), oldHandle_(oldHandle), newHandle_(newHandle) {}

    void apply(document::Project& project) override {
        guides_.begin();
        setHandle(project, newHandle_);
        guides_.follow(project, object_);
    }
    void revert(document::Project& project) override {
        guides_.restore(project);
        setHandle(project, oldHandle_);
    }
    [[nodiscard]] std::string name() const override { return "Déplacer une poignée Bézier"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    SatinGuideFollower guides_;
    void setHandle(document::Project& project, std::optional<Vec2um> handle) {
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path);
                path != nullptr && ref_.node < path->nodes.size()) {
                (isOut_ ? path->nodes[ref_.node].tan_out : path->nodes[ref_.node].tan_in) = handle;
            }
        }
    }

    ObjectId object_;
    document::NodeRef ref_;
    bool isOut_;
    std::optional<Vec2um> oldHandle_;
    std::optional<Vec2um> newHandle_;
};

// Bascule le type (Coin/Lisse) d'un nœud d'objet vectoriel.
class SetNodeTypeCommand final : public ICommand {
public:
    SetNodeTypeCommand(ObjectId object, document::NodeRef ref, geometry::NodeType type)
        : object_(object), ref_(ref), type_(type) {}

    void apply(document::Project& project) override {
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path);
                path != nullptr && ref_.node < path->nodes.size()) {
                previous_ = path->nodes[ref_.node].type;
                path->nodes[ref_.node].type = type_;
            }
        }
        guides_.begin();
        guides_.follow(project, object_);
    }
    void revert(document::Project& project) override {
        guides_.restore(project);
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path);
                path != nullptr && ref_.node < path->nodes.size()) {
                path->nodes[ref_.node].type = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Changer le type de nœud"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId object_;
    document::NodeRef ref_;
    geometry::NodeType type_;
    geometry::NodeType previous_{geometry::NodeType::Corner};
    SatinGuideFollower guides_;
};

// Supprime un nœud d'un objet vectoriel — simplification manuelle d'une
// forme (typiquement après vectorisation d'une région segmentée, quand le
// contour est trop détaillé pour être exploitable tel quel). Refuse de
// vider un chemin sous 3 nœuds (un polygone a besoin d'au moins un
// triangle) : no-op silencieux si la précondition n'est pas respectée,
// l'appelant est censé l'avoir déjà vérifiée avant de pousser la commande.
class RemoveNodeCommand final : public ICommand {
public:
    RemoveNodeCommand(ObjectId object, document::NodeRef ref) : object_(object), ref_(ref) {}

    void apply(document::Project& project) override {
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path);
                path != nullptr && ref_.node < path->nodes.size()) {
                // Minimum valide : 3 nœuds pour un chemin FERMÉ (polygone), 2
                // pour un chemin OUVERT (segment/ligne, ex. importée en DXF) —
                // exiger 3 dans tous les cas bloquait à tort la suppression sur
                // un chemin ouvert de 3 nœuds (défaut remonté en usage réel :
                // « je ne peux pas supprimer certains points »), cf. la même
                // distinction déjà correcte dans geometry::simplify.
                const std::size_t minNodes = path->closed ? 3 : 2;
                if (path->nodes.size() > minNodes) {
                    removed_ = path->nodes[ref_.node];
                    path->nodes.erase(path->nodes.begin() + static_cast<std::ptrdiff_t>(ref_.node));
                    removedApplied_ = true;
                }
            }
        }
        guides_.begin();
        if (removedApplied_) {
            guides_.follow(project, object_);
        }
    }
    void revert(document::Project& project) override {
        if (!removedApplied_) {
            return;
        }
        guides_.restore(project);
        if (auto* object = project.findObject(object_)) {
            if (auto* path = document::path_in(*object, ref_.set, ref_.path);
                path != nullptr && ref_.node <= path->nodes.size()) {
                path->nodes.insert(path->nodes.begin() + static_cast<std::ptrdiff_t>(ref_.node),
                                   removed_);
            }
        }
        removedApplied_ = false;
    }
    [[nodiscard]] std::string name() const override { return "Supprimer un nœud"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId object_;
    document::NodeRef ref_;
    geometry::PathNode removed_{};
    bool removedApplied_{false};
    SatinGuideFollower guides_;
};

// Ajoute en une seule opération plusieurs objets vectoriels et de broderie
// (résultat de l'autonumérisation). L'annulation retire exactement ce lot.
class AddObjectBatchCommand final : public ICommand {
public:
    AddObjectBatchCommand(std::vector<document::VectorObject> vectors,
                          std::vector<document::EmbroideryObject> embroideries,
                          std::string label = "Numérisation automatique")
        : vectors_(std::move(vectors)), embroideries_(std::move(embroideries)),
          label_(std::move(label)) {}

    void apply(document::Project& project) override {
        if (!adopted_) {
            for (auto& v : vectors_) {
                if (!v.calque.valid()) {
                    v.calque = project.active_calque; // calque actif (HP-OBJ-024)
                }
            }
            adopted_ = true;
        }
        for (const auto& v : vectors_) {
            project.vector_objects.push_back(v);
        }
        for (const auto& e : embroideries_) {
            project.embroidery_objects.push_back(e);
        }
    }
    void revert(document::Project& project) override {
        project.vector_objects.resize(project.vector_objects.size() - vectors_.size());
        project.embroidery_objects.resize(project.embroidery_objects.size() - embroideries_.size());
    }
    [[nodiscard]] std::string name() const override { return label_; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    std::vector<document::VectorObject> vectors_;
    std::vector<document::EmbroideryObject> embroideries_;
    std::string label_;
    bool adopted_{false};
};

// Réordonne les objets de broderie selon une permutation d'ObjectId.
class ReorderEmbroideryCommand final : public ICommand {
public:
    explicit ReorderEmbroideryCommand(std::vector<ObjectId> newOrder)
        : newOrder_(std::move(newOrder)) {}

    void apply(document::Project& project) override {
        oldOrder_.clear();
        for (const auto& obj : project.embroidery_objects) {
            oldOrder_.push_back(obj.id);
        }
        reorder(project, newOrder_);
    }
    void revert(document::Project& project) override { reorder(project, oldOrder_); }
    [[nodiscard]] std::string name() const override { return "Réordonner la couture"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    static void reorder(document::Project& project, const std::vector<ObjectId>& order) {
        std::vector<document::EmbroideryObject> next;
        next.reserve(project.embroidery_objects.size());
        for (const ObjectId id : order) {
            if (auto* obj = project.findEmbroidery(id)) {
                next.push_back(*obj);
            }
        }
        if (next.size() == project.embroidery_objects.size()) {
            project.embroidery_objects = std::move(next);
        }
    }

    std::vector<ObjectId> newOrder_;
    std::vector<ObjectId> oldOrder_;
};

// Verrouille/déverrouille un objet de broderie (position figée à l'optimisation).
class SetEmbroideryLockCommand final : public ICommand {
public:
    SetEmbroideryLockCommand(ObjectId id, bool locked) : id_(id), locked_(locked) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->locked;
            obj->locked = locked_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->locked = previous_;
        }
    }
    [[nodiscard]] std::string name() const override {
        return locked_ ? "Figer l'ordre de l'objet" : "Libérer l'ordre de l'objet";
    }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    bool locked_;
    bool previous_{false};
};

// Entrée/sortie automatiques d'un objet (HP-ENG-010) : hérite du projet, force ou refuse
// le choix automatique du sens de couture. Annulable ; sans effet si l'objet a disparu.
class SetEmbroideryJoinModeCommand final : public ICommand {
public:
    SetEmbroideryJoinModeCommand(ObjectId id, document::JoinMode mode) : id_(id), mode_(mode) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->join;
            obj->join = mode_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->join = previous_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Entrée/sortie automatiques"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::JoinMode mode_;
    document::JoinMode previous_{document::JoinMode::Inherit};
};

// Connecteur après l'objet (HP-SEQ-005) : suit le projet, force la coupe ou la supprime. Annulable
// ; sans effet si l'objet a disparu.
class SetEmbroideryConnectorModeCommand final : public ICommand {
public:
    SetEmbroideryConnectorModeCommand(ObjectId id, document::ConnectorMode mode)
        : id_(id), mode_(mode) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->connector;
            obj->connector = mode_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->connector = previous_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Connecteur après l'objet"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::ConnectorMode mode_;
    document::ConnectorMode previous_{document::ConnectorMode::Inherit};
};

// « Ne pas coudre sous les objets qui recouvrent » (HP-ENG-011) : active/désactive l'option et fixe
// le recouvrement conservé. Annulable ; sans effet si l'objet a disparu.
class SetEmbroideryKnockoutCommand final : public ICommand {
public:
    SetEmbroideryKnockoutCommand(ObjectId id, bool enabled, Micrometers margin)
        : id_(id), enabled_(enabled), margin_(margin) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previousEnabled_ = obj->knockout;
            previousMargin_ = obj->knockout_margin;
            obj->knockout = enabled_;
            obj->knockout_margin = margin_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->knockout = previousEnabled_;
            obj->knockout_margin = previousMargin_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Retirer les points cachés"; }
    [[nodiscard]] std::string mergeKey() const override {
        return "knockout:" + std::to_string(id_.value);
    }
    bool mergeWith(const ICommand& newer) override {
        const auto* other = dynamic_cast<const SetEmbroideryKnockoutCommand*>(&newer);
        if (other == nullptr || other->id_.value != id_.value) {
            return false;
        }
        enabled_ = other->enabled_; // `previous*` restent l'état d'avant la première frappe
        margin_ = other->margin_;
        return true;
    }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    bool enabled_;
    Micrometers margin_;
    bool previousEnabled_{false};
    Micrometers previousMargin_{300};
};

// Affiche/masque un objet de broderie (case « visible » du panneau Document). Un objet
// masqué n'est ni dessiné ni cousu : annulable comme toute mutation du document.
class SetEmbroideryVisibleCommand final : public ICommand {
public:
    SetEmbroideryVisibleCommand(ObjectId id, bool visible) : id_(id), visible_(visible) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->visible;
            obj->visible = visible_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->visible = previous_;
        }
    }
    [[nodiscard]] std::string name() const override {
        return visible_ ? "Afficher l'objet" : "Masquer l'objet";
    }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    bool visible_;
    bool previous_{true};
};

// Modification atomique et annulable de la mémoire sémantique.
class SetEmbroiderySemanticCommand final : public ICommand {
public:
    SetEmbroiderySemanticCommand(ObjectId id, std::optional<document::SemanticAnnotation> next)
        : id_(id), next_(std::move(next)) {}

    void apply(document::Project& project) override {
        if (auto* object = project.findEmbroidery(id_)) {
            previous_ = object->semantic;
            object->semantic = next_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* object = project.findEmbroidery(id_)) {
            object->semantic = previous_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Mémoire sémantique"; }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::optional<document::SemanticAnnotation> next_;
    std::optional<document::SemanticAnnotation> previous_;
};

// Renomme un objet de broderie (double-clic dans le panneau Document).
class RenameEmbroideryCommand final : public ICommand {
public:
    RenameEmbroideryCommand(ObjectId id, std::string name) : id_(id), name_(std::move(name)) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->name;
            obj->name = name_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->name = previous_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Renommer l'objet"; }

    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::string name_;
    std::string previous_;
};

// Convertit des objets de broderie en remplissage tatami (conserve id, source,
// couleur, nom). Sert à réparer les satins automatiques naïfs qui débordent :
// le tatami est découpé sur la région, donc ne sort jamais du contour. Chaque
// paramètre d'origine est mémorisé pour un retour exact.
class ConvertFillsToTatamiCommand final : public ICommand {
public:
    explicit ConvertFillsToTatamiCommand(std::vector<ObjectId> targets)
        : targets_(std::move(targets)) {}

    void apply(document::Project& project) override {
        previous_.clear();
        for (const ObjectId id : targets_) {
            if (auto* obj = project.findEmbroidery(id)) {
                previous_.emplace_back(id, obj->params);
                obj->params = document::TatamiParams{};
            }
        }
    }
    void revert(document::Project& project) override {
        for (const auto& [id, params] : previous_) {
            if (auto* obj = project.findEmbroidery(id)) {
                obj->params = params;
            }
        }
        previous_.clear();
    }
    [[nodiscard]] std::string name() const override { return "Convertir en tatami"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    std::vector<ObjectId> targets_;
    std::vector<std::pair<ObjectId, document::StitchParams>> previous_;
};

// Remplace le TYPE de points d'un objet de broderie (contour / tatami / satin).
// Les nouveaux paramètres sont construits par l'appelant (le satin exige des
// rails, calculés avant la commande). L'annulation restaure les paramètres
// exacts. Marque aussi `intent` à `ForcedUserChoice` (§21/§24 du plan de
// refonte satin, 2026-08-14) -- une conversion de type via cette commande
// est TOUJOURS une action explicite de l'utilisateur (menu contextuel /
// inspecteur), jamais une classification automatique ; l'intention
// PRÉCÉDENTE est restaurée à l'identique par `revert`, comme `params_`.
class SetStitchTypeCommand final : public ICommand {
public:
    SetStitchTypeCommand(ObjectId id, document::StitchParams params, std::string label)
        : id_(id), params_(std::move(params)), label_(std::move(label)) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->params;
            previousIntent_ = obj->intent;
            obj->params = params_;
            obj->intent = document::EmbroideryIntent::ForcedUserChoice;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->params = previous_;
            obj->intent = previousIntent_;
        }
    }
    [[nodiscard]] std::string name() const override { return label_; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::StitchParams params_;
    std::string label_;
    document::StitchParams previous_{document::RunningStitchParams{}};
    document::EmbroideryIntent previousIntent_{document::EmbroideryIntent::AutoChoice};
};

// Change le type de points d'un GROUPE d'objets de broderie partageant le
// même `source_vector` -- défaut réel signalé par l'utilisateur (2026-09-04,
// « résidu de satin qui reste même en revenant en tatami ») : un réseau
// satin auto-généré en plusieurs sections (`createSatinObject`/
// `autoConvertToSatin`/autodigitize, cf. docs/source/satin.md, "le moteur
// topologique peut produire plusieurs sections ouvertes partageant la même
// source") est plusieurs `EmbroideryObject` distincts pour UN seul
// `source_vector`. `SetStitchTypeCommand` (ci-dessus) ne touche qu'UN seul
// de ces objets -- celui trouvé par `MainWindow::embroideryForVector`, qui
// ne renvoie que le premier. Les autres sections restent inchangées :
// toujours du satin RÉEL, généré et affiché normalement -- pas un artefact
// de rendu, un vrai objet de broderie non converti. Contrairement au satin
// (qui ne remplit QUE sa propre section), tatami et contour cousu remplissent
// TOUJOURS la totalité de `source_vector` : les sections satin restantes
// sont donc à la fois visuellement un résidu ET géométriquement redondantes
// une fois qu'un objet du groupe couvre déjà tout le contour.
//
// Cette commande convertit l'objet ANCRE (`anyMemberId`, résolu par
// l'appelant exactement comme avant) au nouveau type. Si l'ancre est un satin
// à rails, elle RETIRE les autres sections satin du même `source_vector`.
// Les couches indépendantes (notamment fond/ dessus du fondu) sont conservées.
// Jamais une conversion en masse
// (qui dupliquerait le remplissage tatami/contour N fois sur la même
// surface, cf. docs/source/satin.md pour cette limitation connexe). Sans
// sections sœurs (cas courant, un seul objet par `source_vector`), se
// comporte exactement comme `SetStitchTypeCommand`. Annulation : restaure
// l'objet ancre et réinsère les sections retirées à leurs index d'origine
// exacts, en ordre croissant (même garantie que `RemoveVectorObjectCommand`
// ci-dessus).
class ConvertFillGroupCommand final : public ICommand {
public:
    ConvertFillGroupCommand(ObjectId anyMemberId, document::StitchParams params, std::string label)
        : anyMemberId_(anyMemberId), params_(std::move(params)), label_(std::move(label)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        removedSiblings_.clear();
        auto& embs = project.embroidery_objects;
        const auto anchorIt =
            std::find_if(embs.begin(), embs.end(),
                         [&](const document::EmbroideryObject& e) { return e.id == anyMemberId_; });
        if (anchorIt == embs.end()) {
            return; // objet ancre introuvable : no-op, comme les autres commandes de ce fichier
        }
        const ObjectId sourceVector = anchorIt->source_vector;
        primaryId_ = anchorIt->id;
        previousParams_ = anchorIt->params;
        previousIntent_ = anchorIt->intent;
        const bool collapseSatinSections = anchorIt->is_satin();
        anchorIt->params = params_;
        anchorIt->intent = document::EmbroideryIntent::ForcedUserChoice;

        // Deux passes : d'abord repere les INDICES D'ORIGINE de toutes les
        // sections soeurs SANS muter `embs`, puis les retire en partant de
        // l'index le plus haut. Erreur reelle trouvee en ecrivant le test
        // de cette commande (2026-09-04) : un unique passage avant qui
        // erase() au fil de l'eau enregistre l'index COURANT (post-retrait)
        // au lieu de l'index D'ORIGINE des qu'au moins DEUX sections
        // consecutives partagent le meme source_vector -- exactement le cas
        // typique d'un reseau satin auto-genere -- inversant leur ordre a
        // la reinsertion. Retirer en ordre DECROISSANT d'index preserve la
        // validite de tous les index D'ORIGINE deja releves (aucun decalage
        // en amont d'un retrait).
        std::vector<std::size_t> siblingIndices;
        for (std::size_t i = 0; i < embs.size(); ++i) {
            if (collapseSatinSections && embs[i].is_satin() && embs[i].id != primaryId_ &&
                embs[i].source_vector == sourceVector) {
                siblingIndices.push_back(i);
            }
        }
        for (auto it = siblingIndices.rbegin(); it != siblingIndices.rend(); ++it) {
            removedSiblings_.emplace_back(*it, embs[*it]);
            embs.erase(embs.begin() + static_cast<std::ptrdiff_t>(*it));
        }
        // `removedSiblings_` est ici en ordre DECROISSANT d'index d'origine
        // (retrait de la fin vers le debut) -- `revert` a besoin de l'ordre
        // CROISSANT pour reinserer correctement (cf. son propre commentaire).
        std::reverse(removedSiblings_.begin(), removedSiblings_.end());
        applied_ = true;
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        if (auto* obj = project.findEmbroidery(primaryId_)) {
            obj->params = previousParams_;
            obj->intent = previousIntent_;
        }
        // Ordre croissant d'index d'origine (déjà l'ordre de collecte,
        // scan avant) : réinsérer dans cet ordre reproduit exactement la
        // disposition initiale, même garantie que `RemoveVectorObjectCommand`.
        for (const auto& [index, emb] : removedSiblings_) {
            const std::size_t pos = std::min(index, project.embroidery_objects.size());
            project.embroidery_objects.insert(
                project.embroidery_objects.begin() + static_cast<std::ptrdiff_t>(pos), emb);
        }
        removedSiblings_.clear();
        applied_ = false;
    }
    [[nodiscard]] std::string name() const override { return label_; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId anyMemberId_;
    document::StitchParams params_;
    std::string label_;
    ObjectId primaryId_{};
    document::StitchParams previousParams_{document::RunningStitchParams{}};
    document::EmbroideryIntent previousIntent_{document::EmbroideryIntent::AutoChoice};
    std::vector<std::pair<std::size_t, document::EmbroideryObject>> removedSiblings_;
    bool applied_{false};
};

// Change la taille du cadre de broderie (persistée dans le .osp). L'analyse
// « hors cadre » et l'affichage du cadre s'y réfèrent.
class SetCanvasCommand final : public ICommand {
public:
    explicit SetCanvasCommand(document::Canvas canvas) : canvas_(canvas) {}

    void apply(document::Project& project) override {
        previous_ = project.canvas;
        project.canvas = canvas_;
    }
    void revert(document::Project& project) override { project.canvas = previous_; }
    [[nodiscard]] std::string name() const override { return "Modifier la taille du cadre"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    document::Canvas canvas_;
    document::Canvas previous_{};
};

// Modifie les PARAMÈTRES de couture d'un objet (même type de point), depuis
// l'inspecteur. Remplace les `StitchParams` et mémorise les précédents pour un
// retour exact. Généralise `SetFillAngleCommand` à tous les champs.
class SetStitchParamsCommand final : public ICommand {
public:
    // `field` : libellé du champ modifié (« Espacement des rangées »), repris dans
    // le nom d'historique ; une rafale de modifications du MÊME champ du même
    // objet est fusionnée en un seul pas par `UndoStack` (cf. `mergeKey`).
    SetStitchParamsCommand(ObjectId id, document::StitchParams params, std::string field = {})
        : id_(id), params_(std::move(params)), field_(std::move(field)) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previous_ = obj->params;
            obj->params = params_;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->params = previous_;
        }
    }
    [[nodiscard]] std::string name() const override {
        return field_.empty() ? "Modifier les paramètres de couture" : "Modifier : " + field_;
    }
    [[nodiscard]] std::string mergeKey() const override {
        return field_.empty() ? std::string{}
                              : "params:" + std::to_string(id_.value) + ":" + field_;
    }
    bool mergeWith(const ICommand& newer) override {
        const auto* other = dynamic_cast<const SetStitchParamsCommand*>(&newer);
        if (other == nullptr || other->id_.value != id_.value || other->field_ != field_) {
            return false;
        }
        params_ = other->params_; // `previous_` reste l'état d'avant la première
        return true;
    }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::StitchParams params_;
    std::string field_;
    document::StitchParams previous_{document::RunningStitchParams{}};
};

// Change l'orientation des fils (angle des rangées) d'un remplissage tatami.
// Les points sont régénérés depuis les paramètres (ADR-014), donc modifier
// l'angle suffit à réorienter la couture ; l'annulation restaure l'angle.
class SetFillAngleCommand final : public ICommand {
public:
    SetFillAngleCommand(ObjectId id, Angle angle) : id_(id), angle_(angle) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* tatami = std::get_if<document::TatamiParams>(&obj->params)) {
                previous_ = tatami->angle;
                tatami->angle = angle_;
            }
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* tatami = std::get_if<document::TatamiParams>(&obj->params)) {
                tatami->angle = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override {
        return "Modifier l'orientation du remplissage";
    }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    Angle angle_;
    Angle previous_{0.0};
};

// Édition des guides / lignes de rupture d'un remplissage directionnel depuis
// le canevas (tracer, déplacer un point, supprimer). Les nouveaux paramètres
// complets sont construits par l'appelant ; la commande n'agit que si l'objet
// porte TOUJOURS un remplissage directionnel (sinon no-op, comme les autres
// commandes de ce fichier sur un objet introuvable). `label` nomme le geste
// dans l'historique (« Tracer un guide », « Déplacer un point de guide »…).
class EditDirectionalFillCommand final : public ICommand {
public:
    EditDirectionalFillCommand(ObjectId id, document::DirectionalFillParams params,
                               std::string label)
        : id_(id), params_(std::move(params)), label_(std::move(label)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* dir = std::get_if<document::DirectionalFillParams>(&obj->params)) {
                previous_ = *dir;
                *dir = params_;
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* dir = std::get_if<document::DirectionalFillParams>(&obj->params)) {
                *dir = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override { return label_; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::DirectionalFillParams params_;
    std::string label_;
    document::DirectionalFillParams previous_{};
    bool applied_{false};
};

// Édition des paramètres d'un AUTO-SATIN (espacement, fractionnement, finitions)
// et de ses guides d'orientation depuis l'inspecteur ou le canevas. Les nouveaux
// paramètres complets sont construits par l'appelant ; la commande n'agit que si
// l'objet porte TOUJOURS un auto-satin (sinon no-op). `label` nomme le geste
// dans l'historique (« Ajouter un guide d'orientation »…). Annulation exacte.
class EditAutoSatinCommand final : public ICommand {
public:
    EditAutoSatinCommand(ObjectId id, document::AutoSatinParams params, std::string label)
        : id_(id), params_(std::move(params)), label_(std::move(label)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* sat = std::get_if<document::AutoSatinParams>(&obj->params)) {
                previous_ = *sat;
                *sat = params_;
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* sat = std::get_if<document::AutoSatinParams>(&obj->params)) {
                *sat = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override { return label_; }
    // Fusion opt-in (pas de molette sur l'angle d'un guide : un pas par rafale).
    [[nodiscard]] std::string mergeKey() const override {
        return mergeTag_.empty() ? std::string{}
                                 : "autosatin:" + std::to_string(id_.value) + ":" + mergeTag_;
    }
    bool mergeWith(const ICommand& newer) override {
        const auto* other = dynamic_cast<const EditAutoSatinCommand*>(&newer);
        if (other == nullptr || other->id_.value != id_.value) {
            return false;
        }
        params_ = other->params_;
        return true;
    }
    void setMergeTag(std::string tag) { mergeTag_ = std::move(tag); }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    document::AutoSatinParams params_;
    std::string label_;
    std::string mergeTag_;
    document::AutoSatinParams previous_{};
    bool applied_{false};
};

// Retouches manuelles de points generes (Lot 8.1, cf. docs/lot8-manual-editing-design.md
// SS3). `raw_fingerprint`/`raw_point_count` sont le fingerprint/la taille de
// `stitch_generation::raw_slice(objet)` sur la sequence ACTUELLE, calcules par
// l'appelant AVANT de construire la commande (meme convention que
// `SetSegmentationCommand` : un calcul faillible/couteux a lieu hors de la
// commande). Ce choix evite une dependance circulaire libs/commands ->
// libs/stitch_generation (qui depend deja de libs/document, jamais l'inverse) :
// la commande ne connait que document::Project, jamais generate_sequence.
namespace detail {

// Etat memorise par une commande d'edition de point pour un revert exact.
struct StitchEditContext {
    bool valid{false};        // apply() a reellement modifie le document
    bool createdEntry{false}; // l'entree base_index n'existait pas avant
    bool wasClean{false};     // overrides etait vide avant (transition Clean->ManuallyEdited)
    document::StitchOverride previousEntry{};
    std::uint64_t previousFingerprint{0};
    std::uint32_t previousPointCount{0};
};

// Localise (en la creant si besoin) l'entree `overrides[base_index]` de
// l'objet `id`, prete a recevoir la mutation du champ specifique de
// l'appelant (moved_to/forced_type/trim_after). Refuse (retourne nullptr,
// aucune mutation) si l'objet est introuvable, si `base_index` deborde la vue
// brute actuelle (`raw_point_count`), ou si l'objet est deja `Dirty` --
// aucune commande ne doit faire revivre un objet Dirty sans passage explicite
// par `DiscardOverridesCommand` (cadrage SS1, "pas de transition Dirty ->
// ManuallyEdited").
[[nodiscard]] inline document::StitchOverride*
begin_stitch_edit(document::Project& project, ObjectId id, std::size_t base_index,
                  std::uint64_t raw_fingerprint, std::uint32_t raw_point_count,
                  StitchEditContext& ctx) {
    ctx = StitchEditContext{};

    auto* obj = project.findEmbroidery(id);
    if (obj == nullptr || base_index >= raw_point_count) {
        return nullptr;
    }
    const bool wasEmpty = obj->overrides.empty();
    const bool dirty = !wasEmpty && (obj->edited_point_count != raw_point_count ||
                                     obj->edited_fingerprint != raw_fingerprint);
    if (dirty) {
        return nullptr;
    }

    ctx.wasClean = wasEmpty;
    ctx.previousFingerprint = obj->edited_fingerprint;
    ctx.previousPointCount = obj->edited_point_count;
    if (wasEmpty) {
        obj->edited_fingerprint = raw_fingerprint;
        obj->edited_point_count = raw_point_count;
    }

    auto it = std::find_if(
        obj->overrides.begin(), obj->overrides.end(),
        [base_index](const document::StitchOverride& o) { return o.base_index == base_index; });
    ctx.valid = true;
    if (it != obj->overrides.end()) {
        ctx.createdEntry = false;
        ctx.previousEntry = *it;
        return &*it;
    }
    ctx.createdEntry = true;
    document::StitchOverride fresh;
    fresh.base_index = base_index;
    obj->overrides.push_back(fresh);
    return &obj->overrides.back();
}

// Une entree sans aucune modification effective (ni position, ni type force,
// ni coupe demandee) : jamais un etat valide a persister (cf. validation
// stricte a la lecture, `json_serialize.cpp::overrides_from_json`, revue
// corrective 8.1 point 4). `SetStitchTrimCommand` est la seule commande qui
// peut y ramener une entree existante (poser trim_after=false efface son
// seul champ effectif) -- Move/SetType posent toujours un champ a valeur non
// vide, jamais de retour a l'etat vide par ce chemin.
[[nodiscard]] inline bool is_override_empty(const document::StitchOverride& o) {
    return !o.moved_to.has_value() && !o.forced_type.has_value() && !o.trim_after && !o.deleted &&
           o.inserted_after.empty();
}

// Annule exactement l'effet de `begin_stitch_edit` (entree restauree ou
// retiree, `edited_fingerprint`/`edited_point_count` restaures si la
// transition Clean->ManuallyEdited avait eu lieu). No-op si `apply()` n'avait
// rien modifie (`ctx.valid == false`). Gere aussi le cas ou `apply()` a videe
// puis retiree une entree PREEXISTANTE (`SetStitchTrimCommand`, cf.
// `is_override_empty`) : l'entree n'est alors plus trouvable par
// `base_index`, il faut la reinserer depuis `ctx.previousEntry` plutot que de
// ne rien faire.
inline void end_stitch_edit(document::Project& project, ObjectId id, std::size_t base_index,
                            const StitchEditContext& ctx) {
    if (!ctx.valid) {
        return;
    }
    auto* obj = project.findEmbroidery(id);
    if (obj == nullptr) {
        return;
    }
    auto it = std::find_if(
        obj->overrides.begin(), obj->overrides.end(),
        [base_index](const document::StitchOverride& o) { return o.base_index == base_index; });
    if (ctx.createdEntry) {
        if (it != obj->overrides.end()) {
            obj->overrides.erase(it);
        }
    } else if (it != obj->overrides.end()) {
        *it = ctx.previousEntry;
    } else {
        obj->overrides.push_back(ctx.previousEntry);
    }
    if (ctx.wasClean) {
        obj->edited_fingerprint = ctx.previousFingerprint;
        obj->edited_point_count = ctx.previousPointCount;
    }
}

} // namespace detail

// Deplace un point genere (`StitchOverride::moved_to`). Seule la position est
// posee ; l'eligibilite de la cible (Stitch en passe TopStitch) est validee
// plus tard par `stitch_generation::apply_manual_overrides`, pas ici (le
// coeur pur reste l'unique source de verite sur l'eligibilite, cf. cadrage
// SS1).
class MoveStitchPointCommand final : public ICommand {
public:
    MoveStitchPointCommand(ObjectId id, std::size_t base_index, Vec2um new_pos,
                           std::uint64_t raw_fingerprint, std::uint32_t raw_point_count)
        : id_(id), base_index_(base_index), new_pos_(new_pos), raw_fingerprint_(raw_fingerprint),
          raw_point_count_(raw_point_count) {}

    void apply(document::Project& project) override {
        if (auto* entry = detail::begin_stitch_edit(project, id_, base_index_, raw_fingerprint_,
                                                    raw_point_count_, ctx_)) {
            entry->moved_to = new_pos_;
        }
    }
    void revert(document::Project& project) override {
        detail::end_stitch_edit(project, id_, base_index_, ctx_);
    }
    [[nodiscard]] std::string name() const override { return "Déplacer un point"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::size_t base_index_;
    Vec2um new_pos_;
    std::uint64_t raw_fingerprint_;
    std::uint32_t raw_point_count_;
    detail::StitchEditContext ctx_;
};

// Force le type d'un point genere (`StitchOverride::forced_type`) : seule
// transition permise en MVP, Stitch<->Jump (cadrage SS2.2).
class SetStitchPointTypeCommand final : public ICommand {
public:
    SetStitchPointTypeCommand(ObjectId id, std::size_t base_index,
                              document::StitchPointType forced_type, std::uint64_t raw_fingerprint,
                              std::uint32_t raw_point_count)
        : id_(id), base_index_(base_index), forced_type_(forced_type),
          raw_fingerprint_(raw_fingerprint), raw_point_count_(raw_point_count) {}

    void apply(document::Project& project) override {
        if (auto* entry = detail::begin_stitch_edit(project, id_, base_index_, raw_fingerprint_,
                                                    raw_point_count_, ctx_)) {
            entry->forced_type = forced_type_;
        }
    }
    void revert(document::Project& project) override {
        detail::end_stitch_edit(project, id_, base_index_, ctx_);
    }
    [[nodiscard]] std::string name() const override { return "Changer le type de point"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::size_t base_index_;
    document::StitchPointType forced_type_;
    std::uint64_t raw_fingerprint_;
    std::uint32_t raw_point_count_;
    detail::StitchEditContext ctx_;
};

// Ajoute/retire un `Trim` juste apres un point genere
// (`StitchOverride::trim_after`, cadrage SS2.3). N'ajoute ni ne supprime de
// point de couture : une commande machine supplementaire seulement.
class SetStitchTrimCommand final : public ICommand {
public:
    SetStitchTrimCommand(ObjectId id, std::size_t base_index, bool trim_after,
                         std::uint64_t raw_fingerprint, std::uint32_t raw_point_count)
        : id_(id), base_index_(base_index), trim_after_(trim_after),
          raw_fingerprint_(raw_fingerprint), raw_point_count_(raw_point_count) {}

    void apply(document::Project& project) override {
        if (!trim_after_) {
            // Retirer un Trim qui n'existe deja pas est un no-op : ne jamais
            // creer d'entree vide via begin_stitch_edit, ni faire passer
            // l'objet de Clean a ManuallyEdited pour rien (revue corrective
            // 8.1, point 5). Ne s'applique qu'a trim_after_ == false : poser
            // trim_after_ == true est toujours une modification effective,
            // meme sur un index sans entree prealable.
            auto* obj = project.findEmbroidery(id_);
            const bool hasEntry =
                obj != nullptr && std::any_of(obj->overrides.begin(), obj->overrides.end(),
                                              [this](const document::StitchOverride& o) {
                                                  return o.base_index == base_index_;
                                              });
            if (!hasEntry) {
                return;
            }
        }
        if (auto* entry = detail::begin_stitch_edit(project, id_, base_index_, raw_fingerprint_,
                                                    raw_point_count_, ctx_)) {
            entry->trim_after = trim_after_;
            if (detail::is_override_empty(*entry)) {
                // trim_after etait le seul champ effectif de cette entree
                // PREEXISTANTE (sinon `ctx_.createdEntry` serait vrai et le
                // garde-fou ci-dessus l'aurait empechee d'exister) : la
                // retirer plutot que de laisser une entree vide, invalide a
                // la relecture (`json_serialize.cpp`). `end_stitch_edit` sait
                // la reinserer depuis `ctx_.previousEntry` si `revert()` est
                // appele ensuite.
                if (auto* obj = project.findEmbroidery(id_)) {
                    auto it = std::find_if(obj->overrides.begin(), obj->overrides.end(),
                                           [this](const document::StitchOverride& o) {
                                               return o.base_index == base_index_;
                                           });
                    if (it != obj->overrides.end()) {
                        obj->overrides.erase(it);
                    }
                }
            }
        }
    }
    void revert(document::Project& project) override {
        detail::end_stitch_edit(project, id_, base_index_, ctx_);
    }
    [[nodiscard]] std::string name() const override { return "Modifier la coupe de fil"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::size_t base_index_;
    bool trim_after_;
    std::uint64_t raw_fingerprint_;
    std::uint32_t raw_point_count_;
    detail::StitchEditContext ctx_;
};

// Abandonne les retouches manuelles d'un objet (seule sortie de l'etat Dirty
// en MVP, cadrage SS1/SS3) : vide `overrides` et remet le
// fingerprint/compteur a zero. Toujours annulable, meme depuis Dirty (aucune
// perte : l'ancien contenu est memorise pour le revert).
class DiscardOverridesCommand final : public ICommand {
public:
    explicit DiscardOverridesCommand(ObjectId id) : id_(id) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            previousOverrides_ = obj->overrides;
            previousFingerprint_ = obj->edited_fingerprint;
            previousPointCount_ = obj->edited_point_count;
            obj->overrides.clear();
            obj->edited_fingerprint = 0;
            obj->edited_point_count = 0;
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            obj->overrides = previousOverrides_;
            obj->edited_fingerprint = previousFingerprint_;
            obj->edited_point_count = previousPointCount_;
        }
    }
    [[nodiscard]] std::string name() const override { return "Abandonner les retouches"; }
    [[nodiscard]] bool affectsSegmentation() const override { return false; }

private:
    ObjectId id_;
    std::vector<document::StitchOverride> previousOverrides_;
    std::uint64_t previousFingerprint_{0};
    std::uint32_t previousPointCount_{0};
};

// Édition atomique des guides transversaux d'une colonne satin. La validation
// géométrique (projection sur les deux rails et monotonie) est effectuée avant
// construction par l'outil interactif ; ces commandes protègent néanmoins le
// document contre un identifiant/type/index devenu obsolète entre le geste et
// son commit (changement de sélection ou de projet).
class AddSatinGuideCommand final : public ICommand {
public:
    AddSatinGuideCommand(ObjectId id, document::SatinRung guide, std::size_t index)
        : id_(id), guide_(guide), index_(index) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ <= satin->rungs.size()) {
                satin->rungs.insert(satin->rungs.begin() + static_cast<std::ptrdiff_t>(index_),
                                    guide_);
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_)
            return;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ < satin->rungs.size()) {
                satin->rungs.erase(satin->rungs.begin() + static_cast<std::ptrdiff_t>(index_));
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Ajouter un guide satin"; }

private:
    ObjectId id_;
    document::SatinRung guide_;
    std::size_t index_{};
    bool applied_{false};
};

struct SatinGuideAddition {
    ObjectId id{};
    document::SatinRung guide{};
    std::size_t index{};
};

// Ajoute exactement un guide interne par section comme une transaction unique.
// Toutes les sections sont validées avant la première insertion ; les objets
// dupliqués sont refusés car une section de réseau correspond à un objet satin.
class AddSatinGuidesCommand final : public ICommand {
public:
    explicit AddSatinGuidesCommand(std::vector<SatinGuideAddition> additions)
        : additions_(std::move(additions)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (!targetsAreValid(project)) {
            return;
        }
        for (const auto& addition : additions_) {
            auto* object = project.findEmbroidery(addition.id);
            auto& rungs = std::get<document::SatinParams>(object->params).rungs;
            rungs.insert(rungs.begin() + static_cast<std::ptrdiff_t>(addition.index),
                         addition.guide);
        }
        applied_ = true;
    }

    void revert(document::Project& project) override {
        if (!applied_ || !insertionsAreIntact(project)) {
            return;
        }
        for (const auto& addition : additions_) {
            auto* object = project.findEmbroidery(addition.id);
            auto& rungs = std::get<document::SatinParams>(object->params).rungs;
            rungs.erase(rungs.begin() + static_cast<std::ptrdiff_t>(addition.index));
        }
        applied_ = false;
    }

    [[nodiscard]] std::string name() const override {
        return "Ajouter des guides satin coordonnés";
    }

private:
    [[nodiscard]] bool targetsAreValid(document::Project& project) const {
        if (additions_.empty()) {
            return false;
        }
        std::vector<std::uint64_t> ids;
        ids.reserve(additions_.size());
        for (const auto& addition : additions_) {
            auto* object = project.findEmbroidery(addition.id);
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr || addition.index > satin->rungs.size()) {
                return false;
            }
            ids.push_back(addition.id.value);
        }
        std::sort(ids.begin(), ids.end());
        return std::adjacent_find(ids.begin(), ids.end()) == ids.end();
    }

    [[nodiscard]] bool insertionsAreIntact(document::Project& project) const {
        for (const auto& addition : additions_) {
            auto* object = project.findEmbroidery(addition.id);
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr || addition.index >= satin->rungs.size() ||
                satin->rungs[addition.index] != addition.guide) {
                return false;
            }
        }
        return true;
    }

    std::vector<SatinGuideAddition> additions_;
    bool applied_{false};
};

class MoveSatinGuideCommand final : public ICommand {
public:
    MoveSatinGuideCommand(ObjectId id, std::size_t index, document::SatinRung guide)
        : id_(id), index_(index), guide_(guide) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ < satin->rungs.size()) {
                previous_ = satin->rungs[index_];
                satin->rungs[index_] = guide_;
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_)
            return;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ < satin->rungs.size()) {
                satin->rungs[index_] = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Déplacer un guide satin"; }

private:
    ObjectId id_;
    std::size_t index_{};
    document::SatinRung guide_;
    document::SatinRung previous_{};
    bool applied_{false};
};

struct SatinGuideEdit {
    ObjectId id{};
    std::size_t index{};
    document::SatinRung guide{};
};

// Applique plusieurs guides comme une seule transaction undo/redo. Les cibles
// sont toutes validées avant la première mutation : une section supprimée,
// devenue non-satin ou un doublon rend l'ensemble neutre, sans état partiel.
// La projection et la monotonie restent validées par stitch_generation avant
// la construction de la commande, comme pour MoveSatinGuideCommand.
class MoveSatinGuidesCommand final : public ICommand {
public:
    explicit MoveSatinGuidesCommand(std::vector<SatinGuideEdit> edits) : edits_(std::move(edits)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        previous_.clear();
        if (!targetsAreValid(project)) {
            return;
        }
        previous_.reserve(edits_.size());
        for (const auto& edit : edits_) {
            auto* object = project.findEmbroidery(edit.id);
            auto& satin = std::get<document::SatinParams>(object->params);
            previous_.push_back(satin.rungs[edit.index]);
        }
        for (const auto& edit : edits_) {
            auto* object = project.findEmbroidery(edit.id);
            std::get<document::SatinParams>(object->params).rungs[edit.index] = edit.guide;
        }
        applied_ = true;
    }

    void revert(document::Project& project) override {
        if (!applied_ || previous_.size() != edits_.size() || !targetsAreValid(project)) {
            return;
        }
        for (std::size_t i = 0; i < edits_.size(); ++i) {
            auto* object = project.findEmbroidery(edits_[i].id);
            std::get<document::SatinParams>(object->params).rungs[edits_[i].index] = previous_[i];
        }
        applied_ = false;
    }

    [[nodiscard]] std::string name() const override {
        return "Déplacer des guides satin coordonnés";
    }

private:
    [[nodiscard]] bool targetsAreValid(document::Project& project) const {
        if (edits_.empty()) {
            return false;
        }
        std::vector<std::pair<std::uint64_t, std::size_t>> keys;
        keys.reserve(edits_.size());
        for (const auto& edit : edits_) {
            auto* object = project.findEmbroidery(edit.id);
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr || edit.index >= satin->rungs.size()) {
                return false;
            }
            keys.emplace_back(edit.id.value, edit.index);
        }
        std::sort(keys.begin(), keys.end());
        return std::adjacent_find(keys.begin(), keys.end()) == keys.end();
    }

    std::vector<SatinGuideEdit> edits_;
    std::vector<document::SatinRung> previous_;
    bool applied_{false};
};

class RemoveSatinGuideCommand final : public ICommand {
public:
    RemoveSatinGuideCommand(ObjectId id, std::size_t index) : id_(id), index_(index) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ < satin->rungs.size()) {
                removed_ = satin->rungs[index_];
                satin->rungs.erase(satin->rungs.begin() + static_cast<std::ptrdiff_t>(index_));
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_)
            return;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* satin = std::get_if<document::SatinParams>(&obj->params);
                satin != nullptr && index_ <= satin->rungs.size()) {
                satin->rungs.insert(satin->rungs.begin() + static_cast<std::ptrdiff_t>(index_),
                                    removed_);
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Supprimer un guide satin"; }

private:
    ObjectId id_;
    std::size_t index_{};
    document::SatinRung removed_{};
    bool applied_{false};
};

struct SatinGuideRemoval {
    ObjectId id{};
    std::size_t index{};
};

// Supprime plusieurs guides comme une seule transaction undo/redo (groupe lié
// par link_id, cf. RemoveSatinGuidesCommand::apply). Toutes les cibles sont
// validées avant la première suppression, même logique tout-ou-rien que
// MoveSatinGuidesCommand/AddSatinGuidesCommand.
class RemoveSatinGuidesCommand final : public ICommand {
public:
    explicit RemoveSatinGuidesCommand(std::vector<SatinGuideRemoval> removals)
        : removals_(std::move(removals)) {}

    void apply(document::Project& project) override {
        applied_ = false;
        removed_.clear();
        if (!targetsAreValid(project)) {
            return;
        }
        // Retire chaque objet de l'index le plus haut vers le plus bas afin
        // qu'une suppression n'invalide pas l'index d'une autre cible du même
        // objet (rare — un groupe lié compte en pratique un guide par
        // section/objet, mais rien ne l'impose structurellement).
        auto ordered = removals_;
        std::sort(ordered.begin(), ordered.end(), [](const auto& lhs, const auto& rhs) {
            if (lhs.id != rhs.id)
                return lhs.id.value < rhs.id.value;
            return lhs.index > rhs.index;
        });
        removed_.reserve(ordered.size());
        for (const auto& target : ordered) {
            auto* object = project.findEmbroidery(target.id);
            auto& rungs = std::get<document::SatinParams>(object->params).rungs;
            removed_.push_back({target.id, target.index, rungs[target.index]});
            rungs.erase(rungs.begin() + static_cast<std::ptrdiff_t>(target.index));
        }
        applied_ = true;
    }

    void revert(document::Project& project) override {
        if (!applied_ || !revertTargetsAreValid(project)) {
            return; // état divergent depuis apply() : reste "appliqué", jamais de restauration
                    // partielle
        }
        // removed_ est trié index décroissant par objet (ordre de suppression) ;
        // le rejouer en sens inverse réinsère chaque objet index croissant afin
        // que les positions retrouvent exactement leur état d'origine.
        for (auto it = removed_.rbegin(); it != removed_.rend(); ++it) {
            auto* object = project.findEmbroidery(it->id);
            auto* satin = std::get_if<document::SatinParams>(&object->params);
            satin->rungs.insert(satin->rungs.begin() + static_cast<std::ptrdiff_t>(it->index),
                                it->guide);
        }
        applied_ = false;
        removed_.clear();
    }

    [[nodiscard]] std::string name() const override {
        return "Supprimer des guides satin coordonnés";
    }

private:
    // Simule la séquence d'insertion (même ordre que revert()) sur la taille
    // courante de chaque objet, sans muter le projet : garantit que la
    // restauration sera tout-ou-rien même si le document a changé entre
    // apply() et revert() (objet supprimé, redevenu non-satin, etc.).
    [[nodiscard]] bool revertTargetsAreValid(document::Project& project) const {
        std::unordered_map<std::uint64_t, std::size_t> sizes;
        for (auto it = removed_.rbegin(); it != removed_.rend(); ++it) {
            auto* object = project.findEmbroidery(it->id);
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr) {
                return false;
            }
            auto [entry, inserted] = sizes.try_emplace(it->id.value, satin->rungs.size());
            if (it->index > entry->second) {
                return false;
            }
            ++entry->second;
        }
        return true;
    }

    [[nodiscard]] bool targetsAreValid(document::Project& project) const {
        if (removals_.empty()) {
            return false;
        }
        std::vector<std::pair<std::uint64_t, std::size_t>> keys;
        std::unordered_map<std::uint64_t, std::size_t> removalsPerObject;
        keys.reserve(removals_.size());
        for (const auto& target : removals_) {
            auto* object = project.findEmbroidery(target.id);
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr || target.index >= satin->rungs.size()) {
                return false;
            }
            keys.emplace_back(target.id.value, target.index);
            ++removalsPerObject[target.id.value];
        }
        std::sort(keys.begin(), keys.end());
        if (std::adjacent_find(keys.begin(), keys.end()) != keys.end()) {
            return false;
        }
        for (const auto& [id, count] : removalsPerObject) {
            const auto* object = project.findEmbroidery(ObjectId{id});
            const auto* satin =
                object != nullptr ? std::get_if<document::SatinParams>(&object->params) : nullptr;
            if (satin == nullptr || count > satin->rungs.size() ||
                satin->rungs.size() - count < 2) {
                return false;
            }
        }
        return true;
    }

    struct Removed {
        ObjectId id{};
        std::size_t index{};
        document::SatinRung guide{};
    };

    std::vector<SatinGuideRemoval> removals_;
    std::vector<Removed> removed_;
    bool applied_{false};
};

// Côté d'un rail satin (A ou B), adressé indépendamment des barreaux/guides
// ci-dessus : les rails ne sont pas des `VectorObject::paths` (`NodeRef` ne
// s'y applique pas), ils portent leur propre géométrie éditable dans
// `SatinParams` (§ colonne satin manuelle).
enum class SatinRailSide { RailA, RailB };

namespace detail {
[[nodiscard]] inline geometry::Path* satin_rail(document::EmbroideryObject& obj,
                                                SatinRailSide side) {
    auto* satin = std::get_if<document::SatinParams>(&obj.params);
    if (satin == nullptr) {
        return nullptr;
    }
    return side == SatinRailSide::RailA ? &satin->rail_a : &satin->rail_b;
}
} // namespace detail

// Déplace un nœud d'un rail satin (mode remodelage). Miroir de MoveNodeCommand
// pour les objets vectoriels.
class MoveSatinRailNodeCommand final : public ICommand {
public:
    MoveSatinRailNodeCommand(ObjectId id, SatinRailSide side, std::size_t node, Vec2um oldPos,
                             Vec2um newPos)
        : id_(id), side_(side), node_(node), oldPos_(oldPos), newPos_(newPos) {}

    void apply(document::Project& project) override { setPos(project, newPos_); }
    void revert(document::Project& project) override { setPos(project, oldPos_); }
    [[nodiscard]] std::string name() const override { return "Déplacer un nœud de rail satin"; }

private:
    void setPos(document::Project& project, Vec2um pos) {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ < rail->nodes.size()) {
                rail->nodes[node_].pos = pos;
            }
        }
    }

    ObjectId id_;
    SatinRailSide side_;
    std::size_t node_{};
    Vec2um oldPos_;
    Vec2um newPos_;
};

// Déplace une poignée Bézier (tan_in ou tan_out, relative au nœud) d'un rail
// satin. `std::nullopt` efface la poignée (le segment concerné redevient droit).
class MoveSatinRailHandleCommand final : public ICommand {
public:
    MoveSatinRailHandleCommand(ObjectId id, SatinRailSide side, std::size_t node, bool isOut,
                               std::optional<Vec2um> oldHandle, std::optional<Vec2um> newHandle)
        : id_(id), side_(side), node_(node), isOut_(isOut), oldHandle_(oldHandle),
          newHandle_(newHandle) {}

    void apply(document::Project& project) override { setHandle(project, newHandle_); }
    void revert(document::Project& project) override { setHandle(project, oldHandle_); }
    [[nodiscard]] std::string name() const override { return "Déplacer une poignée de rail satin"; }

private:
    void setHandle(document::Project& project, std::optional<Vec2um> handle) {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ < rail->nodes.size()) {
                (isOut_ ? rail->nodes[node_].tan_out : rail->nodes[node_].tan_in) = handle;
            }
        }
    }

    ObjectId id_;
    SatinRailSide side_;
    std::size_t node_{};
    bool isOut_;
    std::optional<Vec2um> oldHandle_;
    std::optional<Vec2um> newHandle_;
};

// Bascule le type (Coin/Lisse) d'un nœud de rail satin.
class SetSatinRailNodeTypeCommand final : public ICommand {
public:
    SetSatinRailNodeTypeCommand(ObjectId id, SatinRailSide side, std::size_t node,
                                geometry::NodeType type)
        : id_(id), side_(side), node_(node), type_(type) {}

    void apply(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ < rail->nodes.size()) {
                previous_ = rail->nodes[node_].type;
                rail->nodes[node_].type = type_;
            }
        }
    }
    void revert(document::Project& project) override {
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ < rail->nodes.size()) {
                rail->nodes[node_].type = previous_;
            }
        }
    }
    [[nodiscard]] std::string name() const override {
        return "Changer le type de nœud de rail satin";
    }

private:
    ObjectId id_;
    SatinRailSide side_;
    std::size_t node_{};
    geometry::NodeType type_;
    geometry::NodeType previous_{geometry::NodeType::Corner};
};

// Insère un nœud sur un segment de rail satin par subdivision De Casteljau
// EXACTE (cf. geometry::insert_node_on_segment) : la forme du rail ne change
// pas, seul un nœud supplémentaire apparaît.
class InsertSatinRailNodeCommand final : public ICommand {
public:
    InsertSatinRailNodeCommand(ObjectId id, SatinRailSide side, std::size_t segmentIndex, double t)
        : id_(id), side_(side), segmentIndex_(segmentIndex), t_(t) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_)) {
                before_ = *rail;
                *rail = geometry::insert_node_on_segment(*rail, segmentIndex_, t_);
                applied_ = rail->nodes.size() == before_.nodes.size() + 1;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_)) {
                *rail = before_;
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Ajouter un nœud de rail satin"; }

private:
    ObjectId id_;
    SatinRailSide side_;
    std::size_t segmentIndex_{};
    double t_{};
    geometry::Path before_;
    bool applied_{false};
};

// Supprime un nœud d'un rail satin. Refuse silencieusement (no-op, comme les
// autres commandes satin ci-dessus) si le rail ne compte plus que deux nœuds :
// un rail a besoin d'au moins deux nœuds pour rester une géométrie valide.
class RemoveSatinRailNodeCommand final : public ICommand {
public:
    RemoveSatinRailNodeCommand(ObjectId id, SatinRailSide side, std::size_t node)
        : id_(id), side_(side), node_(node) {}

    void apply(document::Project& project) override {
        applied_ = false;
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ < rail->nodes.size() && rail->nodes.size() > 2) {
                removed_ = rail->nodes[node_];
                rail->nodes.erase(rail->nodes.begin() + static_cast<std::ptrdiff_t>(node_));
                applied_ = true;
            }
        }
    }
    void revert(document::Project& project) override {
        if (!applied_) {
            return;
        }
        if (auto* obj = project.findEmbroidery(id_)) {
            if (auto* rail = detail::satin_rail(*obj, side_);
                rail != nullptr && node_ <= rail->nodes.size()) {
                rail->nodes.insert(rail->nodes.begin() + static_cast<std::ptrdiff_t>(node_),
                                   removed_);
            }
        }
    }
    [[nodiscard]] std::string name() const override { return "Supprimer un nœud de rail satin"; }

private:
    ObjectId id_;
    SatinRailSide side_;
    std::size_t node_{};
    geometry::PathNode removed_{};
    bool applied_{false};
};

} // namespace openstitch::commands
