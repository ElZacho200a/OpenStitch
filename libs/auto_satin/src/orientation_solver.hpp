// SPDX-License-Identifier: Apache-2.0
// En-tête interne à libs/auto_satin : solveur commun de régularisation de l'orientation des
// fils d'un satin (chantier SATIN-ORIENT-01, lot L2).
//
// Entrée : des stations triées par abscisse physique s (µm, pas quelconque), l'orientation
// souhaitée de la traversée à chaque station (radians, modulo π : une droite n'a pas de sens)
// et des ancres facultatives (guides) imposées exactement ou à une tolérance près.
//
// Sortie : une orientation x(s) dont la vitesse de rotation est bornée,
// |x(i) − x(i−1)| ≤ ω(i)·(s(i) − s(i−1)), et qui respecte les ancres. La solution retenue est
// le milieu des deux enveloppes de Lipschitz de la cible (la plus grande fonction ω-lipschitzienne
// sous la cible et la plus petite au-dessus, McShane-Whitney) : c'est une solution d'écart
// maximal minimal à la cible. Conséquences voulues :
//  - une cible déjà assez lente (droite, arc large) est rendue telle quelle ;
//  - un bruit plus rapide que la borne est ramené à sa valeur moyenne (plateau stable) ;
//  - un changement brusque est réparti symétriquement AVANT et APRÈS le point de rupture
//    (transition anticipée), et le résultat ne dépend pas du sens de parcours ;
//  - 179° puis 1° est un écart de 2°, jamais de 178° (déroulement modulo π).
// Les ancres sont appliquées ensuite par écrêtage dans leur enveloppe de Lipschitz, ce qui
// conserve la borne. Deux ancres incompatibles avec la borne (trop d'écart pour la distance qui
// les sépare) ne sont jamais violées en silence : la borne est relevée sur ce seul intervalle, au
// minimum nécessaire, et le conflit est rendu dans `OrientationSolution::conflicts`.
//
// Coût O(n) (quatre balayages linéaires, trois périodes déroulées pour un axe fermé), sans
// allocation hors des vecteurs de sortie et de travail, déterministe (arithmétique séquentielle).
// Consommateurs : échantillonneur d'axe (squelette, axe médian) ; prévu pour le satin directionnel
// (SATIN-DIR-01 L2) et le rail directeur (SATIN-RAIL-01) : une station par barreau ou par
// traversée candidate, les barreaux imposés devenant des ancres.
#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace openstitch::auto_satin::detail {

// Ancre d'orientation : la station `index` doit valoir `angle` (radians, modulo π) à
// ± `tolerance` près (0 : exacte).
struct OrientationAnchor {
    std::size_t index{0};
    double angle{0.0};
    double tolerance{0.0};
};

struct OrientationSolverParams {
    // Borne ω de la vitesse de rotation, en radians par µm (15°/mm ≈ 2,618e-4).
    double max_rate_rad_per_um{0.0};
    // Borne propre à chaque pas, facultative (même taille que les stations) : `step_rate[i]`
    // s'applique au pas (i−1 → i) et, pour un axe fermé, `step_rate[0]` au pas de couture
    // (dernière station → première). Sert à durcir la borne là où la colonne est large.
    // Vide : `max_rate_rad_per_um` partout.
    std::vector<double> step_rate_rad_per_um;
    // Axe fermé : la station n−1 est suivie de la station 0 décalée de `period_um`.
    bool periodic{false};
    double period_um{0.0};
};

// Deux ancres consécutives (indices dans le tableau d'ancres fourni) qu'aucune orientation ne
// relie à la vitesse demandée : `required_rate` est la vitesse minimale appliquée entre elles
// (rad/µm ; infinie si elles sont à la même abscisse).
struct OrientationConflict {
    std::size_t first_anchor{0};
    std::size_t second_anchor{0};
    double required_rate_rad_per_um{0.0};
};

struct OrientationSolution {
    // Orientation déroulée (radians), congrue modulo π à la cible là où elle n'a pas été
    // corrigée. Même taille que les stations.
    std::vector<double> angle;
    std::vector<OrientationConflict> conflicts;
    std::size_t adjusted{0};         // stations déplacées de plus de 0,05°
    double max_deviation_rad{0.0};   // plus grand écart à la cible
    double max_rate_rad_per_um{0.0}; // vitesse maximale réellement obtenue
    // Axe fermé dont la rotation moyenne (enroulement / période) dépasse la borne : la borne
    // est relevée uniformément au minimum nécessaire et ce drapeau est levé.
    bool winding_exceeds_rate{false};
    double winding_rad{0.0}; // axe fermé : rotation totale sur une période (multiple de π)
};

// Résout. `s_um` doit être croissant au sens large ; `target_rad` a la même taille. Les
// ancres hors bornes sont ignorées. Entrées de tailles différentes : solution vide.
[[nodiscard]] OrientationSolution solve_orientation(std::span<const double> s_um,
                                                    std::span<const double> target_rad,
                                                    std::span<const OrientationAnchor> anchors,
                                                    const OrientationSolverParams& params);

// Champ d'orientation continu reconstruit par interpolation linéaire des stations (une
// interpolation linéaire d'une suite ω-lipschitzienne l'est encore). Hors des stations d'un
// axe ouvert : valeur de la station extrême. Axe fermé : s pris modulo la période.
class OrientationField {
public:
    OrientationField() = default;
    OrientationField(std::vector<double> s_um, std::vector<double> angle, bool periodic,
                     double period_um, double winding_rad);

    [[nodiscard]] bool empty() const { return s_.empty(); }
    [[nodiscard]] double at(double s_um) const;

private:
    std::vector<double> s_;
    std::vector<double> angle_;
    bool periodic_{false};
    double period_{0.0};
    double winding_{0.0};
};

} // namespace openstitch::auto_satin::detail
