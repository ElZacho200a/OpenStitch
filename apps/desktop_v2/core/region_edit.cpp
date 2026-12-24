// SPDX-License-Identifier: Apache-2.0
#include "region_edit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>

#include "openstitch/segmentation/color_merge.hpp"

#include "document_session.hpp"
#include "openstitch/commands/calque_commands.hpp"
#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/replace_project_command.hpp"
#include "openstitch/segmentation/blend_zones.hpp"
#include "openstitch/segmentation/segmentation.hpp"
#include "source_image_tools.hpp"

namespace openstitch::desktop_v2 {

namespace {

constexpr double kIslandCloseDeltaE = 25.0; // teinte assez proche pour primer sur la frontière

[[nodiscard]] const segmentation::Segmentation* segmentationOf(const document::Project& p) {
    return p.imageSource().segmentation ? &*p.imageSource().segmentation : nullptr;
}

struct HoleFix {
    RegionId target;
    std::vector<std::uint32_t> pixels;
};

// Un trou est un composant de fond (label 0) entièrement intérieur à l'image.
// On choisit la région qui partage le plus de bord, puis l'identifiant le plus petit.
std::vector<HoleFix> planSmallHoles(const segmentation::Segmentation& seg, std::size_t maxPixels) {
    std::vector<HoleFix> fixes;
    if (seg.width <= 0 || seg.height <= 0 || maxPixels == 0) {
        return fixes;
    }
    const auto w = static_cast<std::size_t>(seg.width);
    const auto h = static_cast<std::size_t>(seg.height);
    if (h > std::numeric_limits<std::uint32_t>::max() / w || seg.labels.size() != w * h) {
        return fixes;
    }
    std::vector<std::uint8_t> seen(seg.labels.size(), 0);
    for (std::size_t first = 0; first < seg.labels.size(); ++first) {
        if (seg.labels[first] != 0 || seen[first]) {
            continue;
        }
        std::vector<std::uint32_t> cluster{static_cast<std::uint32_t>(first)};
        std::map<std::uint32_t, std::size_t> borders;
        bool outside = false;
        seen[first] = 1;
        for (std::size_t cursor = 0; cursor < cluster.size(); ++cursor) {
            const auto at = cluster[cursor];
            const auto x = static_cast<int>(at % w);
            const auto y = static_cast<int>(at / w);
            if (x == 0 || y == 0 || x == seg.width - 1 || y == seg.height - 1) {
                outside = true;
            }
            const auto visit = [&](int nx, int ny) {
                if (nx < 0 || ny < 0 || nx >= seg.width || ny >= seg.height) {
                    return;
                }
                const auto next = static_cast<std::size_t>(ny) * w + nx;
                const auto label = seg.labels[next];
                if (label == 0 && !seen[next]) {
                    seen[next] = 1;
                    cluster.push_back(static_cast<std::uint32_t>(next));
                } else if (label != 0 && seg.find(RegionId{label}) != nullptr) {
                    ++borders[label];
                }
            };
            visit(x - 1, y);
            visit(x + 1, y);
            visit(x, y - 1);
            visit(x, y + 1);
        }
        if (outside || cluster.size() > maxPixels) {
            continue;
        }
        RegionId target;
        std::size_t bestBorder = 0;
        for (const auto& [label, length] : borders) {
            if (length > bestBorder) {
                bestBorder = length;
                target = RegionId{label};
            }
        }
        if (target.valid()) {
            fixes.push_back({target, std::move(cluster)});
        }
    }
    return fixes;
}

class FillSmallHolesCommand final : public commands::ICommand {
public:
    explicit FillSmallHolesCommand(std::vector<HoleFix> holes) : holes_(std::move(holes)) {}

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (const auto& hole : holes_) {
            for (const auto pixel : hole.pixels) {
                seg.labels[pixel] = static_cast<std::uint32_t>(hole.target.value);
            }
            seg.find(hole.target)->pixel_count += hole.pixels.size();
        }
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (const auto& hole : holes_) {
            for (const auto pixel : hole.pixels) {
                seg.labels[pixel] = 0;
            }
            seg.find(hole.target)->pixel_count -= hole.pixels.size();
        }
    }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    [[nodiscard]] std::string name() const override { return "Boucher les petits trous"; }

private:
    std::vector<HoleFix> holes_;
};

// Pixels repeints par le pinceau, avec leur ancienne étiquette ; les comptes de pixels des régions
// touchées sont recalculés à l'application et à l'annulation (ordre des étiquettes : déterministe).
struct PaintedPixel {
    std::uint32_t index{0};
    std::uint32_t before{0};
};

class PaintRegionCommand final : public commands::ICommand {
public:
    PaintRegionCommand(std::uint32_t target, std::vector<PaintedPixel> pixels, bool erase)
        : target_(target), pixels_(std::move(pixels)), erase_(erase) {
        for (const auto& p : pixels_) {
            if (p.before != 0) {
                ++lost_[p.before];
            }
        }
    }

    void apply(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        const std::uint32_t to = erase_ ? 0 : target_;
        for (const auto& p : pixels_) {
            seg.labels[p.index] = to;
        }
        adjust(seg, +1);
    }
    void revert(document::Project& project) override {
        auto& seg = *project.imageSource().segmentation;
        for (const auto& p : pixels_) {
            seg.labels[p.index] = p.before;
        }
        adjust(seg, -1);
    }
    [[nodiscard]] bool affectsEmbroidery() const override { return false; }
    [[nodiscard]] std::string name() const override {
        return erase_ ? "Effacer au pinceau (région)" : "Peindre une région au pinceau";
    }

private:
    // sign = +1 : application (la cible gagne tous les pixels repeints, les anciennes régions les
    // perdent) ; -1 : l'inverse exact. En mode gomme, `lost_` ne compte que la cible elle-même.
    void adjust(segmentation::Segmentation& seg, int sign) const {
        for (const auto& [label, count] : lost_) {
            if (auto* region = seg.find(RegionId{label})) {
                region->pixel_count =
                    sign > 0 ? region->pixel_count - count : region->pixel_count + count;
            }
        }
        if (!erase_) {
            if (auto* region = seg.find(RegionId{target_})) {
                region->pixel_count = sign > 0 ? region->pixel_count + pixels_.size()
                                               : region->pixel_count - pixels_.size();
            }
        }
    }

    std::uint32_t target_;
    std::vector<PaintedPixel> pixels_;
    bool erase_;
    std::map<std::uint32_t, std::size_t> lost_;
};

ServiceResult noSegmentation() {
    return {false, "Ce projet n'a pas de segmentation : numérisez d'abord une image."};
}

} // namespace

std::vector<RegionInfo> listRegions(const document::Project& project) {
    std::vector<RegionInfo> out;
    const auto* seg = segmentationOf(project);
    if (seg == nullptr) {
        return out;
    }
    for (const auto id : segmentation::all_regions(*seg)) {
        if (const auto* region = seg->find(id)) {
            out.push_back({id.value, region->rgb, region->pixel_count});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const RegionInfo& a, const RegionInfo& b) {
        return a.pixels != b.pixels ? a.pixels > b.pixels : a.id < b.id;
    });
    return out;
}

std::optional<std::uint64_t> regionAtPixel(const document::Project& project, int x, int y) {
    const auto* seg = segmentationOf(project);
    if (seg == nullptr) {
        return std::nullopt;
    }
    const auto id = segmentation::region_at(*seg, x, y);
    return id && id->valid() ? std::optional<std::uint64_t>(id->value) : std::nullopt;
}

std::vector<std::uint64_t> neighbourRegions(const document::Project& project, std::uint64_t id) {
    std::vector<std::pair<std::size_t, std::uint64_t>> found;
    if (const auto* seg = segmentationOf(project)) {
        for (const auto& border : segmentation::region_adjacency(*seg)) {
            if (border.a.value == id) {
                found.emplace_back(border.length, border.b.value);
            } else if (border.b.value == id) {
                found.emplace_back(border.length, border.a.value);
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    std::vector<std::uint64_t> out;
    for (const auto& f : found) {
        out.push_back(f.second);
    }
    return out;
}

RegionMapImage renderRegionMap(const document::Project& project,
                               std::optional<std::uint64_t> highlight) {
    RegionMapImage out;
    const auto* seg = segmentationOf(project);
    if (seg == nullptr) {
        return out;
    }
    std::optional<RegionId> marked;
    if (highlight) {
        marked = RegionId{*highlight};
    }
    const auto map = segmentation::render_map(*seg, marked);
    out.width = map.width;
    out.height = map.height;
    out.rgba = map.rgba;
    return out;
}

RegionMapImage renderRegionMap(const document::Project& project,
                               const std::vector<std::uint64_t>& highlights) {
    RegionMapImage out;
    const auto* seg = segmentationOf(project);
    if (seg == nullptr) {
        return out;
    }
    // Carte sans surbrillance, puis chaque pixel d'une région choisie est éclairci (comme
    // `render_map` le fait pour une seule région).
    auto map = segmentation::render_map(*seg, std::nullopt);
    std::vector<std::uint64_t> sorted = highlights;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t pixels =
        std::min(seg->labels.size(), static_cast<std::size_t>(map.width) * map.height);
    for (std::size_t i = 0; i < pixels; ++i) {
        const auto label = static_cast<std::uint64_t>(seg->labels[i]);
        if (label != 0 && std::binary_search(sorted.begin(), sorted.end(), label)) {
            auto* px = map.rgba.data() + i * 4;
            for (int c = 0; c < 3; ++c) {
                px[c] = static_cast<std::uint8_t>(px[c] + (255 - px[c]) * 55 / 100);
            }
        }
    }
    out.width = map.width;
    out.height = map.height;
    out.rgba = map.rgba;
    return out;
}

std::vector<std::uint64_t> allRegionIds(const document::Project& project) {
    std::vector<std::uint64_t> out;
    for (const auto& r : listRegions(project)) {
        out.push_back(r.id);
    }
    return out;
}

std::vector<std::uint64_t> regionsInZone(const document::Project& project,
                                         const std::vector<PixelPointF>& polygon,
                                         ZoneSelectMode mode) {
    std::vector<std::uint64_t> out;
    const auto* seg = segmentationOf(project);
    if (seg == nullptr || polygon.size() < 3 || seg->width <= 0 || seg->height <= 0) {
        return out;
    }
    const auto w = static_cast<std::size_t>(seg->width);
    const auto h = static_cast<std::size_t>(seg->height);
    if (seg->labels.size() < w * h) {
        return out;
    }
    std::uint32_t maxLabel = 0;
    for (std::size_t i = 0; i < w * h; ++i) {
        maxLabel = std::max(maxLabel, seg->labels[i]);
    }
    std::vector<std::size_t> total(static_cast<std::size_t>(maxLabel) + 1, 0);
    for (std::size_t i = 0; i < w * h; ++i) {
        ++total[seg->labels[i]];
    }

    double minY = polygon.front().y;
    double maxY = minY;
    for (const auto& p : polygon) {
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    // Lignes dont le centre (y + 0,5) peut tomber dans le polygone.
    const auto firstRow = std::max<long long>(0, static_cast<long long>(std::floor(minY - 0.5)));
    const auto lastRow = std::min<long long>(static_cast<long long>(h) - 1,
                                             static_cast<long long>(std::ceil(maxY - 0.5)));
    std::vector<std::size_t> inside(total.size(), 0);
    std::vector<double> crossings;
    for (long long row = firstRow; row <= lastRow; ++row) {
        const double cy = static_cast<double>(row) + 0.5;
        crossings.clear();
        // Même règle d'arête demi-ouverte que `pointInPolygon` : chaque sommet compte une fois.
        for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
            const auto& a = polygon[i];
            const auto& b = polygon[j];
            if ((a.y > cy) != (b.y > cy)) {
                crossings.push_back(a.x + (cy - a.y) * (b.x - a.x) / (b.y - a.y));
            }
        }
        std::sort(crossings.begin(), crossings.end());
        const std::size_t rowStart = static_cast<std::size_t>(row) * w;
        for (std::size_t k = 0; k + 1 < crossings.size(); k += 2) {
            // Pixels dont le centre x + 0,5 est dans [x0, x1).
            const auto from =
                std::max<long long>(0, static_cast<long long>(std::ceil(crossings[k] - 0.5)));
            const auto to =
                std::min<long long>(static_cast<long long>(w),
                                    static_cast<long long>(std::ceil(crossings[k + 1] - 0.5)));
            for (long long x = from; x < to; ++x) {
                ++inside[seg->labels[rowStart + static_cast<std::size_t>(x)]];
            }
        }
    }

    std::set<std::uint64_t> chosen;
    for (std::size_t i = 0; i < w * h; ++i) {
        const std::uint32_t label = seg->labels[i];
        if (label == 0 || inside[label] == 0) {
            continue;
        }
        const bool take = mode == ZoneSelectMode::Touching || inside[label] == total[label];
        inside[label] = 0; // un seul passage par étiquette
        if (take) {
            const auto id =
                segmentation::region_at(*seg, static_cast<int>(i % w), static_cast<int>(i / w));
            if (id && id->valid()) {
                chosen.insert(id->value);
            }
        }
    }
    for (const auto& r : listRegions(project)) {
        if (chosen.count(r.id) != 0) {
            out.push_back(r.id);
        }
    }
    return out;
}

std::vector<std::uint64_t> sameColorRegions(const document::Project& project, std::uint64_t id) {
    std::vector<std::uint64_t> out;
    const auto regions = listRegions(project);
    const auto it = std::find_if(regions.begin(), regions.end(),
                                 [id](const RegionInfo& r) { return r.id == id; });
    if (it == regions.end()) {
        return out;
    }
    for (const auto& r : regions) {
        if (r.rgb == it->rgb) {
            out.push_back(r.id);
        }
    }
    return out;
}

std::vector<std::uint64_t> neighboursOfSet(const document::Project& project,
                                           const std::vector<std::uint64_t>& ids) {
    std::vector<std::uint64_t> out;
    for (const auto id : ids) {
        for (const auto n : neighbourRegions(project, id)) {
            if (std::find(ids.begin(), ids.end(), n) == ids.end() &&
                std::find(out.begin(), out.end(), n) == out.end()) {
                out.push_back(n);
            }
        }
    }
    return out;
}

std::vector<std::uint64_t> invertRegionSet(const document::Project& project,
                                           const std::vector<std::uint64_t>& ids) {
    std::vector<std::uint64_t> out;
    for (const auto id : allRegionIds(project)) {
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
            out.push_back(id);
        }
    }
    return out;
}

std::vector<std::uint64_t> objectsOfRegions(const document::Project& project,
                                            const std::vector<std::uint64_t>& regionIds) {
    std::vector<std::uint64_t> vectors;
    for (const auto& v : project.vector_objects) {
        if (project.fromActiveImage(v) && std::find(regionIds.begin(), regionIds.end(),
                                                    v.source_region->value) != regionIds.end()) {
            vectors.push_back(v.id.value);
        }
    }
    std::vector<std::uint64_t> out;
    for (const auto& e : project.embroidery_objects) {
        if (std::find(vectors.begin(), vectors.end(), e.source_vector.value) != vectors.end()) {
            out.push_back(e.id.value);
        }
    }
    return out;
}

std::vector<std::uint64_t> regionsOfObjects(const document::Project& project,
                                            const std::vector<std::uint64_t>& objectIds) {
    std::vector<std::uint64_t> out;
    for (const auto objectId : objectIds) {
        const auto e =
            std::find_if(project.embroidery_objects.begin(), project.embroidery_objects.end(),
                         [objectId](const auto& o) { return o.id.value == objectId; });
        if (e == project.embroidery_objects.end()) {
            continue;
        }
        const auto v = std::find_if(project.vector_objects.begin(), project.vector_objects.end(),
                                    [&](const auto& o) { return o.id == e->source_vector; });
        if (v == project.vector_objects.end() || !project.fromActiveImage(*v)) {
            continue;
        }
        const auto region = v->source_region->value;
        if (std::find(out.begin(), out.end(), region) == out.end()) {
            out.push_back(region);
        }
    }
    return out;
}

namespace {
// Identifiants vivants, sans doublon, dans l'ordre reçu.
std::vector<std::uint64_t> liveRegions(const segmentation::Segmentation& seg,
                                       const std::vector<std::uint64_t>& ids) {
    std::vector<std::uint64_t> out;
    for (const auto id : ids) {
        if (seg.find(RegionId{id}) != nullptr &&
            std::find(out.begin(), out.end(), id) == out.end()) {
            out.push_back(id);
        }
    }
    return out;
}
} // namespace

ServiceResult mergeRegionSet(DocumentSession& session, const std::vector<std::uint64_t>& ids,
                             std::optional<std::uint64_t> into) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    auto live = liveRegions(*seg, ids);
    std::uint64_t target = 0;
    if (into) {
        if (seg->find(RegionId{*into}) == nullptr) {
            return {false, "Région cible introuvable (déjà fusionnée ou supprimée)."};
        }
        target = *into;
    } else {
        if (live.size() < 2) {
            return {false, "Choisissez au moins deux régions à fusionner."};
        }
        std::size_t best = 0;
        for (const auto& r : listRegions(session.project())) {
            if (std::find(live.begin(), live.end(), r.id) != live.end() && r.pixels >= best) {
                if (r.pixels > best || target == 0) {
                    target = r.id; // listRegions : plus grandes d'abord, id croissant à égalité
                    best = r.pixels;
                }
            }
        }
    }
    std::erase(live, target);
    if (live.empty()) {
        return {false, "Choisissez deux régions différentes."};
    }
    if (live.size() == 1) {
        return mergeRegionInto(session, target, live.front());
    }
    auto group = std::make_unique<commands::CompositeCommand>(
        "Fusionner " + std::to_string(live.size() + 1) + " régions");
    for (const auto id : live) {
        group->add(std::make_unique<commands::MergeRegionsCommand>(RegionId{target}, RegionId{id}));
    }
    session.execute(std::move(group));
    return {true, {}};
}

ServiceResult deleteRegionSet(DocumentSession& session, const std::vector<std::uint64_t>& ids) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    const auto live = liveRegions(*seg, ids);
    if (live.empty()) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    if (live.size() == 1) {
        return deleteRegion(session, live.front());
    }
    if (seg->region_count() <= live.size()) {
        return {false, "Il ne resterait aucune région : il n'y aurait rien à broder."};
    }
    auto group = std::make_unique<commands::CompositeCommand>(
        "Supprimer " + std::to_string(live.size()) + " régions");
    for (const auto id : live) {
        group->add(std::make_unique<commands::RemoveRegionCommand>(RegionId{id}));
    }
    session.execute(std::move(group));
    return {true, {}};
}

ServiceResult recolorRegionSet(DocumentSession& session, const std::vector<std::uint64_t>& ids,
                               std::array<std::uint8_t, 3> rgb) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    const auto live = liveRegions(*seg, ids);
    if (live.empty()) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    auto group = std::make_unique<commands::CompositeCommand>(
        "Recolorer " + std::to_string(live.size()) + " régions");
    for (const auto id : live) {
        if (seg->find(RegionId{id})->rgb != rgb) {
            group->add(std::make_unique<commands::RecolorRegionCommand>(RegionId{id}, rgb));
        }
    }
    if (group->empty()) {
        return {false, "Ces régions ont déjà cette couleur."};
    }
    session.execute(std::move(group));
    return {true, {}};
}

ServiceResult mergeRegionInto(DocumentSession& session, std::uint64_t keep, std::uint64_t absorb) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    if (keep == absorb) {
        return {false, "Choisissez deux régions différentes."};
    }
    if (seg->find(RegionId{keep}) == nullptr || seg->find(RegionId{absorb}) == nullptr) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    session.execute(
        std::make_unique<commands::MergeRegionsCommand>(RegionId{keep}, RegionId{absorb}));
    return {true, {}};
}

ServiceResult deleteRegion(DocumentSession& session, std::uint64_t id) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    if (seg->find(RegionId{id}) == nullptr) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    if (seg->region_count() <= 1) {
        return {false, "C'est la dernière région : il ne resterait rien à broder."};
    }
    session.execute(std::make_unique<commands::RemoveRegionCommand>(RegionId{id}));
    return {true, {}};
}

ServiceResult recolorRegion(DocumentSession& session, std::uint64_t id,
                            std::array<std::uint8_t, 3> rgb) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    const auto* region = seg->find(RegionId{id});
    if (region == nullptr) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    if (region->rgb == rgb) {
        return {false, "Cette région a déjà cette couleur."};
    }
    session.execute(std::make_unique<commands::RecolorRegionCommand>(RegionId{id}, rgb));
    return {true, {}};
}

ServiceResult splitRegion(DocumentSession& session, std::uint64_t id) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    if (seg->find(RegionId{id}) == nullptr) {
        return {false, "Région introuvable (déjà fusionnée ou supprimée)."};
    }
    if (!segmentation::region_has_multiple_components(*seg, RegionId{id})) {
        return {false, "Cette région est déjà d'un seul tenant : rien à séparer."};
    }
    session.execute(std::make_unique<commands::SplitRegionCommand>(RegionId{id}));
    return {true, {}};
}

ServiceResult mergeRegionColors(DocumentSession& session, std::uint64_t source,
                                std::uint64_t target) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    const auto* from = seg->find(RegionId{source});
    const auto* into = seg->find(RegionId{target});
    if (from == nullptr || into == nullptr) {
        return {false, "Couleur introuvable : choisissez deux régions existantes."};
    }
    if (from->rgb == into->rgb) {
        return {false, "Les régions portent déjà la même couleur."};
    }
    const std::array<std::array<std::uint8_t, 3>, 1> sources{from->rgb};
    auto plan = segmentation::plan_merge_colors(*seg, sources, into->rgb, true);
    if (plan.empty()) {
        return {false, "Aucune couleur à fusionner."};
    }
    session.execute(std::make_unique<commands::MergeColorsCommand>(std::move(plan)));
    return {true, {}};
}

ServiceResult fillSmallHoles(DocumentSession& session, std::size_t maxPixels) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    if (maxPixels == 0) {
        return {false, "La taille maximale doit être au moins un pixel."};
    }
    auto plan = planSmallHoles(*seg, seg->labels.size());
    const auto larger = std::stable_partition(
        plan.begin(), plan.end(), [&](const HoleFix& h) { return h.pixels.size() <= maxPixels; });
    std::string rest;
    if (larger != plan.end()) {
        const auto count = static_cast<std::size_t>(plan.end() - larger);
        const auto smallest =
            std::min_element(larger, plan.end(), [](const auto& a, const auto& b) {
                return a.pixels.size() < b.pixels.size();
            });
        rest =
            (count > 1 ? std::to_string(count) + " trous plus grands restent, le plus petit fait "
                       : std::string("Un trou plus grand reste, il fait ")) +
            std::to_string(smallest->pixels.size()) + " px.";
    }
    plan.erase(larger, plan.end());
    if (plan.empty()) {
        return {false, "Aucun trou fermé de " + std::to_string(maxPixels) + " px ou moins. " +
                           (rest.empty() ? "Le fond extérieur reste intact." : rest)};
    }
    const auto filled = plan.size();
    session.execute(std::make_unique<FillSmallHolesCommand>(std::move(plan)));
    return {true, std::to_string(filled) + (filled > 1 ? " trous rebouchés." : " trou rebouché.") +
                      (rest.empty() ? "" : " " + rest)};
}

ServiceResult paintRegionStroke(DocumentSession& session, std::uint64_t regionId,
                                const std::vector<std::pair<double, double>>& centresPx,
                                double radiusPx, bool erase) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    const RegionId target{regionId};
    if (!target.valid() || seg->find(target) == nullptr) {
        return {false, "Choisissez d'abord la région à peindre (outil Régions)."};
    }
    if (!std::isfinite(radiusPx) || radiusPx < 0.5 || radiusPx > 200.0) {
        return {false, "Rayon du pinceau : entre 0,5 et 200 pixels."};
    }
    if (centresPx.empty()) {
        return {false, "Le trait est vide."};
    }
    const std::uint32_t label = static_cast<std::uint32_t>(regionId);
    const double r2 = radiusPx * radiusPx;
    const int reach = static_cast<int>(std::ceil(radiusPx));
    std::vector<bool> seen(seg->labels.size(), false);
    std::vector<PaintedPixel> pixels;
    for (const auto& [cx, cy] : centresPx) {
        if (!std::isfinite(cx) || !std::isfinite(cy)) {
            return {false, "Position de pinceau invalide."};
        }
        const int x0 = static_cast<int>(std::floor(cx)) - reach;
        const int y0 = static_cast<int>(std::floor(cy)) - reach;
        for (int y = std::max(0, y0); y <= std::min(seg->height - 1, y0 + 2 * reach); ++y) {
            for (int x = std::max(0, x0); x <= std::min(seg->width - 1, x0 + 2 * reach); ++x) {
                const double dx = (x + 0.5) - cx;
                const double dy = (y + 0.5) - cy;
                if (dx * dx + dy * dy > r2) {
                    continue;
                }
                const auto index =
                    static_cast<std::size_t>(y) * static_cast<std::size_t>(seg->width) +
                    static_cast<std::size_t>(x);
                if (seen[index]) {
                    continue;
                }
                seen[index] = true;
                const std::uint32_t before = seg->labels[index];
                const bool change = erase ? before == label : before != label;
                if (change) {
                    pixels.push_back({static_cast<std::uint32_t>(index), before});
                }
            }
        }
    }
    if (pixels.empty()) {
        return {false, erase ? "Rien à effacer : le trait ne touche pas cette région."
                             : "Rien à peindre : le trait est déjà entièrement dans cette région."};
    }
    // Une région ne doit pas disparaître en silence (une région vide casserait la carte). En mode
    // peinture, une région voisine ENTIÈREMENT couverte par le trait est épargnée (ses pixels ne
    // sont pas repeints) : un trait qui croise le moindre îlot ne doit pas être refusé en bloc.
    // « Supprimer » retire une région volontairement.
    std::map<std::uint32_t, std::size_t> lost;
    for (const auto& p : pixels) {
        if (p.before != 0) {
            ++lost[p.before];
        }
    }
    std::vector<std::uint32_t> spared;
    for (const auto& [other, count] : lost) {
        if (const auto* region = seg->find(RegionId{other});
            region != nullptr && count >= region->pixel_count) {
            spared.push_back(other);
        }
    }
    if (!spared.empty()) {
        if (erase) {
            return {false,
                    "Le trait effacerait entièrement cette région : utilisez « Supprimer »."};
        }
        std::erase_if(pixels, [&spared](const PaintedPixel& p) {
            return std::find(spared.begin(), spared.end(), p.before) != spared.end();
        });
        if (pixels.empty()) {
            return {false,
                    "Le trait ne couvre que de petites régions entières, laissées intactes : "
                    "utilisez « Supprimer » pour les retirer."};
        }
    }
    session.execute(std::make_unique<PaintRegionCommand>(label, std::move(pixels), erase));
    if (spared.empty()) {
        return {true, {}};
    }
    return {true, std::to_string(spared.size()) +
                      " petite(s) région(s) entièrement couverte(s) laissée(s) intacte(s) "
                      "(« Supprimer » les retire)."};
}

ServiceResult cleanSmallIslands(DocumentSession& session, std::size_t maxPixels) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    if (maxPixels == 0) {
        return {false, "Indiquez une taille d'au moins 1 pixel."};
    }
    const auto regions = listRegions(session.project());
    const auto small = std::count_if(regions.begin(), regions.end(),
                                     [&](const RegionInfo& r) { return r.pixels <= maxPixels; });
    if (small == 0) {
        return {false,
                "Aucun îlot de " + std::to_string(maxPixels) + " px ou moins : rien à nettoyer."};
    }
    if (static_cast<std::size_t>(small) == regions.size()) {
        return {false, "Toutes les régions font " + std::to_string(maxPixels) +
                           " px ou moins : baissez la taille pour garder le motif."};
    }
    session.execute(commands::CleanIslandsCommand::all(maxPixels + 1, kIslandCloseDeltaE));
    const auto cleaned = regions.size() - listRegions(session.project()).size();
    return {true, std::to_string(cleaned) + (cleaned > 1 ? " îlots nettoyés." : " îlot nettoyé.")};
}

Result<Regeneration> regenerateObjects(std::shared_ptr<const document::Project> project,
                                       std::uint64_t revision, const image::Image& working,
                                       const project_ops::DigitizeSettings& settings,
                                       const TaskContext& task) {
    if (!project || !project->imageSource().segmentation) {
        return fail(ErrorCategory::OperationImpossible, "Pas de segmentation à régénérer",
                    "Numérisez d'abord une image.");
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    auto copy = std::make_shared<document::Project>(*project);
    Regeneration out;
    out.objectsBefore = copy->embroidery_objects.size();
    out.revision = revision;

    // Même règle de fond que la numérisation : région candidate recommandée, ou choix explicite.
    const auto candidate = segmentation::background_candidate(*copy->imageSource().segmentation);
    const bool skipLargest = settings.skip_background < 0 ? (candidate && candidate->recommended)
                                                          : (settings.skip_background != 0);

    // Les objets SANS région d'origine (formes dessinées, SVG importé…) ne viennent pas de la
    // segmentation : ils sont mis de côté puis remis, jamais effacés en silence.
    std::vector<document::VectorObject> keptVectors;
    std::vector<document::EmbroideryObject> keptEmbroideries;
    for (auto& v : copy->vector_objects) {
        if (!copy->fromActiveImage(v)) {
            keptVectors.push_back(v);
        }
    }
    for (auto& e : copy->embroidery_objects) {
        const auto* vector = copy->findObject(e.source_vector);
        const bool keep = vector == nullptr || !copy->fromActiveImage(*vector);
        if (keep) {
            keptEmbroideries.push_back(e);
        } else if (!e.overrides.empty()) {
            ++out.lostRetouches;
        }
    }
    copy->vector_objects.clear();
    copy->embroidery_objects.clear();
    // Zones de détail : vectorisation plus fine (et petites formes cousues) à ces endroits.
    const project_ops::DigitizeSource source{
        &*copy->imageSource().segmentation, &working, copy->imageSource().mm_per_px,
        usableDetailMask(copy->imageSource(), copy->imageSource().segmentation->width,
                         copy->imageSource().segmentation->height)};
    auto produced = project_ops::digitize_objects(source, copy->object_ids, settings, skipLargest);
    if (!produced) {
        return std::unexpected(produced.error());
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    // HP-AUTO-024 : les régions écartées par le moteur sont signalées, jamais perdues en silence.
    out.warnings = produced->objects.warnings;

    // Rebuilding the whole segmentation must not throw away the per-object stitch cache
    // for unchanged regions. Match the newly digitized vector paths against the old source
    // region, then restore the original IDs only for equal geometry and stitch parameters.
    // This is conservative: changed regions, settings or new regions receive new IDs.
    // Keeping the original embroidery IDs allows generate_sequence's chunk cache to hit.
    std::map<std::uint64_t, std::vector<const document::VectorObject*>> oldVectorsByRegion;
    std::map<std::uint64_t, std::vector<const document::EmbroideryObject*>> oldThreadsByVector;
    for (const auto& vector : project->vector_objects) {
        if (project->fromActiveImage(vector)) {
            oldVectorsByRegion[vector.source_region->value].push_back(&vector);
        }
    }
    for (const auto& object : project->embroidery_objects) {
        oldThreadsByVector[object.source_vector.value].push_back(&object);
    }
    std::map<std::uint64_t, ObjectId> vectorIdRemap;
    std::set<std::uint64_t> matchedVectors;
    std::set<std::uint64_t> matchedThreads;
    for (auto& vector : produced->objects.vectors) {
        vector.calque = project->imageSourceId();
        if (!vector.source_region) {
            continue;
        }
        vector.source_image = project->imageSourceId();
        const auto previous = oldVectorsByRegion.find(vector.source_region->value);
        if (previous == oldVectorsByRegion.end()) {
            continue;
        }
        for (const auto* old : previous->second) {
            if (matchedVectors.contains(old->id.value) || old->paths != vector.paths ||
                old->rgb != vector.rgb) {
                continue;
            }
            const auto newId = vector.id.value;
            vectorIdRemap.emplace(newId, old->id);
            matchedVectors.insert(old->id.value);
            vector = *old;
            break;
        }
    }
    for (auto& object : produced->objects.embroideries) {
        const auto remapped = vectorIdRemap.find(object.source_vector.value);
        if (remapped == vectorIdRemap.end()) {
            continue;
        }
        object.source_vector = remapped->second;
        const auto previous = oldThreadsByVector.find(remapped->second.value);
        if (previous == oldThreadsByVector.end()) {
            continue;
        }
        for (const auto* old : previous->second) {
            if (matchedThreads.contains(old->id.value) || old->params != object.params ||
                old->rgb != object.rgb) {
                continue;
            }
            object = *old;
            matchedThreads.insert(old->id.value);
            ++out.reused;
            if (!old->overrides.empty()) {
                --out.lostRetouches;
            }
            break;
        }
    }
    for (auto& v : produced->objects.vectors) {
        copy->vector_objects.push_back(std::move(v));
    }
    for (auto& e : produced->objects.embroideries) {
        copy->embroidery_objects.push_back(std::move(e));
    }
    // Zones de fondu (expérimental) : chaque zone devient un fondu, AVANT de remettre les objets
    // dessinés à la main (seuls les objets de l'image sont concernés).
    if (settings.mode == "blend" && !copy->embroidery_objects.empty()) {
        project_ops::DigitizeReport report;
        if (auto blended = project_ops::apply_blend_zones(*copy, working, settings, report);
            !blended) {
            return std::unexpected(blended.error());
        }
        if (task.cancelled()) {
            return cancelled_error();
        }
        out.warnings.insert(out.warnings.end(), report.warnings.begin(), report.warnings.end());
    }
    if (copy->embroidery_objects.empty() && keptEmbroideries.empty()) {
        return fail(ErrorCategory::OperationImpossible, "Aucun objet de broderie généré",
                    "Les régions restantes sont trop petites ou ne forment que le fond.");
    }
    out.preserved = keptEmbroideries.size();
    for (auto& v : keptVectors) {
        copy->vector_objects.push_back(std::move(v));
    }
    for (auto& e : keptEmbroideries) {
        copy->embroidery_objects.push_back(std::move(e));
    }
    out.objectsAfter = copy->embroidery_objects.size();
    out.after = std::move(copy);
    return out;
}

Result<Regeneration> resegmentObjects(std::shared_ptr<const document::Project> project,
                                      std::uint64_t revision, const image::Image& working,
                                      const project_ops::DigitizeSettings& settings,
                                      const TaskContext& task) {
    if (!project) {
        return fail(ErrorCategory::Internal, "Re-segmentation demandée sans projet");
    }
    if (working.empty()) {
        return fail(ErrorCategory::OperationImpossible, "Image de travail introuvable",
                    "Re-segmenter demande l'image numérisée : ouvrez l'image d'origine.");
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    segmentation::SegmentationOptions segOptions{
        .max_colors = settings.max_colors,
        .min_region_px = settings.min_region_px,
        .smoothing_radius_px = settings.smoothing_px,
        .detail_mask = usableDetailMask(project->imageSource(), working.width, working.height)};
    if (settings.fine_structures) {
        segOptions.fine_structures = segmentation::FineStructureOptions{};
    }
    segOptions.references = settings.keep_colors;
    auto seg =
        settings.mode == "blend"
            ? segmentation::segment_blend_zones(working, project->imageSource().mm_per_px,
                                                {.edge_threshold = settings.blend_edge,
                                                 .min_zone_mm2 = settings.blend_min_zone_mm2})
            : segmentation::segment(working, segOptions);
    if (!seg) {
        return fail(ErrorCategory::OperationImpossible,
                    "Segmentation impossible : " + seg.error().message,
                    "Essayez un autre nombre de couleurs.");
    }
    auto copy = std::make_shared<document::Project>(*project);
    copy->imageSource().segmentation = std::move(*seg);
    copy->imageSource().palette.reset();
    if (settings.mode != "blend" && !settings.keep_colors.empty()) {
        copy->imageSource().palette =
            segmentation::SegmentationPalette{settings.max_colors, settings.keep_colors};
    }
    auto regenerated = regenerateObjects(copy, revision, working, settings, task);
    if (regenerated) {
        regenerated->objectsBefore = project->embroidery_objects.size();
    }
    return regenerated;
}

Result<Regeneration> resegmentAllLayers(std::shared_ptr<const document::Project> project,
                                        std::uint64_t revision,
                                        const project_ops::DigitizeSettings& settings,
                                        const TaskContext& task) {
    if (!project) {
        return fail(ErrorCategory::Internal, "Numérisation par calques demandée sans projet");
    }
    // Images du document, du fond vers le dessus : l'image principale, puis chaque calque image.
    std::vector<ObjectId> sources;
    if (project->hasImage()) {
        sources.push_back(ObjectId{});
    }
    for (const auto& calque : project->calques) {
        const auto* source = project->findImageSource(calque.id);
        if (calque.id.valid() && source != nullptr && !source->original.empty()) {
            sources.push_back(calque.id);
        }
    }
    if (sources.size() < 2) {
        return fail(ErrorCategory::OperationImpossible,
                    "Le document n'a qu'une image : rien à numériser calque par calque",
                    "Importez une image découpée en calques (.ora) ou plusieurs images.");
    }
    std::shared_ptr<const document::Project> current = project;
    Regeneration total;
    total.objectsBefore = project->embroidery_objects.size();
    total.revision = revision;
    std::optional<std::array<std::uint8_t, 3>> fabricRgb;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        auto copy = std::make_shared<document::Project>(*current);
        copy->active_image_source = sources[i];
        const auto* calque = copy->findCalque(sources[i]);
        const std::string name = calque != nullptr ? calque->name : std::string("Image");
        auto working = processedImage(*copy);
        if (!working) {
            return fail(ErrorCategory::OperationImpossible,
                        "Calque « " + name + " » : " + working.error().message);
        }
        project_ops::DigitizeSettings layer = settings;
        layer.mode = project_ops::layer_mode_from_name(name, settings.mode);
        if (i > 0) {
            layer.skip_background = 0; // seule la transparence tient lieu de fond au-dessus
            if (fabricRgb) {
                (void)project_ops::clear_background_colour(*working, *fabricRgb);
            }
        }
        auto step = resegmentObjects(copy, revision, *working, layer, task);
        if (!step) {
            if (step.error().category == ErrorCategory::Cancelled) {
                return std::unexpected(step.error());
            }
            return fail(step.error().category, "Calque « " + name + " » : " + step.error().message,
                        step.error().hint);
        }
        if (i == 0 && step->after && step->after->imageSource().segmentation) {
            const auto candidate =
                segmentation::background_candidate(*step->after->imageSource().segmentation);
            const bool skipped = settings.skip_background < 0
                                     ? (candidate && candidate->recommended)
                                     : (settings.skip_background != 0);
            if (skipped && candidate) {
                fabricRgb = candidate->rgb;
            }
        }
        total.reused += step->reused;
        total.lostRetouches += step->lostRetouches;
        total.preserved = step->preserved;
        for (auto& w : step->warnings) {
            total.warnings.push_back(name + " : " + w);
        }
        current = step->after;
    }
    auto finalProject = std::make_shared<document::Project>(*current);
    finalProject->active_image_source = project->active_image_source; // état d'interface
    // Objets dessinés à la main : ceux qui ne viennent d'aucune image du document.
    total.preserved = 0;
    for (const auto& e : finalProject->embroidery_objects) {
        const auto* vector = finalProject->findObject(e.source_vector);
        if (vector == nullptr || !vector->source_region) {
            ++total.preserved;
        }
    }
    total.objectsAfter = finalProject->embroidery_objects.size();
    total.after = std::move(finalProject);
    return total;
}

ServiceResult detachObjectToLayer(DocumentSession& session, const std::vector<std::uint8_t>& mask,
                                  int width, int height, const std::string& name) {
    const auto& project = session.project();
    if (!project.hasActiveImage()) {
        return {false, "Le document n'a pas d'image : importez-en une d'abord."};
    }
    const auto& source = project.imageSource();
    if (source.original.width != width || source.original.height != height ||
        mask.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
        return {false, "L'image a été recadrée ou redimensionnée par ses traitements : retirez-les "
                       "(espace Image) pour détacher un objet."};
    }
    std::size_t opaque = 0;
    for (std::size_t i = 0; i < mask.size(); ++i) {
        opaque += (mask[i] != 0 && source.original.rgba[i * 4 + 3] >= 128) ? 1 : 0;
    }
    if (opaque == 0) {
        return {false, "Cet objet est déjà détaché dans un autre calque."};
    }
    std::size_t objects = 0;
    for (const auto& calque : project.calques) {
        objects += project.findImageSource(calque.id) != nullptr ? 1 : 0;
    }
    const ObjectId sourceId = project.imageSourceId();
    const ObjectId background = project.calques.empty() ? session.allocateObjectId() : ObjectId{};
    document::Calque calque{session.allocateObjectId(),
                            name.empty() ? "Objet " + std::to_string(objects + 1) : name, true,
                            false};
    session.execute(std::make_unique<commands::DetachImageObjectCommand>(
        sourceId, mask, std::move(calque), background));
    return {true, {}};
}

ColorReductionPreview previewColorReduction(const document::Project& project, std::size_t maxColors,
                                            double maxDistance, bool mergeAdjacent) {
    ColorReductionPreview out;
    const auto* seg = segmentationOf(project);
    if (seg == nullptr) {
        return out;
    }
    const auto plan = segmentation::plan_reduce_colors(*seg, maxColors, maxDistance, mergeAdjacent);
    out.colorsBefore = plan.colors_before;
    out.colorsAfter = plan.colors_after;
    out.recolors = plan.recolors.size();
    out.merges = plan.merges.size();
    return out;
}

ServiceResult reduceColors(DocumentSession& session, std::size_t maxColors, double maxDistance,
                           bool mergeAdjacent) {
    const auto* seg = segmentationOf(session.project());
    if (seg == nullptr) {
        return noSegmentation();
    }
    auto plan = segmentation::plan_reduce_colors(*seg, maxColors, maxDistance, mergeAdjacent);
    if (plan.empty()) {
        return {false, "Aucune couleur à réduire avec ces réglages."};
    }
    session.execute(std::make_unique<commands::MergeColorsCommand>(std::move(plan)));
    return {true, {}};
}

HandEdits countHandEdits(const document::Project& project) {
    HandEdits out;
    for (const auto& e : project.embroidery_objects) {
        const auto v = std::find_if(project.vector_objects.begin(), project.vector_objects.end(),
                                    [&](const auto& o) { return o.id == e.source_vector; });
        const bool fromRegion = v != project.vector_objects.end() && project.fromActiveImage(*v);
        if (!fromRegion) {
            ++out.handDrawnObjects;
        } else if (!e.overrides.empty()) {
            ++out.retouchedObjects;
        }
    }
    return out;
}

ServiceResult applyRegeneration(DocumentSession& session, const Regeneration& regeneration) {
    if (!regeneration.after) {
        return {false, "Rien à appliquer."};
    }
    if (regeneration.revision != session.revision()) {
        return {false, "Le document a changé depuis le calcul : relancez la régénération."};
    }
    session.execute(std::make_unique<commands::ReplaceProjectCommand>(
        "Régénérer les objets depuis les régions", session.snapshot(), regeneration.after));
    return {true, {}};
}

} // namespace openstitch::desktop_v2
