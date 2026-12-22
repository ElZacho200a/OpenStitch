// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cmath>

#include "openstitch/stitch_render/segments.hpp"

namespace openstitch::stitch_render {

// Fils serrés (satin dense) : le fil suivant recouvre une bonne part du fil courant. Ombrer
// chaque fil comme un cylindre entier ne laisse alors voir qu'un seul de ses flancs, éclairé ou
// noir selon le SENS DE COUTURE : deux moitiés de feuille du même vert sortaient l'une claire,
// l'autre presque noire. En réalité les fils se tassent côte à côte : on ramène donc le profil
// complet du fil sur sa seule bande visible. La silhouette du fil ne change jamais (aucun effet
// sur la couverture montrée), seul l'éclairage en travers est resserré.
struct ThreadPacking {
    float visible{1.0F}; // part visible de la largeur, dans ]0, 1] ; 1 = fil isolé
    int hidden_side{0};  // côté recouvert : +1 = +perpendiculaire (-dy, dx), -1 = l'autre

    bool operator==(const ThreadPacking&) const = default;
};

// Tassement de `cur` sous `next`, le fil cousu juste après (même couleur, presque parallèle, à
// moins d'une largeur). Fil isolé dans tous les autres cas.
[[nodiscard]] inline ThreadPacking
thread_packing(const ThreadSegment& cur, const ThreadSegment& next, double thread_width_mm) {
    constexpr float kParallel = 0.87F;   // moins de 30 degrés entre les deux fils
    constexpr float kIsolated = 0.9F;    // au-delà, le recouvrement ne se voit pas
    constexpr float kMinVisible = 0.08F; // sous ce seuil, les fils sont superposés
    const auto width = static_cast<float>(thread_width_mm);
    const float ux = cur.bx - cur.ax, uy = cur.by - cur.ay;
    const float vx = next.bx - next.ax, vy = next.by - next.ay;
    const float lu = std::hypot(ux, uy), lv = std::hypot(vx, vy);
    if (cur.rgb != next.rgb || width <= 0.0F || lu < width || lv < width ||
        std::abs(ux * vx + uy * vy) < kParallel * lu * lv) {
        return {};
    }
    const float mx = (next.ax + next.bx - cur.ax - cur.bx) * 0.5F;
    const float my = (next.ay + next.by - cur.ay - cur.by) * 0.5F;
    const float across = (my * ux - mx * uy) / lu;
    const float along = (mx * ux + my * uy) / lu;
    const float visible = std::abs(across) / width;
    if (visible >= kIsolated || visible < kMinVisible || std::abs(along) > 0.5F * lu) {
        return {};
    }
    return {visible, across > 0.0F ? 1 : -1};
}

// Abscisse d'éclairage, dans [-1, 1], de l'abscisse géométrique `u` en travers du fil.
// `soft_edge` : largeur (en demi-largeurs) du bord translucide de la silhouette, où l'on voit
// surtout le fil du dessous ; la bande visible commence après.
[[nodiscard]] inline float packed_profile(float u, const ThreadPacking& packing,
                                          float soft_edge = 0.0F) {
    if (packing.hidden_side == 0) {
        return u;
    }
    const auto side = static_cast<float>(packing.hidden_side);
    // Distance au bord libre, en bandes visibles ; au-delà d'une bande le fil est caché, sauf
    // au bout ouvert d'un zigzag : le profil y revient vers le sommet, sans arête noire.
    const float t = std::max(0.0F, u * side + 1.0F - soft_edge) / (2.0F * packing.visible);
    const float v = t <= 1.0F ? 2.0F * t - 1.0F : std::max(0.0F, 2.0F - t);
    return v * side;
}

} // namespace openstitch::stitch_render
