// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/generate.hpp"

#include "openstitch/core/pipeline_profile.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <unordered_map>
#include <variant>

#include "chunk_cache.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/core/parallel.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/offset.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/stitch_generation/applique.hpp"
#include "openstitch/stitch_generation/auto_satin_engine.hpp"
#include "openstitch/stitch_generation/blanket_stitch.hpp"
#include "openstitch/stitch_generation/border_satin.hpp"
#include "openstitch/stitch_generation/boundary_blend.hpp"
#include "openstitch/stitch_generation/contour_fill.hpp"
#include "openstitch/stitch_generation/couching.hpp"
#include "openstitch/stitch_generation/cross_stitch.hpp"
#include "openstitch/stitch_generation/crosshatch_fill.hpp"
#include "openstitch/stitch_generation/directional_fill.hpp"
#include "openstitch/stitch_generation/join.hpp"
#include "openstitch/stitch_generation/lock.hpp"
#include "openstitch/stitch_generation/motif_fill.hpp"
#include "openstitch/stitch_generation/motif_run.hpp"
#include "openstitch/stitch_generation/pull_auto.hpp"
#include "openstitch/stitch_generation/radial_fill.hpp"
#include "openstitch/stitch_generation/routing.hpp"
#include "openstitch/stitch_generation/running_stitch.hpp"
#include "openstitch/stitch_generation/satin.hpp"
#include "openstitch/stitch_generation/spiral_fill.hpp"
#include "openstitch/stitch_generation/tatami.hpp"
#include "openstitch/stitch_generation/underlay_auto.hpp"

namespace openstitch::stitch_generation {

namespace {

// Tolérance d'aplatissement des courbes avant remplissage (µm).
constexpr Micrometers kFillFlattenTolerance{50};

// Ajoute une polyligne à la séquence : un saut vers son premier point, puis
// les points cousus. Ignore les tracés dégénérés.
void emit_polyline(stitch::StitchSequence& sequence, const std::vector<Vec2um>& points,
                   ObjectId source, stitch::StitchPass pass = stitch::StitchPass::TopStitch) {
    if (points.size() < 2) {
        return;
    }
    // Un saut vers le premier point, sauf si l'on enchaîne directement depuis un
    // point cousu situé à la même position (passe précédente du même objet :
    // sous-couche -> lock -> satin). On saute toujours après un ColorChange, un
    // Jump ou une frontière d'objet, même à position identique.
    const bool chained = !sequence.commands.empty() &&
                         sequence.commands.back().type == stitch::CommandType::Stitch &&
                         sequence.commands.back().pos == points.front();
    if (!chained) {
        sequence.commands.push_back(
            {points.front(), stitch::CommandType::Jump, source, stitch::StitchPass::Travel});
    }
    for (const Vec2um& p : points) {
        sequence.commands.push_back({p, stitch::CommandType::Stitch, source, pass});
    }
}

// Comme `emit_polyline`, mais certains points internes (`jump_before`,
// indices triés dans `points`) sont eux aussi atteints par un saut plutôt
// qu'enchaînés depuis le point précédent -- cf. `SatinResult::jump_before` :
// une colonne satin dont deux barreaux consécutifs cessent de se comporter
// comme un ruban (coude serré) lève le fil plutôt que de forcer un point
// continu disproportionné qui traverserait visuellement la forme.
void emit_polyline_with_breaks(stitch::StitchSequence& sequence, const std::vector<Vec2um>& points,
                               const std::vector<std::size_t>& jump_before, ObjectId source,
                               stitch::StitchPass pass = stitch::StitchPass::TopStitch) {
    if (points.size() < 2) {
        return;
    }
    std::size_t nextBreak = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const bool isBreak =
            i == 0 || (nextBreak < jump_before.size() && jump_before[nextBreak] == i);
        if (isBreak) {
            if (nextBreak < jump_before.size() && jump_before[nextBreak] == i) {
                ++nextBreak;
            }
            const bool chained = !sequence.commands.empty() &&
                                 sequence.commands.back().type == stitch::CommandType::Stitch &&
                                 sequence.commands.back().pos == points[i];
            if (!chained) {
                sequence.commands.push_back(
                    {points[i], stitch::CommandType::Jump, source, stitch::StitchPass::Travel});
            }
        }
        sequence.commands.push_back({points[i], stitch::CommandType::Stitch, source, pass});
    }
}

// Liaison COUSUE cachée entre les tracés d'une même région (sous-couche -> sous-couche ->
// remplissage). Sans elle, chaque tracé commence par un saut ; au-delà de `trim_threshold`
// ce saut devient une coupe (verrous de sortie et d'entrée, temps machine) alors que tout
// ce trajet disparaît de toute façon sous la couche supérieure.
// Le trajet de la dernière pénétration au point visé est cousu s'il existe DANS la région
// (`HiddenRouter` : droit, sinon contournant les trous par le contour rentré) et ne dépasse
// pas le plafond ; sinon le saut d'origine est conservé. Pénétrations cachées (passe Travel)
// d'au plus `stitch_length`, comme les liaisons internes du tatami.
class FillLinker {
public:
    // Plafond d'une liaison : elle est découpée en pénétrations de `stitch_length`, donc 60 mm
    // font ~20 piqûres cachées (~1,7 s à 700 pts/min) contre une coupe (3 s) plus ses verrous
    // de sortie et d'entrée : la liaison reste gagnante bien au-delà du seuil de coupe.
    static constexpr double kMaxLinkUm = 60'000.0;

    // `region` doit survivre au linker. Le routeur (index des arêtes) n'est construit qu'à la
    // première liaison tentée : une région sans saut interne ne paie rien.
    FillLinker(const geometry::PathSet& region, Micrometers stitch_length, Micrometers inset)
        : region_(&region), inset_(inset),
          stitch_length_(std::max(1.0, double(stitch_length.value))) {}

    // Dernière position cousue dans cette région (début d'une liaison).
    void set_tail(Vec2um p) { tail_ = p; }
    [[nodiscard]] bool has_tail() const { return tail_.has_value(); }

    // Coud la liaison jusqu'à `target` INCLUS (dernière pénétration en `target`). Faux, sans
    // rien émettre, si elle n'est pas possible : l'appelant émet alors son saut habituel.
    bool link_to(stitch::StitchSequence& sequence, Vec2um target, ObjectId source) {
        if (!tail_) {
            return false;
        }
        if (!router_) {
            router_.emplace(*region_, inset_, kMaxLinkUm);
        }
        const std::vector<Vec2um> route = router_->route(*tail_, target);
        if (route.size() < 2) {
            return false;
        }
        for (std::size_t leg = 1; leg < route.size(); ++leg) {
            const Vec2um from = route[leg - 1];
            const Vec2um to = route[leg];
            const double dx = double(to.x.value) - double(from.x.value);
            const double dy = double(to.y.value) - double(from.y.value);
            const int steps =
                std::max(1, static_cast<int>(std::ceil(std::hypot(dx, dy) / stitch_length_)));
            for (int t = 1; t <= steps; ++t) {
                Vec2um p = to;
                if (t < steps) {
                    const double f = double(t) / double(steps);
                    p = Vec2um{Micrometers{static_cast<std::int32_t>(
                                   std::lround(double(from.x.value) + dx * f))},
                               Micrometers{static_cast<std::int32_t>(
                                   std::lround(double(from.y.value) + dy * f))}};
                }
                sequence.commands.push_back(
                    {p, stitch::CommandType::Stitch, source, stitch::StitchPass::Travel});
            }
        }
        tail_ = target;
        return true;
    }

private:
    const geometry::PathSet* region_;
    Micrometers inset_;
    std::optional<HiddenRouter> router_;
    double stitch_length_;
    std::optional<Vec2um> tail_;
};

// Tracé de sous-couche d'une région : relié depuis la dernière pénétration quand c'est possible
// (le premier point devient alors le dernier point de la liaison, passe Travel), sinon saut.
void emit_underlay_pass(stitch::StitchSequence& sequence, const std::vector<Vec2um>& points,
                        ObjectId source, FillLinker* linker) {
    if (points.size() < 2) {
        return;
    }
    if (linker != nullptr && linker->link_to(sequence, points.front(), source)) {
        for (std::size_t i = 1; i < points.size(); ++i) {
            sequence.commands.push_back(
                {points[i], stitch::CommandType::Stitch, source, stitch::StitchPass::Underlay});
        }
    } else {
        emit_polyline(sequence, points, source, stitch::StitchPass::Underlay);
    }
    if (linker != nullptr) {
        linker->set_tail(points.back());
    }
}

// Émet un remplissage : un point `jump` (ou le tout premier) devient un
// déplacement (Jump, aiguille relevée, passe Travel), un point `travel` une
// pénétration cachée (Stitch, passe Travel), les autres la couche supérieure
// (Stitch, TopStitch). Garantit qu'aucune couture ne traverse un trou.
// Avec `linker`, le premier point est atteint par une liaison cousue cachée depuis la
// sous-couche quand le trajet reste dans la région (au lieu d'un saut) ; de même un saut
// INTERNE plus long que `kMinLinkedJumpUm` (que `fill_tatami` n'a pas su relier : au-delà de
// son plafond de 16 mm, ou sans trajet par le contour rentré) est recousu par le routeur
// plutôt que de devenir une coupe. Les sauts plus courts restent des sauts : sous le seuil de
// coupe ils ne coûtent ni verrou ni arrêt.
constexpr double kMinLinkedJumpUm = 3'000.0;

void emit_fill(stitch::StitchSequence& sequence, const std::vector<FillStitch>& fill,
               ObjectId source, FillLinker* linker = nullptr) {
    bool started = false;
    for (const FillStitch& fs : fill) {
        if (!started && linker != nullptr && linker->link_to(sequence, fs.pos, source)) {
            started = true;
            continue;
        }
        if (started && fs.jump && linker != nullptr && !sequence.commands.empty() &&
            sequence.commands.back().type == stitch::CommandType::Stitch) {
            const Vec2um tail = sequence.commands.back().pos;
            const double jump = std::hypot(double(fs.pos.x.value) - double(tail.x.value),
                                           double(fs.pos.y.value) - double(tail.y.value));
            if (jump > kMinLinkedJumpUm) {
                linker->set_tail(tail);
                if (linker->link_to(sequence, fs.pos, source)) {
                    continue;
                }
            }
        }
        if (!started || fs.jump) {
            sequence.commands.push_back(
                {fs.pos, stitch::CommandType::Jump, source, stitch::StitchPass::Travel});
            // Piqûre à l'arrivée, comme `emit_polyline` : sans elle, le tronçon jusqu'au point
            // suivant n'était pas ancré, et un pont caché le supprimait entièrement.
            sequence.commands.push_back(
                {fs.pos, stitch::CommandType::Stitch, source,
                 fs.travel ? stitch::StitchPass::Travel : stitch::StitchPass::TopStitch});
        } else if (fs.travel) {
            sequence.commands.push_back(
                {fs.pos, stitch::CommandType::Stitch, source, stitch::StitchPass::Travel});
        } else {
            sequence.commands.push_back(
                {fs.pos, stitch::CommandType::Stitch, source, stitch::StitchPass::TopStitch});
        }
        started = true;
    }
}

void generate_running(stitch::StitchSequence& sequence, const document::VectorObject& source,
                      const document::EmbroideryObject& object,
                      const document::RunningStitchParams& params) {
    const auto stitchContour = [&](const geometry::Path& path) {
        const auto sampled = sample_path_adaptive(path, params.stitch_length, params.min_length,
                                                  params.chord_tolerance);
        std::vector<Vec2um> points;
        switch (params.style) {
        case document::RunningStyle::Bean:
            points = apply_repeat_mode(sampled, RepeatMode::BeanStitch, 3);
            break;
        case document::RunningStyle::Backstitch:
            points = apply_repeat_mode(sampled, RepeatMode::Backstitch);
            break;
        case document::RunningStyle::Stem:
            points = apply_stem_stitch(sampled, params.stem_offset);
            break;
        case document::RunningStyle::Run:
            points = apply_repeats(sampled, params.repeats);
            break;
        }
        emit_polyline(sequence, points, object.id);
    };
    for (const geometry::PathSet& set : source.paths) {
        stitchContour(set.outer);
        for (const geometry::Path& hole : set.holes) {
            stitchContour(hole);
        }
    }
}

// Coud les mêmes fils dans l'autre sens. Recalculer la colonne à l'envers donnerait un autre satin
// : le zigzag repartirait du même bord et toutes ses diagonales basculeraient.
void reverse_threads(SatinResult& result) {
    const std::size_t n = result.satin.size();
    std::reverse(result.satin.begin(), result.satin.end());
    std::vector<std::size_t> ends;
    ends.reserve(result.station_ends.size());
    for (std::size_t i = result.station_ends.size(); i-- > 0;) {
        ends.push_back(n - (i == 0 ? 0 : result.station_ends[i - 1]));
    }
    result.station_ends = std::move(ends);
    // `jump_before[k]` marque l'arête (i-1, i) : inversée, elle précède l'ancien point i-1.
    for (std::size_t& idx : result.jump_before) {
        idx = n - idx;
    }
    std::reverse(result.jump_before.begin(), result.jump_before.end());
}

void generate_satin(stitch::StitchSequence& sequence, const document::EmbroideryObject& object,
                    const document::SatinParams& params) {
    SatinConfig config;
    config.track_stations = object.multi_blend.has_value();
    config.density = params.density;
    config.pull_compensation = params.pull_compensation;
    config.center_underlay = params.center_underlay;
    // Finitions (Lot 3) : mêmes valeurs d'énumération, graine = id objet.
    config.short_stitch = static_cast<ShortStitchMode>(static_cast<int>(params.short_stitch));
    config.split_stitch = static_cast<SplitStitchMode>(static_cast<int>(params.split_stitch));
    config.cap_start = static_cast<SatinCapType>(static_cast<int>(params.cap_start));
    config.cap_end = static_cast<SatinCapType>(static_cast<int>(params.cap_end));
    config.max_stitch_length = params.max_stitch_length;
    config.split_seed = object.id.value;
    // Sous-couches + compensation (Lot 4).
    config.underlay_edge = params.underlay_edge;
    config.underlay_zigzag = params.underlay_zigzag;
    config.pull_left = params.pull_left;
    config.pull_right = params.pull_right;
    config.push_start = params.push_start;
    config.push_end = params.push_end;
    config.auto_spacing = params.auto_spacing;
    config.continuous = params.continuous;
    config.corner_mode = static_cast<SatinCornerMode>(static_cast<int>(params.corner_mode));
    config.corner_angle_deg = params.corner_threshold.radians * 180.0 / std::numbers::pi;
    config.jagged = static_cast<SatinJaggedMode>(static_cast<int>(params.jagged));
    config.jagged_amplitude = params.jagged_amplitude;
    config.jagged_seed = params.jagged_seed;
    // Sous-couche automatique (HP-ENG-002) : selon la largeur réelle de la colonne.
    if (params.underlay_mode == document::UnderlayMode::Auto) {
        const SatinUnderlayChoice c =
            choose_satin_underlay(satin_mean_width_mm(params.rail_a, params.rail_b));
        config.center_underlay = c.center;
        config.underlay_edge = c.edge;
        config.underlay_zigzag = c.zigzag;
    }
    // Compensation du tirage automatique (HP-ENG-001.b) : selon la largeur réelle de la colonne.
    if (params.pull_mode == document::PullMode::Auto) {
        config.pull_compensation =
            choose_satin_pull(satin_mean_width_mm(params.rail_a, params.rail_b));
    } else if (params.pull_mode == document::PullMode::Adaptive ||
               params.pull_mode == document::PullMode::Predicted) {
        // Le modèle prédictif corrige les interactions entre points ; la largeur
        // géométrique de base reste protégée par Adaptive (sans cumul manuel).
        config.pull_compensation = Micrometers{0};
        config.adaptive_pull = true;
    }
    // Avec barreaux (satin auto) : correspondance par sections + espacement
    // perpendiculaire. Sans barreaux (satin manuel/legacy) : ré-échantillonnage
    // par fraction d'abscisse.
    SatinResult result;
    if (params.rungs.size() >= 2) {
        std::vector<SatinRungSeg> rungs;
        rungs.reserve(params.rungs.size());
        for (const auto& r : params.rungs) {
            rungs.emplace_back(r.a, r.b);
        }
        result = fill_satin_columns(params.rail_a, params.rail_b, rungs, config);
    } else {
        result = fill_satin(params.rail_a, params.rail_b, config);
    }
    // Entrée/sortie (§12) : oriente le satin pour démarrer près de l'entrée et
    // finir près de la sortie (projection = point le plus proche des extrémités).
    if ((params.entry_point || params.exit_point) && result.satin.size() >= 2) {
        const Vec2um s = result.satin.front();
        const Vec2um e = result.satin.back();
        double normal = 0.0;
        double reversed = 0.0;
        if (params.entry_point) {
            normal += length_um(*params.entry_point - s);
            reversed += length_um(*params.entry_point - e);
        }
        if (params.exit_point) {
            normal += length_um(*params.exit_point - e);
            reversed += length_um(*params.exit_point - s);
        }
        if (reversed < normal) {
            reverse_threads(result);
        }
    }

    // Fondu SATIN multicolore : chaque traversée est attribuée à UN seul
    // fil avec un hachage stable (graine = groupe logique + rang de traversée).
    // Cela évite les surépaisseurs dues à N colonnes satins superposées.
    // Une traversée est conservée EN ENTIER, avec tous ses split stitches ;
    // aucune découpe arbitraire d'un fil long en milieu de colonne.
    if (object.multi_blend && object.multi_blend->count >= 2 && object.multi_blend->count <= 8 &&
        object.multi_blend->index < object.multi_blend->count && !result.station_ends.empty()) {
        const auto link = *object.multi_blend;
        const auto old = std::move(result.satin);
        const auto oldBreaks = std::move(result.jump_before);
        std::vector<Vec2um> selected;
        std::vector<std::size_t> breaks;
        selected.reserve(old.size() / link.count + 16);
        std::size_t offset = 0;
        std::size_t lastSelected = result.station_ends.size();
        const std::size_t stations = result.station_ends.size();
        for (std::size_t s = 0; s < stations; ++s) {
            const std::size_t end = result.station_ends[s];
            if (end <= offset || end > old.size()) {
                break;
            }
            // Le melange d'une traverse sur deux cree une multitude
            // d'ilots de satin et autant de sauts entre ses groupes de points.
            // Dither par petites plages de trois traverses : on conserve
            // l'alternance optique (typiquement 1,2 mm a 0,4 mm de densite)
            // tout en gardant des plages consecutives pour chaque fil.
            constexpr std::size_t kDitherStations = 3;
            const std::size_t groupStart = (s / kDitherStations) * kDitherStations;
            const std::size_t groupEnd = std::min(stations, groupStart + kDitherStations);
            const double middle = static_cast<double>(groupStart + groupEnd - 1) * 0.5;
            const double t = stations > 1 ? middle / static_cast<double>(stations - 1) : 0.0;
            const double band = t * static_cast<double>(link.count - 1);
            // Le centre de chaque fil occupe une plage continue. Seules les
            // frontieres entre deux fils sont tramées (0,32 plage de couleur).
            // Un tirage sur toute la longueur fragmentait chaque couleur en
            // dizaines d'ilots et imposait trop de sauts/coupes satin.
            const int lower =
                std::clamp(static_cast<int>(band), 0, static_cast<int>(link.count) - 2);
            const int upper = lower + 1;
            const double position = (band - (static_cast<double>(lower) + 0.5)) / 0.32 + 0.5;
            const double fraction = std::clamp(position, 0.0, 1.0);
            const std::size_t groupIndex = s / kDitherStations;
            std::uint64_t z = link.group.value ^ (groupIndex * 0x9E3779B97F4A7C15ull);
            z ^= z >> 30;
            z *= 0xBF58476D1CE4E5B9ull;
            z ^= z >> 27;
            z *= 0x94D049BB133111EBull;
            z ^= z >> 31;
            const double random = static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
            int chosen = random < (1.0 - fraction) ? lower : upper;
            bool keep = chosen == static_cast<int>(link.index);
            if (!link.complementary && link.index == 0) {
                keep = true; // fond uniforme pour le mode superposition
            } else if (!link.complementary && link.index > 0) {
                // Indépendant du tirage complémentaire : un second hash
                // décide de la probabilité du voile coloré. Réutiliser random
                // forçait certains fils à disparaître dans toute une demi-zone.
                double weight = 0.0;
                if (lower == static_cast<int>(link.index)) {
                    weight = 1.0 - fraction;
                } else if (upper == static_cast<int>(link.index)) {
                    weight = fraction;
                }
                std::uint64_t overlay = z ^ 0xD1B54A32D192ED03ull;
                overlay ^= overlay >> 30;
                overlay *= 0xBF58476D1CE4E5B9ull;
                overlay ^= overlay >> 27;
                overlay *= 0x94D049BB133111EBull;
                overlay ^= overlay >> 31;
                const double draw = static_cast<double>(overlay >> 11) / 9007199254740992.0;
                keep = draw < weight * 0.25;
            }
            if (keep) {
                if (!selected.empty() && lastSelected + 1 != s) {
                    breaks.push_back(selected.size());
                }
                for (const std::size_t jump : oldBreaks) {
                    if (jump >= offset && jump < end) {
                        breaks.push_back(selected.size() + (jump - offset));
                    }
                }
                selected.insert(selected.end(), old.begin() + offset, old.begin() + end);
                lastSelected = s;
            }
            offset = end;
        }
        result.satin = std::move(selected);
        // Les stations sont parcourues dans l'ordre, et oldBreaks est déjà
        // ordonné. La liste est donc monotone sans tri supplémentaire.
        breaks.erase(std::unique(breaks.begin(), breaks.end()), breaks.end());
        result.jump_before = std::move(breaks);
    }

    // Sous-couches d'abord (passes distinctes), puis lock d'entrée, couche
    // supérieure, lock de sortie. Un seul lock par bout (jamais par sous-passe).
    for (const auto& u : result.underlays) {
        emit_polyline(sequence, u.points, object.id, stitch::StitchPass::Underlay);
    }
    if (params.lock_start != document::SatinLock::None && result.satin.size() >= 2) {
        const auto lk = lock_stitches(result.satin.front(), result.satin[1],
                                      static_cast<LockType>(static_cast<int>(params.lock_start)),
                                      params.lock_length, params.lock_passes);
        emit_polyline(sequence, lk, object.id, stitch::StitchPass::Lock);
    }
    emit_polyline_with_breaks(sequence, result.satin, result.jump_before, object.id,
                              stitch::StitchPass::TopStitch);
    if (params.lock_end != document::SatinLock::None && result.satin.size() >= 2) {
        const std::size_t n = result.satin.size();
        const auto lk = lock_stitches(result.satin[n - 1], result.satin[n - 2],
                                      static_cast<LockType>(static_cast<int>(params.lock_end)),
                                      params.lock_length, params.lock_passes);
        emit_polyline(sequence, lk, object.id, stitch::StitchPass::Lock);
    }
}

// Appliqué (HP-SPEC-001) : ligne de placement -> ARRÊT -> point de maintien -> ARRÊT -> satin de
// couverture centré sur le contour. Les anneaux (extérieur puis trous) de chaque région sont
// cousus passe par passe, pour que chaque ARRÊT sépare réellement deux étapes.
void generate_applique(stitch::StitchSequence& sequence, const document::VectorObject& source,
                       const document::EmbroideryObject& object,
                       const document::AppliqueParams& rawParams) {
    const document::AppliqueParams params = clamp_applique(rawParams);
    const auto emitStop = [&]() {
        if (params.stops && !sequence.commands.empty()) {
            sequence.commands.push_back(
                {sequence.commands.back().pos, stitch::CommandType::Stop, object.id});
        }
    };
    const auto forEachRing = [&](const auto& fn) {
        for (const geometry::PathSet& set : source.paths) {
            fn(set.outer);
            for (const geometry::Path& hole : set.holes) {
                fn(hole);
            }
        }
    };
    forEachRing([&](const geometry::Path& ring) {
        emit_polyline(sequence, applique_placement_points(ring, params), object.id);
    });
    emitStop();
    forEachRing([&](const geometry::Path& ring) {
        emit_polyline(sequence, applique_tack_points(ring, params), object.id);
    });
    emitStop();
    document::BorderSatinSpec spec;
    spec.width = params.cover_width;
    spec.side = document::BorderSide::Centered;
    spec.corner = document::BorderCorner::Sharp;
    for (std::size_t i = 0; i < source.paths.size(); ++i) {
        for (const document::SatinParams& cover : border_satin_from_region(
                 source.paths[i], spec, params.cover_density, static_cast<std::uint32_t>(i))) {
            generate_satin(sequence, object, cover);
        }
    }
}

// Auto-satin par squelette et traversées orientées (spec
// specs/plans/satin-squelette-traversees.md) : l'objet suit la région de son
// vecteur source, les traversées sont recalculées à chaque génération. Chaque
// colonne (branche du squelette) passe par les finitions communes du satin
// (`finish_satin_stations`) ; les colonnes sont enchaînées au plus proche.
// Paramètres du moteur de squelette pour un auto-satin (partagés entre la génération et le
// préchauffage parallèle du cache : mêmes entrées exactes, donc mêmes entrées de cache).

// Routing depends on the preceding object; sampling and finishing do not.
// Keep those expensive stages independent of the route, including both
// possible directions of each column (computed lazily).
struct PreparedSatin {
    document::AutoSatinParams key;
    std::vector<geometry::PathSet> paths;
    SatinConfig config;
    std::vector<std::vector<SatinStation>> columns;
    std::vector<std::array<std::shared_ptr<const SatinResult>, 2>> finished;
    std::size_t bytes{0};
    std::uint64_t lastUse{0};
};

struct PreparedSatinCache {
    std::mutex mutex;
    std::unordered_map<std::uint64_t, std::shared_ptr<PreparedSatin>> entries;
    std::size_t bytes{0};
    std::uint64_t clock{0};
    static constexpr std::size_t budget = 64U * 1024U * 1024U;

    void evict() {
        const auto older = [](const auto& a, const auto& b) {
            return a.second->lastUse < b.second->lastUse;
        };
        while (bytes > budget && !entries.empty()) {
            const auto victim = std::min_element(entries.begin(), entries.end(), older);
            bytes -= victim->second->bytes;
            entries.erase(victim);
        }
    }
};

PreparedSatinCache& prepared_satin_cache() {
    static PreparedSatinCache cache;
    return cache;
}

using PreparedPtr = std::shared_ptr<PreparedSatin>;
using FinishedPtr = std::shared_ptr<const SatinResult>;

PreparedPtr prepare_auto_satin(const document::VectorObject& source,
                               const document::EmbroideryObject& object,
                               const document::AutoSatinParams& params) {
    auto key = params;
    key.entry_point.reset();
    key.exit_point.reset();
    auto& cache = prepared_satin_cache();
    const bool enabled = chunk_cache_enabled();
    if (enabled) {
        const std::lock_guard lock(cache.mutex);
        const auto it = cache.entries.find(object.id.value);
        if (it != cache.entries.end() && it->second->key == key &&
            it->second->paths == source.paths) {
            it->second->lastUse = ++cache.clock;
            return it->second;
        }
    }
    auto prepared = std::make_shared<PreparedSatin>();
    prepared->key = std::move(key);
    const auto_satin::SkeletonSatinParameters engine = auto_satin_engine(params);

    SatinConfig config;
    config.density = params.spacing;
    config.pull_compensation = params.pull_compensation;
    config.center_underlay = params.center_underlay;
    config.short_stitch = static_cast<ShortStitchMode>(static_cast<int>(params.short_stitch));
    config.split_stitch = static_cast<SplitStitchMode>(static_cast<int>(params.split_stitch));
    config.max_stitch_length = params.split_threshold;
    config.split_length = params.split_length;
    config.split_connecting_throws = true;
    config.split_seed = object.id.value;
    config.cap_start = static_cast<SatinCapType>(static_cast<int>(params.cap_start));
    config.cap_end = static_cast<SatinCapType>(static_cast<int>(params.cap_end));
    config.underlay_edge = params.underlay_edge;
    config.underlay_zigzag = params.underlay_zigzag;
    config.pull_left = params.pull_left;
    config.pull_right = params.pull_right;
    config.push_start = params.push_start;
    config.push_end = params.push_end;
    config.auto_spacing = params.auto_spacing;
    config.preserve_sweep_rows = params.strategy == document::AutoSatinStrategy::ParallelSweep;
    config.corner_mode = static_cast<SatinCornerMode>(static_cast<int>(params.corner_mode));
    config.corner_angle_deg = params.corner_threshold.radians * 180.0 / std::numbers::pi;
    config.jagged = static_cast<SatinJaggedMode>(static_cast<int>(params.jagged));
    config.jagged_amplitude = params.jagged_amplitude;
    config.jagged_seed = params.jagged_seed;
    // Réglages automatiques (HP-ENG-002 sous-couche, HP-ENG-001.b tirage) : largeur moyenne de
    // la région source.
    if (params.underlay_mode == document::UnderlayMode::Auto ||
        params.pull_mode == document::PullMode::Auto) {
        double area = 0.0;
        double perimeter = 0.0;
        for (const geometry::PathSet& rawSet : source.paths) {
            const ShapeMetrics m =
                measure_shape(geometry::flatten_to_polygon(rawSet, kFillFlattenTolerance));
            area += m.area_mm2;
            perimeter += m.perimeter_mm;
        }
        const double widthMm = perimeter > 1e-9 ? 2.0 * area / perimeter : 0.0;
        if (params.underlay_mode == document::UnderlayMode::Auto) {
            const SatinUnderlayChoice c = choose_satin_underlay(widthMm);
            config.center_underlay = c.center;
            config.underlay_edge = c.edge;
            config.underlay_zigzag = c.zigzag;
        }
        if (params.pull_mode == document::PullMode::Auto) {
            config.pull_compensation = choose_satin_pull(widthMm);
        }
    }
    if (params.pull_mode == document::PullMode::Adaptive ||
        params.pull_mode == document::PullMode::Predicted) {
        // Auto-satin : même socle local qu'Adaptive, prédiction en passe finale.
        config.pull_compensation = Micrometers{0};
        config.adaptive_pull = true;
    }

    std::vector<std::vector<SatinStation>> columns;
    for (const geometry::PathSet& rawSet : source.paths) {
        const geometry::PathSet set = geometry::flatten_to_polygon(rawSet, kFillFlattenTolerance);
        auto result = auto_satin::generate_satin(set, engine);
        if ((!result || result->columns.empty()) &&
            params.strategy == document::AutoSatinStrategy::Directional) {
            // Satin directionnel refusé (aucun barreau, barreau hors du bord, forme trouée...) :
            // repli sur le squelette plutôt qu'un objet sans aucun fil. Le refus nommé reste
            // visible dans le Studio (barreaux) et à l'opération `auto_satin`.
            auto fallback = engine;
            fallback.strategy = auto_satin::SatinStrategy::Skeleton;
            fallback.bars.clear();
            result = auto_satin::generate_satin(set, fallback);
        }
        if (!result) {
            continue; // région non analysable : aucun point pour ce morceau
        }
        for (const auto& column : result->columns) {
            std::vector<SatinStation> stations;
            stations.reserve(column.crossings.size());
            for (const auto& c : column.crossings) {
                stations.push_back({c.a, c.b, false, false});
            }
            if (stations.size() >= 2 ||
                (params.strategy == document::AutoSatinStrategy::ParallelSweep &&
                 stations.size() == 1)) {
                columns.push_back(std::move(stations));
            }
        }
    }
    prepared->config = config;
    prepared->columns = std::move(columns);
    prepared->finished.resize(prepared->columns.size());
    if (enabled) {
        prepared->paths = source.paths;
        std::size_t bytes = sizeof(PreparedSatin);
        for (const auto& path : prepared->paths) {
            bytes += sizeof(path) + path.outer.nodes.size() * sizeof(geometry::PathNode);
            for (const auto& hole : path.holes) {
                bytes += sizeof(hole) + hole.nodes.size() * sizeof(geometry::PathNode);
            }
        }
        for (const auto& g : prepared->key.guides) {
            bytes += sizeof(g) + g.path.size() * sizeof(Vec2um);
        }
        for (const auto& col : prepared->columns) {
            bytes += sizeof(col) + col.capacity() * sizeof(SatinStation);
        }
        bytes += prepared->finished.capacity() * sizeof(decltype(prepared->finished)::value_type);
        if (bytes <= PreparedSatinCache::budget) {
            const std::lock_guard lock(cache.mutex);
            const auto old = cache.entries.find(object.id.value);
            if (old != cache.entries.end()) {
                cache.bytes -= old->second->bytes;
                cache.entries.erase(old);
            }
            prepared->bytes = bytes;
            prepared->lastUse = ++cache.clock;
            cache.entries.emplace(object.id.value, prepared);
            cache.bytes += bytes;
            cache.evict();
        }
    }
    return prepared;
}

FinishedPtr finish_prepared_satin(const PreparedPtr& p, ObjectId id, std::size_t column,
                                  bool reversed) {
    auto& cache = prepared_satin_cache();
    const std::size_t dir = reversed ? 1U : 0U;
    const bool enabled = chunk_cache_enabled();
    if (enabled) {
        const std::lock_guard lock(cache.mutex);
        if (const auto& hit = p->finished[column][dir]) {
            return hit;
        }
    }
    auto result = [&] {
        if (!reversed) {
            return std::make_shared<const SatinResult>(
                finish_satin_stations(p->columns[column], p->config));
        }
        // Les sous-couches, elles, partent du bout d'où arrive le fil.
        auto stations = p->columns[column];
        std::reverse(stations.begin(), stations.end());
        SatinResult back = finish_satin_stations(p->columns[column], p->config);
        reverse_threads(back);
        back.underlays = finish_satin_stations(stations, p->config).underlays;
        return std::make_shared<const SatinResult>(std::move(back));
    }();
    if (enabled) {
        std::size_t bytes = sizeof(SatinResult) + result->satin.capacity() * sizeof(Vec2um);
        for (const auto& pass : result->underlays) {
            bytes += sizeof(pass) + pass.points.capacity() * sizeof(Vec2um);
        }
        bytes += result->jump_before.capacity() * sizeof(std::size_t);
        bytes += result->station_ends.capacity() * sizeof(std::size_t);
        bytes += result->pull_profile.capacity() * sizeof(SatinPullSample);
        const std::lock_guard lock(cache.mutex);
        const auto entry = cache.entries.find(id.value);
        if (entry != cache.entries.end() && entry->second == p && !p->finished[column][dir] &&
            bytes <= PreparedSatinCache::budget - p->bytes) {
            p->finished[column][dir] = result;
            p->bytes += bytes;
            cache.bytes += bytes;
            p->lastUse = ++cache.clock;
            cache.evict();
        }
    }
    return result;
}

void generate_auto_satin(stitch::StitchSequence& sequence, const document::VectorObject& source,
                         const document::EmbroideryObject& object,
                         const document::AutoSatinParams& params) {
    const auto prepared = prepare_auto_satin(source, object, params);
    const auto& columns = prepared->columns;
    if (columns.empty()) {
        return;
    }

    const auto midpoint = [](const SatinStation& st) {
        return Vec2um{Micrometers{(st.a.x.value + st.b.x.value) / 2},
                      Micrometers{(st.a.y.value + st.b.y.value) / 2}};
    };
    // Enchaînement glouton au plus proche : à chaque pas, la colonne et le sens
    // dont le DÉBUT est le plus proche de la position courante.
    struct Step {
        std::size_t column;
        bool reversed;
    };
    std::vector<Step> order;
    order.reserve(columns.size());
    std::vector<char> taken(columns.size(), 0);
    Vec2um here = params.entry_point          ? *params.entry_point
                  : sequence.commands.empty() ? midpoint(columns.front().front())
                                              : sequence.commands.back().pos;
    for (std::size_t n = 0; n < columns.size(); ++n) {
        double best = -1.0;
        Step pick{0, false};
        for (std::size_t c = 0; c < columns.size(); ++c) {
            if (taken[c]) {
                continue;
            }
            for (const bool rev : {false, true}) {
                const auto& st = rev ? columns[c].back() : columns[c].front();
                const double d = length_um(midpoint(st) - here);
                if (best < 0.0 || d < best) {
                    best = d;
                    pick = {c, rev};
                }
            }
        }
        taken[pick.column] = 1;
        order.push_back(pick);
        const auto& last =
            pick.reversed ? columns[pick.column].front() : columns[pick.column].back();
        here = midpoint(last);
    }
    // Entrée/sortie : on inverse tout le parcours si cela rapproche le début de
    // l'entrée et la fin de la sortie (même règle que `generate_satin`).
    if (params.entry_point || params.exit_point) {
        const auto start = [&](const std::vector<Step>& o) {
            const auto& c = columns[o.front().column];
            return midpoint(o.front().reversed ? c.back() : c.front());
        };
        const auto finish = [&](const std::vector<Step>& o) {
            const auto& c = columns[o.back().column];
            return midpoint(o.back().reversed ? c.front() : c.back());
        };
        std::vector<Step> flipped(order.rbegin(), order.rend());
        for (auto& st : flipped) {
            st.reversed = !st.reversed;
        }
        const auto cost = [&](const std::vector<Step>& o) {
            double total = 0.0;
            if (params.entry_point) {
                total += length_um(*params.entry_point - start(o));
            }
            if (params.exit_point) {
                total += length_um(*params.exit_point - finish(o));
            }
            return total;
        };
        if (cost(flipped) < cost(order)) {
            order = std::move(flipped);
        }
    }

    for (std::size_t i = 0; i < order.size(); ++i) {
        const auto finished =
            finish_prepared_satin(prepared, object.id, order[i].column, order[i].reversed);
        const auto& result = *finished;
        for (const auto& u : result.underlays) {
            emit_polyline(sequence, u.points, object.id, stitch::StitchPass::Underlay);
        }
        if (i == 0 && params.lock_start != document::SatinLock::None && result.satin.size() >= 2) {
            const auto lk =
                lock_stitches(result.satin.front(), result.satin[1],
                              static_cast<LockType>(static_cast<int>(params.lock_start)),
                              params.lock_length, params.lock_passes);
            emit_polyline(sequence, lk, object.id, stitch::StitchPass::Lock);
        }
        emit_polyline_with_breaks(sequence, result.satin, result.jump_before, object.id,
                                  stitch::StitchPass::TopStitch);
        if (i + 1 == order.size() && params.lock_end != document::SatinLock::None &&
            result.satin.size() >= 2) {
            const std::size_t n = result.satin.size();
            const auto lk = lock_stitches(result.satin[n - 1], result.satin[n - 2],
                                          static_cast<LockType>(static_cast<int>(params.lock_end)),
                                          params.lock_length, params.lock_passes);
            emit_polyline(sequence, lk, object.id, stitch::StitchPass::Lock);
        }
    }
}

// Extrémités représentatives d'une colonne satin, pour le routage (§13) :
// milieux des barreaux d'about, sinon extrémités du rail A.
std::pair<Vec2um, Vec2um> column_endpoints(const document::SatinParams& p) {
    const auto mid = [](Vec2um a, Vec2um b) {
        return Vec2um{Micrometers{(a.x.value + b.x.value) / 2},
                      Micrometers{(a.y.value + b.y.value) / 2}};
    };
    // Reproduit le décalage longitudinal (`push_start`/`push_end`) réellement
    // appliqué par `fill_satin_columns` (`shiftEnd`, satin.cpp) — même borne
    // (jamais au-delà du barreau voisin). Sans cela, la décision de routage
    // (§ trajet caché / saut) se fonderait sur le milieu du barreau BRUT, pas
    // sur le point réellement cousu une fois la colonne décalée : un écart
    // évalué à quelques mm près du seuil pourrait, une fois le décalage réel
    // appliqué, dépasser le seuil (trajet caché non garanti par un fil traversant
    // un espace non couvert) ou, symétriquement, imposer un saut évitable —
    // défaut trouvé par revue.
    const auto shifted = [](Vec2um at, Vec2um away, Micrometers push) -> Vec2um {
        if (push.value == 0) {
            return at;
        }
        const double dx = static_cast<double>(at.x.value - away.x.value);
        const double dy = static_cast<double>(at.y.value - away.y.value);
        const double n = std::hypot(dx, dy);
        if (n < 1e-6) {
            return at;
        }
        const double amount = std::max(static_cast<double>(push.value), -(n - 1.0));
        return Vec2um{
            Micrometers{static_cast<std::int32_t>(std::lround(at.x.value + dx / n * amount))},
            Micrometers{static_cast<std::int32_t>(std::lround(at.y.value + dy / n * amount))}};
    };
    if (p.rungs.size() >= 2) {
        const Vec2um s = mid(p.rungs.front().a, p.rungs.front().b);
        const Vec2um e = mid(p.rungs.back().a, p.rungs.back().b);
        const Vec2um sNext = mid(p.rungs[1].a, p.rungs[1].b);
        const Vec2um eNext = mid(p.rungs[p.rungs.size() - 2].a, p.rungs[p.rungs.size() - 2].b);
        return {shifted(s, sNext, p.push_start), shifted(e, eNext, p.push_end)};
    }
    if (p.rail_a.nodes.size() >= 2) {
        return {p.rail_a.nodes.front().pos, p.rail_a.nodes.back().pos};
    }
    return {Vec2um{}, Vec2um{}};
}

// Route un groupe de colonnes satin de même couleur (§13) : ordre et
// orientation minimisant les déplacements, liaisons courtes cousues en trajet
// caché (passe Travel, pas de coupe) plutôt qu'en sauts.
void generate_satin_group(stitch::StitchSequence& sequence,
                          const std::vector<const document::EmbroideryObject*>& group) {
    std::vector<RouteColumn> cols;
    cols.reserve(group.size());
    for (const auto* obj : group) {
        const auto& sp = std::get<document::SatinParams>(obj->params);
        const auto [s, e] = column_endpoints(sp);
        RouteColumn route{obj->id, s, e};
        if (sp.topology) {
            route.start_junction = sp.topology->start_junction;
            route.end_junction = sp.topology->end_junction;
        }
        cols.push_back(route);
    }
    const Vec2um origin =
        sequence.commands.empty() ? cols.front().start : sequence.commands.back().pos;
    const RoutePlan plan = route_columns(cols, origin, RoutingConfig{});

    for (const RouteStep& step : plan.steps) {
        const document::EmbroideryObject& obj = *group[step.column_index];
        document::SatinParams sp = std::get<document::SatinParams>(obj.params);
        const auto [s, e] = column_endpoints(sp);
        // L'orientation décidée par le routage est imposée via entrée/sortie
        // (chemin déjà testé dans generate_satin).
        sp.entry_point = step.reversed ? e : s;
        sp.exit_point = step.reversed ? s : e;

        stitch::StitchSequence tmp;
        generate_satin(tmp, obj, sp);
        if (tmp.commands.empty()) {
            continue;
        }
        // Position de la première pénétration de la colonne (cible de liaison).
        Vec2um firstStitch = tmp.commands.front().pos;
        for (const auto& c : tmp.commands) {
            if (c.type == stitch::CommandType::Stitch) {
                firstStitch = c.pos;
                break;
            }
        }
        if (step.connector == ConnectorKind::Underpath && !sequence.commands.empty()) {
            // Trajet caché : running stitch de la position courante vers l'entrée,
            // cousu (passe Travel) — remplace un saut, sans coupe.
            geometry::Path link;
            link.closed = false;
            link.nodes = {{sequence.commands.back().pos, geometry::NodeType::Corner, {}, {}},
                          {firstStitch, geometry::NodeType::Corner, {}, {}}};
            const auto up = sample_path(link, Micrometers{2'500}, Micrometers{500});
            // On saute up[0] (== position courante) et up[dernier] (== firstStitch,
            // fourni par la colonne) pour n'ajouter que les pénétrations cachées.
            for (std::size_t i = 1; i + 1 < up.size(); ++i) {
                sequence.commands.push_back(
                    {up[i], stitch::CommandType::Stitch, obj.id, stitch::StitchPass::Travel});
            }
            // On enchaîne la colonne sans son saut de tête (index 0).
            for (std::size_t i = 1; i < tmp.commands.size(); ++i) {
                sequence.commands.push_back(tmp.commands[i]);
            }
        } else {
            // Début de groupe ou liaison trop longue : on garde le saut de tête.
            for (const auto& c : tmp.commands) {
                sequence.commands.push_back(c);
            }
        }
    }
}

// Régions (îlots) d'un objet de remplissage, retrait de bord appliqué, dans
// l'ordre de COUTURE : plus proche voisin depuis la position courante de
// l'aiguille (boîte englobante), au lieu de l'ordre de stockage -- qui
// renvoyait l'aiguille d'un bout à l'autre de la forme à chaque îlot.
// Déterministe (égalités départagées par l'indice).
std::vector<geometry::PathSet> fill_regions_in_sewing_order(const stitch::StitchSequence& sequence,
                                                            const document::VectorObject& source,
                                                            Micrometers inset) {
    std::vector<geometry::PathSet> regions;
    for (const geometry::PathSet& rawSet : source.paths) {
        // Les remplissages ne lisent que les positions de nœuds : les courbes
        // (vectorisation par Bézier, ellipses) sont aplaties d'abord.
        const geometry::PathSet set = geometry::flatten_to_polygon(rawSet, kFillFlattenTolerance);
        // Retrait de bord (compensation de contour). Si le retrait fait
        // disparaître la forme, on remplit la forme brute.
        std::vector<geometry::PathSet> filled;
        if (inset.value > 0) {
            if (auto shrunk = geometry::inset_path_set(set, inset); shrunk && !shrunk->empty()) {
                filled = std::move(*shrunk);
            }
        }
        if (filled.empty()) {
            filled.push_back(set);
        }
        for (auto& region : filled) {
            regions.push_back(std::move(region));
        }
    }
    if (regions.size() < 2) {
        return regions;
    }
    struct Box {
        double x0{0}, y0{0}, x1{0}, y1{0};
    };
    std::vector<Box> boxes;
    boxes.reserve(regions.size());
    for (const auto& region : regions) {
        Box b{1e300, 1e300, -1e300, -1e300};
        for (const auto& node : region.outer.nodes) {
            b.x0 = std::min(b.x0, static_cast<double>(node.pos.x.value));
            b.y0 = std::min(b.y0, static_cast<double>(node.pos.y.value));
            b.x1 = std::max(b.x1, static_cast<double>(node.pos.x.value));
            b.y1 = std::max(b.y1, static_cast<double>(node.pos.y.value));
        }
        boxes.push_back(b);
    }
    std::vector<geometry::PathSet> ordered;
    ordered.reserve(regions.size());
    std::vector<char> used(regions.size(), 0);
    // Aiguille au repos (début de séquence) : on part du premier îlot stocké.
    Vec2um at =
        sequence.commands.empty()
            ? Vec2um{Micrometers{static_cast<std::int32_t>((boxes[0].x0 + boxes[0].x1) / 2)},
                     Micrometers{static_cast<std::int32_t>((boxes[0].y0 + boxes[0].y1) / 2)}}
            : sequence.commands.back().pos;
    for (std::size_t n = 0; n < regions.size(); ++n) {
        std::size_t best = regions.size();
        double bestD = 0.0;
        for (std::size_t i = 0; i < regions.size(); ++i) {
            if (used[i]) {
                continue;
            }
            const double dx = std::max({boxes[i].x0 - at.x.value, 0.0, at.x.value - boxes[i].x1});
            const double dy = std::max({boxes[i].y0 - at.y.value, 0.0, at.y.value - boxes[i].y1});
            const double d = dx * dx + dy * dy;
            if (best == regions.size() || d < bestD) {
                best = i;
                bestD = d;
            }
        }
        used[best] = 1;
        // Prochain point de départ : le centre de la boîte (la fin réelle de la
        // couture dans cet îlot n'est pas connue avant génération).
        at = Vec2um{Micrometers{static_cast<std::int32_t>((boxes[best].x0 + boxes[best].x1) / 2)},
                    Micrometers{static_cast<std::int32_t>((boxes[best].y0 + boxes[best].y1) / 2)}};
        ordered.push_back(std::move(regions[best]));
    }
    return ordered;
}

// Passe de contour d'un tatami (`edge_outline`) : point droit le long du bord de la région et de
// ses trous, cousu PAR-DESSUS le remplissage pour masquer les bouts de rangées (bords
// « effilochés »). Chaque boucle démarre au plus près de l'aiguille. Plus rien ne cachera la
// liaison : elle n'est cousue que si elle tient en un point, sinon c'est un saut.
constexpr std::int32_t kEdgeOutlineStitchUm = 2'000;
constexpr std::int32_t kEdgeOutlineMinUm = 500;
constexpr std::int32_t kEdgeOutlineChordUm = 100; // au-delà, un point long coupe le virage

void emit_edge_outline(stitch::StitchSequence& sequence, const geometry::PathSet& region,
                       ObjectId source, Micrometers underlay_inset) {
    FillLinker linker(region, Micrometers{kEdgeOutlineStitchUm}, underlay_inset);
    const auto outline = [&](const geometry::Path& path) {
        if (path.nodes.size() < 3) {
            return;
        }
        RunningConfig cfg;
        cfg.target_length = Micrometers{kEdgeOutlineStitchUm};
        cfg.min_length = Micrometers{kEdgeOutlineMinUm};
        cfg.chord_tolerance = Micrometers{kEdgeOutlineChordUm};
        if (!sequence.commands.empty()) {
            cfg.start = sequence.commands.back().pos;
        }
        const std::vector<Vec2um> points = run_stitch(path, cfg).points;
        if (points.size() < 2) {
            return;
        }
        const bool near =
            !sequence.commands.empty() &&
            sequence.commands.back().type == stitch::CommandType::Stitch &&
            length_um(points.front() - sequence.commands.back().pos) <= kEdgeOutlineStitchUm;
        if (near) {
            linker.set_tail(sequence.commands.back().pos);
        }
        if (near && linker.link_to(sequence, points.front(), source)) {
            for (std::size_t i = 1; i < points.size(); ++i) {
                sequence.commands.push_back({points[i], stitch::CommandType::Stitch, source,
                                             stitch::StitchPass::TopStitch});
            }
        } else {
            emit_polyline(sequence, points, source);
        }
    };
    outline(region.outer);
    for (const geometry::Path& hole : region.holes) {
        outline(hole);
    }
}

void generate_tatami(stitch::StitchSequence& sequence, const document::VectorObject& source,
                     const document::EmbroideryObject& object,
                     const document::TatamiParams& params) {
    for (const geometry::PathSet& region :
         fill_regions_in_sewing_order(sequence, source, params.inset)) {
        // Sous-couches d'abord (§15), puis couche supérieure. Avec liaisons cachées, les
        // tracés de sous-couche et le remplissage s'enchaînent sans saut (donc sans coupe).
        const auto underlay = tatami_underlay(region, resolve_underlay(params, region));
        std::optional<FillLinker> linker;
        if (params.hidden_underpath) {
            linker.emplace(region, params.stitch_length, params.underlay_inset);
        }
        for (const auto& up : underlay) {
            emit_underlay_pass(sequence, up, object.id, linker ? &*linker : nullptr);
        }
        const auto laid = fill_tatami(region, resolve_pull_compensation(params, region));
        emit_fill(sequence, laid, object.id, linker ? &*linker : nullptr);
        // Couchage (STCH-CROS-01) : fils de couchage attachés, cousus SUR la couche posée.
        if (params.couching_spacing.value > 0) {
            auto couch = couching_pass(region, params);
            // Partir de l'extrémité la plus proche du dernier point posé. Les indicateurs
            // qualifient le segment ENTRANT : les décaler avant de retourner la passe.
            // Garder le sens imposé par une finition de bord.
            if (!params.edge_outline && !laid.empty() && couch.size() > 1 &&
                length_um(couch.back().pos - laid.back().pos) <
                    length_um(couch.front().pos - laid.back().pos)) {
                for (std::size_t i = 1; i < couch.size(); ++i) {
                    couch[i - 1].jump = couch[i].jump;
                    couch[i - 1].travel = couch[i].travel;
                }
                couch.back().jump = true;
                couch.back().travel = false;
                std::reverse(couch.begin(), couch.end());
            }
            // Une liaison activée par la sous-couche ou par une coupure interne
            // doit repartir de la vraie dernière piqûre, jamais d'une ancienne ancre.
            if (linker && !laid.empty() && !couch.empty() && linker->has_tail()) {
                linker->set_tail(laid.back().pos);
            }
            emit_fill(sequence, couch, object.id, linker ? &*linker : nullptr);
        }
        if (params.edge_outline) {
            emit_edge_outline(sequence, region, object.id, params.underlay_inset);
        }
    }
}

// Sous-couche d'une zone selon le type de remplissage. Deux surcharges plutôt qu'un lambda à
// `if constexpr` imbriqué dans le visiteur générique : MSVC 14.50 (C1001) plante en Release sur
// ce motif à l'instanciation pour `TatamiParams`.
auto boundary_underlay_for(const document::TatamiParams& params, const geometry::PathSet& region) {
    return tatami_underlay(region, resolve_underlay(params, region));
}
auto boundary_underlay_for(const document::DirectionalFillParams& params,
                           const geometry::PathSet& region) {
    return directional_underlay(region, resolve_underlay(params, region));
}

// Couche d'une zone en FONDU À LA FRONTIÈRE : sous-couches sur la zone privée de sa demi-bande
// (jamais sous le fil voisin, et pas le long de la frontière où la couche supérieure clairsemée
// ne les couvrirait plus), puis la couche masquée, prolongée dans la demi-bande de l'autre zone
// (`boundary_blend_layer`). Contour de bord éventuel sur la zone elle-même.
void generate_boundary_blend_layer(stitch::StitchSequence& sequence,
                                   const document::VectorObject& source,
                                   const document::EmbroideryObject& object,
                                   BoundaryBlendLayer layer) {
    std::visit(
        [&](const auto& params) {
            using T = std::decay_t<decltype(params)>;
            if constexpr (std::is_same_v<T, document::TatamiParams> ||
                          std::is_same_v<T, document::DirectionalFillParams>) {
                const auto regions = fill_regions_in_sewing_order(sequence, source, params.inset);
                for (const geometry::PathSet& region : layer.underlay_zones) {
                    const auto underlay = boundary_underlay_for(params, region);
                    for (const auto& up : underlay) {
                        emit_underlay_pass(sequence, up, object.id, nullptr);
                    }
                }
                emit_fill(sequence, std::move(layer.stitches), object.id, nullptr);
                for (const geometry::PathSet& region : regions) {
                    if (params.edge_outline) {
                        emit_edge_outline(sequence, region, object.id, params.underlay_inset);
                    }
                }
            }
        },
        object.params);
}

// Remplissage directionnel : même enveloppe que le tatami (retrait de bord,
// repli sur la forme brute si le retrait la fait disparaître, sous-couches
// puis couche supérieure), seul le générateur de lignes change.
void generate_directional(stitch::StitchSequence& sequence, const document::VectorObject& source,
                          const document::EmbroideryObject& object,
                          const document::DirectionalFillParams& params) {
    for (const geometry::PathSet& region :
         fill_regions_in_sewing_order(sequence, source, params.inset)) {
        const auto underlay = directional_underlay(region, resolve_underlay(params, region));
        std::optional<FillLinker> linker;
        // Les liaisons cachées seraient visibles au-dessus du tissu entre
        // les ilots d'un fil dont le masque descend à densité nulle.
        bool masked = false;
        if (params.density_gradient) {
            masked = density_mask_is_sparse(*params.density_gradient);
        }
        if (params.hidden_underpath && !masked) {
            linker.emplace(region, params.stitch_length, params.underlay_inset);
        }
        for (const auto& up : underlay) {
            emit_underlay_pass(sequence, up, object.id, linker ? &*linker : nullptr);
        }
        emit_fill(sequence, fill_directional(region, resolve_pull_compensation(params, region)),
                  object.id, linker ? &*linker : nullptr);
        if (params.edge_outline) {
            emit_edge_outline(sequence, region, object.id, params.underlay_inset);
        }
    }
}

// Remplissage concentrique (HP-STI-007) : même enveloppe que le tatami (retrait de bord, îlots
// dans l'ordre de couture, liaisons longues cachées), sans sous-couche.
void generate_contour(stitch::StitchSequence& sequence, const document::VectorObject& source,
                      const document::EmbroideryObject& object,
                      const document::ContourFillParams& params) {
    for (const geometry::PathSet& region :
         fill_regions_in_sewing_order(sequence, source, params.inset)) {
        std::optional<FillLinker> linker;
        if (params.hidden_underpath) {
            linker.emplace(region,
                           Micrometers{std::clamp(params.stitch_length.value, 1'000, 7'000)},
                           Micrometers{600});
        }
        emit_fill(sequence, fill_contour(region, resolve_pull_compensation(params, region)),
                  object.id, linker ? &*linker : nullptr);
    }
}

// Remplissages radial / spirale / croisé (HP-STI-008/009/014) : même enveloppe que le concentrique
// (retrait de bord, îlots dans l'ordre de couture, liaisons longues cachées), sans sous-couche.
template <class Params, class Fill>
void generate_simple_fill(stitch::StitchSequence& sequence, const document::VectorObject& source,
                          const document::EmbroideryObject& object, const Params& params,
                          Fill&& fill) {
    for (const geometry::PathSet& region :
         fill_regions_in_sewing_order(sequence, source, params.inset)) {
        std::optional<FillLinker> linker;
        if (params.hidden_underpath) {
            linker.emplace(region,
                           Micrometers{std::clamp(params.stitch_length.value, 1'000, 7'000)},
                           Micrometers{600});
        }
        emit_fill(sequence, fill(region, resolve_pull_compensation(params, region)), object.id,
                  linker ? &*linker : nullptr);
    }
}

// Point de croix (HP-STI-012) : pas de retrait de bord (les cellules sont choisies par leur
// centre), îlots dans l'ordre de couture, liaisons longues cachées.
void generate_cross_stitch(stitch::StitchSequence& sequence, const document::VectorObject& source,
                           const document::EmbroideryObject& object,
                           const document::CrossStitchParams& params) {
    for (const geometry::PathSet& region :
         fill_regions_in_sewing_order(sequence, source, Micrometers{0})) {
        std::optional<FillLinker> linker;
        if (params.hidden_underpath) {
            linker.emplace(region, Micrometers{3'000}, Micrometers{600});
        }
        emit_fill(sequence, fill_cross_stitch(region, params), object.id,
                  linker ? &*linker : nullptr);
    }
}

} // namespace

namespace {

// Une colonne satin auto route avec ses voisines : elle porte des barreaux
// (issue de `build_satin_columns`), par opposition à un satin manuel/legacy.
bool is_routable_satin(const document::EmbroideryObject& o) {
    if (!o.is_satin()) {
        return false;
    }
    const auto& p = std::get<document::SatinParams>(o.params);
    // Un satin de bordure (HP-STI-004) est une boucle ou un tracé indépendant : jamais
    // routé avec ses voisins (le routage supposerait un réseau de colonnes jointives).
    return p.rungs.size() >= 2 && !p.border;
}

} // namespace

namespace {

// Remplissage opaque (HP-ENG-011) : couvre entièrement sa forme, donc cache ce qui est dessous.
bool covers_opaquely(const document::EmbroideryObject& o) {
    return o.visible && (o.is_tatami() || o.is_directional());
}

// Forme de `objects[index]` privée de la partie cachée par les remplissages opaques posés après
// elle, chacun rétréci de `knockout_margin` (le recouvrement garde le fond couvert). `nullopt` :
// rien à retirer ou calcul impossible -> la forme d'origine est cousue (jamais moins que avant).
//
// Recalcul évité (chasse aux recalculs, 2026-11-18) : ce calcul est une fonction pure de la forme,
// de la marge et des tracés des formes au-dessus, et coûtait ~225 ms par régénération sur
// tentabrode (158 objets) alors que presque rien n'avait changé. Deux caches à clé EXACTE
// (copie des entrées, comparée entièrement) : les couvertures rétrécies par (forme, marge), et le
// résultat par objet, validé par la liste ordonnée (forme, version) des couvertures. Une version
// est un numéro neuf attribué chaque fois que le contenu d'une couverture change : comparer les
// versions revient à comparer les tracés sans les relire.
struct ResolvedCover {
    std::uint64_t version{0};
    std::shared_ptr<const std::vector<geometry::PathSet>> shrunk;
};

struct CoverEntry {
    std::vector<geometry::PathSet> paths;
    ResolvedCover resolved;
};

struct KnockoutEntry {
    std::vector<geometry::PathSet> source;
    std::int32_t margin{0};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> covers; // (forme, version), dans l'ordre
    std::shared_ptr<const std::vector<geometry::PathSet>> remaining; // nul : forme d'origine
};

struct KnockoutCache {
    std::mutex mutex;
    std::map<std::pair<std::uint64_t, std::int32_t>, CoverEntry> covers;
    std::unordered_map<std::uint64_t, KnockoutEntry> objects;
    std::atomic<std::uint64_t> nextVersion{1};
};

KnockoutCache& knockout_cache() {
    static KnockoutCache instance;
    return instance;
}

constexpr std::size_t kKnockoutCacheEntries = 4096;

std::shared_ptr<const std::vector<geometry::PathSet>>
shrink_cover(const document::VectorObject& vec, Micrometers margin) {
    auto out = std::make_shared<std::vector<geometry::PathSet>>();
    for (const geometry::PathSet& set : vec.paths) {
        if (margin.value <= 0) {
            out->push_back(set);
        } else if (auto shrunk = geometry::inset_path_set(set, margin)) {
            out->insert(out->end(), shrunk->begin(), shrunk->end());
        }
    }
    return out;
}

ResolvedCover resolve_cover(const document::VectorObject& vec, Micrometers margin) {
    KnockoutCache& cache = knockout_cache();
    const bool enabled = chunk_cache_enabled();
    const auto key = std::make_pair(vec.id.value, margin.value);
    if (enabled) {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        const auto it = cache.covers.find(key);
        if (it != cache.covers.end() && it->second.paths == vec.paths) {
            return it->second.resolved;
        }
    }
    ResolvedCover resolved{cache.nextVersion.fetch_add(1), shrink_cover(vec, margin)};
    if (enabled) {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        if (cache.covers.size() >= kKnockoutCacheEntries) {
            cache.covers.clear();
        }
        cache.covers.insert_or_assign(key, CoverEntry{vec.paths, resolved});
    }
    return resolved;
}

// Index des formes et couvertures déjà résolues, pour UN appel de `generate_sequence`.
class KnockoutPlanner {
public:
    explicit KnockoutPlanner(const document::Project& project) {
        byId_.reserve(project.vector_objects.size());
        for (const auto& vec : project.vector_objects) {
            byId_.emplace(vec.id.value, &vec); // première occurrence, comme la recherche linéaire
        }
    }

    [[nodiscard]] const document::VectorObject* find(ObjectId id) const {
        const auto it = byId_.find(id.value);
        return it == byId_.end() ? nullptr : it->second;
    }

    std::optional<document::VectorObject>
    knocked_out(const std::vector<document::EmbroideryObject>& objects, std::size_t index,
                const document::VectorObject& source) {
        const document::EmbroideryObject& self = objects[index];
        std::vector<ResolvedCover> list;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> tokens;
        bool any = false;
        for (std::size_t j = index + 1; j < objects.size(); ++j) {
            const document::EmbroideryObject& above = objects[j];
            if (!covers_opaquely(above) || above.source_vector == self.source_vector) {
                continue;
            }
            const document::VectorObject* vec = find(above.source_vector);
            if (vec == nullptr) {
                continue;
            }
            const auto key = std::make_pair(vec->id.value, self.knockout_margin.value);
            auto it = resolved_.find(key);
            if (it == resolved_.end()) {
                it = resolved_.emplace(key, resolve_cover(*vec, self.knockout_margin)).first;
            }
            list.push_back(it->second);
            tokens.emplace_back(key.first, it->second.version);
            any = any || !it->second.shrunk->empty();
        }
        if (!any) {
            return std::nullopt;
        }
        KnockoutCache& cache = knockout_cache();
        const bool enabled = chunk_cache_enabled();
        if (enabled) {
            const std::lock_guard<std::mutex> lock(cache.mutex);
            const auto it = cache.objects.find(self.id.value);
            if (it != cache.objects.end() && it->second.margin == self.knockout_margin.value &&
                it->second.covers == tokens && it->second.source == source.paths) {
                return rebuilt(source, it->second.remaining);
            }
        }
        std::vector<geometry::PathSet> covers;
        for (const ResolvedCover& cover : list) {
            covers.insert(covers.end(), cover.shrunk->begin(), cover.shrunk->end());
        }
        std::shared_ptr<const std::vector<geometry::PathSet>> remaining;
        if (auto diff = geometry::difference_polygons(source.paths, covers)) {
            remaining = std::make_shared<const std::vector<geometry::PathSet>>(std::move(*diff));
        }
        if (enabled) {
            const std::lock_guard<std::mutex> lock(cache.mutex);
            if (cache.objects.size() >= kKnockoutCacheEntries) {
                cache.objects.clear();
            }
            cache.objects.insert_or_assign(self.id.value,
                                           KnockoutEntry{source.paths, self.knockout_margin.value,
                                                         std::move(tokens), remaining});
        }
        return rebuilt(source, remaining);
    }

private:
    static std::optional<document::VectorObject>
    rebuilt(const document::VectorObject& source,
            const std::shared_ptr<const std::vector<geometry::PathSet>>& remaining) {
        if (!remaining) {
            return std::nullopt;
        }
        document::VectorObject copy = source;
        copy.paths = *remaining;
        return copy;
    }

    std::unordered_map<std::uint64_t, const document::VectorObject*> byId_;
    std::map<std::pair<std::uint64_t, std::int32_t>, ResolvedCover> resolved_;
};

// Forme de `objects[index]` élargie, le long des frontières communes, de `underlap` UNIQUEMENT sous
// les remplissages opaques cousus après elle (débord orienté, HiddenTravel::underlap) : la bande
// ajoutée est (forme élargie) ∩ (formes des remplissages suivants), donc toujours recouverte plus
// tard. `nullopt` : rien à ajouter ou calcul impossible -> forme d'origine (jamais moins qu'avant).
std::optional<document::VectorObject>
underlapped_source(const document::Project& project,
                   const std::vector<document::EmbroideryObject>& objects, std::size_t index,
                   const document::VectorObject& source, Micrometers underlap) {
    const document::EmbroideryObject& self = objects[index];
    std::vector<geometry::PathSet> above;
    for (std::size_t j = index + 1; j < objects.size(); ++j) {
        const document::EmbroideryObject& later = objects[j];
        if (!covers_opaquely(later) || later.source_vector == self.source_vector) {
            continue;
        }
        for (const auto& candidate : project.vector_objects) {
            if (candidate.id == later.source_vector) {
                above.insert(above.end(), candidate.paths.begin(), candidate.paths.end());
                break;
            }
        }
    }
    if (above.empty()) {
        return std::nullopt;
    }
    // Le remplissage rentre son bord de `inset` : on déborde de `underlap + inset` pour qu'après ce
    // retrait il reste `underlap` sous le voisin (sinon 0,3 mm de débord et 0,2 mm de retrait ne
    // laissent que des lamelles qui fragmentent le remplissage).
    std::int32_t inset = 0;
    if (self.is_tatami()) {
        inset = std::get<document::TatamiParams>(self.params).inset.value;
    } else if (self.is_directional()) {
        inset = std::get<document::DirectionalFillParams>(self.params).inset.value;
    }
    const std::int32_t growBy = underlap.value + std::max(0, inset);
    std::vector<geometry::PathSet> grown;
    for (const geometry::PathSet& set : source.paths) {
        if (auto g = geometry::inset_path_set(set, Micrometers{-growBy}); g) {
            grown.insert(grown.end(), g->begin(), g->end());
        } else {
            return std::nullopt;
        }
    }
    // Les formes voisines ne sont pas jointives au micron près (contours vectorisés indépendants) :
    // un débord limité à la forme exacte des voisins resterait détaché de la zone et deviendrait un
    // îlot cousu à part (coupes en plus). On élargit donc les voisins de la même distance : le
    // débord reste collé à la zone et comble le filet de tissu nu entre les deux.
    std::vector<geometry::PathSet> aboveGrown;
    for (const geometry::PathSet& set : above) {
        if (auto g = geometry::inset_path_set(set, Micrometers{-growBy}); g) {
            aboveGrown.insert(aboveGrown.end(), g->begin(), g->end());
        } else {
            return std::nullopt;
        }
    }
    auto band = geometry::intersect_polygons(grown, aboveGrown);
    if (!band || band->empty()) {
        return std::nullopt;
    }
    // Jamais sur une zone déjà cousue (le débord y serait visible).
    std::vector<geometry::PathSet> before;
    for (std::size_t j = 0; j < index; ++j) {
        const document::EmbroideryObject& earlier = objects[j];
        if (!earlier.visible || earlier.source_vector == self.source_vector) {
            continue;
        }
        for (const auto& candidate : project.vector_objects) {
            if (candidate.id == earlier.source_vector) {
                before.insert(before.end(), candidate.paths.begin(), candidate.paths.end());
                break;
            }
        }
    }
    if (!before.empty()) {
        auto trimmed = geometry::difference_polygons(*band, before);
        if (!trimmed || trimmed->empty()) {
            return std::nullopt;
        }
        band = std::move(trimmed);
    }
    std::vector<geometry::PathSet> parts = source.paths;
    parts.insert(parts.end(), band->begin(), band->end());
    auto merged = geometry::union_polygons(parts);
    if (!merged || merged->empty()) {
        return std::nullopt;
    }
    document::VectorObject copy = source;
    copy.paths = std::move(*merged);
    return copy;
}

} // namespace

Result<stitch::StitchSequence> generate_sequence(const document::Project& project) {
    return generate_sequence(project, TaskContext{});
}

Result<stitch::StitchSequence> generate_sequence(const document::Project& project,
                                                 const TaskContext& task) {
    const auto& cfg = project.finishing.hidden_travel;
    return generate_sequence(project, task,
                             project.finishing.enabled && cfg.enabled && cfg.between_objects
                                 ? cfg.underlap
                                 : Micrometers{0});
}

Result<stitch::StitchSequence> generate_sequence(const document::Project& project,
                                                 const TaskContext& task,
                                                 Micrometers hiddenUnderlap) {
    // S2a (AD-04) : un design importé est une donnée SOURCE, jamais
    // régénérée par objet -- restituée telle quelle, avant toute
    // construction depuis `embroidery_objects` (vide pour un projet
    // d'import). Remplace l'ancienne exception desktop
    // `MainWindow::sequenceImported_` (§17) : ce chemin est désormais le
    // SEUL, commun à tous les consommateurs de production via
    // `effective_sequence`.
    if (project.imported_design) {
        return project.imported_design->sequence;
    }
    stitch::StitchSequence sequence;
    // Calques (HP-OBJ-024) : le rang du calque de la forme est la clé principale de l'ordre de
    // couture, l'ordre du document départage les objets d'un même calque ; un calque masqué n'est
    // pas cousu. Le cas courant (aucun calque, ou déjà dans l'ordre et tous visibles) lit
    // `embroidery_objects` tel quel, sans copie.
    const std::vector<document::EmbroideryObject>* objectsSource = &project.embroidery_objects;
    std::vector<document::EmbroideryObject> calqueOrdered;
    if (!project.calques.empty()) {
        const std::vector<std::size_t> order = project.sewingOrder();
        bool needsCopy = false;
        for (std::size_t i = 0; i < order.size(); ++i) {
            needsCopy =
                needsCopy || order[i] != i || !project.calqueVisible(project.embroidery_objects[i]);
        }
        if (needsCopy) {
            calqueOrdered.reserve(order.size());
            for (const std::size_t index : order) {
                calqueOrdered.push_back(project.embroidery_objects[index]);
                if (!project.calqueVisible(project.embroidery_objects[index])) {
                    calqueOrdered.back().visible = false;
                }
            }
            objectsSource = &calqueOrdered;
        }
    }
    const auto& objects = *objectsSource;

    // Phase 1 -- plan : les « unités » de génération, dans l'ordre de couture. Une unité est un
    // objet seul, ou un groupe contigu de colonnes satin routées ensemble (§13).
    enum class Kind { Independent, AutoSatin, Sequential };
    struct Unit {
        std::size_t first{0};
        std::size_t count{1};
        const document::VectorObject* source{nullptr};
        Kind kind{Kind::Sequential};
    };
    std::vector<Unit> units;
    std::deque<document::VectorObject> knockedSources; // adresses stables (HP-ENG-011)
    KnockoutPlanner knockout(project);
    for (std::size_t idx = 0; idx < objects.size();) {
        const document::EmbroideryObject& object = objects[idx];
        // L'ancre d'un fondu multicolore ne porte aucun point propre (ses couches
        // physiques sont les AUTRES objets tagués vers elle par MultiBlendLink,
        // déjà présents dans `objects` et générées normalement selon leur propre type).
        if (!object.visible || object.is_multicolor_gradient()) {
            ++idx;
            continue;
        }
        // Le satin porte sa géométrie ; les autres types suivent un vecteur.
        Unit unit;
        unit.first = idx;
        if (!object.is_satin()) {
            unit.source = knockout.find(object.source_vector);
            if (unit.source == nullptr) {
                return fail(ErrorCategory::Internal,
                            "Objet vectoriel source introuvable pour « " + object.name + " »",
                            "source_vector=" + std::to_string(object.source_vector.value));
            }
        }
        if (object.knockout && covers_opaquely(object) && unit.source != nullptr) {
            if (auto knocked = knockout.knocked_out(objects, idx, *unit.source)) {
                knockedSources.push_back(std::move(*knocked));
                unit.source = &knockedSources.back();
            }
        } else if (hiddenUnderlap.value > 0 && covers_opaquely(object) && !object.knockout &&
                   unit.source != nullptr) {
            if (auto grown =
                    underlapped_source(project, objects, idx, *unit.source, hiddenUnderlap)) {
                knockedSources.push_back(std::move(*grown));
                unit.source = &knockedSources.back();
            }
        }
        if (is_routable_satin(object)) {
            std::size_t j = idx + 1;
            for (; j < objects.size(); ++j) {
                const auto& o = objects[j];
                if (!o.visible || !is_routable_satin(o) || o.rgb != object.rgb ||
                    o.source_vector != object.source_vector) {
                    break;
                }
            }
            unit.count = j - idx;
        } else if (object.is_auto_satin()) {
            unit.kind = Kind::AutoSatin;
        } else if (!object.is_satin()) {
            unit.kind = Kind::Independent;
        }
        idx += unit.count;
        units.push_back(unit);
    }

    // Phase 2 -- calcul parallèle de ce qui ne dépend pas de la position précédente. Les
    // remplissages et contours sont générés dans une séquence locale (leur seul lien avec
    // l'objet précédent est le saut d'entrée, toujours émis à une frontière d'objet) ; le
    // squelette d'un auto-satin (partie coûteuse) est calculé dans le cache partagé, que la
    // phase 3 relit sans recalcul. Chaque tâche n'écrit que dans sa propre case : le résultat ne
    // dépend ni du nombre de fils ni de leur ordonnancement.
    std::vector<std::size_t> parallelUnits;
    for (std::size_t u = 0; u < units.size(); ++u) {
        if (units[u].kind != Kind::Sequential) {
            parallelUnits.push_back(u);
        }
    }
    std::vector<stitch::StitchSequence> chunks(units.size());
    // A cache hit already owns an immutable sequence. Keep its shared pointer rather
    // than cloning thousands of commands into a temporary mutable chunk.
    std::vector<std::shared_ptr<const stitch::StitchSequence>> cachedChunks(units.size());
    std::atomic<std::size_t> unitsDone{0};
    const std::size_t unitsTotal = units.size();
    parallel_for(parallelUnits.size(), [&](std::size_t k) {
        if (task.cancelled()) {
            return; // annulation coopérative : le résultat partiel est écarté après la phase
        }
        const std::size_t u = parallelUnits[k];
        struct Progress {
            const TaskContext& task;
            std::atomic<std::size_t>& done;
            std::size_t total;
            ~Progress() { task.report(done.fetch_add(1) + 1, total); }
        } const progress{task, unitsDone, unitsTotal};
        const Unit& unit = units[u];
        const document::EmbroideryObject& object = objects[unit.first];
        if (unit.kind == Kind::AutoSatin) {
            const auto& params = std::get<document::AutoSatinParams>(object.params);
            if (chunk_cache_enabled()) {
                (void)prepare_auto_satin(*unit.source, object, params);
            }
            return;
        }
        stitch::StitchSequence& chunk = chunks[u];
        // Fondu à la frontière (docs/studio-fondu-frontiere-spec.md) : la couche dépend aussi de
        // TOUTES les zones de son groupe de fondus (formes, paramètres, liens ; §6.4), hors de la
        // clé du cache de séquences -> jamais servie ni rangée dans ce cache. Lien invalide ou
        // frontière disparue : génération habituelle ci-dessous.
        if (!object.boundary_blends.empty()) {
            if (auto layer = boundary_blend_layer(project, object)) {
                generate_boundary_blend_layer(chunk, *unit.source, object, std::move(*layer));
                return;
            }
        }
        // HP-PERF-002 : séquence inchangée depuis le dernier calcul -> servie du cache (clé
        // exacte : identifiant, paramètres, géométrie source).
        if (const auto hit = chunk_cache_find(object.id, object.params, unit.source->paths)) {
            cachedChunks[u] = hit;
            return;
        }
        std::visit(
            [&](const auto& params) {
                using T = std::decay_t<decltype(params)>;
                if constexpr (std::is_same_v<T, document::RunningStitchParams>) {
                    generate_running(chunk, *unit.source, object, params);
                } else if constexpr (std::is_same_v<T, document::TatamiParams>) {
                    const pipeline_profile::Scope profile(pipeline_profile::Stage::Tatami);
                    generate_tatami(chunk, *unit.source, object, params);
                } else if constexpr (std::is_same_v<T, document::DirectionalFillParams>) {
                    const pipeline_profile::Scope profile(pipeline_profile::Stage::Directional);
                    generate_directional(chunk, *unit.source, object, params);
                } else if constexpr (std::is_same_v<T, document::BlanketStitchParams>) {
                    // HP-STI-003 : blanket / zigzag le long de chaque contour de la source.
                    for (const geometry::PathSet& set : unit.source->paths) {
                        emit_polyline(chunk, blanket_stitch_points(set.outer, params), object.id);
                        for (const geometry::Path& hole : set.holes) {
                            emit_polyline(chunk, blanket_stitch_points(hole, params), object.id);
                        }
                    }
                } else if constexpr (std::is_same_v<T, document::AppliqueParams>) {
                    generate_applique(chunk, *unit.source, object, params);
                } else if constexpr (std::is_same_v<T, document::ContourFillParams>) {
                    generate_contour(chunk, *unit.source, object, params);
                } else if constexpr (std::is_same_v<T, document::MotifRunParams>) {
                    // HP-STI-002 : motif répété le long de chaque contour de la source.
                    for (const geometry::PathSet& set : unit.source->paths) {
                        emit_polyline(chunk, motif_run_points(set.outer, params), object.id);
                        for (const geometry::Path& hole : set.holes) {
                            emit_polyline(chunk, motif_run_points(hole, params), object.id);
                        }
                    }
                } else if constexpr (std::is_same_v<T, document::MotifFillParams>) {
                    generate_simple_fill(chunk, *unit.source, object, params, fill_motif);
                } else if constexpr (std::is_same_v<T, document::RadialFillParams>) {
                    const pipeline_profile::Scope profile(pipeline_profile::Stage::Radial);
                    generate_simple_fill(chunk, *unit.source, object, params, fill_radial);
                } else if constexpr (std::is_same_v<T, document::SpiralFillParams>) {
                    generate_simple_fill(chunk, *unit.source, object, params, fill_spiral);
                } else if constexpr (std::is_same_v<T, document::CrosshatchFillParams>) {
                    generate_simple_fill(chunk, *unit.source, object, params, fill_crosshatch);
                } else if constexpr (std::is_same_v<T, document::CrossStitchParams>) {
                    generate_cross_stitch(chunk, *unit.source, object, params);
                }
            },
            object.params);
        chunk_cache_store(object.id, object.params, unit.source->paths,
                          std::make_shared<const stitch::StitchSequence>(chunk));
    });

    if (task.cancelled()) {
        return cancelled_error();
    }

    // Phase 3 -- assemblage séquentiel, dans l'ordre de couture.
    // Le fragment est déjà immutable sur un hit : seule l'insertion dans la sortie copie
    // les commandes. Aucun buffer mutable intermédiaire à allouer pour les objets inchangés.
    const auto commandsFor = [&](std::size_t index) -> const std::vector<stitch::StitchCommand>& {
        if (cachedChunks[index]) {
            return cachedChunks[index]->commands;
        }
        return chunks[index].commands;
    };
    // HP-PERF-002 (suite) : unité satin / auto-satin routée. Le générateur ne lit de la séquence
    // précédente que sa dernière commande (position et type) : le résultat est une fonction pure
    // de (identifiants, paramètres effectifs, géométrie source, dernière commande), clés d'un
    // cache exact (chunk_cache.hpp). On n'y met que les commandes AJOUTÉES par l'unité ; un hit
    // les rejoue, un échec génère directement dans `sequence` puis mémorise la plage ajoutée.
    const auto cachedRouted = [&](std::span<const RoutedMember> members,
                                  const std::vector<geometry::PathSet>* paths,
                                  const auto& generate) {
        std::optional<RoutedTail> tail;
        if (!sequence.commands.empty()) {
            tail = RoutedTail{sequence.commands.back().pos, sequence.commands.back().type};
        }
        if (const auto hit = routed_cache_find(members, paths, tail)) {
            sequence.commands.insert(sequence.commands.end(), hit->commands.begin(),
                                     hit->commands.end());
            return;
        }
        const std::size_t before = sequence.commands.size();
        generate();
        auto added = std::make_shared<stitch::StitchSequence>();
        added->commands.assign(sequence.commands.begin() + static_cast<std::ptrdiff_t>(before),
                               sequence.commands.end());
        routed_cache_store(members, paths, tail, std::move(added));
    };
    const document::EmbroideryObject* previous = nullptr;
    for (std::size_t u = 0; u < units.size(); ++u) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        const Unit& unit = units[u];
        const document::EmbroideryObject& object = objects[unit.first];
        if (previous != nullptr && previous->rgb != object.rgb && !sequence.commands.empty()) {
            sequence.commands.push_back(
                {sequence.commands.back().pos, stitch::CommandType::ColorChange, object.id});
        }

        // Routage (§13) : un groupe **contigu** de colonnes satin auto de même
        // couleur et même source est ordonné/orienté ensemble, liaisons cachées.
        if (unit.kind == Kind::Sequential) {
            task.report(unitsDone.fetch_add(1) + 1, unitsTotal);
        }
        if (is_routable_satin(object)) {
            std::vector<const document::EmbroideryObject*> group;
            for (std::size_t j = unit.first; j < unit.first + unit.count; ++j) {
                group.push_back(&objects[j]);
            }
            if (group.size() >= 2) {
                std::vector<RoutedMember> members;
                members.reserve(group.size());
                for (const auto* member : group) {
                    members.push_back({member->id, &member->params});
                }
                cachedRouted(members, nullptr, [&] { generate_satin_group(sequence, group); });
            } else {
                document::SatinParams single = std::get<document::SatinParams>(object.params);
                // Entrée automatique (HP-ENG-010) : même règle que pour les autres colonnes.
                if (join_active(project, object) && !sequence.commands.empty() &&
                    !single.entry_point && !single.exit_point) {
                    single.entry_point = sequence.commands.back().pos;
                }
                // Clé : paramètres EFFECTIFS (entrée automatique incluse).
                const document::StitchParams effective{single};
                const RoutedMember member{object.id, &effective};
                cachedRouted(std::span<const RoutedMember>(&member, 1), nullptr,
                             [&] { generate_satin(sequence, object, single); });
            }
            previous = group.back();
            continue;
        }

        // Entrée/sortie automatiques (HP-ENG-010) : l'objet est cousu dans le sens qui
        // minimise le déplacement depuis la fin de l'objet précédent. Un point d'entrée
        // explicite de l'objet est toujours respecté.
        const bool joinHere = join_active(project, object) && !sequence.commands.empty();
        const std::optional<Vec2um> previousEnd =
            joinHere ? std::optional<Vec2um>{sequence.commands.back().pos} : std::nullopt;

        if (unit.kind == Kind::Independent) {
            const auto& chunk = commandsFor(u);
            const auto* tatami = std::get_if<document::TatamiParams>(&object.params);
            if (joinHere && !(tatami != nullptr && tatami->entry_point)) {
                std::optional<Vec2um> nextStart;
                if (u + 1 < units.size() && units[u + 1].kind == Kind::Independent) {
                    const auto& next = commandsFor(u + 1);
                    if (!next.empty()) {
                        nextStart = next.front().pos;
                    }
                }
                // orient_chunk retourne un nouvel ordre uniquement quand la jointure
                // est demandée : ne jamais modifier le fragment conservé dans le cache.
                const auto oriented = orient_chunk(chunk, previousEnd, nextStart);
                sequence.commands.insert(sequence.commands.end(), oriented.begin(), oriented.end());
            } else {
                sequence.commands.insert(sequence.commands.end(), chunk.begin(), chunk.end());
            }
            previous = &object;
            continue;
        }

        std::visit(
            [&](const auto& params) {
                using T = std::decay_t<decltype(params)>;
                if constexpr (std::is_same_v<T, document::SatinParams>) {
                    T effectiveParams = params;
                    if (previousEnd && !params.entry_point && !params.exit_point) {
                        effectiveParams.entry_point = previousEnd;
                    }
                    const document::StitchParams effective{effectiveParams};
                    const RoutedMember member{object.id, &effective};
                    cachedRouted(std::span<const RoutedMember>(&member, 1), nullptr,
                                 [&] { generate_satin(sequence, object, effectiveParams); });
                } else if constexpr (std::is_same_v<T, document::AutoSatinParams>) {
                    T effectiveParams = params;
                    if (previousEnd && !params.entry_point && !params.exit_point) {
                        effectiveParams.entry_point = previousEnd;
                    }
                    const document::StitchParams effective{effectiveParams};
                    const RoutedMember member{object.id, &effective};
                    cachedRouted(
                        std::span<const RoutedMember>(&member, 1), &unit.source->paths, [&] {
                            generate_auto_satin(sequence, *unit.source, object, effectiveParams);
                        });
                }
            },
            object.params);
        previous = &object;
    }

    if (sequence.commands.empty()) {
        return fail(ErrorCategory::UserInput, "Aucun objet de broderie visible : rien à générer");
    }
    sequence.commands.push_back(
        {sequence.commands.back().pos, stitch::CommandType::End, ObjectId{}});
    return sequence;
}

void clear_prepared_satin_cache() {
    auto& cache = prepared_satin_cache();
    const std::lock_guard lock(cache.mutex);
    cache.entries.clear();
    cache.bytes = 0;
    cache.clock = 0;
}

void clear_knockout_cache() {
    KnockoutCache& cache = knockout_cache();
    const std::lock_guard<std::mutex> lock(cache.mutex);
    cache.covers.clear();
    cache.objects.clear();
}

auto_satin::SkeletonSatinParameters auto_satin_engine(const document::AutoSatinParams& params) {
    auto_satin::SkeletonSatinParameters engine;
    engine.spacing = params.spacing;
    engine.compact_axis = params.compact_axis;
    switch (params.strategy) {
    case document::AutoSatinStrategy::Skeleton:
        engine.strategy = auto_satin::SatinStrategy::Skeleton;
        break;
    case document::AutoSatinStrategy::ParallelSweep:
        engine.strategy = auto_satin::SatinStrategy::ParallelSweep;
        break;
    case document::AutoSatinStrategy::MedialAxis:
        engine.strategy = auto_satin::SatinStrategy::MedialAxis;
        break;
    case document::AutoSatinStrategy::Guided:
        engine.strategy = auto_satin::SatinStrategy::Guided;
        break;
    case document::AutoSatinStrategy::Directional:
        engine.strategy = auto_satin::SatinStrategy::Directional;
        break;
    }
    if (params.sweep_angle) {
        engine.sweep_auto_angle = false;
        engine.sweep_angle_rad = params.sweep_angle->radians;
    }
    for (const auto& g : params.guides) {
        if (params.strategy == document::AutoSatinStrategy::Directional && g.bar_end) {
            // Satin directionnel : le barreau est une traversée imposée, pas un guide d'angle.
            engine.bars.push_back({g.anchor, *g.bar_end, g.terminal});
            continue;
        }
        if (g.bar_end) {
            // Un barreau n'est lu que par le directionnel : sur les autres méthodes il ne doit
            // pas devenir un guide d'angle (les barreaux proposés ne changent rien aux points).
            continue;
        }
        engine.guides.push_back({g.anchor, g.angle.radians, g.absolute, g.path});
    }
    return engine;
}

} // namespace openstitch::stitch_generation
