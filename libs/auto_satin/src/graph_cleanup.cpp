// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/graph_cleanup.hpp"

#include <algorithm>
#include <numbers>
#include <numeric>

namespace openstitch::auto_satin {

namespace {

double mean_radius(const SkeletonEdge& e) {
    if (e.local_radii_um.empty()) {
        return 0.0;
    }
    double s = 0.0;
    for (const double r : e.local_radii_um) {
        s += r;
    }
    return s / static_cast<double>(e.local_radii_um.size());
}

// Degré d'un nœud = nombre d'arêtes vivantes incidentes.
std::vector<int> degrees(const SkeletonGraph& g, const std::vector<char>& alive) {
    std::vector<int> deg(g.nodes.size(), 0);
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        if (!alive[i]) {
            continue;
        }
        deg[g.edges[i].from]++;
        deg[g.edges[i].to]++;
    }
    return deg;
}

// Saillie maximale d'un coin droit ou obtus hors du disque inscrit qui touche ses deux côtés :
// le coin est à rJ / sin(45°) du centre, soit (√2 − 1)·rJ au-delà du disque. Le rameau que le
// squelette pousse vers un tel coin ne dépasse donc pas cette borne (mesuré : ≤ 0,42·rJ sur les
// lettres Vera, Vera Bold de 10 et 25 mm) ; un bout de trait (fût du t au-dessus de la barre,
// ergot du n, 0,46 à 1,5·rJ) la dépasse.
constexpr double kRightCornerProtrusionToRadius = std::numbers::sqrt2 - 1.0;

// Un tour de la règle de longueur en mode borné. Comme la règle historique, une arête
// terminale plus courte que max(minimum_branch_length, ratio · rayon moyen) est retirée, SAUF
// si elle est SAILLANTE : la jonction où elle aboutit relie au moins deux autres branches
// structurelles (arêtes vivantes qui ne sont pas des terminales courtes) et sa saillie
// `h = L + rE − rJ` dépasse le seuil d'élagage borné ET la borne d'un coin droit. Sans cette
// exception, la longueur retirait la branche avant que l'élagage borné ne la garde : le moteur
// voyait un coude là où il y a une jonction et couvrait la branche retirée par un éventail de
// cordes qui débordent (« t », « n », « b », « d » du lettrage, 2026-12-01). La fourche en Y d'un
// bout de trait (un tronc et deux rameaux courts, bruit de contour) n'a qu'une branche
// structurelle : ses rameaux restent retirés et l'axe du tronc est prolongé jusqu'au bord.
// Rend vrai si une arête a été retirée.
bool prune_short_branches(const SkeletonGraph& g, const GraphCleanupParameters& params,
                          std::vector<char>& alive, int& aliveCount, GraphCleanupResult& result) {
    const std::vector<int> deg = degrees(g, alive);
    const double minLen = static_cast<double>(params.minimum_branch_length.value);
    const auto shortTerminal = [&](std::size_t i) {
        const SkeletonEdge& e = g.edges[i];
        const double threshold =
            std::max(minLen, params.minimum_length_to_radius_ratio * mean_radius(e));
        return (deg[e.from] == 1 || deg[e.to] == 1) && e.length_um < threshold;
    };
    std::vector<int> structural(g.nodes.size(), 0);
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        if (alive[i] && !shortTerminal(i)) {
            structural[g.edges[i].from]++;
            structural[g.edges[i].to]++;
        }
    }
    const double protrusionAbs = static_cast<double>(params.max_protrusion.value);
    const auto salient = [&](const SkeletonEdge& e) {
        const bool fromEnd = deg[e.from] == 1;
        const std::uint32_t end = fromEnd ? e.from : e.to;
        const std::uint32_t base = fromEnd ? e.to : e.from;
        if (deg[base] < 3 || structural[base] < 2) {
            return false;
        }
        const double rJ = g.nodes[base].local_radius_um;
        const double h = e.length_um + g.nodes[end].local_radius_um - rJ;
        return h > std::max({protrusionAbs, params.max_protrusion_to_radius * rJ,
                             kRightCornerProtrusionToRadius * rJ});
    };
    bool changed = false;
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
        if (!alive[i] || !shortTerminal(i) || aliveCount <= 1) {
            continue;
        }
        const SkeletonEdge& e = g.edges[i];
        if (salient(e)) {
            continue; // vrai bout de trait : l'élagage borné le garde, la longueur aussi
        }
        alive[i] = 0;
        --aliveCount;
        changed = true;
        result.removed.push_back({e.length_um, mean_radius(e),
                                  "branche terminale courte (longueur " +
                                      std::to_string(static_cast<int>(e.length_um / 100) / 10.0) +
                                      " mm < seuil)"});
    }
    return changed;
}

} // namespace

GraphCleanupResult prune_graph(const SkeletonGraph& graph, const GraphCleanupParameters& params) {
    GraphCleanupResult result;
    std::vector<char> alive(graph.edges.size(), 1);
    const double minLen = static_cast<double>(params.minimum_branch_length.value);
    const double protrusionAbs = static_cast<double>(params.max_protrusion.value);
    const bool bounded = protrusionAbs > 0.0 || params.max_protrusion_to_radius > 0.0;

    int aliveCount = static_cast<int>(graph.edges.size());
    for (int iter = 0; bounded && iter < params.maximum_iterations && aliveCount > 1; ++iter) {
        if (!prune_short_branches(graph, params, alive, aliveCount, result)) {
            break;
        }
    }
    // Règle historique, arête par arête (élagage borné désactivé : comportement inchangé).
    for (int iter = 0; !bounded && iter < params.maximum_iterations && aliveCount > 1; ++iter) {
        const std::vector<int> deg = degrees(graph, alive);
        bool changed = false;
        for (std::size_t i = 0; i < graph.edges.size(); ++i) {
            if (!alive[i]) {
                continue;
            }
            const SkeletonEdge& e = graph.edges[i];
            const bool terminal = deg[e.from] == 1 || deg[e.to] == 1;
            if (!terminal) {
                continue;
            }
            const double r = mean_radius(e);
            const double threshold = std::max(minLen, params.minimum_length_to_radius_ratio * r);
            if (e.length_um < threshold && aliveCount > 1) {
                alive[i] = 0;
                --aliveCount;
                changed = true;
                result.removed.push_back(
                    {e.length_um, r,
                     "branche terminale courte (longueur " +
                         std::to_string(static_cast<int>(e.length_um / 100) / 10.0) +
                         " mm < seuil)"});
            }
        }
        if (!changed) {
            break;
        }
    }

    // Élagage par erreur bornée (voir GraphCleanupParameters::max_protrusion).
    if (bounded) {
        for (int iter = 0; iter < params.maximum_iterations && aliveCount > 1; ++iter) {
            const std::vector<int> deg = degrees(graph, alive);
            struct Candidate {
                double h;
                std::size_t edge;
                double junctionRadius;
                double radiusEnd;
            };
            std::vector<Candidate> candidates;
            for (std::size_t i = 0; i < graph.edges.size(); ++i) {
                if (!alive[i]) {
                    continue;
                }
                const SkeletonEdge& e = graph.edges[i];
                // Terminale : une extrémité de degré 1, l'autre une vraie jonction.
                std::uint32_t end;
                std::uint32_t junction;
                if (deg[e.from] == 1 && deg[e.to] >= 3) {
                    end = e.from;
                    junction = e.to;
                } else if (deg[e.to] == 1 && deg[e.from] >= 3) {
                    end = e.to;
                    junction = e.from;
                } else {
                    continue;
                }
                const double rJ = graph.nodes[junction].local_radius_um;
                const double rE = graph.nodes[end].local_radius_um;
                const double h = e.length_um + rE - rJ;
                const double threshold =
                    std::max(protrusionAbs, params.max_protrusion_to_radius * rJ);
                if (h <= threshold) {
                    candidates.push_back({h, i, rJ, rE});
                }
            }
            if (candidates.empty()) {
                break;
            }
            // total-order-ok: cle (h, indice d arete) totale
            std::sort(candidates.begin(), candidates.end(),
                      [](const Candidate& a, const Candidate& b) {
                          return a.h != b.h ? a.h < b.h : a.edge < b.edge;
                      });
            bool changed = false;
            for (const Candidate& c : candidates) {
                if (aliveCount <= 1) {
                    break;
                }
                // Un nœud ne perd jamais plus de branches qu'il n'en garde : on ne
                // retire pas tous les rameaux d'une jonction de degré 3 d'un coup
                // si cela ne laisse qu'un tronçon (le degré est recalculé au tour suivant).
                alive[c.edge] = 0;
                --aliveCount;
                changed = true;
                result.removed.push_back(
                    {graph.edges[c.edge].length_um, c.radiusEnd,
                     "branche terminale non significative (saillie " +
                         std::to_string(static_cast<int>(std::max(0.0, c.h) / 100) / 10.0) +
                         " mm sous le seuil)"});
            }
            if (!changed) {
                break;
            }
        }
    }

    // Reconstruit le graphe avec les arêtes survivantes et les nœuds référencés,
    // reclassés par degré. Ordre stable (par identifiant d'origine).
    const std::vector<int> finalDeg = degrees(graph, alive);
    std::vector<std::uint32_t> remap(graph.nodes.size(), 0xFFFFFFFF);
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        if (!alive[i]) {
            continue;
        }
        for (const std::uint32_t nid : {graph.edges[i].from, graph.edges[i].to}) {
            if (remap[nid] == 0xFFFFFFFF) {
                remap[nid] = static_cast<std::uint32_t>(result.graph.nodes.size());
                SkeletonNode n = graph.nodes[nid];
                n.id = remap[nid];
                const int d = finalDeg[nid];
                n.type = d == 1   ? SkeletonNodeType::Endpoint
                         : d >= 3 ? SkeletonNodeType::Junction
                         : d == 2 ? SkeletonNodeType::Continuation
                                  : SkeletonNodeType::Isolated;
                result.graph.nodes.push_back(n);
            }
        }
    }
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        if (!alive[i]) {
            continue;
        }
        SkeletonEdge e = graph.edges[i];
        e.id = static_cast<std::uint32_t>(result.graph.edges.size());
        e.from = remap[e.from];
        e.to = remap[e.to];
        result.graph.edges.push_back(std::move(e));
    }

    // Un nœud du graphe d'origine sans AUCUNE arête vivante incidente (isolé dès
    // le départ, ou devenu orphelin après élagage d'une arête terminale courte)
    // n'est référencé par aucune paire (from, to) ci-dessus et disparaîtrait donc
    // du graphe résultat sans jamais apparaître dans `remap` ni dans `removed` —
    // violation du contrat documenté (« ne supprime rien silencieusement »).
    // Défaut trouvé par revue. Diagnostiqué ici explicitement.
    for (std::size_t nid = 0; nid < graph.nodes.size(); ++nid) {
        if (remap[nid] != 0xFFFFFFFF) {
            continue;
        }
        result.removed.push_back({0.0, graph.nodes[nid].local_radius_um,
                                  "noeud sans arete vivante (isole ou orphelin apres elagage)"});
    }
    return result;
}

SkeletonGraph compress_continuations(const SkeletonGraph& graph) {
    const std::vector<char> all(graph.edges.size(), 1);
    const std::vector<int> deg = degrees(graph, all);
    std::vector<std::vector<std::size_t>> incident(graph.nodes.size());
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        incident[graph.edges[i].from].push_back(i);
        incident[graph.edges[i].to].push_back(i);
    }
    // Nœuds gardés : tout sauf les continuations (degré 2). Un cycle fait seulement de
    // continuations n'a aucun nœud gardé : ses arêtes sont recopiées telles quelles.
    std::vector<std::uint32_t> remap(graph.nodes.size(), 0xFFFFFFFF);
    SkeletonGraph out;
    const auto keep = [&](std::uint32_t n) {
        if (remap[n] == 0xFFFFFFFF) {
            remap[n] = static_cast<std::uint32_t>(out.nodes.size());
            SkeletonNode node = graph.nodes[n];
            node.id = remap[n];
            out.nodes.push_back(node);
        }
        return remap[n];
    };
    std::vector<char> used(graph.edges.size(), 0);
    for (std::uint32_t n = 0; n < graph.nodes.size(); ++n) {
        if (deg[n] == 2) {
            continue;
        }
        for (const std::size_t first : incident[n]) {
            if (used[first]) {
                continue;
            }
            SkeletonEdge merged;
            std::uint32_t cur = n;
            std::size_t edge = first;
            for (std::size_t steps = 0; steps < graph.edges.size(); ++steps) {
                const SkeletonEdge& e = graph.edges[edge];
                used[edge] = 1;
                const bool forward = e.from == cur;
                std::vector<Vec2um> pts = e.centerline;
                std::vector<double> radii = e.local_radii_um;
                if (!forward) {
                    std::reverse(pts.begin(), pts.end());
                    std::reverse(radii.begin(), radii.end());
                }
                // Le point partagé avec l'arête précédente n'est gardé qu'une fois.
                const std::size_t skip = merged.centerline.empty() ? 0 : 1;
                merged.centerline.insert(merged.centerline.end(),
                                         pts.begin() + std::min(skip, pts.size()), pts.end());
                merged.local_radii_um.insert(merged.local_radii_um.end(),
                                             radii.begin() + std::min(skip, radii.size()),
                                             radii.end());
                merged.length_um += e.length_um;
                const std::uint32_t next = forward ? e.to : e.from;
                if (deg[next] != 2 || next == n) {
                    merged.from = keep(n);
                    merged.to = keep(next);
                    break;
                }
                const auto& inc = incident[next];
                edge = inc[0] == edge ? inc[1] : inc[0];
                cur = next;
            }
            merged.id = static_cast<std::uint32_t>(out.edges.size());
            out.edges.push_back(std::move(merged));
        }
    }
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        if (used[i]) {
            continue;
        }
        SkeletonEdge e = graph.edges[i];
        e.from = keep(e.from);
        e.to = keep(e.to);
        e.id = static_cast<std::uint32_t>(out.edges.size());
        out.edges.push_back(std::move(e));
    }
    return out;
}

} // namespace openstitch::auto_satin
