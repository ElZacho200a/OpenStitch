// SPDX-License-Identifier: Apache-2.0
// Façade de l'auto-satin : aiguillage vers la méthode demandée, traitements communs (bouts de
// colonne, couverture à la demande) et mémoire bornée des résultats.
#include <bit>
#include <cstdint>
#include <iterator>
#include <list>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "column_ends.hpp"
#include "coverage.hpp"
#include "openstitch/auto_satin/directional_satin.hpp"
#include "openstitch/auto_satin/guided_satin.hpp"
#include "openstitch/auto_satin/medial_axis_satin.hpp"
#include "openstitch/auto_satin/parallel_sweep.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "skeleton_columns.hpp"

namespace openstitch::auto_satin {

namespace {

// Clé EXACTE d'une génération : tous les nœuds (positions, types, tangentes) de
// l'extérieur et des trous, et tous les paramètres. Comparée intégralement : aucune
// collision de hachage possible, donc un résultat en cache est identique octet pour octet
// à un recalcul.
using CacheKey = std::vector<std::int64_t>;

void push_path(CacheKey& key, const geometry::Path& path) {
    key.push_back(path.closed ? 1 : 0);
    key.push_back(static_cast<std::int64_t>(path.nodes.size()));
    for (const auto& n : path.nodes) {
        key.push_back(n.pos.x.value);
        key.push_back(n.pos.y.value);
        key.push_back(static_cast<std::int64_t>(n.type));
        for (const auto& t : {n.tan_in, n.tan_out}) {
            key.push_back(t ? 1 : 0);
            key.push_back(t ? t->x.value : 0);
            key.push_back(t ? t->y.value : 0);
        }
    }
}

CacheKey make_key(const geometry::PathSet& region, const SkeletonSatinParameters& p) {
    CacheKey key;
    push_path(key, region.outer);
    key.push_back(static_cast<std::int64_t>(region.holes.size()));
    for (const auto& h : region.holes) {
        push_path(key, h);
    }
    const auto bits = [](double v) { return std::bit_cast<std::int64_t>(v); };
    const auto& a = p.analysis;
    key.insert(key.end(),
               {a.raster.pixel_size.value, a.raster.max_dimension, a.raster.margin_px,
                a.raster.keep_diagonal_tips ? 1 : 0, a.cleanup.minimum_branch_length.value,
                bits(a.cleanup.minimum_length_to_radius_ratio), a.cleanup.maximum_iterations,
                a.cleanup.max_protrusion.value, bits(a.cleanup.max_protrusion_to_radius),
                bits(a.cleanup.corner_ray_slope), a.thresholds.min_satin_width.value,
                a.thresholds.max_satin_width.value, bits(a.thresholds.min_elongation),
                p.compact_axis ? 1 : 0, p.spacing.value, p.min_thread_length.value,
                p.cell_overlap.value, bits(p.bend_threshold_deg),
                bits(p.directional_max_rate_deg_per_mm)});
    key.push_back(static_cast<std::int64_t>(p.strategy));
    key.push_back(p.sweep_auto_angle ? 1 : 0);
    key.push_back(bits(p.sweep_angle_rad));
    key.push_back(static_cast<std::int64_t>(p.guides.size()));
    for (const auto& g : p.guides) {
        key.insert(key.end(),
                   {g.anchor.x.value, g.anchor.y.value, bits(g.angle_rad), g.absolute ? 1 : 0});
        key.push_back(static_cast<std::int64_t>(g.path.size()));
        for (const auto& pt : g.path) {
            key.insert(key.end(), {pt.x.value, pt.y.value});
        }
    }
    key.push_back(static_cast<std::int64_t>(p.bars.size()));
    for (const auto& bar : p.bars) {
        key.insert(key.end(), {bar.a.x.value, bar.a.y.value, bar.b.x.value, bar.b.y.value,
                               bar.terminal ? 1 : 0});
    }
    return key;
}

// Empreinte 64 bits (FNV-1a) de la clé : sert SEULEMENT à trouver les candidats ; l'égalité est
// toujours confirmée sur la clé entière (aucune collision possible sur le résultat).
std::uint64_t key_hash(const CacheKey& key) {
    std::uint64_t h = 1469598103934665603ULL;
    for (const std::int64_t v : key) {
        h ^= static_cast<std::uint64_t>(v);
        h *= 1099511628211ULL;
    }
    return h;
}

// Taille approximative (octets) d'un résultat mémorisé : sert au budget du cache.
std::size_t result_bytes(const SkeletonSatinResult& r) {
    std::size_t bytes = sizeof(SkeletonSatinResult);
    for (const auto& c : r.columns) {
        bytes += sizeof(c) + c.crossings.capacity() * sizeof(SkeletonSatinCrossing);
    }
    for (const auto& a : r.axes) {
        bytes += sizeof(a) + a.capacity() * sizeof(Vec2um);
    }
    for (const auto& m : r.diagnostics.messages) {
        bytes += sizeof(m) + m.capacity();
    }
    return bytes;
}

// Mémoire bornée (LRU) partagée par la génération de points, l'aperçu, le résumé de
// l'inspecteur et la couche de guides : une modification qui ne change pas la forme ou ses
// paramètres ne relance plus le squelette (~7 ms par objet en Release, jusqu'à 100-300 ms sur
// une forme complexe).
//
// Borne en OCTETS, pas en nombre d'entrées : avec 128 entrées, un projet de plus de 128 auto-satin
// parcourait ses objets dans l'ordre et chaque objet évincait celui qu'on relirait 128 pas plus
// tard (balayage séquentiel d'un LRU trop petit : 0 succès, 1,9 s à chaque modification sur un
// projet de 275 auto-satin). Les entrées sont retrouvées par empreinte, pas par balayage.
struct ResultCache {
    struct Entry {
        CacheKey key;
        std::uint64_t hash{0};
        std::size_t bytes{0};
        SkeletonSatinResult value; // couverture mesurée ou non selon `value.diagnostics`
    };
    using List = std::list<Entry>;
    std::mutex mutex;
    List entries; // le plus récent en tête
    std::unordered_multimap<std::uint64_t, List::iterator> index;
    std::size_t total_bytes{0};
    std::size_t hits{0};
    std::size_t misses{0};
    static constexpr std::size_t kCapacityBytes = 192U * 1024U * 1024U;
    // Une entrée seule plus grosse que la moitié du budget n'est pas mémorisée.
    static constexpr std::size_t kMaxEntryBytes = kCapacityBytes / 2U;

    void erase_back() {
        auto last = std::prev(entries.end());
        auto range = index.equal_range(last->hash);
        for (auto it = range.first; it != range.second; ++it) {
            if (it->second == last) {
                index.erase(it);
                break;
            }
        }
        total_bytes -= last->bytes;
        entries.pop_back();
    }
};

ResultCache& result_cache() {
    static ResultCache cache;
    return cache;
}

} // namespace

SkeletonResultCacheStats skeleton_result_cache_stats() {
    auto& cache = result_cache();
    const std::lock_guard<std::mutex> lock(cache.mutex);
    return {cache.entries.size(), cache.total_bytes, cache.hits, cache.misses};
}

namespace {

Result<SkeletonSatinResult> generate_columns(const geometry::PathSet& region,
                                             const SkeletonSatinParameters& params) {
    switch (params.strategy) {
    case SatinStrategy::ParallelSweep:
        return generate_parallel_sweep(region, params);
    case SatinStrategy::MedialAxis:
        return generate_medial_axis_satin(region, params);
    case SatinStrategy::Guided:
        return generate_guided_satin(region, params);
    case SatinStrategy::Directional:
        return generate_directional_satin(region, params);
    case SatinStrategy::Skeleton:
        break;
    }
    return generate_skeleton_columns(region, params);
}

} // namespace

Result<SkeletonSatinResult> generate_satin(const geometry::PathSet& region,
                                           const SkeletonSatinParameters& params) {
    CacheKey key = make_key(region, params);
    auto& cache = result_cache();
    {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        const std::uint64_t hash = key_hash(key);
        const auto range = cache.index.equal_range(hash);
        for (auto found = range.first; found != range.second; ++found) {
            const auto it = found->second;
            if (it->key != key) {
                continue;
            }
            ++cache.hits;
            cache.entries.splice(cache.entries.begin(), cache.entries, it);
            auto& entry = cache.entries.front().value;
            // La couverture est un diagnostic ajouté À LA DEMANDE : une entrée sans
            // couverture est complétée (puis conservée), une entrée avec couverture est
            // rendue sans elle à qui n'en veut pas (même résultat qu'un calcul à neuf).
            if (params.measure_coverage && !entry.diagnostics.coverage_measured) {
                detail::measure_coverage(geometry::flatten_to_polygon(region, Micrometers{50}),
                                         entry);
            }
            SkeletonSatinResult out = entry;
            if (!params.measure_coverage) {
                out.diagnostics.coverage_measured = false;
                out.diagnostics.coverage_ratio = 0.0;
                out.diagnostics.overlap_ratio = 0.0;
                out.diagnostics.uncovered_area_mm2 = 0.0;
                out.diagnostics.overlap_peak = 0;
                out.diagnostics.uncovered_min = Vec2um{};
                out.diagnostics.uncovered_max = Vec2um{};
            }
            return out;
        }
    }
    {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        ++cache.misses;
    }
    auto computed = generate_columns(region, params);
    if (computed) {
        const auto flat = geometry::flatten_to_polygon(region, Micrometers{50});
        detail::close_column_ends(flat, params, *computed);
        if (params.measure_coverage) {
            detail::measure_coverage(flat, *computed);
        }
    }
    if (computed) {
        const std::size_t bytes = result_bytes(*computed) + key.capacity() * sizeof(std::int64_t);
        if (bytes <= ResultCache::kMaxEntryBytes) {
            const std::uint64_t hash = key_hash(key);
            const std::lock_guard<std::mutex> lock(cache.mutex);
            cache.entries.push_front({std::move(key), hash, bytes, *computed});
            cache.index.emplace(hash, cache.entries.begin());
            cache.total_bytes += bytes;
            while (cache.total_bytes > ResultCache::kCapacityBytes && cache.entries.size() > 1) {
                cache.erase_back();
            }
        }
    }
    return computed;
}

Result<SkeletonSatinResult> generate_skeleton_satin(const geometry::PathSet& region,
                                                    const SkeletonSatinParameters& params) {
    return generate_satin(SatinStrategy::Skeleton, region, params);
}

} // namespace openstitch::auto_satin
