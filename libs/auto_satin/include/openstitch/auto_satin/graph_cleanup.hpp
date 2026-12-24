// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <vector>

#include "openstitch/auto_satin/skeleton_graph.hpp"
#include "openstitch/core/units.hpp"

namespace openstitch::auto_satin {

struct GraphCleanupParameters {
    Micrometers minimum_branch_length{1'500}; // 1,5 mm
    double minimum_length_to_radius_ratio{1.5};
    int maximum_iterations{6};

    // Élagage par ERREUR BORNÉE (squelette stable, bruit de contour). Une
    // branche terminale qui part d'une jonction de rayon `r_J` et finit par une
    // extrémité de rayon `r_E`, de longueur `L`, ne dépasse du disque de la
    // jonction que de `h = L + r_E - r_J` : c'est la borne (de Hausdorff) de
    // l'écart à la forme reconstruite si on la supprime, car `s + r(s)` ne décroît
    // jamais le long d'une branche (le rayon varie au plus d'autant que la
    // distance). On supprime la branche si `h <= max(max_protrusion,
    // max_protrusion_to_radius * r_J)`. Les branches qui portent un vrai détail
    // (h grand) restent quelle que soit leur longueur. 0 et 0 : désactivé
    // (comportement historique inchangé). Actif, il protège aussi de la règle de
    // longueur (qui passe en premier) une branche saillante — h au-delà de ce seuil et
    // de (√2 − 1)·r_J, borne d'un coin droit — dont la jonction relie au moins deux
    // autres branches structurelles (fût du « t » au-dessus de la barre, ergot du « n »).
    Micrometers max_protrusion{0};
    double max_protrusion_to_radius{0.0};

    // Rayon vers un coin convexe : branche terminale dont le rayon inscrit chute d'au moins cette
    // fraction de sa longueur (sinus du demi-angle du coin ; 0,707 pour un coin droit). Ce n'est
    // pas un bras : le tronc prolongé jusqu'au bord couvre le coin. L'axe médian vectoriel écarte
    // déjà ces rayons à la source ; sur le squelette raster ils font dévier le bout de l'axe vers
    // un coin. Sans effet si toutes les branches sont de tels rayons. 0 : désactivé.
    double corner_ray_slope{0.0};
};

struct RemovedBranch {
    double length_um{0.0};
    double mean_radius_um{0.0};
    std::string reason;
};

struct GraphCleanupResult {
    SkeletonGraph graph;                // graphe élagué
    std::vector<RemovedBranch> removed; // branches supprimées (diagnostic)
};

// Élague les branches terminales parasites (§11) : une arête terminale
// (reliée à une extrémité) est supprimée si elle est plus courte que
// max(minimum_branch_length, minimum_length_to_radius_ratio · rayon moyen), sauf
// branche saillante protégée par l'élagage borné (voir `max_protrusion`), puis
// l'élagage borné s'applique. Ne supprime jamais tout le graphe. Après élagage,
// les nœuds sont reclassés selon leur degré (les jonctions redevenues de degré 2
// deviennent des continuations). Déterministe. Ne supprime rien silencieusement
// (chaque suppression est diagnostiquée).
[[nodiscard]] GraphCleanupResult prune_graph(const SkeletonGraph& graph,
                                             const GraphCleanupParameters& params);

// Fusionne les chaînes de nœuds de continuité (degré 2) en arêtes uniques (centerline et rayons
// concaténés, longueurs additionnées), comme le graphe du squelette raster où une arête est une
// branche entière. L'axe médian vectoriel (Voronoï) découpe chaque branche en arêtes courtes :
// sans cette fusion, `prune_graph` jugeait chaque morceau seul et grignotait les branches par le
// bout, tour après tour (fût du « t » au-dessus de la barre, 2026-12-01). Déterministe ; un cycle
// fait seulement de continuations est recopié tel quel.
[[nodiscard]] SkeletonGraph compress_continuations(const SkeletonGraph& graph);

// Réunit deux jonctions trop proches pour être distinctes : l'arête qui les relie est plus courte
// que `max_length_to_radius` fois le plus petit des deux rayons inscrits (leurs disques se
// recouvrent presque entièrement). Une croix dont les bras sont décalés de 0,3 mm, ou une étoile
// dont les branches ne se croisent pas exactement, donne sinon une colonne d'un ou deux fils entre
// les deux nœuds. L'arête est contractée en son milieu et les branches y sont prolongées ; la plus
// courte d'abord (égalité : indice), jusqu'à stabilité. Une arête parallèle entre les deux mêmes
// nœuds (petite boucle autour d'un trou) interdit la fusion. Déterministe.
[[nodiscard]] SkeletonGraph merge_close_junctions(const SkeletonGraph& graph,
                                                  double max_length_to_radius = 0.5);

} // namespace openstitch::auto_satin
