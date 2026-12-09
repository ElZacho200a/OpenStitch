// SPDX-License-Identifier: Apache-2.0
// En-tête interne à libs/auto_satin : échantillonnage d'un axe en traversées
// satin (specs/plans/satin-squelette-traversees.md, §6).
//
// Pour chaque échantillon P(s) de l'axe : orientation g(s), droite orientée
// P + t·u(g), corde = intervalle intérieur contenant P. Le pas entre
// échantillons est piloté par l'espacement au bord le plus écarté de la corde
// (et non par l'axe), de sorte qu'aucun trou n'apparaît du côté extérieur d'un
// virage ; le côté intérieur, plus dense, relève des points courts.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "axis.hpp"
#include "chord.hpp"
#include "orientation.hpp"

namespace openstitch::auto_satin::detail {

struct SamplerParams {
    // ρ : espacement cible au bord le plus écarté.
    double spacing_um{400.0};
    // Pas minimal sur l'axe.
    double h_min_um{10.0};
    // Pas maximal = ratio × ρ.
    double h_max_ratio{3.0};
    // Sous cette longueur, la corde n'est pas émise.
    double min_chord_um{300.0};
    // |sin(g − α)| minimal (≈ 10°) : jamais de corde ∥ à l'axe.
    double min_sin{0.17};
    // Écart toléré d'un échantillon au bord (raster ≠ polygone).
    double tolerance_um{60.0};
    // Plafond absolu du prolongement de chaque bout (le plafond effectif est
    // 3 r + 1 mm, r = rayon inscrit au bout).
    double max_extension_um{40000};
    // Espacement local minimal côté convergent, en rapport de celui de l'axe.
    double converge_keep{0.1};
    // Corde > garde × rayon inscrit : écrêtée et comptée en diagnostic.
    double radius_guard{2.5};
    // Vitesse maximale de rotation des traversées le long de l'axe (°/mm), appliquée par le
    // solveur commun d'orientation (orientation_solver.hpp, SATIN-ORIENT-01) sur une grille de
    // 0,1 mm, guides compris (ancres exactes). 0 : pas de régularisation (comportement antérieur).
    double max_rate_deg_per_mm{0.0};
    // Borne plus stricte là où la colonne est large : κ / r (rad/mm, r = rayon inscrit en mm).
    // Au-delà, deux traversées voisines se croisent avant le bord. 0 : désactivée.
    double converge_rate_factor{0.0};
    // La borne suit la courbure de l'axe là où son rayon de courbure dépasse ce multiple de la
    // demi-largeur locale (la perpendiculaire y reste valide). 0 : borne absolue partout.
    double follow_curve_radius_ratio{1.5};
};

// Une traversée calculée. `a` est du côté droit de l'axe (−n), `b` du côté gauche.
struct AxisSample {
    double s{0.0};     // abscisse sur l'axe (peut sortir de [0, L] aux bouts prolongés)
    P2 p{};            // point de l'axe
    double alpha{0.0}; // tangente
    double g{0.0};     // orientation de la corde (modulo π)
    P2 a{};
    P2 b{};
    double length{0.0};
};

struct SamplerDiagnostics {
    int outside_samples{0};   // échantillon hors région, abandonné
    int too_short{0};         // corde < min_chord_um, non émise
    int clamped_angle{0};     // g ramené pour respecter min_sin
    int radius_guard_hits{0}; // corde anormalement longue pour le rayon inscrit
    // Régularisation de l'orientation (si max_rate_deg_per_mm > 0) : stations de la grille
    // déplacées, plus grand écart à l'orientation souhaitée, guides incompatibles avec la borne
    // (borne relevée entre eux au minimum nécessaire, jamais violée en silence).
    int orientation_adjusted{0};
    double orientation_max_deviation_deg{0.0};
    int orientation_conflicts{0};
    double orientation_conflict_rate_deg_per_mm{0.0};
};

struct SamplerResult {
    std::vector<AxisSample> samples;
    SamplerDiagnostics diagnostics;
    double s_begin{0.0}; // abscisse du premier échantillon (≤ 0 : bout prolongé)
    double s_end{0.0};   // abscisse du dernier (≥ L)
};

// Écrêtage optionnel d'une corde (par ex. à la cellule de sa branche) : reçoit
// l'abscisse, le point d'axe, la direction unitaire et la corde brute, renvoie la
// corde retenue ou nullopt pour abandonner l'échantillon.
using ChordClip =
    std::function<std::optional<ChordInterval>(double s, P2 p, P2 u, const ChordInterval& raw)>;

// Contexte d'un appel : quels bouts de l'axe sont libres (prolongés jusqu'au bord)
// et, éventuellement, l'écrêtage des cordes.
struct SamplerContext {
    bool extend_start{true};
    bool extend_end{true};
    ChordClip clip{};
};

// Échantillonne l'axe. Déterministe. `polys` est la région (extérieur + trous).
[[nodiscard]] SamplerResult sample_axis(const Axis& axis, const std::vector<Poly>& polys,
                                        const OrientationKeys& keys, const SamplerParams& params,
                                        const SamplerContext& context = {});

} // namespace openstitch::auto_satin::detail
