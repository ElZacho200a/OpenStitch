// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "openstitch/segmentation/segmentation.hpp"

using namespace openstitch;
using namespace openstitch::segmentation;

namespace {

void set_px(image::Image& img, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b,
            std::uint8_t a = 255) {
    std::uint8_t* px =
        img.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) +
                           static_cast<std::size_t>(x)) *
                              4;
    px[0] = r;
    px[1] = g;
    px[2] = b;
    px[3] = a;
}

image::Image blank(int w, int h) {
    image::Image img;
    img.width = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
    return img;
}

// Image 8x8 en 4 quadrants : rouge, vert, bleu, jaune.
image::Image quadrants() {
    image::Image img = blank(8, 8);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            if (x < 4 && y < 4)
                set_px(img, x, y, 220, 30, 30);
            else if (x >= 4 && y < 4)
                set_px(img, x, y, 30, 200, 30);
            else if (x < 4)
                set_px(img, x, y, 30, 30, 220);
            else
                set_px(img, x, y, 230, 220, 40);
        }
    }
    return img;
}

} // namespace

TEST_CASE("quatre quadrants -> quatre regions selectionnables") {
    const auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 4);

    const auto a = region_at(*seg, 1, 1);
    const auto b = region_at(*seg, 6, 1);
    const auto c = region_at(*seg, 1, 6);
    const auto d = region_at(*seg, 6, 6);
    REQUIRE((a && b && c && d));
    CHECK(a != b);
    CHECK(a != c);
    CHECK(a != d);
    CHECK(b != c);

    // La couleur representative du quadrant rouge est bien rougeatre.
    const Region* ra = seg->find(*a);
    REQUIRE(ra != nullptr);
    CHECK(ra->rgb[0] > 150);
    CHECK(ra->rgb[1] < 100);
    CHECK(ra->pixel_count == 16);
}

TEST_CASE("deux regions de meme couleur restent distinctes") {
    // Deux carres rouges separes par une colonne verte.
    image::Image img = blank(7, 3);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 7; ++x) {
            if (x < 3)
                set_px(img, x, y, 220, 30, 30);
            else if (x == 3)
                set_px(img, x, y, 30, 200, 30);
            else
                set_px(img, x, y, 220, 30, 30);
        }
    }
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 3);
    CHECK(region_at(*seg, 0, 1) != region_at(*seg, 6, 1));
}

TEST_CASE("pixels transparents = fond, sans region") {
    image::Image img = quadrants();
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 4; ++x) {
            set_px(img, x, y, 0, 0, 0, 0); // moitie gauche transparente
        }
    }
    const auto seg = segment(img, {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK_FALSE(region_at(*seg, 1, 1).has_value());
    CHECK(region_at(*seg, 6, 1).has_value());
}

TEST_CASE("image entierement transparente -> erreur utilisateur") {
    const auto seg = segment(blank(4, 4), {.max_colors = 4, .min_region_px = 1});
    REQUIRE_FALSE(seg.has_value());
    CHECK(seg.error().category == ErrorCategory::UserInput);
}

TEST_CASE("nettoyage des petites regions") {
    // Fond rouge avec un seul pixel bleu : absorbe par la voisine.
    image::Image img = blank(8, 8);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            set_px(img, x, y, 220, 30, 30);
        }
    }
    set_px(img, 4, 4, 30, 30, 220);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 4});
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 1);
    // Le pixel bleu appartient desormais a la region rouge.
    CHECK(region_at(*seg, 4, 4) == region_at(*seg, 0, 0));
}

TEST_CASE("fusion : ids stables, comptes corrects, indices renvoyes") {
    auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto a = *region_at(*seg, 1, 1);
    const auto b = *region_at(*seg, 6, 1);
    const auto c = *region_at(*seg, 1, 6);

    const auto changed = merge_regions(*seg, a, b);
    REQUIRE(changed.has_value());
    CHECK(changed->size() == 16);
    CHECK(seg->region_count() == 3);
    CHECK(seg->find(b) == nullptr);
    CHECK(seg->find(a)->pixel_count == 32);
    CHECK(*region_at(*seg, 6, 1) == a);
    CHECK(seg->find(c) != nullptr); // les autres ids restent valides

    CHECK_FALSE(merge_regions(*seg, a, a).has_value());
    CHECK_FALSE(merge_regions(*seg, a, b).has_value()); // b n'existe plus
}

TEST_CASE("suppression : la region disparait (retour au fond, pas de fusion)") {
    auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto a = *region_at(*seg, 1, 1);
    const auto voisine = *region_at(*seg, 6, 1);

    const auto result = remove_region(*seg, a);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->first.valid()); // pixels renvoyes au fond, pas a une region
    CHECK(result->second.size() == 16);
    CHECK(seg->region_count() == 3);
    // Le quadrant supprime est desormais du fond (aucune region).
    CHECK_FALSE(region_at(*seg, 1, 1).has_value());
    // Les voisines ne recuperent PAS ses pixels : leur taille est inchangee.
    CHECK(seg->find(voisine)->pixel_count == 16);
}

TEST_CASE("recoloration") {
    auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto a = *region_at(*seg, 1, 1);
    const auto old = recolor_region(*seg, a, {1, 2, 3});
    REQUIRE(old.has_value());
    CHECK(seg->find(a)->rgb == std::array<std::uint8_t, 3>{1, 2, 3});
    CHECK((*old)[0] > 150); // ancienne couleur rougeatre renvoyee
}

TEST_CASE("determinisme : deux segmentations identiques") {
    const auto a = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    const auto b = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE((a.has_value() && b.has_value()));
    CHECK(a->labels == b->labels);
}

TEST_CASE("lissage desactive par defaut : comportement inchange") {
    const auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 4);
}

TEST_CASE("lissage : bruit poivre-et-sel absorbe par la classe majoritaire locale") {
    image::Image img = blank(9, 9);
    for (int y = 0; y < 9; ++y) {
        for (int x = 0; x < 9; ++x) {
            set_px(img, x, y, 220, 30, 30); // rouge partout
        }
    }
    // Quelques pixels de bruit bleu, isoles (aucun voisin bleu adjacent).
    set_px(img, 1, 1, 30, 30, 220);
    set_px(img, 4, 2, 30, 30, 220);
    set_px(img, 7, 4, 30, 30, 220);
    set_px(img, 2, 6, 30, 30, 220);
    set_px(img, 6, 7, 30, 30, 220);

    const auto noisy =
        segment(img, {.max_colors = 2, .min_region_px = 1, .smoothing_radius_px = 0});
    REQUIRE(noisy.has_value());
    CHECK(noisy->region_count() > 1); // le bruit forme des regions bleues isolees

    const auto smoothed =
        segment(img, {.max_colors = 2, .min_region_px = 1, .smoothing_radius_px = 2});
    REQUIRE(smoothed.has_value());
    CHECK(smoothed->region_count() == 1); // absorbe par le vote majoritaire local (rouge)
}

TEST_CASE("lissage : determinisme preserve") {
    image::Image img = quadrants();
    const auto a = segment(img, {.max_colors = 4, .min_region_px = 1, .smoothing_radius_px = 2});
    const auto b = segment(img, {.max_colors = 4, .min_region_px = 1, .smoothing_radius_px = 2});
    REQUIRE((a.has_value() && b.has_value()));
    CHECK(a->labels == b->labels);
}

TEST_CASE("lissage : les pixels transparents restent hors de toute region") {
    image::Image img = quadrants();
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 4; ++x) {
            set_px(img, x, y, 0, 0, 0, 0);
        }
    }
    const auto seg = segment(img, {.max_colors = 4, .min_region_px = 1, .smoothing_radius_px = 2});
    REQUIRE(seg.has_value());
    CHECK_FALSE(region_at(*seg, 1, 1).has_value());
    CHECK(region_at(*seg, 6, 1).has_value());
}

namespace {

// 20x10 rouge ; un pixel bleu isole a gauche (x=3) et un a droite (x=16).
image::Image two_specks() {
    image::Image img = blank(20, 10);
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 20; ++x) {
            set_px(img, x, y, 220, 30, 30);
        }
    }
    set_px(img, 3, 5, 30, 30, 220);
    set_px(img, 16, 5, 30, 30, 220);
    return img;
}

DetailMask right_half_detail() {
    DetailMask mask;
    mask.width = 20;
    mask.height = 10;
    mask.weights.assign(200, 0);
    for (int y = 0; y < 10; ++y) {
        for (int x = 10; x < 20; ++x) {
            mask.weights[static_cast<std::size_t>(y * 20 + x)] = 255;
        }
    }
    return mask;
}

} // namespace

TEST_CASE("zones de detail : le detail est garde, l'aplat est nettoye") {
    const auto img = two_specks();
    const auto mask = right_half_detail();
    const auto seg = segment(img, {.max_colors = 2,
                                   .min_region_px = 4,
                                   .smoothing_radius_px = 0,
                                   .detail_mask = &mask,
                                   .detail_smoothing_radius_px = 0,
                                   .detail_min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto bleuAplat = region_at(*seg, 3, 5);
    const auto bleuDetail = region_at(*seg, 16, 5);
    REQUIRE(bleuAplat.has_value());
    REQUIRE(bleuDetail.has_value());
    CHECK(seg->find(*bleuAplat)->rgb == seg->find(*region_at(*seg, 0, 0))->rgb); // absorbe
    CHECK(seg->find(*bleuDetail)->pixel_count == 1);                             // conserve
}

TEST_CASE("zones de detail : lissage different par zone") {
    const auto img = two_specks();
    const auto mask = right_half_detail();
    const auto seg = segment(img, {.max_colors = 2,
                                   .min_region_px = 1,
                                   .smoothing_radius_px = 2,
                                   .detail_mask = &mask,
                                   .detail_smoothing_radius_px = 0,
                                   .detail_min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(seg->find(*region_at(*seg, 3, 5))->rgb ==
          seg->find(*region_at(*seg, 0, 0))->rgb);               // lisse a gauche
    CHECK(seg->find(*region_at(*seg, 16, 5))->pixel_count == 1); // intact a droite
}

TEST_CASE("zones de detail : masque vide ou absent = resultat historique") {
    const auto img = two_specks();
    DetailMask empty_mask;
    empty_mask.width = 20;
    empty_mask.height = 10;
    empty_mask.weights.assign(200, 0);
    const auto base = segment(img, {.max_colors = 2, .min_region_px = 4, .smoothing_radius_px = 1});
    const auto withMask = segment(img, {.max_colors = 2,
                                        .min_region_px = 4,
                                        .smoothing_radius_px = 1,
                                        .detail_mask = &empty_mask,
                                        .detail_smoothing_radius_px = 0,
                                        .detail_min_region_px = 1});
    REQUIRE((base.has_value() && withMask.has_value()));
    CHECK(base->labels == withMask->labels);
}

TEST_CASE("zones de detail : masque de mauvaise taille refuse, resultat deterministe") {
    const auto img = two_specks();
    DetailMask wrong;
    wrong.width = 5;
    wrong.height = 5;
    wrong.weights.assign(25, 255);
    CHECK_FALSE(segment(img, {.max_colors = 2, .detail_mask = &wrong}).has_value());

    const auto mask = right_half_detail();
    const SegmentationOptions options{.max_colors = 2,
                                      .min_region_px = 4,
                                      .smoothing_radius_px = 2,
                                      .detail_mask = &mask,
                                      .detail_smoothing_radius_px = 1,
                                      .detail_min_region_px = 1};
    const auto a = segment(img, options);
    const auto b = segment(img, options);
    REQUIRE((a.has_value() && b.has_value()));
    CHECK(a->labels == b->labels);
}

TEST_CASE("pinceau de detail : peindre, effacer, annuler") {
    DetailMask mask;
    const auto changes = paint_detail_disc(mask, 20, 10, 10, 5, 3, 255, 1.0);
    REQUIRE_FALSE(changes.empty());
    CHECK(mask.matches(20, 10));
    CHECK(mask.weights[5 * 20 + 10] == 255);
    CHECK(mask.weights[0] == 0);
    CHECK(mask.any_detail());

    // Repeindre au meme endroit ne change rien.
    CHECK(paint_detail_disc(mask, 20, 10, 10, 5, 3, 255, 1.0).empty());

    const DetailMask painted = mask;
    const auto erased = paint_detail_disc(mask, 20, 10, 10, 5, 1, 0, 1.0);
    REQUIRE_FALSE(erased.empty());
    CHECK(mask.weights[5 * 20 + 10] == 0);
    revert_detail_changes(mask, erased);
    CHECK(mask == painted);

    revert_detail_changes(mask, changes);
    CHECK_FALSE(mask.any_detail());
}

TEST_CASE("pinceau de detail : bord doux et hors image") {
    DetailMask mask;
    paint_detail_disc(mask, 20, 10, 0, 0, 6, 255, 0.0); // coin : ne deborde pas
    CHECK(mask.weights[0] == 255);
    CHECK(mask.weights[5] > 0);
    CHECK(mask.weights[5] < 255); // degrade vers le bord
    CHECK(mask.weights[19] == 0);
}

TEST_CASE("rendu de la carte : fond transparent, selection eclaircie") {
    auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto a = *region_at(*seg, 1, 1);

    const auto plain = render_map(*seg);
    const auto highlighted = render_map(*seg, a);
    CHECK(plain.width == 8);
    // Pixel de la region selectionnee eclairci, les autres inchanges.
    const std::size_t insideIdx = (1 * 8 + 1) * 4;
    const std::size_t outsideIdx = (1 * 8 + 6) * 4;
    CHECK(highlighted.rgba[insideIdx] > plain.rgba[insideIdx]);
    CHECK(highlighted.rgba[outsideIdx] == plain.rgba[outsideIdx]);
}

// --- Lot A (audit marine plein cadre) : fond présumé ------------------------

namespace {

// Image opaque w x h remplie de `bg`, avec un rectangle `fg` [x0,x1)x[y0,y1).
image::Image framed(int w, int h, std::array<std::uint8_t, 3> bg, std::array<std::uint8_t, 3> fg,
                    int x0, int y0, int x1, int y1) {
    image::Image img = blank(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool inside = x >= x0 && x < x1 && y >= y0 && y < y1;
            const auto& c = inside ? fg : bg;
            set_px(img, x, y, c[0], c[1], c[2]);
        }
    }
    return img;
}

} // namespace

TEST_CASE("cielab_lightness : blanc 100, noir 0, bleu du ciel sombre") {
    CHECK(cielab_lightness({255, 255, 255}) > 99.9);
    CHECK(cielab_lightness({0, 0, 0}) < 0.1);
    // Bleu du ciel de l'image d'exemple (sample/, L* ~ 43).
    const double sky = cielab_lightness({57, 93, 213});
    CHECK(sky > 40.0);
    CHECK(sky < 47.0);
}

TEST_CASE("fond blanc qui encadre le motif -> ignorer recommande") {
    const auto img = framed(40, 30, {250, 250, 250}, {200, 30, 30}, 10, 8, 30, 22);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->sides_touched == 4);
    CHECK(cand->lightness > 90.0);
    CHECK(cand->area_ratio > 0.7);
    CHECK(cand->area_ratio < 0.8);
    CHECK(cand->recommended);
}

TEST_CASE("fond colore (beige) qui encadre le motif -> ignorer recommande") {
    // Papier beige (L* ~ 86, sous le seuil « quasi blanc ») autour d'un motif bleu : il occupe
    // tout le pourtour, donc c'est un fond.
    const auto img = framed(40, 30, {227, 212, 187}, {15, 101, 186}, 8, 6, 32, 24);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->lightness < 90.0);
    CHECK(cand->sides_touched == 4);
    CHECK(cand->border_ratio > 0.99);
    CHECK(cand->recommended);
    // Réglage : > 1 désactive la voie « pourtour ».
    const auto off = background_candidate(*seg, {.min_border_ratio = 2.0});
    REQUIRE(off.has_value());
    CHECK_FALSE(off->recommended);
}

TEST_CASE("image plein cadre dont la plus grande region est coloree -> jamais ignoree") {
    // Ciel bleu sur la moitié haute, mer verte (plus petite) en bas : la plus
    // grande région touche 3 bords mais n'est pas claire -- c'est un vrai
    // élément du motif (défaut de l'audit : le ciel n'était pas brodé).
    const auto img = framed(40, 30, {57, 93, 213}, {6, 101, 60}, 0, 20, 40, 30);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->rgb[2] > cand->rgb[1]); // le bleu est bien la candidate
    CHECK(cand->sides_touched == 3);
    CHECK(cand->border_ratio < 0.85);
    CHECK_FALSE(cand->recommended);
}

TEST_CASE("region blanche centrale qui ne touche pas les bords -> pas recommandee") {
    const auto img = framed(40, 30, {200, 30, 30}, {250, 250, 250}, 2, 2, 38, 28);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->lightness > 90.0);
    CHECK(cand->sides_touched == 0);
    CHECK_FALSE(cand->recommended);
}

TEST_CASE("fond blanc ne touchant que 2 bords -> pas recommande par defaut") {
    // Blanc sur un coin (L inversé), motif rouge ailleurs.
    image::Image img = blank(40, 30);
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 40; ++x) {
            const bool white = x < 32 && y < 24; // 768 px blancs contre 432 rouges
            set_px(img, x, y, white ? 250 : 200, white ? 250 : 30, white ? 250 : 30);
        }
    }
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->sides_touched == 2);
    CHECK_FALSE(cand->recommended);
    // Le seuil de bords reste réglable.
    const auto lax = background_candidate(*seg, {.min_lightness = 90.0, .min_sides_touched = 2});
    REQUIRE(lax.has_value());
    CHECK(lax->recommended);
}

TEST_CASE("logo recadre serre : le cadre blanc fin est le fond, pas le motif") {
    // Motif bleu de 36x26 dans une image 40x30 : le motif est la plus grande région (78 %), le
    // blanc n'est qu'un cadre de 2 px. Avant : candidate = le motif, non recommandé, fond brodé.
    const auto img = framed(40, 30, {250, 250, 250}, {30, 100, 200}, 2, 2, 38, 28);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK(cand->lightness > 90.0);
    CHECK(cand->sides_touched == 4);
    CHECK(cand->border_ratio > 0.99);
    CHECK(cand->area_ratio < 0.3);
    CHECK(cand->recommended);
    // La voie « pourtour » désactivée, on retrouve l'ancien comportement.
    const auto off = background_candidate(*seg, {.min_border_ratio = 2.0});
    REQUIRE(off.has_value());
    CHECK(off->rgb[2] > 150); // le motif bleu
    CHECK_FALSE(off->recommended);
}

TEST_CASE("plein cadre : une petite region qui ne fait pas tout le tour n'est pas le fond") {
    // Mer (plus grande) et bande de ciel clair en haut sur 3 bords : rien n'encadre l'image.
    const auto img = framed(40, 30, {6, 101, 60}, {240, 240, 245}, 0, 0, 40, 8);
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto cand = background_candidate(*seg);
    REQUIRE(cand.has_value());
    CHECK_FALSE(cand->recommended);
}

TEST_CASE("region_adjacency : longueurs de frontiere des quatre quadrants") {
    const auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto borders = region_adjacency(*seg);
    // 4 quadrants 4x4 : chaque paire côte à côte partage 4 arêtes de pixels,
    // les paires diagonales ne se touchent pas (4-connexité).
    REQUIRE(borders.size() == 4);
    for (const auto& b : borders) {
        CHECK(b.a.value < b.b.value);
        CHECK(b.length == 4);
    }
    // Déterministe et trié.
    CHECK(borders == region_adjacency(*seg));
    CHECK(std::is_sorted(borders.begin(), borders.end(), [](const auto& l, const auto& r) {
        return std::pair{l.a.value, l.b.value} < std::pair{r.a.value, r.b.value};
    }));
}

TEST_CASE("region_adjacency : le fond transparent n'est jamais une region voisine") {
    image::Image img = blank(6, 6); // tout transparent
    for (int y = 1; y < 5; ++y) {
        for (int x = 1; x < 5; ++x) {
            set_px(img, x, y, 200, 30, 30);
        }
    }
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK(region_adjacency(*seg).empty());
}

// --- Lot D (audit marine) : fragments -----------------------------------------

namespace {

// Région vivante contenant le pixel (x, y), ou nullptr.
const Region* region_under(const Segmentation& seg, int x, int y) {
    const auto id = region_at(seg, x, y);
    return id ? seg.find(*id) : nullptr;
}

// Rouge [0,15) | bleu [15,30) sur 30x10, avec des pixels verts optionnels.
image::Image halves_with(const std::vector<std::pair<int, int>>& green) {
    image::Image img = blank(30, 10);
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 30; ++x) {
            if (x < 15) {
                set_px(img, x, y, 220, 30, 30);
            } else {
                set_px(img, x, y, 30, 30, 220);
            }
        }
    }
    for (const auto& [x, y] : green) {
        set_px(img, x, y, 30, 200, 30);
    }
    return img;
}

} // namespace

TEST_CASE("merge_small_regions : un fragment rejoint la voisine de plus longue frontiere") {
    // Bloc vert 2x3 (x 13..14, y 2..4) : 7 arêtes avec le rouge, 3 avec le bleu.
    const auto seg0 = segment(halves_with({{13, 2}, {14, 2}, {13, 3}, {14, 3}, {13, 4}, {14, 4}}),
                              {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg0.has_value());
    REQUIRE(seg0->region_count() == 3);
    Segmentation seg = *seg0;
    const auto* redBefore = region_under(seg, 0, 0);
    REQUIRE(redBefore != nullptr);
    const RegionId red = redBefore->id;
    const std::size_t redCount = redBefore->pixel_count;

    CHECK(merge_small_regions(seg, 10) == 1);
    CHECK(seg.region_count() == 2);
    CHECK(region_under(seg, 13, 3)->id == red);
    CHECK(seg.find(red)->pixel_count == redCount + 6);

    // Déterministe.
    Segmentation again = *seg0;
    CHECK(merge_small_regions(again, 10) == 1);
    CHECK(again.labels == seg.labels);
}

TEST_CASE("merge_small_regions : jamais dans une couleur exclue (fond ignore)") {
    // Vert entouré de rouge seul : si le rouge est le fond ignoré, le
    // fragment n'a aucune voisine admissible et reste tel quel (il sera
    // cousu en contour, isolé au milieu du fond).
    const auto seg0 = segment(halves_with({{5, 4}, {6, 4}, {5, 5}, {6, 5}}),
                              {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg0.has_value());
    Segmentation seg = *seg0;
    const auto redRgb = region_under(seg, 0, 0)->rgb;
    CHECK(merge_small_regions(seg, 10, redRgb) == 0);
    CHECK(seg.region_count() == 3);
}

TEST_CASE("remove_thin_parts : une lamelle de 1 px rejoint sa voisine, le corps reste") {
    // Carré rouge 20x20 (x 0..19) + lamelle rouge de 1 px (y = 10) qui
    // s'avance dans le bleu (x 20..29).
    image::Image img = blank(40, 20);
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 40; ++x) {
            const bool red = x < 20 || (y == 10 && x < 30);
            set_px(img, x, y, red ? 220 : 30, 30, red ? 30 : 220);
        }
    }
    const auto seg0 = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg0.has_value());
    Segmentation seg = *seg0;
    const RegionId red = region_under(seg, 0, 0)->id;
    const RegionId blue = region_under(seg, 39, 0)->id;
    CHECK(region_under(seg, 25, 10)->id == red);

    // 10 px de lamelle ; le noyau elliptique (croix en 3x3) arrondit aussi
    // les deux coins convexes du carré côté bleu -- rien d'autre.
    const std::size_t moved = remove_thin_parts(seg, 3);
    CHECK(moved >= 10);
    CHECK(moved <= 12);
    CHECK(region_under(seg, 25, 10)->id == blue);
    CHECK(region_under(seg, 21, 10)->id == blue);
    CHECK(region_under(seg, 10, 10)->id == red); // le corps du carré reste
    CHECK(seg.find(red)->pixel_count + seg.find(blue)->pixel_count == 800);
    CHECK(seg.find(red)->pixel_count >= 398);

    // Largeur < 2 px : sans effet (aucune ouverture possible).
    Segmentation same = *seg0;
    CHECK(remove_thin_parts(same, 1) == 0);
    CHECK(same.labels == seg0->labels);
}

TEST_CASE("remove_thin_parts : une lamelle isolee dans le vide reste en place") {
    image::Image img = blank(20, 10); // transparent
    for (int x = 2; x < 18; ++x) {
        set_px(img, x, 5, 220, 30, 30);
    }
    const auto seg0 = segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg0.has_value());
    Segmentation seg = *seg0;
    CHECK(remove_thin_parts(seg, 3) == 0);
    CHECK(seg.region_count() == 1);
}

namespace {

// Nettoyage des petites régions tel qu'implémenté AVANT l'audit de
// performance 2026-09 (balayage complet de l'image par région), recopié
// comme référence d'équivalence.
void reference_small_region_cleanup(Segmentation& seg, int min_region_px) {
    const int w = seg.width;
    const int h = seg.height;
    const auto majority = [&](std::uint32_t label) -> std::optional<std::uint32_t> {
        std::map<std::uint32_t, std::size_t> counts;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                if (seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                               static_cast<std::size_t>(x)] != label) {
                    continue;
                }
                const auto visit = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) {
                        return;
                    }
                    const std::uint32_t other =
                        seg.labels[static_cast<std::size_t>(ny) * static_cast<std::size_t>(w) +
                                   static_cast<std::size_t>(nx)];
                    if (other != label && other != 0) {
                        ++counts[other];
                    }
                };
                visit(x - 1, y);
                visit(x + 1, y);
                visit(x, y - 1);
                visit(x, y + 1);
            }
        }
        if (counts.empty()) {
            return std::nullopt;
        }
        return std::max_element(counts.begin(), counts.end(),
                                [](const auto& a, const auto& b) { return a.second < b.second; })
            ->first;
    };
    std::vector<std::size_t> order;
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        if (seg.region_slots[s] &&
            seg.region_slots[s]->pixel_count < static_cast<std::size_t>(min_region_px)) {
            order.push_back(s);
        }
    }
    // Meme ordre total que la bibliotheque (taille puis numero de case).
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const auto ca = seg.region_slots[a]->pixel_count;
        const auto cb = seg.region_slots[b]->pixel_count;
        return ca != cb ? ca < cb : a < b;
    });
    for (const std::size_t s : order) {
        if (!seg.region_slots[s]) {
            continue;
        }
        const auto label = static_cast<std::uint32_t>(s + 1);
        const std::uint32_t target = majority(label).value_or(0);
        std::size_t changed = 0;
        for (auto& l : seg.labels) {
            if (l == label) {
                l = target;
                ++changed;
            }
        }
        if (target != 0) {
            seg.region_slots[target - 1]->pixel_count += changed;
        }
        seg.region_slots[s].reset();
    }
    // Puis réunion naïve des voisines de même couleur, jusqu'à stabilité (le plus petit
    // identifiant l'emporte).
    for (bool again = true; again;) {
        again = false;
        for (const auto& border : region_adjacency(seg)) {
            const auto keep = static_cast<std::uint32_t>(border.a.value);
            const auto gone = static_cast<std::uint32_t>(border.b.value);
            if (seg.region_slots[keep - 1]->rgb != seg.region_slots[gone - 1]->rgb) {
                continue;
            }
            std::replace(seg.labels.begin(), seg.labels.end(), gone, keep);
            seg.region_slots[keep - 1]->pixel_count += seg.region_slots[gone - 1]->pixel_count;
            seg.region_slots[gone - 1].reset();
            again = true;
            break; // les frontières ont changé
        }
    }
}

// Image bruitée déterministe : blocs de couleur + bruit pixel (beaucoup de
// petites régions en cascade) + quelques pixels transparents.
image::Image noisy_image(int w, int h, unsigned seed) {
    image::Image img = blank(w, h);
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int block = ((x / 7) + (y / 5)) % 4;
            std::uint8_t r = static_cast<std::uint8_t>(40 + 60 * block);
            std::uint8_t g = static_cast<std::uint8_t>(200 - 40 * block);
            std::uint8_t b = static_cast<std::uint8_t>(90 + 30 * ((x / 11) % 3));
            if (next() % 5 == 0) {
                r = static_cast<std::uint8_t>(next() % 256);
                g = static_cast<std::uint8_t>(next() % 256);
                b = static_cast<std::uint8_t>(next() % 256);
            }
            const std::uint8_t a = (next() % 97 == 0) ? 0 : 255;
            set_px(img, x, y, r, g, b, a);
        }
    }
    return img;
}

} // namespace

// Performance (docs/performance-audit.md §22) : une passe pour toutes les régions au lieu d'une
// passe sur l'image par région ; mêmes couleurs que `region_mean_color`.
TEST_CASE("couleurs moyennes en une passe : identiques a region_mean_color",
          "[segmentation][perf]") {
    const image::Image img = noisy_image(120, 90, 7u);
    const auto seg = segment(img, {.max_colors = 8, .min_region_px = 4, .smoothing_radius_px = 0});
    REQUIRE(seg.has_value());
    REQUIRE(seg->region_count() > 20);
    Segmentation fast = *seg;
    assign_region_mean_colors(fast, img);
    std::size_t changed = 0;
    for (std::size_t s = 0; s < seg->region_slots.size(); ++s) {
        REQUIRE(fast.region_slots[s].has_value() == seg->region_slots[s].has_value());
        if (!seg->region_slots[s]) {
            continue;
        }
        const auto mean = region_mean_color(*seg, img, seg->region_slots[s]->id);
        REQUIRE(mean.has_value());
        CHECK(fast.region_slots[s]->rgb == *mean);
        changed += *mean != seg->region_slots[s]->rgb ? 1 : 0;
    }
    CHECK(changed > 0); // le test compare bien des couleurs recalculées
    CHECK(fast.labels == seg->labels);
    // Image d'une autre taille : rien ne change.
    Segmentation untouched = *seg;
    assign_region_mean_colors(untouched, blank(10, 10));
    for (std::size_t s = 0; s < seg->region_slots.size(); ++s) {
        if (seg->region_slots[s]) {
            CHECK(untouched.region_slots[s]->rgb == seg->region_slots[s]->rgb);
        }
    }
}

TEST_CASE("nettoyage des petites regions : identique a l'implementation de reference",
          "[segmentation][perf]") {
    for (const auto [w, h, seed] :
         {std::tuple{64, 48, 1u}, std::tuple{120, 90, 7u}, std::tuple{200, 60, 42u}}) {
        const image::Image img = noisy_image(w, h, seed);
        for (const int minPx : {4, 16, 50}) {
            for (const int smoothing : {0, 1}) {
                INFO("image " << w << "x" << h << " graine " << seed << " min " << minPx
                              << " lissage " << smoothing);
                auto raw = segment(img, {.max_colors = 8,
                                         .min_region_px = 1, // aucun nettoyage
                                         .smoothing_radius_px = smoothing});
                REQUIRE(raw.has_value());
                reference_small_region_cleanup(*raw, minPx);
                const auto fast = segment(
                    img,
                    {.max_colors = 8, .min_region_px = minPx, .smoothing_radius_px = smoothing});
                REQUIRE(fast.has_value());
                CHECK(fast->labels == raw->labels);
                REQUIRE(fast->region_slots.size() == raw->region_slots.size());
                for (std::size_t s = 0; s < fast->region_slots.size(); ++s) {
                    REQUIRE(fast->region_slots[s].has_value() == raw->region_slots[s].has_value());
                    if (fast->region_slots[s]) {
                        CHECK(fast->region_slots[s]->pixel_count ==
                              raw->region_slots[s]->pixel_count);
                        CHECK(fast->region_slots[s]->rgb == raw->region_slots[s]->rgb);
                    }
                }
            }
        }
    }
}

// La clarté ne doit pas peser plus que la teinte : deux aplats de même L* et de teintes nettement
// différentes ne partagent pas une classe pendant que le dégradé de gris en occupe trois.
TEST_CASE("couleurs : deux teintes de meme clarte ne sont pas confondues") {
    image::Image img = blank(300, 300);
    for (int y = 0; y < 300; ++y) {
        for (int x = 0; x < 300; ++x) {
            if (y < 150) {
                const auto grey = static_cast<std::uint8_t>(10 + x * 235 / 299);
                set_px(img, x, y, grey, grey, grey);
            } else if (x < 150) {
                set_px(img, x, y, 150, 120, 118);
            } else {
                set_px(img, x, y, 112, 130, 142);
            }
        }
    }
    CHECK(std::abs(cielab_lightness({150, 120, 118}) - cielab_lightness({112, 130, 142})) < 1.5);
    const auto seg = segment(img, {.max_colors = 4, .min_region_px = 16});
    REQUIRE(seg.has_value());
    const auto warm = region_at(*seg, 75, 225);
    const auto cold = region_at(*seg, 225, 225);
    REQUIRE(warm.has_value());
    REQUIRE(cold.has_value());
    CHECK(seg->find(*warm)->rgb != seg->find(*cold)->rgb);
}

// 1000 x 1000 donne un pas de 50, diviseur de la largeur : un pas régulier ne lisait que les
// colonnes 0, 50, 100... et la bande rouge (colonnes 10 à 39) manquait à la palette.
TEST_CASE("palette : une bande verticale n'echappe pas a l'echantillonnage") {
    image::Image img = blank(1000, 1000);
    std::uint32_t state = 5;
    for (int y = 0; y < 1000; ++y) {
        for (int x = 0; x < 1000; ++x) {
            state = state * 1664525u + 1013904223u;
            const int n = static_cast<int>((state >> 16) % 25) - 12;
            const bool red = x >= 10 && x < 40;
            set_px(img, x, y, static_cast<std::uint8_t>(red ? 200 : 235 + n),
                   static_cast<std::uint8_t>(red ? 30 : 230 + n),
                   static_cast<std::uint8_t>(red ? 40 : 215 + n));
        }
    }
    const auto seg = segment(img, {.max_colors = 8, .min_region_px = 16, .smoothing_radius_px = 3});
    REQUIRE(seg.has_value());
    const auto band = region_at(*seg, 25, 500);
    REQUIRE(band.has_value());
    CHECK(cielab_delta_e(seg->find(*band)->rgb, {200, 30, 40}) < 5.0);
}

TEST_CASE("nettoyage : aucune frontiere entre deux regions voisines de meme couleur") {
    // Un trait bleu de 1 px coupe un aplat rouge en deux ; absorbé, il ne doit plus rien séparer.
    image::Image img = blank(41, 12);
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 41; ++x) {
            const bool line = x == 20;
            set_px(img, x, y, line ? 20 : 210, 30, line ? 210 : 30);
        }
    }
    const auto seg = segment(img, {.max_colors = 2, .min_region_px = 16});
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 1);
    REQUIRE(region_at(*seg, 0, 0).has_value());
    CHECK(seg->find(*region_at(*seg, 0, 0))->pixel_count == 41u * 12u);

    const auto noisy = segment(noisy_image(200, 160, 42u), {.max_colors = 6, .min_region_px = 16});
    REQUIRE(noisy.has_value());
    std::size_t useless = 0;
    for (const auto& border : region_adjacency(*noisy)) {
        useless += noisy->find(border.a)->rgb == noisy->find(border.b)->rgb ? 1 : 0;
    }
    CHECK(useless == 0);
}

TEST_CASE("merge_small_regions : taille effective = pixels - poids x frontiere") {
    // Bande verte 2x5 px (10 px) dans le rouge : 14 arêtes de frontière.
    std::vector<std::pair<int, int>> green;
    for (int y = 2; y < 7; ++y) {
        green.emplace_back(5, y);
        green.emplace_back(6, y);
    }
    const auto seg0 = segment(halves_with(green), {.max_colors = 3, .min_region_px = 1});
    REQUIRE(seg0.has_value());
    Segmentation plain = *seg0;
    CHECK(merge_small_regions(plain, 8) == 0); // 10 px >= 8
    Segmentation weighted = *seg0;
    // 10 - 7 + 1 = 4 px effectifs (le polygone vectorisé fait 1 x 4 px) < 8.
    CHECK(merge_small_regions(weighted, 8, std::nullopt, 0.5) == 1);
}

TEST_CASE("aides de selection : regions, couleur, voisines, cadre") {
    const auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = *region_at(*seg, 1, 1);
    const auto green = *region_at(*seg, 6, 1);
    const auto blue = *region_at(*seg, 1, 6);
    const auto yellow = *region_at(*seg, 6, 6);

    CHECK(all_regions(*seg).size() == 4);
    CHECK(regions_with_color(*seg, seg->find(red)->rgb) == std::vector<RegionId>{red});
    CHECK(regions_with_color(*seg, {1, 2, 3}).empty());

    // Chaque quadrant touche deux voisins (4-connexite), 4 aretes communes chacun.
    const auto n = neighbors_of(*seg, red);
    CHECK(n.size() == 2);
    CHECK(std::find(n.begin(), n.end(), green) != n.end());
    CHECK(std::find(n.begin(), n.end(), blue) != n.end());
    CHECK(std::find(n.begin(), n.end(), yellow) == n.end()); // en diagonale seulement

    // Cadre : un seul quadrant, deux quadrants, tout ; coordonnees inversees ou hors image.
    CHECK(regions_in_rect(*seg, 0, 0, 2, 2) == std::vector<RegionId>{red});
    CHECK(regions_in_rect(*seg, 2, 2, 5, 2).size() == 2);
    CHECK(regions_in_rect(*seg, 7, 7, 0, 0).size() == 4);
    CHECK(regions_in_rect(*seg, -50, -50, 100, 100).size() == 4);
    CHECK(regions_in_rect(*seg, 20, 20, 30, 30).empty());
}

TEST_CASE("couleur moyenne d'une region dans l'image d'origine") {
    const image::Image original = quadrants();
    auto seg = segment(original, {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = *region_at(*seg, 1, 1);
    const auto mean = region_mean_color(*seg, original, red);
    REQUIRE(mean.has_value());
    CHECK((*mean == std::array<std::uint8_t, 3>{220, 30, 30}));

    // Recolorer puis revenir a la couleur d'origine par la couleur moyenne.
    REQUIRE(recolor_region(*seg, red, {0, 0, 0}).has_value());
    CHECK((seg->find(red)->rgb == std::array<std::uint8_t, 3>{0, 0, 0}));
    CHECK(recolor_region(*seg, red, *mean).has_value());
    CHECK((seg->find(red)->rgb == *mean));

    image::Image wrongSize = blank(3, 3);
    CHECK_FALSE(region_mean_color(*seg, wrongSize, red).has_value());
    CHECK_FALSE(region_mean_color(*seg, original, RegionId{99}).has_value());
}

TEST_CASE("carte avec plusieurs regions eclaircies") {
    const auto seg = segment(quadrants(), {.max_colors = 4, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = *region_at(*seg, 1, 1);
    const auto green = *region_at(*seg, 6, 1);
    const auto plain = render_map(*seg, std::nullopt);
    const auto both = render_map_multi(*seg, {red, green});
    const auto onlyRed = render_map_multi(*seg, {red});
    CHECK(onlyRed.rgba == render_map(*seg, red).rgba); // meme eclaircissement qu'une seule
    const auto px = [&](const image::Image& m, int x, int y) {
        return m.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(m.width) +
                       static_cast<std::size_t>(x)) *
                          4 +
                      1];
    };
    CHECK(px(both, 1, 1) > px(plain, 1, 1));  // rouge eclairci
    CHECK(px(both, 6, 1) > px(plain, 6, 1));  // vert eclairci
    CHECK(px(both, 1, 6) == px(plain, 1, 6)); // bleu inchange
    CHECK(px(both, 6, 6) == px(plain, 6, 6)); // jaune inchange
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

TEST_CASE("segmentation : meme resultat avec un seul fil et avec plusieurs") {
    const auto img = noisy_image(160, 120, 4242u);
    for (const int smoothing : {0, 3}) {
        const SegmentationOptions options{
            .max_colors = 8, .min_region_px = 16, .smoothing_radius_px = smoothing};
        Result<Segmentation> single = fail(ErrorCategory::Internal, "non calcule");
        Result<Segmentation> many = fail(ErrorCategory::Internal, "non calcule");
        {
            const ThreadCountOverride one("1");
            single = segment(img, options);
        }
        {
            const ThreadCountOverride eight("8");
            many = segment(img, options);
        }
        REQUIRE(single.has_value());
        REQUIRE(many.has_value());
        CHECK(single->labels == many->labels);
        REQUIRE(single->region_slots.size() == many->region_slots.size());
        for (std::size_t s = 0; s < single->region_slots.size(); ++s) {
            REQUIRE(single->region_slots[s].has_value() == many->region_slots[s].has_value());
            if (single->region_slots[s]) {
                CHECK(single->region_slots[s]->id == many->region_slots[s]->id);
                CHECK(single->region_slots[s]->rgb == many->region_slots[s]->rgb);
                CHECK(single->region_slots[s]->pixel_count == many->region_slots[s]->pixel_count);
            }
        }
    }
}

TEST_CASE("segmentation : deux segment() concurrents donnent chacun le resultat isole") {
    // HP-QA-012 : cv::kmeans lit l'etat RNG par fil d'OpenCV ; la graine fixee par un appel ne
    // doit ni dependre ni perturber un appel simultane sur un autre fil.
    const auto imgA = noisy_image(160, 120, 4242u);
    const auto imgB = noisy_image(140, 100, 777u);
    const SegmentationOptions options{.max_colors = 8, .min_region_px = 16};
    const auto isolatedA = segment(imgA, options);
    const auto isolatedB = segment(imgB, options);
    REQUIRE(isolatedA.has_value());
    REQUIRE(isolatedB.has_value());

    for (int round = 0; round < 4; ++round) {
        Result<Segmentation> a = fail(ErrorCategory::Internal, "non calcule");
        Result<Segmentation> b = fail(ErrorCategory::Internal, "non calcule");
        Result<Segmentation> a2 = fail(ErrorCategory::Internal, "non calcule");
        std::thread ta([&] { a = segment(imgA, options); });
        std::thread tb([&] { b = segment(imgB, options); });
        std::thread ta2([&] { a2 = segment(imgA, options); });
        ta.join();
        tb.join();
        ta2.join();
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(a2.has_value());
        CHECK(a->labels == isolatedA->labels);
        CHECK(a2->labels == isolatedA->labels);
        CHECK(b->labels == isolatedB->labels);
    }
}

namespace {

// Rouge à gauche (1), bleu à droite (2) ; un îlot 2x2 (3) en haut, au bord de la zone rouge : il
// partage 4 arêtes avec le rouge et 2 avec le bleu, mais sa couleur est proche du bleu.
Segmentation island_scene() {
    Segmentation seg;
    seg.width = 12;
    seg.height = 6;
    seg.labels.assign(72, 0);
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 12; ++x) {
            seg.labels[static_cast<std::size_t>(y * 12 + x)] = x < 6 ? 1U : 2U;
        }
    }
    for (int y = 0; y < 2; ++y) {
        for (int x = 4; x < 6; ++x) {
            seg.labels[static_cast<std::size_t>(y * 12 + x)] = 3U;
        }
    }
    seg.region_slots.resize(3);
    seg.region_slots[0] = Region{RegionId{1}, {200, 30, 30}, 32};
    seg.region_slots[1] = Region{RegionId{2}, {15, 101, 186}, 36};
    seg.region_slots[2] = Region{RegionId{3}, {20, 90, 200}, 4};
    return seg;
}

} // namespace

TEST_CASE("cielab_delta_e : nul pour la meme couleur, grand entre rouge et bleu") {
    CHECK(cielab_delta_e({10, 20, 30}, {10, 20, 30}) == 0.0);
    CHECK(cielab_delta_e({200, 30, 30}, {15, 101, 186}) > 50.0);
    CHECK(cielab_delta_e({20, 90, 200}, {15, 101, 186}) < 20.0);
    // Symétrique.
    CHECK(cielab_delta_e({1, 2, 3}, {200, 100, 50}) == cielab_delta_e({200, 100, 50}, {1, 2, 3}));
}

TEST_CASE("ilot : voisine de couleur la plus proche, pas de plus longue frontiere") {
    // Par frontière : le rouge (4 arêtes contre 2).
    auto byBorder = island_scene();
    CHECK(merge_small_regions(byBorder, 10) == 1);
    CHECK(byBorder.labels[4] == 1U);
    // Par couleur : le bleu.
    auto byColour = island_scene();
    CHECK(merge_small_regions(byColour, 10, std::nullopt, 0.0, MergeTarget::ClosestColour) == 1);
    CHECK(byColour.labels[4] == 2U);
    CHECK_FALSE(byColour.region_slots[2].has_value());
    CHECK(byColour.region_slots[1]->pixel_count == 40);
    CHECK(byColour.region_slots[0]->pixel_count == 32);
    // La région absorbante garde sa couleur.
    CHECK(byColour.region_slots[1]->rgb == std::array<std::uint8_t, 3>{15, 101, 186});
}

TEST_CASE("ilot : ecart de couleur maximal refuse une voisine trop eloignee") {
    auto seg = island_scene();
    seg.region_slots[2]->rgb = {120, 120, 120}; // gris : loin des deux voisines
    CHECK(merge_small_regions(seg, 10, std::nullopt, 0.0, MergeTarget::ClosestColour, 5.0) == 0);
    CHECK(seg.labels[4] == 3U);
    CHECK(seg.region_slots[2].has_value());
    // Sans limite : fusionné quand même.
    CHECK(merge_small_regions(seg, 10, std::nullopt, 0.0, MergeTarget::ClosestColour, 0.0) == 1);
}

TEST_CASE("ilot : une grande region n'est jamais fusionnee, le fond ignore n'absorbe pas") {
    auto big = island_scene();
    CHECK(merge_small_regions(big, 3, std::nullopt, 0.0, MergeTarget::ClosestColour) == 0);
    auto excluded = island_scene();
    // Le bleu est le fond ignoré : l'îlot se rabat sur le rouge malgré la couleur.
    CHECK(merge_small_regions(excluded, 10, std::array<std::uint8_t, 3>{15, 101, 186}, 0.0,
                              MergeTarget::ClosestColour) == 1);
    CHECK(excluded.labels[4] == 1U);
}

TEST_CASE("ilot : resultat deterministe") {
    auto a = island_scene();
    auto b = island_scene();
    (void)merge_small_regions(a, 10, std::nullopt, 0.0, MergeTarget::ClosestColour);
    (void)merge_small_regions(b, 10, std::nullopt, 0.0, MergeTarget::ClosestColour);
    CHECK(a.labels == b.labels);
}

// ---------------------------------------------------------------------------------------------
// HP-PERF-015 : le lissage ne doit plus allouer une carte de densite par classe ; les etiquettes
// doivent rester identiques octet pour octet. Les empreintes ci-dessous ont ete figees AVANT la
// refonte (algorithme a k cartes), puis regenerees avec SEG-COLOR-01 (2026-12-21) : le lissage n'a
// pas change, mais les classes qu'il recoit (clarte a l'echelle, echantillonnage) et la reunion des
// voisines de meme couleur, si.
namespace {

image::Image perf015_image(int w, int h, std::uint32_t seed) {
    image::Image img = blank(w, h);
    std::uint32_t s = seed;
    const auto next = [&s]() {
        s = s * 1664525u + 1013904223u;
        return s >> 16;
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // Bandes diagonales + bruit fort : beaucoup de frontieres a voter.
            const int band = ((x + 2 * y) / 7) % 5;
            const int base = band * 50;
            const auto n = static_cast<int>(next() % 61) - 30;
            const auto c = [&](int off) {
                return static_cast<std::uint8_t>(std::clamp(base + off + n, 0, 255));
            };
            const bool transparent = (x * 7 + y * 3) % 41 == 0;
            set_px(img, x, y, c(0), c(40), c(90), transparent ? 0 : 255);
        }
    }
    return img;
}

std::uint64_t hash_labels(const Segmentation& seg) {
    std::uint64_t h = 1469598103934665603ull;
    for (const auto l : seg.labels) {
        h = (h ^ static_cast<std::uint64_t>(l)) * 1099511628211ull;
    }
    return (h ^ seg.region_count()) * 1099511628211ull;
}

} // namespace

TEST_CASE("lissage : etiquettes figees pour plusieurs tailles, classes et rayons") {
    struct Case {
        int w, h, colors, radius;
        std::uint64_t expected;
    };
    const Case cases[] = {
        {37, 29, 2, 1, 10830033193112100740ull},   {64, 64, 4, 2, 9186087699569188511ull},
        {130, 97, 8, 3, 15971626049897821524ull},  {200, 150, 16, 2, 17780903014395853975ull},
        {90, 300, 32, 5, 15026001178749602845ull}, {150, 150, 64, 4, 9339690886663535487ull},
        {20, 20, 5, 30, 11442600856838109306ull},
    };
    for (const auto& c : cases) {
        const auto seg =
            segment(perf015_image(c.w, c.h, 77u + static_cast<std::uint32_t>(c.w)),
                    {.max_colors = c.colors, .min_region_px = 3, .smoothing_radius_px = c.radius});
        REQUIRE(seg.has_value());
        INFO("w=" << c.w << " h=" << c.h << " k=" << c.colors << " r=" << c.radius);
        CHECK(hash_labels(*seg) == c.expected);
    }
}

TEST_CASE("lissage avec masque de detail : etiquettes figees") {
    struct Case {
        int w, h, colors, radius, detailRadius;
        std::uint64_t expected;
    };
    const Case cases[] = {
        {64, 64, 4, 3, 0, 1486903182624322780ull},
        {130, 97, 8, 4, 1, 15101202672321412996ull},
        {150, 120, 24, 5, 2, 11540444575950327152ull},
        {40, 33, 6, 40, 3, 15478927366354645472ull},
    };
    for (const auto& c : cases) {
        DetailMask mask;
        mask.width = c.w;
        mask.height = c.h;
        mask.weights.assign(static_cast<std::size_t>(c.w) * static_cast<std::size_t>(c.h), 0);
        for (int y = 0; y < c.h; ++y) {
            for (int x = 0; x < c.w; ++x) {
                // Degrade horizontal : zones d'aplat, de detail et de melange.
                mask.weights[static_cast<std::size_t>(y) * static_cast<std::size_t>(c.w) +
                             static_cast<std::size_t>(x)] =
                    static_cast<std::uint8_t>((x * 255) / std::max(1, c.w - 1));
            }
        }
        const auto seg = segment(perf015_image(c.w, c.h, 5u + static_cast<std::uint32_t>(c.h)),
                                 {.max_colors = c.colors,
                                  .min_region_px = 3,
                                  .smoothing_radius_px = c.radius,
                                  .detail_mask = &mask,
                                  .detail_smoothing_radius_px = c.detailRadius});
        REQUIRE(seg.has_value());
        INFO("w=" << c.w << " h=" << c.h << " k=" << c.colors << " r=" << c.radius);
        CHECK(hash_labels(*seg) == c.expected);
    }
}

// Banc manuel (cache) : `test_segmentation "[.perf015]"`. Mesure le temps de segment() avec
// lissage ; la memoire des cartes de densite est estimee analytiquement dans la roadmap.
TEST_CASE("banc lissage : temps de segment() avec k classes", "[.perf015]") {
    for (const int colors : {8, 32, 64}) {
        const auto img = perf015_image(1600, 1200, 99u);
        const auto t0 = std::chrono::steady_clock::now();
        const auto seg =
            segment(img, {.max_colors = colors, .min_region_px = 3, .smoothing_radius_px = 3});
        const auto t1 = std::chrono::steady_clock::now();
        REQUIRE(seg.has_value());
        WARN("PERF k=" << colors << " "
                       << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count()
                       << " ms");
    }
}

// --- HP-AUTO-015 : pixels de transition des bords flous ---------------------------------------

namespace {

constexpr std::array<std::uint8_t, 3> kCream{235, 225, 200};
constexpr std::array<std::uint8_t, 3> kRed{200, 30, 40};

// Distance signée (px) au bord d'un rectangle [x0, x1] x [y0, y1] (négative dedans).
double box_sdf(double px, double py, double x0, double y0, double x1, double y1) {
    const double cx = (x0 + x1) / 2.0;
    const double cy = (y0 + y1) / 2.0;
    const double qx = std::abs(px - cx) - (x1 - x0) / 2.0;
    const double qy = std::abs(py - cy) - (y1 - y0) / 2.0;
    const double outside = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0));
    return outside + std::min(std::max(qx, qy), 0.0);
}

// Logo synthétique à bords flous : fond crème, un disque rouge (centre (70, 50), rayon 25) et un
// carré rouge [10, 35] x [85, 110], bords en rampe linéaire de 4 px (flou d'export anticrénelé).
constexpr double kDiskCx = 70.0;
constexpr double kDiskCy = 50.0;
constexpr double kDiskR = 25.0;
constexpr double kPi = 3.14159265358979;

image::Image blurred_logo() {
    image::Image img = blank(120, 120);
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double dDisk = std::hypot(px - kDiskCx, py - kDiskCy) - kDiskR;
            const double dBox = box_sdf(px, py, 10.0, 85.0, 35.0, 110.0);
            const double d = std::min(dDisk, dBox);
            const double s = std::clamp(0.5 - d / 4.0, 0.0, 1.0); // part de rouge
            const auto mix = [&](std::size_t ch) {
                return static_cast<std::uint8_t>(
                    std::lround(kCream[ch] + s * (static_cast<double>(kRed[ch]) - kCream[ch])));
            };
            set_px(img, x, y, mix(0), mix(1), mix(2));
        }
    }
    return img;
}

} // namespace

TEST_CASE("transition pixels: blurred logo leaves no thin halo region") {
    const auto img = blurred_logo();
    const SegmentationOptions plain{.max_colors = 4, .min_region_px = 16};

    // Sans traitement : les mélanges forment des classes intermédiaires (régions-liserés).
    const auto before = segment(img, plain);
    REQUIRE(before.has_value());
    CHECK(before->region_count() > 3);

    SegmentationOptions fixed = plain;
    fixed.transition_pixels = TransitionPixelOptions{};
    const auto after = segment(img, fixed);
    REQUIRE(after.has_value());
    // Fond, disque, carré : rien d'autre, et chaque région porte la couleur d'un aplat.
    CHECK(after->region_count() == 3);
    for (const auto& slot : after->region_slots) {
        if (!slot) {
            continue;
        }
        const double toCream = cielab_delta_e(slot->rgb, kCream);
        const double toRed = cielab_delta_e(slot->rgb, kRed);
        CHECK(std::min(toCream, toRed) < 8.0);
    }

    // Perte de surface : écart d'aire / périmètre = déplacement moyen du bord. À 0,1 mm/px, la
    // tolérance de 0,3 mm vaut 3 px.
    constexpr double kMmPerPx = 0.1;
    const auto disk = region_at(*after, static_cast<int>(kDiskCx), static_cast<int>(kDiskCy));
    REQUIRE(disk.has_value());
    const double diskArea = kPi * kDiskR * kDiskR;
    const double diskShiftMm =
        std::abs(static_cast<double>(after->find(*disk)->pixel_count) - diskArea) /
        (2.0 * kPi * kDiskR) * kMmPerPx;
    CHECK(diskShiftMm <= 0.3);
    const auto box = region_at(*after, 22, 97);
    REQUIRE(box.has_value());
    const double boxShiftMm =
        std::abs(static_cast<double>(after->find(*box)->pixel_count) - 25.0 * 25.0) / 100.0 *
        kMmPerPx;
    CHECK(boxShiftMm <= 0.3);
}

TEST_CASE("transition pixels: a genuine thin stroke of another colour is kept") {
    // Trait bleu net de 2 px entre un aplat crème et un aplat rouge : pas un mélange des deux.
    image::Image img = blank(60, 40);
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            if (x == 29 || x == 30) {
                set_px(img, x, y, 30, 60, 200);
            } else if (x < 29) {
                set_px(img, x, y, kCream[0], kCream[1], kCream[2]);
            } else {
                set_px(img, x, y, kRed[0], kRed[1], kRed[2]);
            }
        }
    }
    SegmentationOptions options{.max_colors = 3, .min_region_px = 4};
    options.transition_pixels = TransitionPixelOptions{};
    const auto seg = segment(img, options);
    REQUIRE(seg.has_value());
    CHECK(seg->region_count() == 3);
    const auto stroke = region_at(*seg, 29, 20);
    REQUIRE(stroke.has_value());
    CHECK(seg->find(*stroke)->pixel_count == 80u);
}

// --- HP-AUTO-016 : frange alpha -----------------------------------------------------------------

namespace {

// Deux carrés accolés (rouge x [10,40) et bleu x [40,70), y [10,50)) sur fond transparent,
// exportés avec une frange : couture semi-transparente (alpha 90) en x = 40, rayure translucide
// (alpha 100) dans le rouge en y = 30, anneau extérieur prémultiplié (alpha 160 puis 60).
image::Image soft_alpha_logo() {
    image::Image img = blank(80, 60);
    const auto premul = [](std::uint8_t c, std::uint8_t a) {
        return static_cast<std::uint8_t>(c * a / 255);
    };
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            const int cx = std::clamp(x, 10, 69);
            const int cy = std::clamp(y, 10, 49);
            const bool left = cx < 40;
            const std::uint8_t r = left ? 200 : 30;
            const std::uint8_t g = left ? 30 : 60;
            const std::uint8_t b = left ? 40 : 200;
            const int ring = std::max(std::abs(x - cx), std::abs(y - cy));
            if (ring == 0) {
                if (x == 40) {
                    set_px(img, x, y, 115, 45, 120, 90); // couture
                } else if (y == 30 && x >= 12 && x < 38) {
                    set_px(img, x, y, r, g, b, 100); // rayure translucide
                } else {
                    set_px(img, x, y, r, g, b, 255);
                }
            } else if (ring == 1) {
                set_px(img, x, y, premul(r, 160), premul(g, 160), premul(b, 160), 160);
            } else if (ring == 2) {
                set_px(img, x, y, premul(r, 60), premul(g, 60), premul(b, 60), 60);
            }
        }
    }
    return img;
}

// Pixels de fond (label 0) non reliés au bord de l'image en 4-connexité : les trous.
std::size_t hole_pixels(const Segmentation& seg) {
    std::vector<char> reached(seg.labels.size(), 0);
    std::deque<std::pair<int, int>> queue;
    const auto push = [&](int x, int y) {
        const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                       static_cast<std::size_t>(x);
        if (seg.labels[i] == 0 && reached[i] == 0) {
            reached[i] = 1;
            queue.emplace_back(x, y);
        }
    };
    for (int x = 0; x < seg.width; ++x) {
        push(x, 0);
        push(x, seg.height - 1);
    }
    for (int y = 0; y < seg.height; ++y) {
        push(0, y);
        push(seg.width - 1, y);
    }
    while (!queue.empty()) {
        const auto [x, y] = queue.front();
        queue.pop_front();
        if (x > 0) {
            push(x - 1, y);
        }
        if (y > 0) {
            push(x, y - 1);
        }
        if (x + 1 < seg.width) {
            push(x + 1, y);
        }
        if (y + 1 < seg.height) {
            push(x, y + 1);
        }
    }
    std::size_t holes = 0;
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        if (seg.labels[i] == 0 && reached[i] == 0) {
            ++holes;
        }
    }
    return holes;
}

} // namespace

TEST_CASE("alpha fringe: soft edged PNG leaves neither hole nor empty band") {
    const auto img = soft_alpha_logo();
    const SegmentationOptions plain{.max_colors = 4, .min_region_px = 4};

    // Seuil dur historique : la couture est une bande vide, la rayure coupe le rouge en deux.
    const auto before = segment(img, plain);
    REQUIRE(before.has_value());
    CHECK_FALSE(region_at(*before, 40, 30).has_value());
    CHECK_FALSE(region_at(*before, 20, 30).has_value());

    SegmentationOptions fringe = plain;
    fringe.alpha_fringe = AlphaFringeOptions{};
    const auto after = segment(img, fringe);
    REQUIRE(after.has_value());
    CHECK(hole_pixels(*after) == 0u);
    // Aucune bande vide : toute la forme (anneau d'alpha >= 128 compris) est couverte.
    std::size_t uncovered = 0;
    for (int y = 9; y <= 50; ++y) {
        for (int x = 9; x <= 70; ++x) {
            if (!region_at(*after, x, y).has_value()) {
                ++uncovered;
            }
        }
    }
    CHECK(uncovered == 0u);
    // La silhouette ne grossit pas : l'anneau d'alpha 60 reste du fond.
    CHECK_FALSE(region_at(*after, 8, 30).has_value());
    CHECK_FALSE(region_at(*after, 71, 30).has_value());
    // Deux régions, aux couleurs franches (pas de liseré sombre prémultiplié).
    CHECK(after->region_count() == 2);
    const auto red = region_at(*after, 20, 20);
    const auto blue = region_at(*after, 60, 20);
    REQUIRE(red.has_value());
    REQUIRE(blue.has_value());
    CHECK(*red != *blue);
    CHECK(region_at(*after, 20, 30) == red);
    CHECK(region_at(*after, 9, 9) == red);
    CHECK(region_at(*after, 70, 50) == blue);
    CHECK(cielab_delta_e(after->find(*red)->rgb, {200, 30, 40}) < 8.0);
    CHECK(cielab_delta_e(after->find(*blue)->rgb, {30, 60, 200}) < 8.0);
}

TEST_CASE("alpha fringe: opacity threshold is adjustable") {
    const auto img = soft_alpha_logo();
    SegmentationOptions options{.max_colors = 4, .min_region_px = 4};
    options.alpha_threshold = 64;
    const auto seg = segment(img, options);
    REQUIRE(seg.has_value());
    CHECK(region_at(*seg, 40, 30).has_value());      // couture d'alpha 90 retenue
    CHECK(region_at(*seg, 20, 30).has_value());      // rayure d'alpha 100 retenue
    CHECK_FALSE(region_at(*seg, 8, 30).has_value()); // alpha 60 : fond
}

TEST_CASE("transition pixels and alpha fringe: same labels with one and eight threads") {
    std::vector<std::pair<image::Image, SegmentationOptions>> cases;
    SegmentationOptions a{.max_colors = 4, .min_region_px = 16, .smoothing_radius_px = 1};
    a.transition_pixels = TransitionPixelOptions{};
    cases.emplace_back(blurred_logo(), a);
    SegmentationOptions b{.max_colors = 4, .min_region_px = 4};
    b.alpha_fringe = AlphaFringeOptions{};
    b.transition_pixels = TransitionPixelOptions{};
    cases.emplace_back(soft_alpha_logo(), b);
    for (const auto& [img, options] : cases) {
        Result<Segmentation> single = fail(ErrorCategory::Internal, "non calcule");
        Result<Segmentation> many = fail(ErrorCategory::Internal, "non calcule");
        {
            const ThreadCountOverride one("1");
            single = segment(img, options);
        }
        {
            const ThreadCountOverride eight("8");
            many = segment(img, options);
        }
        REQUIRE(single.has_value());
        REQUIRE(many.has_value());
        CHECK(single->labels == many->labels);
        CHECK(single->region_count() == many->region_count());
    }
}
