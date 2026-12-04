// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/autodigitize/autodigitize.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/vectorization/vectorize.hpp"

using namespace openstitch;
using namespace openstitch::autodigitize;

namespace {

void set_px(image::Image& img, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    std::uint8_t* px =
        img.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) +
                           static_cast<std::size_t>(x)) *
                              4;
    px[0] = r;
    px[1] = g;
    px[2] = b;
    px[3] = 255;
}

image::Image blank(int w, int h) {
    image::Image img;
    img.width = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
    return img;
}

AutoOptions opts() {
    AutoOptions o;
    o.mm_per_px = Millimeters{1.0}; // 1 px = 1 mm (formes de test en mm)
    o.min_fill_area_mm2 = 20.0;
    o.satin_max_width = Micrometers{6'000};
    return o;
}

// Même convention que libs/auto_satin/src/shapes.cpp : coordonnées en µm.
geometry::PathNode node(double x, double y) {
    return geometry::PathNode{Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x))},
                                     Micrometers{static_cast<std::int32_t>(std::lround(y))}},
                              geometry::NodeType::Corner, std::nullopt, std::nullopt};
}

geometry::Path rect_path_um(double x0, double y0, double x1, double y1) {
    geometry::Path p;
    p.closed = true;
    p.nodes = {node(x0, y0), node(x1, y0), node(x1, y1), node(x0, y1)};
    return p;
}

document::VectorObject make_vector(ObjectId id, geometry::Path outer,
                                   std::array<std::uint8_t, 3> rgb = {220, 30, 30}) {
    document::VectorObject v;
    v.id = id;
    v.name = "Import test " + std::to_string(id.value);
    v.rgb = rgb;
    v.paths.push_back(geometry::PathSet{std::move(outer), {}});
    return v;
}

} // namespace

TEST_CASE("grande zone pleine -> tatami editable") {
    // Carré plein 30x30 mm rouge.
    image::Image img = blank(30, 30);
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 30; ++x) {
            set_px(img, x, y, 220, 30, 30);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto result = auto_digitize(*seg, ids, opts());
    REQUIRE(result.has_value());
    REQUIRE(result->vectors.size() == 1);
    REQUIRE(result->embroideries.size() == 1);
    CHECK(result->embroideries[0].is_tatami());
    // Editable : la geometrie vectorielle est presente.
    CHECK_FALSE(result->vectors[0].paths.empty());
    // Lien objet -> vecteur coherent.
    CHECK(result->embroideries[0].source_vector == result->vectors[0].id);
}

TEST_CASE("bande fine -> tatami par defaut") {
    // En auto-broderie, meme une bande fine reste un remplissage tatami. Le
    // satin est reserve aux actions manuelles.
    image::Image img = blank(44, 8);
    for (int y = 2; y < 5; ++y) {
        for (int x = 2; x < 42; ++x) {
            set_px(img, x, y, 30, 30, 220);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto result = auto_digitize(*seg, ids, opts());
    REQUIRE(result.has_value());
    REQUIRE(result->embroideries.size() == 1);
    for (const auto& e : result->embroideries) {
        CHECK_FALSE(e.is_satin());
    }
    CHECK(result->embroideries.front().is_tatami());
}

TEST_CASE("bande fine -> tatami par defaut (satin_bands desactive)") {
    image::Image img = blank(44, 8);
    for (int y = 2; y < 5; ++y) {
        for (int x = 2; x < 42; ++x) {
            set_px(img, x, y, 30, 30, 220);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());
    REQUIRE(result->embroideries.size() == 1);
    CHECK(result->embroideries.front().is_tatami());
}

TEST_CASE("reseau en T -> tatami sans decomposition satin automatique") {
    // Region branchee (reseau en T) : l'auto-broderie ne subdivise plus en
    // colonnes satin ; elle cree un remplissage tatami unique et editable.
    image::Image img = blank(64, 64);
    for (int y = 8; y < 58; ++y) {
        for (int x = 29; x < 35; ++x)
            set_px(img, x, y, 25, 180, 110);
    }
    for (int y = 8; y < 14; ++y) {
        for (int x = 8; x < 56; ++x)
            set_px(img, x, y, 25, 180, 110);
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    o.satin_max_width = Micrometers{8'000};
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());
    REQUIRE_FALSE(result->vectors.empty());
    const auto& sourceVec = result->vectors.front();
    CHECK(sourceVec.paths.size() == 1);
    REQUIRE(result->embroideries.size() == 1);
    for (const auto& e : result->embroideries) {
        CHECK_FALSE(e.is_satin());
    }
    CHECK(result->embroideries.front().is_tatami());
    CHECK(result->embroideries.front().source_vector == sourceVec.id);
}

TEST_CASE("anneau fin -> tatami et trou preserve") {
    image::Image img = blank(64, 64);
    constexpr int center = 32;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const int dx = x - center;
            const int dy = y - center;
            const int radiusSquared = dx * dx + dy * dy;
            if (radiusSquared <= 24 * 24 && radiusSquared >= 18 * 18) {
                set_px(img, x, y, 230, 205, 90);
            }
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    o.satin_max_width = Micrometers{12'000};
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());
    REQUIRE_FALSE(result->vectors.empty());
    REQUIRE(result->vectors.front().paths.size() == 1);
    INFO("trous: " << result->vectors.front().paths.front().holes.size());
    REQUIRE(result->vectors.front().paths.front().holes.size() == 1);
    REQUIRE(result->embroideries.size() == 1);
    for (const auto& e : result->embroideries) {
        CHECK_FALSE(e.is_satin());
    }
    CHECK(result->embroideries.front().is_tatami());
}

TEST_CASE("petite region -> contour (point triple)") {
    // Petit carre 3x3 mm : aire 9 < 20 mm² -> contour.
    image::Image img = blank(9, 9);
    for (int y = 3; y < 6; ++y) {
        for (int x = 3; x < 6; ++x) {
            set_px(img, x, y, 30, 200, 30);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto result = auto_digitize(*seg, ids, opts());
    REQUIRE(result.has_value());
    bool anyRunning = false;
    for (const auto& e : result->embroideries) {
        if (std::holds_alternative<document::RunningStitchParams>(e.params)) {
            anyRunning = true;
        }
    }
    CHECK(anyRunning);
}

TEST_CASE("zone de detail : petite region cousue en tatami au lieu d'un contour") {
    // Carre 3x3 mm (9 mm²) sous le seuil de remplissage (20 mm²) : contour sans masque, tatami
    // quand il est peint en detail (seuil de detail 4 mm²) ; un masque d'aplat ne change rien.
    image::Image img = blank(9, 9);
    for (int y = 3; y < 6; ++y) {
        for (int x = 3; x < 6; ++x) {
            set_px(img, x, y, 30, 200, 30);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());

    const auto countKinds = [&](const segmentation::DetailMask* mask) {
        AutoOptions o = opts();
        o.detail_mask = mask;
        o.detail_min_fill_area_mm2 = 4.0;
        IdGenerator<ObjectId> ids;
        const auto result = auto_digitize(*seg, ids, o);
        REQUIRE(result.has_value());
        std::pair<int, int> kinds{0, 0}; // (tatami, contour)
        for (const auto& e : result->embroideries) {
            kinds.first += std::holds_alternative<document::TatamiParams>(e.params) ? 1 : 0;
            kinds.second += std::holds_alternative<document::RunningStitchParams>(e.params) ? 1 : 0;
        }
        return kinds;
    };

    segmentation::DetailMask flat;
    flat.width = 9;
    flat.height = 9;
    flat.weights.assign(81, 0);
    segmentation::DetailMask detail = flat;
    detail.weights.assign(81, 255);

    CHECK(countKinds(nullptr) == std::pair<int, int>{0, 1});
    CHECK(countKinds(&flat) == std::pair<int, int>{0, 1});
    CHECK(countKinds(&detail) == std::pair<int, int>{1, 0});
}

// Défaut trouvé sur un projet réel (logo circulaire sans canal alpha) : le
// fond se fragmentait en plusieurs régions blanches DISJOINTES (les zones
// hors d'un motif rond inscrit dans une image carrée). skip_largest_region
// n'excluait à l'origine que le plus gros MORCEAU -- les autres fragments
// du même fond se faisaient numériser comme de vrais objets (87,9 % des
// pixels du projet réel, répartis sur 3 régions blanches, contre 40,9 %
// pour la plus grosse seule). Corrigé : exclut toute région de la même
// couleur exacte, pas seulement le plus gros morceau.
TEST_CASE(
    "fond fragmente en plusieurs regions disjointes -> toutes exclues par skip_largest_region") {
    // Croix rouge FINE (2 px) sur fond blanc, image 40x40 : les 4 coins
    // blancs (~19x19 px chacun) sont mutuellement disjoints (la croix les
    // sépare entièrement) et individuellement PLUS GRANDS que la croix
    // elle-même (~156 px) -- essentiel pour que le plus gros morceau soit
    // bien un fragment du fond, pas la croix.
    image::Image img = blank(40, 40);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 40; ++x) {
            set_px(img, x, y, 255, 255, 255);
        }
    }
    for (int y = 19; y < 21; ++y) {
        for (int x = 0; x < 40; ++x) {
            set_px(img, x, y, 220, 30, 30); // barre horizontale
        }
    }
    for (int x = 19; x < 21; ++x) {
        for (int y = 0; y < 40; ++y) {
            set_px(img, x, y, 220, 30, 30); // barre verticale
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());

    // Vérifie l'hypothèse du test : plusieurs régions blanches disjointes,
    // pas une seule (sinon l'ancien comportement suffisait déjà).
    constexpr std::array<std::uint8_t, 3> kWhite{255, 255, 255};
    std::size_t whiteRegions = 0;
    for (const auto& slot : seg->region_slots) {
        if (slot && slot->rgb == kWhite) {
            ++whiteRegions;
        }
    }
    REQUIRE(whiteRegions > 1);

    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    o.skip_largest_region = true;
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());

    // Aucun objet blanc ne doit survivre, quel que soit le fragment d'origine.
    for (const auto& v : result->vectors) {
        CHECK(v.rgb != kWhite);
    }
    // La croix rouge, elle, reste un vrai objet numérisé.
    CHECK_FALSE(result->vectors.empty());
}

// Audit IA-DATA-01 (formes synthétiques passées dans `project digitize`) : un motif qui remplit
// presque toute l'image est la plus grande région ; l'ancien choix ignorait alors le MOTIF... ou,
// en mode automatique, rien du tout, et le liseré blanc était brodé en tatami autour du motif.
TEST_CASE("logo recadre serre -> le cadre blanc est ignore, le motif est brode") {
    image::Image img = blank(40, 30);
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 40; ++x) {
            const bool motif = x >= 3 && x < 37 && y >= 3 && y < 27; // 816 px contre 384
            set_px(img, x, y, motif ? 30 : 255, motif ? 100 : 255, motif ? 200 : 255);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());

    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    o.skip_largest_region = true;
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());
    REQUIRE(result->vectors.size() == 1);
    CHECK(result->vectors.front().rgb[2] > 150); // le motif bleu (couleur quantifiée)
    CHECK(result->vectors.front().rgb[0] < 100);
}

TEST_CASE("identifiants uniques, objets editables, deterministe") {
    image::Image img = blank(30, 30);
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 30; ++x) {
            set_px(img, x, y, x < 15 ? 220 : 30, 30, x < 15 ? 30 : 220);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());

    IdGenerator<ObjectId> ids1;
    const auto a = auto_digitize(*seg, ids1, opts());
    IdGenerator<ObjectId> ids2;
    const auto b = auto_digitize(*seg, ids2, opts());
    REQUIRE((a.has_value() && b.has_value()));
    CHECK(a->vectors.size() == b->vectors.size());
    CHECK(a->embroideries.size() == b->embroideries.size());

    // Tous les ids d'objets sont distincts.
    std::vector<std::uint64_t> allIds;
    for (const auto& v : a->vectors)
        allIds.push_back(v.id.value);
    for (const auto& e : a->embroideries)
        allIds.push_back(e.id.value);
    const auto uniqueEnd = std::unique(allIds.begin(), allIds.end());
    CHECK(uniqueEnd == allIds.end()); // deja tous distincts (pas de doublon adjacent)
}

TEST_CASE("segmentation vide -> erreur propre") {
    segmentation::Segmentation seg;
    IdGenerator<ObjectId> ids;
    CHECK_FALSE(auto_digitize(seg, ids, opts()).has_value());
}

// Point dans polygone (pair-impair), coordonnées en mm.
bool point_in_poly_mm(const std::vector<std::pair<double, double>>& poly, double px, double py) {
    bool inside = false;
    const std::size_t n = poly.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const auto& [ax, ay] = poly[i];
        const auto& [bx, by] = poly[j];
        if (((ay > py) != (by > py)) && (px < (bx - ax) * (py - ay) / (by - ay) + ax)) {
            inside = !inside;
        }
    }
    return inside;
}

TEST_CASE("ancienne forme piege satin -> tatami sans avertissement auto-satin") {
    // Ancien cas de squelette satin incomplet : l'auto-broderie ne passant plus
    // par le satin, la forme doit simplement devenir un tatami.
    const std::vector<std::pair<double, double>> letterT = {
        {-101.859, 238.244}, {-89.160, 243.006},  {-87.043, 244.329},  {-87.572, 244.858},
        {-92.599, 245.123},  {-93.128, 245.652},  {-99.478, 261.526},  {-102.652, 270.786},
        {-100.801, 271.579}, {-96.832, 271.844},  {-94.715, 270.786},  {-91.541, 268.140},
        {-89.953, 267.875},  {-89.953, 269.463},  {-90.482, 270.521},  {-90.482, 271.315},
        {-92.863, 276.342},  {-94.186, 276.342},  {-94.980, 275.812},  {-98.419, 274.754},
        {-114.293, 268.405}, {-121.966, 264.965}, {-121.437, 262.584}, {-120.114, 259.938},
        {-120.114, 259.409}, {-118.262, 257.028}, {-117.733, 257.028}, {-116.939, 258.351},
        {-116.939, 261.261}, {-116.145, 263.907}, {-112.971, 266.553}, {-110.854, 267.346},
        {-110.325, 266.817}, {-101.859, 245.652}, {-100.536, 241.683}, {-103.711, 239.037},
        {-104.240, 237.979},
    };
    double minX = letterT[0].first, maxX = letterT[0].first;
    double minY = letterT[0].second, maxY = letterT[0].second;
    for (const auto& [x, y] : letterT) {
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    constexpr double kMmPerPx = 0.5;
    constexpr int kMargin = 4;
    const int w = static_cast<int>((maxX - minX) / kMmPerPx) + kMargin * 2;
    const int h = static_cast<int>((maxY - minY) / kMmPerPx) + kMargin * 2;
    image::Image img = blank(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            set_px(img, x, y, 255, 255, 255); // fond blanc
        }
    }
    for (int py = 0; py < h; ++py) {
        // Modèle Y vers le haut, image Y vers le bas : ligne 0 = maxY.
        const double my = maxY - (py - kMargin) * kMmPerPx;
        for (int px = 0; px < w; ++px) {
            const double mx = minX + (px - kMargin) * kMmPerPx;
            if (point_in_poly_mm(letterT, mx, my)) {
                set_px(img, px, py, 220, 30, 30);
            }
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    AutoOptions o = opts();
    o.mm_per_px = Millimeters{kMmPerPx};
    o.skip_largest_region = true; // exclut le fond blanc
    const auto result = auto_digitize(*seg, ids, o);
    REQUIRE(result.has_value());
    CHECK(result->warnings.empty());
    REQUIRE(result->embroideries.size() == 1);
    for (const auto& e : result->embroideries) {
        CHECK_FALSE(e.is_satin());
    }
    CHECK(result->embroideries.front().is_tatami());
}

// `auto_digitize_vectors` : même classification AutoChoice qu'`auto_digitize`,
// mais à partir d'objets vectoriels DÉJÀ existants -- le cas d'un import SVG
// direct (formats::svg_import), qui construit des VectorObject sans jamais
// passer par image/segmentation/vectorisation (§ demande utilisateur
// "éviter la segmentation"). Réutilise le corpus de formes déjà couvert
// ci-dessus pour la voie segmentation, en µm directs plutôt qu'en pixels.
TEST_CASE("auto_digitize_vectors : grande zone pleine -> tatami editable, sans nouveau vecteur") {
    IdGenerator<ObjectId> ids;
    document::VectorObject v = make_vector(ids.next(), rect_path_um(0, 0, 30'000, 30'000));
    const ObjectId vecId = v.id;
    const auto result = auto_digitize_vectors({v}, ids, opts());
    REQUIRE(result.has_value());
    // L'objet vectoriel d'entrée existe déjà chez l'appelant (§ openSvg) --
    // aucun nouveau vecteur ne doit être créé pour lui.
    CHECK(result->vectors.empty());
    REQUIRE(result->embroideries.size() == 1);
    CHECK(result->embroideries[0].is_tatami());
    CHECK(result->embroideries[0].source_vector == vecId);
}

TEST_CASE("auto_digitize_vectors : bande fine -> tatami, meme regle que la segmentation") {
    IdGenerator<ObjectId> ids;
    // Bande 40x3 mm, meme proportions que le test segmentation equivalent.
    document::VectorObject v = make_vector(ids.next(), rect_path_um(0, 0, 40'000, 3'000));
    const auto result = auto_digitize_vectors({v}, ids, opts());
    REQUIRE(result.has_value());
    REQUIRE(result->embroideries.size() == 1);
    for (const auto& e : result->embroideries) {
        CHECK_FALSE(e.is_satin());
    }
    CHECK(result->embroideries.front().is_tatami());
}

TEST_CASE("auto_digitize_vectors : petit objet -> contour, comme la voie segmentation") {
    IdGenerator<ObjectId> ids;
    // Carre 3x3 mm : aire 9 < 20 mm^2 (opts().min_fill_area_mm2) -> contour.
    document::VectorObject v = make_vector(ids.next(), rect_path_um(0, 0, 3'000, 3'000));
    const auto result = auto_digitize_vectors({v}, ids, opts());
    REQUIRE(result.has_value());
    REQUIRE(result->embroideries.size() == 1);
    CHECK(std::holds_alternative<document::RunningStitchParams>(result->embroideries[0].params));
}

TEST_CASE(
    "auto_digitize_vectors : plusieurs objets -> chacun classe independamment, ids distincts") {
    IdGenerator<ObjectId> ids;
    document::VectorObject big = make_vector(ids.next(), rect_path_um(0, 0, 30'000, 30'000));
    document::VectorObject strip = make_vector(ids.next(), rect_path_um(0, 0, 40'000, 3'000));
    document::VectorObject tiny = make_vector(ids.next(), rect_path_um(0, 0, 3'000, 3'000));
    const auto result = auto_digitize_vectors({big, strip, tiny}, ids, opts());
    REQUIRE(result.has_value());
    std::set<ObjectId> sources;
    for (const auto& e : result->embroideries) {
        sources.insert(e.source_vector);
    }
    // Un objet source par forme d'entree.
    CHECK(sources.count(big.id) == 1);
    CHECK(sources.count(strip.id) == 1);
    CHECK(sources.count(tiny.id) == 1);

    std::vector<std::uint64_t> allIds;
    for (const auto& v : result->vectors)
        allIds.push_back(v.id.value);
    for (const auto& e : result->embroideries)
        allIds.push_back(e.id.value);
    std::sort(allIds.begin(), allIds.end());
    CHECK(std::adjacent_find(allIds.begin(), allIds.end()) == allIds.end()); // tous distincts
}

TEST_CASE("auto_digitize_vectors : aucun objet vectoriel -> erreur propre") {
    IdGenerator<ObjectId> ids;
    CHECK_FALSE(auto_digitize_vectors({}, ids, opts()).has_value());
}

TEST_CASE("auto_digitize_vectors : objet sans geometrie exploitable -> ignore sans crash, erreur "
          "globale si seul") {
    IdGenerator<ObjectId> ids;
    document::VectorObject empty;
    empty.id = ids.next();
    empty.name = "vide";
    // paths volontairement vide : simule un objet vectoriel degenere.
    CHECK_FALSE(auto_digitize_vectors({empty}, ids, opts()).has_value());
}

// --- Lot B (audit marine plein cadre) : orientation et sous-couche ----------
// Avant : tous les tatami de l'auto-numérisation étaient à 0°, sans
// sous-couche (`TatamiParams{}`), quelle que soit la forme.

namespace {

// Image opaque w x h (1 px = 1 mm avec opts()) : une liste de rectangles
// colorés [x0,x1)x[y0,y1) peints dans l'ordre sur un fond transparent.
struct Rect {
    int x0, y0, x1, y1;
    std::array<std::uint8_t, 3> rgb;
};
image::Image paint(int w, int h, const std::vector<Rect>& rects) {
    image::Image img = blank(w, h);
    for (const auto& r : rects) {
        for (int y = r.y0; y < r.y1; ++y) {
            for (int x = r.x0; x < r.x1; ++x) {
                set_px(img, x, y, r.rgb[0], r.rgb[1], r.rgb[2]);
            }
        }
    }
    return img;
}

AutoOptions tatami_only_opts() {
    AutoOptions o = opts();
    o.min_fill_area_mm2 = 4.0;
    return o;
}

double deg(const document::TatamiParams& p) {
    return p.angle.radians * 180.0 / std::numbers::pi;
}

// Écart angulaire entre deux orientations de rangées (modulo 180°), en degrés.
double row_gap_deg(double a, double b) {
    const double d = std::fmod(std::abs(a - b), 180.0);
    return std::min(d, 180.0 - d);
}

std::vector<document::TatamiParams> tatamis_by_color(const AutoResult& r,
                                                     std::array<std::uint8_t, 3> rgb) {
    std::vector<document::TatamiParams> out;
    // La segmentation rend le centre k-means (reconverti Lab -> RGB), pas la
    // couleur exacte peinte : comparaison à tolérance.
    const auto close = [&](const std::array<std::uint8_t, 3>& c) {
        int d = 0;
        for (int i = 0; i < 3; ++i) {
            d += std::abs(int{c[static_cast<std::size_t>(i)]} -
                          int{rgb[static_cast<std::size_t>(i)]});
        }
        return d <= 24;
    };
    for (const auto& e : r.embroideries) {
        if (close(e.rgb) && e.is_tatami()) {
            out.push_back(std::get<document::TatamiParams>(e.params));
        }
    }
    return out;
}

constexpr std::array<std::uint8_t, 3> kRed{220, 30, 30};
constexpr std::array<std::uint8_t, 3> kBlue{30, 30, 220};

} // namespace

TEST_CASE("Lot B : angle du tatami selon l'axe principal de la region") {
    SECTION("bande horizontale -> rangees a 0 degre") {
        const auto seg = segmentation::segment(paint(70, 20, {{5, 4, 65, 16, kRed}}),
                                               {.max_colors = 2, .min_region_px = 1});
        REQUIRE(seg.has_value());
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize(*seg, ids, tatami_only_opts());
        REQUIRE(r.has_value());
        const auto t = tatamis_by_color(*r, kRed);
        REQUIRE(t.size() == 1);
        CHECK(row_gap_deg(deg(t[0]), 0.0) < 2.0);
    }
    SECTION("bande verticale -> rangees a 90 degres") {
        const auto seg = segmentation::segment(paint(20, 70, {{4, 5, 16, 65, kRed}}),
                                               {.max_colors = 2, .min_region_px = 1});
        REQUIRE(seg.has_value());
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize(*seg, ids, tatami_only_opts());
        REQUIRE(r.has_value());
        const auto t = tatamis_by_color(*r, kRed);
        REQUIRE(t.size() == 1);
        CHECK(row_gap_deg(deg(t[0]), 90.0) < 2.0);
    }
    SECTION("carre quasi isotrope -> 45 degres") {
        const auto seg = segmentation::segment(paint(40, 40, {{5, 5, 35, 35, kRed}}),
                                               {.max_colors = 2, .min_region_px = 1});
        REQUIRE(seg.has_value());
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize(*seg, ids, tatami_only_opts());
        REQUIRE(r.has_value());
        const auto t = tatamis_by_color(*r, kRed);
        REQUIRE(t.size() == 1);
        CHECK(row_gap_deg(deg(t[0]), 45.0) < 0.5);
    }
}

TEST_CASE("Lot B : deux tatami voisins jamais a moins de 20 degres, la plus petite cede") {
    // Deux bandes horizontales empilées (même axe naturel 0°) : la grande
    // (rouge, 60x20) garde son angle, la petite (bleue, 60x12) est décalée.
    const auto seg =
        segmentation::segment(paint(70, 40, {{5, 4, 65, 24, kRed}, {5, 24, 65, 36, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, tatami_only_opts());
    REQUIRE(r.has_value());
    const auto red = tatamis_by_color(*r, kRed);
    const auto blue = tatamis_by_color(*r, kBlue);
    REQUIRE((red.size() == 1 && blue.size() == 1));
    CHECK(row_gap_deg(deg(red[0]), 0.0) < 2.0);
    CHECK(row_gap_deg(deg(red[0]), deg(blue[0])) >= 20.0 - 1e-6);

    // Les régions non voisines ne se contraignent pas : deux bandes séparées
    // par du vide gardent toutes deux leur axe naturel.
    const auto seg2 =
        segmentation::segment(paint(70, 50, {{5, 4, 65, 24, kRed}, {5, 30, 65, 42, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg2.has_value());
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg2, ids2, tatami_only_opts());
    REQUIRE(r2.has_value());
    CHECK(row_gap_deg(deg(tatamis_by_color(*r2, kBlue).at(0)), 0.0) < 2.0);
}

TEST_CASE("Lot B : sous-couche selon l'aire (aucune, contour, contour + rangees)") {
    // Trois carrés isolés : 4x4 = 16 mm², 7x7 = 49 mm², 20x20 = 400 mm².
    const std::array<std::uint8_t, 3> kGreen{30, 200, 30};
    const auto seg = segmentation::segment(
        paint(60, 30, {{2, 2, 6, 6, kRed}, {10, 2, 17, 9, kBlue}, {30, 2, 50, 22, kGreen}}),
        {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, tatami_only_opts());
    REQUIRE(r.has_value());
    const auto small = tatamis_by_color(*r, kRed);
    const auto medium = tatamis_by_color(*r, kBlue);
    const auto large = tatamis_by_color(*r, kGreen);
    REQUIRE((small.size() == 1 && medium.size() == 1 && large.size() == 1));
    CHECK_FALSE(small[0].underlay_edge);
    CHECK_FALSE(small[0].underlay_parallel);
    CHECK(medium[0].underlay_edge);
    CHECK_FALSE(medium[0].underlay_parallel);
    CHECK(large[0].underlay_edge);
    CHECK(large[0].underlay_parallel);

    // Réglages désactivables : comportement historique (TatamiParams{}).
    AutoOptions off = tatami_only_opts();
    off.auto_fill_angle = false;
    off.auto_fill_underlay = false;
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg, ids2, off);
    REQUIRE(r2.has_value());
    const auto big2 = tatamis_by_color(*r2, kGreen);
    REQUIRE(big2.size() == 1);
    CHECK(big2[0].angle.radians == 0.0);
    CHECK_FALSE(big2[0].underlay_edge);
}

TEST_CASE("Lot B : auto_digitize_vectors oriente aussi ses tatami (sans voisinage)") {
    IdGenerator<ObjectId> ids;
    std::vector<document::VectorObject> vecs{
        make_vector(ids.next(), rect_path_um(0, 0, 12'000, 60'000))};
    AutoOptions o = tatami_only_opts();
    const auto r = auto_digitize_vectors(vecs, ids, o);
    REQUIRE(r.has_value());
    REQUIRE(r->embroideries.size() == 1);
    REQUIRE(r->embroideries[0].is_tatami());
    const auto& p = std::get<document::TatamiParams>(r->embroideries[0].params);
    CHECK(row_gap_deg(deg(p), 90.0) < 0.5);
    CHECK(p.underlay_edge);
    CHECK(p.underlay_parallel);
}

// --- Lot C (audit marine plein cadre) : chevauchement et ordre --------------
// Avant : chaque tatami était rentré de `inset` (0,2 mm) sur TOUS ses bords,
// y compris ceux partagés avec un voisin brodé -- interstices visibles.

namespace {

struct BoundsMm {
    double x0, y0, x1, y1;
};

BoundsMm bounds_mm(const document::VectorObject& v) {
    BoundsMm b{1e18, 1e18, -1e18, -1e18};
    for (const auto& set : v.paths) {
        for (const auto& n : set.outer.nodes) {
            b.x0 = std::min(b.x0, n.pos.x.value / 1000.0);
            b.y0 = std::min(b.y0, n.pos.y.value / 1000.0);
            b.x1 = std::max(b.x1, n.pos.x.value / 1000.0);
            b.y1 = std::max(b.y1, n.pos.y.value / 1000.0);
        }
    }
    return b;
}

// Objet vectoriel suivi par le (seul) tatami de couleur proche de `rgb`.
const document::VectorObject* tatami_vector(const AutoResult& r, std::array<std::uint8_t, 3> rgb,
                                            const document::TatamiParams** params = nullptr) {
    for (const auto& e : r.embroideries) {
        int d = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            d += std::abs(int{e.rgb[i]} - int{rgb[i]});
        }
        if (d > 24 || !e.is_tatami()) {
            continue;
        }
        if (params != nullptr) {
            *params = &std::get<document::TatamiParams>(e.params);
        }
        for (const auto& v : r.vectors) {
            if (v.id == e.source_vector) {
                return &v;
            }
        }
    }
    return nullptr;
}

std::size_t first_index_of(const AutoResult& r, std::array<std::uint8_t, 3> rgb) {
    for (std::size_t i = 0; i < r.embroideries.size(); ++i) {
        int d = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            d += std::abs(int{r.embroideries[i].rgb[k]} - int{rgb[k]});
        }
        if (d <= 24) {
            return i;
        }
    }
    return r.embroideries.size();
}

} // namespace

TEST_CASE("Lot C : tatami voisins -> debord de 0,3 mm sur le bord partage, retrait ailleurs") {
    // Rouge [5,25) et bleu [25,45) en x, 1 px = 1 mm, fond transparent autour.
    const auto seg =
        segmentation::segment(paint(50, 30, {{5, 5, 25, 25, kRed}, {25, 5, 45, 25, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    // Le recouvrement n'est plus actif par défaut : on le demande explicitement.
    AutoOptions withOverlap = tatami_only_opts();
    withOverlap.fill_overlap = Micrometers{300};
    const auto r = auto_digitize(*seg, ids, withOverlap);
    REQUIRE(r.has_value());
    const document::TatamiParams* redParams = nullptr;
    const auto* red = tatami_vector(*r, kRed, &redParams);
    REQUIRE(red != nullptr);
    // Repère vectoriel centré sur l'image (50 px -> x de -25 à 25 mm), contours
    // exacts sur les frontières des cellules.
    const auto b = bounds_mm(*red);
    // Frontière partagée (pixel x = 25 -> 0 mm) : débord de 0,3 mm sur le bleu.
    CHECK(b.x1 >= 0.25);
    CHECK(b.x1 <= 0.35);
    // Bord extérieur (pixel x = 5 -> -20 mm) : retrait de
    // 0,2 mm conservé, désormais porté par la géométrie -- le paramètre inset
    // passe à 0 pour ne pas le doubler.
    CHECK(b.x0 >= -19.85);
    CHECK(b.x0 <= -19.75);
    CHECK(redParams->inset.value == 0);
    const auto* blue = tatami_vector(*r, kBlue);
    REQUIRE(blue != nullptr);
    CHECK(bounds_mm(*blue).x0 >= -0.35);
    CHECK(bounds_mm(*blue).x0 <= -0.25); // le bleu déborde aussi sur le rouge

    // Réglage désactivable : comportement historique (géométrie brute + inset).
    AutoOptions off = tatami_only_opts();
    off.fill_overlap = Micrometers{0};
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg, ids2, off);
    REQUIRE(r2.has_value());
    const document::TatamiParams* p2 = nullptr;
    const auto* red2 = tatami_vector(*r2, kRed, &p2);
    REQUIRE(red2 != nullptr);
    CHECK(bounds_mm(*red2).x1 == 0.0); // frontière exacte, sans débord
    CHECK(p2->inset.value == 200);
}

TEST_CASE("Par defaut aucun recouvrement : le contour vectoriel reste celui de la region") {
    // Regression : le recouvrement integre a la geometrie du vecteur faisait deborder tout
    // satin, contour ou remplissage directionnel cree ensuite sur la region.
    const auto seg =
        segmentation::segment(paint(50, 30, {{5, 5, 25, 25, kRed}, {25, 5, 45, 25, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(AutoOptions{}.fill_overlap.value == 0);
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, tatami_only_opts());
    REQUIRE(r.has_value());
    const document::TatamiParams* redParams = nullptr;
    const auto* red = tatami_vector(*r, kRed, &redParams);
    REQUIRE(red != nullptr);
    CHECK(bounds_mm(*red).x1 == 0.0); // frontière exacte, sans débord
    CHECK(redParams->inset.value == 200);
}

TEST_CASE("Bloc uni : debord sous les voisins, reglages plus forts conserves") {
    const auto seg =
        segmentation::segment(paint(50, 30, {{5, 5, 25, 25, kRed}, {25, 5, 45, 25, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    AutoOptions solid = tatami_only_opts();
    apply_solid_block(solid);
    CHECK(solid.fill_overlap.value == 500);
    CHECK(solid.min_region_area_mm2 >= solid.min_fill_area_mm2);
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, solid);
    REQUIRE(r.has_value());
    const auto* red = tatami_vector(*r, kRed);
    REQUIRE(red != nullptr);
    CHECK(bounds_mm(*red).x1 >= 0.45); // débord de 0,5 mm
    CHECK(bounds_mm(*red).x1 <= 0.55);
    CHECK(bounds_mm(*red).x0 >= -19.85); // retrait de 0,2 mm conservé
    CHECK(bounds_mm(*red).x0 <= -19.75);

    AutoOptions stronger = tatami_only_opts();
    stronger.fill_overlap = Micrometers{800};
    stronger.min_region_area_mm2 = 9.0;
    apply_solid_block(stronger);
    CHECK(stronger.fill_overlap.value == 800);
    CHECK(stronger.min_region_area_mm2 == 9.0);
}

TEST_CASE("Lot C : pas de debord vers le fond ignore") {
    // Fond blanc ignoré (skip_largest_region) autour d'un carré rouge : le
    // fond n'est pas brodé, le carré garde son retrait sur tous ses bords.
    const std::array<std::uint8_t, 3> kWhite{250, 250, 250};
    const auto seg =
        segmentation::segment(paint(60, 60, {{0, 0, 60, 60, kWhite}, {20, 20, 40, 40, kRed}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    AutoOptions o = tatami_only_opts();
    o.skip_largest_region = true;
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, o);
    REQUIRE(r.has_value());
    const document::TatamiParams* params = nullptr;
    const auto* red = tatami_vector(*r, kRed, &params);
    REQUIRE(red != nullptr);
    // Aucun voisin brodé : géométrie inchangée, retrait `inset` conservé.
    CHECK(params->inset.value == 200);
    // Carré pixels [20,40) dans 60 px -> [-10, 10] mm, frontière exacte.
    const auto b = bounds_mm(*red);
    CHECK(b.x0 == -10.0);
    CHECK(b.x1 == 10.0);
    CHECK(b.y0 == -10.0);
    CHECK(b.y1 == 10.0);
}

TEST_CASE("Lot C : la grande region de fond est cousue avant le detail pose dessus") {
    // Petit bateau rouge (6x6) posé sur une grande mer bleue (40x40). Les
    // régions de segmentation sont numérotées par couleur k-means : l'ordre
    // naturel ne garantit rien -- l'auto-numérisation doit ordonner en couches.
    const auto seg =
        segmentation::segment(paint(50, 50, {{5, 5, 45, 45, kBlue}, {20, 20, 26, 26, kRed}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, tatami_only_opts());
    REQUIRE(r.has_value());
    CHECK(first_index_of(*r, kBlue) < first_index_of(*r, kRed));

    // Même résultat quel que soit l'ordre des couleurs dans la segmentation :
    // inverser les couleurs inverse les identifiants de région, pas l'ordre
    // de couture (la grande zone reste d'abord).
    const auto seg2 =
        segmentation::segment(paint(50, 50, {{5, 5, 45, 45, kRed}, {20, 20, 26, 26, kBlue}}),
                              {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg2.has_value());
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg2, ids2, tatami_only_opts());
    REQUIRE(r2.has_value());
    CHECK(first_index_of(*r2, kRed) < first_index_of(*r2, kBlue));
}

// --- Lot D (audit marine plein cadre) : fragments ---------------------------
// Avant : toute région sous min_fill_area_mm2 devenait un contour point
// triple, même au milieu d'autres régions brodées (683 morceaux de moins de
// 15 points pour le seul reflet de la marine).

TEST_CASE("Lot D : un petit fragment entre deux regions est fusionne, pas cousu en contour") {
    const std::array<std::uint8_t, 3> kGreen{30, 200, 30};
    // Rouge | bleu à 0,8 mm/px ; fragment vert 2x2 px (2,56 mm²) dans le rouge.
    const auto seg = segmentation::segment(
        paint(40, 20, {{0, 0, 20, 20, kRed}, {20, 0, 40, 20, kBlue}, {10, 8, 12, 10, kGreen}}),
        {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg.has_value());
    REQUIRE(seg->region_count() == 3);
    AutoOptions o = tatami_only_opts();
    o.mm_per_px = Millimeters{0.8};
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, o);
    REQUIRE(r.has_value());
    for (const auto& e : r->embroideries) {
        CHECK_FALSE(std::holds_alternative<document::RunningStitchParams>(e.params));
    }
    CHECK(r->vectors.size() == 2);
    // La segmentation d'entrée n'est jamais modifiée (copie de travail).
    CHECK(seg->region_count() == 3);

    // Seuil nul : comportement historique (le fragment devient un contour).
    AutoOptions off = o;
    off.min_region_area_mm2 = 0.0;
    off.min_feature_width_mm = 0.0;
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg, ids2, off);
    REQUIRE(r2.has_value());
    CHECK(r2->vectors.size() == 3);
}

TEST_CASE("Lot D : seuil de fragment exprime en mm2, independant de la resolution") {
    // Même dessin à une autre résolution : 2x2 px à 3 mm/px (36 mm²) est une
    // vraie région, gardée (à 0,8 mm/px elle est fusionnée, cf. ci-dessus).
    const std::array<std::uint8_t, 3> kGreen{30, 200, 30};
    const auto seg = segmentation::segment(
        paint(40, 20, {{0, 0, 20, 20, kRed}, {20, 0, 40, 20, kBlue}, {10, 8, 12, 10, kGreen}}),
        {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg.has_value());
    AutoOptions coarse = tatami_only_opts();
    coarse.mm_per_px = Millimeters{3.0};
    coarse.min_feature_width_mm = 0.0; // isole le critère d'aire
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, coarse);
    REQUIRE(r.has_value());
    CHECK(r->vectors.size() == 3);
}

TEST_CASE("auto_digitize vectorise un reseau de lignes fines comme vectorize_region") {
    // Réseau rouge de lignes de 3 px (0,45 mm à 0,15 mm/px : sous l'ancien noyau de 1,2 mm)
    // sur fond bleu. Les défauts ne doivent ni découper ni amincir le réseau : le vecteur
    // de l'auto-numérisation est celui de la vectorisation manuelle de la même région.
    const auto seg = segmentation::segment(paint(60, 40,
                                                 {{0, 0, 60, 40, kBlue},
                                                  {0, 10, 60, 13, kRed},
                                                  {0, 26, 60, 29, kRed},
                                                  {20, 0, 23, 40, kRed},
                                                  {40, 0, 43, 40, kRed}}),
                                           {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    std::optional<RegionId> redRegion;
    for (const auto& slot : seg->region_slots) {
        if (slot && slot->rgb[0] > slot->rgb[2]) { // couleur quantifiée : rouge = dominante R
            redRegion = slot->id;
        }
    }
    REQUIRE(redRegion.has_value());

    AutoOptions o = tatami_only_opts(); // seuils de fragments laissés à leurs défauts
    o.mm_per_px = Millimeters{0.15};
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, o);
    REQUIRE(r.has_value());

    vectorization::VectorizeOptions vo;
    vo.mm_per_px = o.mm_per_px;
    vo.simplify_tolerance = o.simplify_tolerance;
    const auto manual = vectorization::vectorize_region(*seg, *redRegion, vo);
    REQUIRE(manual.has_value());

    const document::VectorObject* autoVector = nullptr;
    for (const auto& v : r->vectors) {
        if (v.source_region == redRegion) {
            autoVector = &v;
        }
    }
    REQUIRE(autoVector != nullptr);
    CHECK(autoVector->paths == *manual);

    // Contre-épreuve : l'ancienne ouverture de 1,2 mm (8 px) découpe ce réseau.
    AutoOptions legacy = o;
    legacy.min_feature_width_mm = 1.2;
    IdGenerator<ObjectId> legacyIds;
    const auto legacyResult = auto_digitize(*seg, legacyIds, legacy);
    REQUIRE(legacyResult.has_value());
    for (const auto& v : legacyResult->vectors) {
        if (v.source_region == redRegion) {
            CHECK(v.paths != *manual);
        }
    }
}

TEST_CASE("Lot D : fragment isole au milieu du fond ignore -> contour point triple") {
    const std::array<std::uint8_t, 3> kWhite{250, 250, 250};
    const std::array<std::uint8_t, 3> kGreen{30, 200, 30};
    const auto seg = segmentation::segment(
        paint(60, 40, {{0, 0, 60, 40, kWhite}, {5, 5, 25, 25, kRed}, {45, 20, 47, 22, kGreen}}),
        {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg.has_value());
    AutoOptions o = tatami_only_opts();
    o.skip_largest_region = true;
    o.mm_per_px = Millimeters{0.8};
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, o);
    REQUIRE(r.has_value());
    bool greenContour = false;
    for (const auto& e : r->embroideries) {
        if (e.rgb[1] > 150 && e.rgb[0] < 100) {
            greenContour = std::holds_alternative<document::RunningStitchParams>(e.params);
        }
    }
    CHECK(greenContour);
}

// --- Lot F : déplacements internes au tatami ---------------------------------
TEST_CASE("Lot F : les tatami de l'auto-numerisation ont le trajet cache active") {
    const auto seg = segmentation::segment(paint(40, 40, {{5, 5, 35, 35, kRed}}),
                                           {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    const auto r = auto_digitize(*seg, ids, tatami_only_opts());
    REQUIRE(r.has_value());
    const auto t = tatamis_by_color(*r, kRed);
    REQUIRE(t.size() == 1);
    CHECK(t[0].hidden_underpath);

    AutoOptions off = tatami_only_opts();
    off.fill_hidden_underpath = false;
    IdGenerator<ObjectId> ids2;
    const auto r2 = auto_digitize(*seg, ids2, off);
    REQUIRE(r2.has_value());
    CHECK_FALSE(tatamis_by_color(*r2, kRed).at(0).hidden_underpath);
    // Le défaut du modèle, lui, ne change pas (objets manuels, .osp existants).
    CHECK_FALSE(document::TatamiParams{}.hidden_underpath);
}

TEST_CASE("Lot D : seuil de fragment sur l'aire exacte des pixels") {
    // À 0,8 mm/px, 3x1 cellules = 1,92 mm² (fusion), 3x2 = 3,84 mm²
    // (conservation). Le contour exact ne perd plus un demi-pixel par bord.
    const std::array<std::uint8_t, 3> kGreen{30, 200, 30};
    for (const int height : {1, 2}) {
        CAPTURE(height);
        const auto seg = segmentation::segment(
            paint(40, 20,
                  {{0, 0, 20, 20, kRed}, {20, 0, 40, 20, kBlue}, {10, 8, 13, 8 + height, kGreen}}),
            {.max_colors = 3, .min_region_px = 1});
        REQUIRE(seg.has_value());
        AutoOptions o = tatami_only_opts();
        o.mm_per_px = Millimeters{0.8};
        o.min_fill_area_mm2 = 3.0;
        o.min_feature_width_mm = 0.0; // isole le critère d'aire
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize(*seg, ids, o);
        REQUIRE(r.has_value());
        CHECK(r->vectors.size() == (height == 1 ? 2 : 3));
        for (const auto& e : r->embroideries) {
            CHECK_FALSE(std::holds_alternative<document::RunningStitchParams>(e.params));
        }
    }
}

// --- Satin sur les bandes ---------------------------------------------------

namespace {

// Image 200x200 blanche avec un anneau rouge (rayon ext. `outer`, int. `inner`)
// ou un disque plein (`inner` = 0).
image::Image ring_image_px(int outer, int inner) {
    image::Image img;
    img.width = 200;
    img.height = 200;
    img.rgba.assign(200 * 200 * 4, 255);
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            const double d = std::hypot(x - 99.5, y - 99.5);
            if (d <= outer && d >= inner) {
                std::uint8_t* p = img.rgba.data() + (static_cast<std::size_t>(y) * 200 + x) * 4;
                p[0] = 200;
                p[1] = 30;
                p[2] = 30;
            }
        }
    }
    return img;
}

bool any_auto_satin(const AutoResult& r) {
    return std::any_of(r.embroideries.begin(), r.embroideries.end(),
                       [](const auto& e) { return e.is_auto_satin(); });
}

Result<AutoResult> digitize_ring(int outer, int inner, bool satinBands) {
    const auto seg =
        segmentation::segment(ring_image_px(outer, inner), {.max_colors = 2, .min_region_px = 4});
    REQUIRE(seg.has_value());
    IdGenerator<ObjectId> ids;
    AutoOptions opt;
    opt.mm_per_px = Millimeters{0.2};
    opt.skip_largest_region = true; // le fond blanc
    opt.satin_bands = satinBands;
    return auto_digitize(*seg, ids, opt);
}

} // namespace

TEST_CASE("satin bandes : anneau mince -> auto-satin, desactive -> tatami") {
    // Anneau de 40 px de rayon, 7 px d'epaisseur = 1,4 mm.
    const auto on = digitize_ring(40, 33, true);
    REQUIRE(on.has_value());
    CHECK(any_auto_satin(*on));

    const auto off = digitize_ring(40, 33, false);
    REQUIRE(off.has_value());
    CHECK_FALSE(any_auto_satin(*off));
}

TEST_CASE("satin bandes : petit disque en satin a cordes paralleles, grand disque en tatami") {
    // Disque de 25 px de rayon a 0,2 mm/px : 10 mm de diametre.
    const auto small = digitize_ring(25, 0, true);
    REQUIRE(small.has_value());
    REQUIRE(any_auto_satin(*small));
    for (const auto& e : small->embroideries) {
        if (e.is_auto_satin()) {
            CHECK(std::get<document::AutoSatinParams>(e.params).compact_axis);
        }
    }
    // Reglage a 0 : les formes compactes restent en tatami.
    {
        const auto seg =
            segmentation::segment(ring_image_px(25, 0), {.max_colors = 2, .min_region_px = 4});
        REQUIRE(seg.has_value());
        IdGenerator<ObjectId> ids;
        AutoOptions opt;
        opt.mm_per_px = Millimeters{0.2};
        opt.skip_largest_region = true;
        opt.satin_bands = true;
        opt.satin_compact_max_width = Micrometers{0};
        const auto off = auto_digitize(*seg, ids, opt);
        REQUIRE(off.has_value());
        CHECK_FALSE(any_auto_satin(*off));
    }
    // Disque de 16 mm : au-dessus de satin_compact_max_width.
    const auto big = digitize_ring(40, 0, true);
    REQUIRE(big.has_value());
    CHECK_FALSE(any_auto_satin(*big));

    // Anneau de 60 px d'epaisseur (12 mm) : au-dessus de satin_max_width.
    const auto wide = digitize_ring(80, 20, true);
    REQUIRE(wide.has_value());
    CHECK_FALSE(any_auto_satin(*wide));
}

namespace {

// AUTO-SATIN-01 : stratégies des auto-satins produits, dans l'ordre des objets.
std::vector<document::AutoSatinStrategy> satin_strategies(const AutoResult& r) {
    std::vector<document::AutoSatinStrategy> out;
    for (const auto& e : r.embroideries) {
        if (e.is_auto_satin()) {
            out.push_back(std::get<document::AutoSatinParams>(e.params).strategy);
        }
    }
    return out;
}

Result<AutoResult> digitize_ring_compare(int outer, int inner, bool compare) {
    const auto seg =
        segmentation::segment(ring_image_px(outer, inner), {.max_colors = 2, .min_region_px = 4});
    if (!seg) {
        return std::unexpected(seg.error());
    }
    IdGenerator<ObjectId> ids;
    AutoOptions opt;
    opt.mm_per_px = Millimeters{0.2};
    opt.skip_largest_region = true;
    opt.satin_bands = true;
    opt.satin_compare = compare;
    return auto_digitize(*seg, ids, opt);
}

} // namespace

TEST_CASE("satin compare : desactive par defaut, comportement historique inchange") {
    CHECK_FALSE(AutoOptions{}.satin_compare);
    const auto off = digitize_ring_compare(40, 33, false);
    REQUIRE(off.has_value());
    for (const auto s : satin_strategies(*off)) {
        CHECK(s == document::AutoSatinStrategy::Skeleton);
    }
}

TEST_CASE("satin compare : bande et disque compact restent en satin, choix deterministe") {
    for (const auto& [outer, inner] : {std::pair{40, 33}, std::pair{25, 0}}) {
        const auto a = digitize_ring_compare(outer, inner, true);
        const auto b = digitize_ring_compare(outer, inner, true);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK(any_auto_satin(*a));
        CHECK(satin_strategies(*a) == satin_strategies(*b));
        // Le satin guide large n'est jamais produit par la comparaison.
        for (const auto s : satin_strategies(*a)) {
            CHECK(s != document::AutoSatinStrategy::Guided);
        }
    }
}

TEST_CASE("satin compare : traversees plus longues que le maximum eliminees") {
    // Disque de 10 mm : satin compact avec le maximum par defaut (10 mm), tatami s'il est ramene a
    // 2 mm (aucun candidat admissible, et le satin guide n'apporte rien sur un disque plein).
    const auto seg =
        segmentation::segment(ring_image_px(25, 0), {.max_colors = 2, .min_region_px = 4});
    REQUIRE(seg.has_value());
    const auto run = [&](Micrometers maxStitch) {
        IdGenerator<ObjectId> ids;
        AutoOptions opt;
        opt.mm_per_px = Millimeters{0.2};
        opt.skip_largest_region = true;
        opt.satin_bands = true;
        opt.satin_compare = true;
        opt.satin_compare_max_stitch = maxStitch;
        auto r = auto_digitize(*seg, ids, opt);
        REQUIRE(r.has_value());
        return any_auto_satin(*r);
    };
    CHECK(run(AutoOptions{}.satin_compare_max_stitch));
    CHECK_FALSE(run(Micrometers{2'000}));
}

TEST_CASE("satin compare : formes trop larges restent en tatami") {
    // Disque de 16 mm et anneau de 12 mm d'epaisseur : aucune voie satin admissible.
    const auto big = digitize_ring_compare(40, 0, true);
    REQUIRE(big.has_value());
    CHECK_FALSE(any_auto_satin(*big));
}

TEST_CASE("fond exterieur seulement : le blanc enferme dans le motif reste couso") {
    // Anneau rouge sur fond blanc : le disque blanc du centre a la couleur du fond mais ne touche
    // pas le pourtour de l'image.
    const auto seg =
        segmentation::segment(ring_image_px(40, 33), {.max_colors = 2, .min_region_px = 4});
    REQUIRE(seg.has_value());
    REQUIRE(segmentation::border_touching_regions(*seg).size() == 1);

    const auto count = [&](bool outerOnly) {
        IdGenerator<ObjectId> ids;
        AutoOptions opt;
        opt.mm_per_px = Millimeters{0.2};
        opt.skip_largest_region = true;
        opt.skip_background_outer_only = outerOnly;
        const auto r = auto_digitize(*seg, ids, opt);
        REQUIRE(r.has_value());
        return r->embroideries.size();
    };
    const std::size_t all = count(false);
    const std::size_t outer = count(true);
    CHECK(outer > all);          // le disque central est cousu en plus de l'anneau
    CHECK(count(true) == outer); // deterministe
}

namespace {

// Force le nombre de fils de `parallel_for` le temps d'un bloc (OPENSTITCH_THREADS).
struct ThreadCountOverride {
    explicit ThreadCountOverride(const char* value) {
#ifdef _WIN32
        _putenv_s("OPENSTITCH_THREADS", value);
#else
        setenv("OPENSTITCH_THREADS", value, 1);
#endif
    }
    ~ThreadCountOverride() {
#ifdef _WIN32
        _putenv_s("OPENSTITCH_THREADS", "");
#else
        unsetenv("OPENSTITCH_THREADS");
#endif
    }
};

} // namespace

TEST_CASE("auto_digitize : meme resultat avec un seul fil et avec plusieurs") {
    // Plusieurs regions de tailles et de formes variees (blocs, bande etroite, petit carre).
    const auto img = paint(120, 90,
                           {{4, 4, 50, 40, {200, 30, 30}},
                            {54, 4, 116, 40, {30, 160, 60}},
                            {4, 44, 116, 52, {30, 30, 200}},
                            {4, 56, 60, 86, {220, 200, 40}},
                            {64, 56, 72, 64, {120, 40, 160}},
                            {80, 56, 116, 86, {40, 180, 190}}});
    const auto seg = segmentation::segment(img, {.max_colors = 8, .min_region_px = 4});
    REQUIRE(seg.has_value());
    for (const bool satinBands : {false, true}) {
        AutoOptions o = opts();
        o.satin_bands = satinBands;
        const auto run = [&](const char* threads) {
            const ThreadCountOverride forced(threads);
            IdGenerator<ObjectId> ids;
            return auto_digitize(*seg, ids, o);
        };
        const auto single = run("1");
        const auto many = run("8");
        REQUIRE(single.has_value());
        REQUIRE(many.has_value());
        REQUIRE(single->vectors.size() == many->vectors.size());
        REQUIRE(single->embroideries.size() == many->embroideries.size());
        for (std::size_t i = 0; i < single->vectors.size(); ++i) {
            CHECK(single->vectors[i].id == many->vectors[i].id);
            CHECK(single->vectors[i].source_region == many->vectors[i].source_region);
            CHECK(single->vectors[i].paths == many->vectors[i].paths);
        }
        for (std::size_t i = 0; i < single->embroideries.size(); ++i) {
            CHECK(single->embroideries[i].id == many->embroideries[i].id);
            CHECK(single->embroideries[i].source_vector == many->embroideries[i].source_vector);
            CHECK(single->embroideries[i].name == many->embroideries[i].name);
            CHECK(single->embroideries[i].params == many->embroideries[i].params);
        }
    }
}

TEST_CASE("nettoyage des ilots : fusion par couleur proche, desactive par defaut") {
    // Rouge à gauche, bleu à droite, un îlot 8x8 (64 mm² à 1 mm/px) de teinte proche du bleu mais
    // collé au rouge par la plus longue frontière.
    segmentation::Segmentation seg;
    seg.width = 40;
    seg.height = 20;
    seg.labels.assign(800, 0);
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 40; ++x) {
            seg.labels[static_cast<std::size_t>(y * 40 + x)] = x < 20 ? 1U : 2U;
        }
    }
    for (int y = 0; y < 8; ++y) {
        for (int x = 12; x < 20; ++x) {
            seg.labels[static_cast<std::size_t>(y * 40 + x)] = 3U;
        }
    }
    seg.region_slots.resize(3);
    seg.region_slots[0] = segmentation::Region{RegionId{1}, {200, 30, 30}, 400 - 64};
    seg.region_slots[1] = segmentation::Region{RegionId{2}, {15, 101, 186}, 400};
    seg.region_slots[2] = segmentation::Region{RegionId{3}, {20, 90, 200}, 64};

    AutoOptions base = opts();
    base.mm_per_px = Millimeters{1.0};
    base.min_region_area_mm2 = 3.0;
    IdGenerator<ObjectId> idsA;
    const auto before = auto_digitize(seg, idsA, base);
    REQUIRE(before.has_value());
    CHECK(before->embroideries.size() == 3);

    AutoOptions cleaned = base;
    cleaned.island_area_mm2 = 100.0;
    IdGenerator<ObjectId> idsB;
    const auto after = auto_digitize(seg, idsB, cleaned);
    REQUIRE(after.has_value());
    CHECK(after->embroideries.size() == 2);

    // Déterminisme.
    IdGenerator<ObjectId> idsC;
    const auto again = auto_digitize(seg, idsC, cleaned);
    REQUIRE(again.has_value());
    CHECK(again->embroideries.size() == after->embroideries.size());
}
