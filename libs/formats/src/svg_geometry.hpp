// SPDX-License-Identifier: Apache-2.0
// Briques SVG communes aux lecteurs de `formats` (dessin vectoriel, polices Ink/Stitch) : nombres,
// longueurs, transformations, données de chemin, propriétés de présentation. En-tête INTERNE.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "openstitch/geometry/path.hpp"

namespace openstitch::formats::svg {

// --- Géométrie de travail en double précision (espace "unités utilisateur"
// SVG, avant conversion finale en Vec2um) -------------------------------

struct V2 {
    double x{0.0};
    double y{0.0};
};

inline V2 operator+(V2 a, V2 b) {
    return {a.x + b.x, a.y + b.y};
}
inline V2 operator-(V2 a, V2 b) {
    return {a.x - b.x, a.y - b.y};
}
inline V2 operator*(V2 a, double s) {
    return {a.x * s, a.y * s};
}

// Transformation affine 2D (matrice SVG [a b c d e f], cf. spec §7.6) :
// point' = (a*x + c*y + e, b*x + d*y + f). Composition SVG : appliquer T1
// puis T2 revient à la matrice T2*T1 (pré-multiplication), exactement ce que
// `compose(outer, inner)` calcule ci-dessous.
struct Affine {
    double a{1.0}, b{0.0}, c{0.0}, d{1.0}, e{0.0}, f{0.0};

    [[nodiscard]] V2 apply_point(V2 p) const {
        return {a * p.x + c * p.y + e, b * p.x + d * p.y + f};
    }
    // Un vecteur (tangente Bézier relative) ignore la translation.
    [[nodiscard]] V2 apply_vector(V2 v) const { return {a * v.x + c * v.y, b * v.x + d * v.y}; }
};

inline Affine compose(const Affine& outer, const Affine& inner) {
    return Affine{
        outer.a * inner.a + outer.c * inner.b,
        outer.b * inner.a + outer.d * inner.b,
        outer.a * inner.c + outer.c * inner.d,
        outer.b * inner.c + outer.d * inner.d,
        outer.a * inner.e + outer.c * inner.f + outer.e,
        outer.b * inner.e + outer.d * inner.f + outer.f,
    };
}

// --- Nœud de chemin en double précision (miroir de geometry::PathNode,
// converti en Vec2um seulement à la toute fin -- évite d'accumuler l'erreur
// d'arrondi au fil de transformations imbriquées) ------------------------

struct DNode {
    V2 pos{};
    bool smooth{false};
    std::optional<V2> tan_in;  // relatif à pos, déjà transformé
    std::optional<V2> tan_out; // relatif à pos, déjà transformé
};

struct DPath {
    std::vector<DNode> nodes;
    bool closed{false};
};

// Longueur CSS/SVG avec unité optionnelle (mm/cm/in/pt/pc/px, ou sans unité
// == px) -- renvoyée en "unités utilisateur" (== px, 1/96 pouce, valeur
// normative CSS ; jamais une supposition arbitraire). `%` non résolu
// proprement (dépendrait du viewport de référence) : traité comme un
// nombre brut avec un signalement à l'appelant.
struct ParsedLength {
    double user_units{0.0};
    bool had_percent{false};
};

void skip_ws_and_commas(std::string_view s, std::size_t& i);
[[nodiscard]] std::optional<double> parse_number(std::string_view s, std::size_t& i);
[[nodiscard]] ParsedLength parse_length(std::string_view raw, double fallback = 0.0);
[[nodiscard]] Affine parse_transform(std::string_view raw);
// Données `d` complètes ; un sous-tracé par élément renvoyé. Ne lève pas : ce qui est illisible est
// ignoré et décrit dans `warnings`.
[[nodiscard]] std::vector<DPath> parse_path_data(std::string_view d,
                                                 std::vector<std::string>& warnings);
[[nodiscard]] DPath ellipse_shape(V2 center, double rx, double ry);
[[nodiscard]] DPath rect_shape(double x, double y, double w, double h);
[[nodiscard]] DPath polyline_shape(std::string_view points, bool close,
                                   std::vector<std::string>& warnings);
[[nodiscard]] DPath transform_path(const DPath& path, const Affine& t);
// Vers le modèle : µm, Y vers le haut, origine en `centerOffsetUserUnits`.
[[nodiscard]] geometry::Path to_geometry_path(const DPath& path, double scaleUserUnitsToMm,
                                              V2 centerOffsetUserUnits);

// Sous-tracés fermés d'un même élément -> régions (extérieur + trous) par imbrication, courbes
// conservées.
[[nodiscard]] std::vector<geometry::PathSet>
group_by_nesting(const std::vector<geometry::Path>& closedPaths);

using Rgb = std::array<std::uint8_t, 3>;
[[nodiscard]] std::string trim(std::string_view s);
// Propriété de présentation : la déclaration `style` l'emporte sur l'attribut (spec CSS).
[[nodiscard]] std::optional<std::string> presentation(const pugi::xml_node& node,
                                                      std::string_view name);
[[nodiscard]] std::optional<Rgb> parse_color(std::string_view raw);

} // namespace openstitch::formats::svg
