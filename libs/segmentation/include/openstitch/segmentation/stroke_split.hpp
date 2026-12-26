// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::segmentation {

// Plan de couleurs (UX-NOVICE-02) : sépare, dans une couleur, ce qui est DESSINÉ AU TRAIT
// (contours, lettres, moustaches, quadrillage) de ce qui est une surface. Tout est en pixels de
// l'image.
struct StrokeSplitOptions {
    double max_width_px{40.0};     // un trait n'est jamais plus large
    double wide_width_px{20.0};    // au-delà, un trait doit être très allongé...
    double wide_min_elongation{8}; // ... sinon c'est une feuille ou un pétale : une surface
    double min_elongation{2.5};    // aire / largeur² : un disque vaut ~0,8, un carré 1
    double min_length_px{10.0};    // plus court : un point, pas un trait
    double min_hole_width_px{0.0}; // un trou plus fin dans la couleur est bouché (0 = jamais)
};

struct StrokeSplit {
    std::vector<char> strokes; // 1 = pixel de trait ; vide si aucun
    std::size_t stroke_pixels{0};
    std::size_t colour_pixels{0};
};

// Traits de la couleur `rgb` (toutes ses régions réunies : un trait que la quantification a coupé
// en deux régions voisines reste un seul trait). Une partie large de la même couleur (corps d'un
// chat noir) reste une surface, coins compris ; seuls les traits qui en sortent sont pris.
// Déterministe.
[[nodiscard]] StrokeSplit split_strokes(const Segmentation& seg, std::array<std::uint8_t, 3> rgb,
                                        const StrokeSplitOptions& options);

// Retire les pixels du masque et les rend à la région la plus PROCHE, fond compris : deux surfaces
// séparées par un trait se rejoignent au milieu du trait, une surface au bord du motif s'arrête au
// milieu de son contour. Recompte les pixels ; une région vidée disparaît.
void fill_under_strokes(Segmentation& seg, const std::vector<char>& strokes);

// Liseré d'adoucissement (anticrénelage, flou) : région large d'au plus `max_width_px` dont la
// teinte est le mélange de ses deux voisines. Cousue, elle donnerait des miettes le long de chaque
// bord : ses pixels sont rendus aux voisines. Renvoie le nombre de régions retirées. Déterministe.
std::size_t dissolve_edge_blends(Segmentation& seg, double max_width_px);

// Réunit les régions voisines de même couleur (4-connexité), en une passe. La région au plus petit
// identifiant absorbe les autres. Renvoie le nombre de régions absorbées. Déterministe.
std::size_t merge_same_colour_neighbours(Segmentation& seg);

} // namespace openstitch::segmentation
