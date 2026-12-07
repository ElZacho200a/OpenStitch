// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stop_token>
#include <string>

#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/vectorization/vectorize.hpp"

using namespace openstitch;
using namespace openstitch::vectorization;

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

// Image 20x20 : anneau rouge (carre exterieur 16x16, trou 6x6) sur fond blanc.
image::Image ring_image() {
    image::Image img;
    img.width = 20;
    img.height = 20;
    img.rgba.assign(20 * 20 * 4, 0);
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 20; ++x) {
            const bool inOuter = (x >= 2 && x < 18 && y >= 2 && y < 18);
            const bool inHole = (x >= 7 && x < 13 && y >= 7 && y < 13);
            if (inOuter && !inHole) {
                set_px(img, x, y, 220, 30, 30);
            } else {
                set_px(img, x, y, 250, 250, 250);
            }
        }
    }
    return img;
}

} // namespace

TEST_CASE("anneau -> un PathSet avec exterieur et un trou") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());

    // La region rouge est celle du pixel (2,2).
    const auto red = segmentation::region_at(*seg, 2, 2);
    REQUIRE(red.has_value());

    const VectorizeOptions options{.mm_per_px = Millimeters{1.0},
                                   .simplify_tolerance = Micrometers{0}};
    const auto sets = vectorize_region(*seg, *red, options);
    REQUIRE(sets.has_value());
    REQUIRE(sets->size() == 1);
    REQUIRE((*sets)[0].holes.size() == 1);
    CHECK(std::abs(geometry::signed_area_um2((*sets)[0].outer)) == 256'000'000.0);
    CHECK(std::abs(geometry::signed_area_um2((*sets)[0].holes[0])) == 36'000'000.0);
    CHECK(geometry::path_set_area_um2((*sets)[0]) == 220'000'000.0);
    CHECK((*sets)[0].outer.nodes.size() == 4);
}

TEST_CASE("coordonnees physiques : centre de l'image = origine, Y vers le haut") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = segmentation::region_at(*seg, 2, 2);
    REQUIRE(red.has_value());

    const auto sets = vectorize_region(
        *seg, *red, {.mm_per_px = Millimeters{1.0}, .simplify_tolerance = Micrometers{200}});
    REQUIRE(sets.has_value());

    // L'anneau est centre : ses bornes doivent etre symetriques autour de 0,
    // et contenues dans la moitie de l'image (10 mm).
    std::int32_t minX = INT32_MAX, maxX = INT32_MIN, minY = INT32_MAX, maxY = INT32_MIN;
    for (const auto& n : (*sets)[0].outer.nodes) {
        minX = std::min(minX, n.pos.x.value);
        maxX = std::max(maxX, n.pos.x.value);
        minY = std::min(minY, n.pos.y.value);
        maxY = std::max(maxY, n.pos.y.value);
    }
    CHECK(minX == -maxX);
    CHECK(minY == -maxY);
    CHECK(maxX < 10'000);
    CHECK(maxY < 10'000);
}

TEST_CASE("region inexistante -> erreur interne propre") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    CHECK_FALSE(vectorize_region(*seg, RegionId{9999}, {}).has_value());
}

TEST_CASE("deux morceaux de meme region... deviennent deux PathSet") {
    // Deux carres rouges disjoints de la MEME couleur : deux regions
    // distinctes, chacune vectorisee separement produit un PathSet.
    image::Image img;
    img.width = 16;
    img.height = 8;
    img.rgba.assign(16 * 8 * 4, 0);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool left = (x >= 1 && x < 6 && y >= 1 && y < 7);
            const bool right = (x >= 10 && x < 15 && y >= 1 && y < 7);
            set_px(img, x, y, (left || right) ? 220 : 250, (left || right) ? 30 : 250,
                   (left || right) ? 30 : 250);
        }
    }
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto a = segmentation::region_at(*seg, 2, 2);
    const auto b = segmentation::region_at(*seg, 12, 2);
    REQUIRE((a && b));
    CHECK(*a != *b); // deux regions distinctes malgre la meme couleur (§4.3)

    const auto setsA = vectorize_region(*seg, *a, {.mm_per_px = Millimeters{1.0}});
    REQUIRE(setsA.has_value());
    CHECK(setsA->size() == 1);
}

namespace {

// Disque rouge de rayon `r` px (anneau si `hole` > 0) sur fond blanc.
image::Image disc_image(int size, int r, int hole) {
    image::Image img;
    img.width = size;
    img.height = size;
    img.rgba.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4, 0);
    const double c = (size - 1) / 2.0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double d = std::hypot(x - c, y - c);
            if (d <= r && d >= hole) {
                set_px(img, x, y, 220, 30, 30);
            } else {
                set_px(img, x, y, 250, 250, 250);
            }
        }
    }
    return img;
}

std::size_t total_nodes(const std::vector<geometry::PathSet>& sets) {
    std::size_t n = 0;
    for (const auto& s : sets) {
        n += s.outer.nodes.size();
        for (const auto& h : s.holes) {
            n += h.nodes.size();
        }
    }
    return n;
}

bool has_curve(const std::vector<geometry::PathSet>& sets) {
    return std::any_of(sets.begin(), sets.end(), [](const geometry::PathSet& set) {
        return std::any_of(set.outer.nodes.begin(), set.outer.nodes.end(),
                           [](const auto& node) { return node.tan_out.has_value(); });
    });
}

} // namespace

TEST_CASE("courbes : un disque tient en 3 fois moins de noeuds, aire conservee") {
    const auto seg =
        segmentation::segment(disc_image(240, 100, 0), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = segmentation::region_at(*seg, 120, 120);
    REQUIRE(red.has_value());

    const VectorizeOptions exact{.mm_per_px = Millimeters{0.2646}};
    const auto a = vectorize_region(*seg, *red, exact);
    REQUIRE(a.has_value());
    CHECK_FALSE(has_curve(*a));
    // Toute la plage du curseur de Studio doit agir (1,5 px par defaut, jusqu'a 10 px).
    for (const int toleranceUm : {400, 800, 2646}) {
        auto curved = exact;
        curved.curve_tolerance = Micrometers{toleranceUm};
        const auto b = vectorize_region(*seg, *red, curved);
        REQUIRE(b.has_value());
        REQUIRE(b->size() == 1);
        CHECK(has_curve(*b));
        CHECK(total_nodes(*b) * 3 <= total_nodes(*a));
        const double area = geometry::path_set_area_um2((*a)[0]);
        CHECK(std::abs(geometry::path_set_area_um2((*b)[0]) - area) < 0.02 * area);
    }
}

TEST_CASE("tolerance polygonale : sur demande, moins de noeuds, forme conservee") {
    const auto seg =
        segmentation::segment(disc_image(240, 100, 50), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = segmentation::region_at(*seg, 120, 20);
    REQUIRE(red.has_value());

    VectorizeOptions options{.mm_per_px = Millimeters{0.2646},
                             .simplify_tolerance = Micrometers{400}};
    const auto exact = vectorize_region(*seg, *red, options);
    options.simplify_polygons = true;
    const auto reduced = vectorize_region(*seg, *red, options);
    REQUIRE(exact.has_value());
    REQUIRE(reduced.has_value());
    REQUIRE(reduced->size() == 1);
    CHECK((*reduced)[0].holes.size() == 1);
    CHECK_FALSE(has_curve(*reduced));
    CHECK(total_nodes(*reduced) * 3 <= total_nodes(*exact));
    const double area = geometry::path_set_area_um2((*exact)[0]);
    CHECK(std::abs(geometry::path_set_area_um2((*reduced)[0]) - area) <= 0.08 * area);
}

TEST_CASE("courbes : un trait d'un pixel reste exact") {
    segmentation::Segmentation seg;
    seg.width = 40;
    seg.height = 40;
    seg.labels.assign(40 * 40, 0u);
    for (int i = 2; i < 38; ++i) { // escalier diagonal d'un pixel de large
        seg.labels[static_cast<std::size_t>(i * 40 + i)] = 1u;
        seg.labels[static_cast<std::size_t>(i * 40 + i + 1)] = 1u;
    }
    segmentation::Region region;
    region.id = RegionId{1};
    region.pixel_count = 72;
    seg.region_slots.push_back(region);

    const VectorizeOptions exact{.mm_per_px = Millimeters{1.0}};
    auto curved = exact;
    curved.curve_tolerance = Micrometers{3000};
    const auto a = vectorize_region(seg, RegionId{1}, exact);
    const auto b = vectorize_region(seg, RegionId{1}, curved);
    auto reduced = exact;
    reduced.simplify_polygons = true;
    reduced.simplify_tolerance = Micrometers{2000};
    const auto c = vectorize_region(seg, RegionId{1}, reduced);
    REQUIRE(c.has_value());
    REQUIRE(a.has_value());
    REQUIRE(c->size() == a->size());
    CHECK(std::abs(geometry::path_set_area_um2((*c)[0]) - geometry::path_set_area_um2((*a)[0])) <=
          0.08 * geometry::path_set_area_um2((*a)[0]));
    REQUIRE(b.has_value());
    const double area = geometry::path_set_area_um2((*a)[0]);
    REQUIRE(b->size() == a->size());
    CHECK(std::abs(geometry::path_set_area_um2((*b)[0]) - area) <= 0.08 * area);
}

TEST_CASE("courbes : un anneau garde son trou, resultat deterministe, defaut inchange") {
    const auto img = disc_image(240, 100, 50);
    const auto seg = segmentation::segment(img, {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = segmentation::region_at(*seg, 120, 20);
    REQUIRE(red.has_value());

    VectorizeOptions curved{.mm_per_px = Millimeters{0.2646},
                            .simplify_tolerance = Micrometers{400}};
    curved.curve_tolerance = Micrometers{400};
    const auto a = vectorize_region(*seg, *red, curved);
    const auto b = vectorize_region(*seg, *red, curved);
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    REQUIRE(a->size() == 1);
    CHECK((*a)[0].holes.size() == 1);
    CHECK(*a == *b);

    CHECK(has_curve(*a));
    // curve_tolerance = 0 (defaut) : frontieres exactes, sans tangente.
    const VectorizeOptions legacy{.mm_per_px = Millimeters{0.2646},
                                  .simplify_tolerance = Micrometers{400}};
    const auto p = vectorize_region(*seg, *red, legacy);
    REQUIRE(p.has_value());
    CHECK_FALSE(has_curve(*p));
}

TEST_CASE("vectorize_region : annulation avant calcul sans geometrie partielle", "[task]") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    const auto red = segmentation::region_at(*seg, 2, 2);
    REQUIRE(red.has_value());

    std::stop_source stop;
    stop.request_stop();
    const TaskContext task{.stop = stop.get_token()};
    const auto result = vectorize_region(*seg, *red, {}, task);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().category == ErrorCategory::Cancelled);
}

TEST_CASE("vectorize_regions : annulation batch et progres deterministe", "[task]") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    std::vector<RegionId> ids;
    for (const auto& slot : seg->region_slots) {
        if (slot) {
            ids.push_back(slot->id);
        }
    }
    REQUIRE(ids.size() >= 2);
    const VectorizeOptions options{.mm_per_px = Millimeters{1.0},
                                   .simplify_tolerance = Micrometers{200}};
    std::stop_source stop;
    stop.request_stop();
    std::atomic<std::size_t> reports{0};
    std::atomic<std::size_t> totalReported{0};
    TaskContext cancelled;
    cancelled.stop = stop.get_token();
    cancelled.progress = [&](std::size_t, std::size_t total) {
        ++reports;
        totalReported = total;
    };
    const auto batch = vectorize_regions(*seg, ids, options, cancelled);
    REQUIRE(batch.size() == ids.size());
    for (const auto& result : batch) {
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().category == ErrorCategory::Cancelled);
    }
    CHECK(reports.load() == ids.size() + 1); // initialisation + une fin par region
    CHECK(totalReported.load() == ids.size());

    std::atomic<std::size_t> completed{0};
    TaskContext progress;
    progress.progress = [&](std::size_t done, std::size_t total) {
        if (done > 0 && total == ids.size()) {
            ++completed;
        }
    };
    const auto withProgress = vectorize_regions(*seg, ids, options, progress);
    const auto legacy = vectorize_regions(*seg, ids, options);
    REQUIRE(withProgress.size() == legacy.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        REQUIRE(withProgress[i].has_value() == legacy[i].has_value());
        if (legacy[i]) {
            CHECK(*withProgress[i] == *legacy[i]);
        }
    }
    CHECK(completed.load() == ids.size());
}

TEST_CASE("vectorize_regions : meme resultat que la boucle sequentielle, dans l'ordre demande") {
    const auto seg = segmentation::segment(ring_image(), {.max_colors = 2, .min_region_px = 1});
    REQUIRE(seg.has_value());
    std::vector<RegionId> ids;
    for (const auto& slot : seg->region_slots) {
        if (slot) {
            ids.push_back(slot->id);
        }
    }
    REQUIRE(ids.size() >= 2);
    // Une region inexistante au milieu : son erreur reste a SA place.
    ids.insert(ids.begin() + 1, RegionId{987'654});
    const VectorizeOptions options{.mm_per_px = Millimeters{1.0},
                                   .simplify_tolerance = Micrometers{200}};
    const auto batch = vectorize_regions(*seg, ids, options);
    REQUIRE(batch.size() == ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto one = vectorize_region(*seg, ids[i], options);
        REQUIRE(batch[i].has_value() == one.has_value());
        if (one) {
            CHECK(*batch[i] == *one);
        }
    }
    CHECK_FALSE(batch[1].has_value());
    CHECK(vectorize_regions(*seg, {}, options).empty());
}

namespace {

// Carre axis-aligned [x0,x1]x[y0,y1] en mm.
geometry::PathSet square_mm(double x0, double y0, double x1, double y1) {
    const auto node = [](double x, double y) {
        return geometry::PathNode{
            Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                   Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}},
            geometry::NodeType::Corner, std::nullopt, std::nullopt};
    };
    geometry::PathSet set;
    set.outer.closed = true;
    set.outer.nodes = {node(x0, y0), node(x1, y0), node(x1, y1), node(x0, y1)};
    return set;
}

} // namespace

TEST_CASE("is_overlap_grown_contour : bande fine oui, fusion ou retouche non") {
    const std::vector<geometry::PathSet> raw{square_mm(0, 0, 20, 20)};

    // Identique ou quasi : rien a restaurer.
    CHECK_FALSE(is_overlap_grown_contour(raw, raw));
    // Recouvrement des voisins : 0,4 mm de plus tout autour -> contour brut a restaurer.
    CHECK(is_overlap_grown_contour({square_mm(-0.4, -0.4, 20.4, 20.4)}, raw));
    // Fusion de deux zones : la region d'origine + une zone voisine de meme taille. Le contour
    // fusionne est voulu, il ne doit jamais redevenir la forme premiere.
    CHECK_FALSE(is_overlap_grown_contour({square_mm(0, 0, 40, 20)}, raw));
    // Meme chose avec une zone voisine plus petite (surface ajoutee > 3 %).
    CHECK_FALSE(is_overlap_grown_contour({square_mm(0, 0, 26, 20)}, raw));
    // Agrandissement homothetique par l'utilisateur.
    CHECK_FALSE(is_overlap_grown_contour({square_mm(-5, -5, 25, 25)}, raw));
    // Forme retouchee plus petite : jamais restauree.
    CHECK_FALSE(is_overlap_grown_contour({square_mm(2, 2, 18, 18)}, raw));
}

namespace {

// Remplissage pair-impair aux centres des cellules, en coordonnées physiques.
bool covers(const geometry::Path& path, int x, int y) {
    bool inside = false;
    for (std::size_t i = 0; i < path.nodes.size(); ++i) {
        const auto a = path.nodes[i].pos;
        const auto b = path.nodes[(i + 1) % path.nodes.size()].pos;
        if (a.x.value > x && ((a.y.value > y) != (b.y.value > y))) {
            inside = !inside;
        }
    }
    return inside;
}

void check_mask(const std::vector<std::string>& rows, std::size_t components, std::size_t holes) {
    segmentation::Segmentation seg;
    seg.width = static_cast<int>(rows.front().size());
    seg.height = static_cast<int>(rows.size());
    for (const auto& row : rows) {
        for (const char pixel : row) {
            seg.labels.push_back(pixel == '.' ? 0u : static_cast<std::uint32_t>(pixel - '0'));
        }
    }
    const auto labelCount = *std::max_element(seg.labels.begin(), seg.labels.end());
    std::vector<RegionId> ids;
    for (std::uint32_t label = 1; label <= labelCount; ++label) {
        ids.push_back(RegionId{label});
        segmentation::Region region;
        region.id = ids.back();
        region.pixel_count =
            static_cast<std::size_t>(std::count(seg.labels.begin(), seg.labels.end(), label));
        seg.region_slots.push_back(region);
    }

    for (const int umPerPx : {2, 20, 100, 1000}) {
        INFO("um/px " << umPerPx);
        VectorizeOptions options{.mm_per_px = Millimeters{umPerPx / 1000.0},
                                 .simplify_tolerance = Micrometers{0}};
        const auto exact = vectorize_regions(seg, ids, options);
        // Une demande d'approximation ne doit pas détruire une surface fine.
        options.simplify_tolerance = Micrometers{200};
        options.curve_tolerance = Micrometers{400};
        segmentation::DetailMask detail;
        detail.width = seg.width;
        detail.height = seg.height;
        detail.weights.assign(seg.labels.size(), 255);
        options.detail_mask = &detail;
        const auto requestedFit = vectorize_regions(seg, ids, options);

        std::size_t actualComponents = 0;
        std::size_t actualHoles = 0;
        for (std::size_t i = 0; i < exact.size(); ++i) {
            REQUIRE(exact[i].has_value());
            REQUIRE(requestedFit[i].has_value());
            CHECK(*requestedFit[i] == *exact[i]);
            actualComponents += exact[i]->size();
            double area = 0;
            const auto check_path = [](const geometry::Path& path) {
                REQUIRE(path.closed);
                REQUIRE(path.nodes.size() >= 4);
                for (std::size_t n = 0; n < path.nodes.size(); ++n) {
                    const auto& a = path.nodes[n];
                    const auto& b = path.nodes[(n + 1) % path.nodes.size()];
                    CHECK((a.pos.x == b.pos.x || a.pos.y == b.pos.y));
                    CHECK_FALSE(a.tan_in.has_value());
                    CHECK_FALSE(a.tan_out.has_value());
                }
            };
            for (const auto& set : *exact[i]) {
                actualHoles += set.holes.size();
                area += geometry::path_set_area_um2(set);
                check_path(set.outer);
                for (const auto& hole : set.holes) {
                    check_path(hole);
                }
            }
            CHECK(area ==
                  static_cast<double>(seg.region_slots[i]->pixel_count) * umPerPx * umPerPx);
        }
        CHECK(actualComponents == components);
        CHECK(actualHoles == holes);

        for (int y = 0; y < seg.height; ++y) {
            for (int x = 0; x < seg.width; ++x) {
                INFO("pixel " << x << "," << y);
                const int modelX = (2 * x + 1 - seg.width) * umPerPx / 2;
                const int modelY = (seg.height - 2 * y - 1) * umPerPx / 2;
                const char expected = rows[y][x];
                for (std::size_t i = 0; i < exact.size(); ++i) {
                    int coverage = 0;
                    for (const auto& set : *exact[i]) {
                        if (covers(set.outer, modelX, modelY) &&
                            std::none_of(set.holes.begin(), set.holes.end(), [&](const auto& hole) {
                                return covers(hole, modelX, modelY);
                            })) {
                            ++coverage;
                        }
                    }
                    CHECK(coverage == (expected == static_cast<char>('1' + i) ? 1 : 0));
                }
            }
        }
        if (labelCount == 2) {
            const auto overlap = geometry::intersect_polygons(*exact[0], *exact[1]);
            REQUIRE(overlap.has_value());
            CHECK(overlap->empty());
        }
    }
}

} // namespace

TEST_CASE("surfaces raster exactes : aire et masque restitues", "[vectorization]") {
    SECTION("pixel isole") {
        check_mask({"...", ".1.", "..."}, 1, 0);
    }
    SECTION("ligne horizontale") {
        check_mask({std::string(100, '1')}, 1, 0);
    }
    SECTION("ligne verticale") {
        check_mask(std::vector<std::string>(100, "1"), 1, 0);
    }
    SECTION("rectangle 2 x 10") {
        check_mask(std::vector<std::string>(10, ".11."), 1, 0);
    }
    SECTION("diagonale") {
        check_mask({"1....", ".1...", "..1..", "...1.", "....1"}, 5, 0);
    }
    SECTION("ramification en T") {
        check_mask({".....", ".111.", "..1..", "..1.."}, 1, 0);
    }
    SECTION("anneau fin") {
        check_mask({"11111", "1...1", "1...1", "11111"}, 1, 1);
    }
    SECTION("bord asymetrique") {
        check_mask({"11...", "1....", "111..", "....."}, 1, 0);
    }
    SECTION("regions adjacentes") {
        check_mask({"1122", "1222", "1112"}, 2, 0);
    }
    SECTION("contact par un coin") {
        check_mask({"11..", "11..", "..11", "..11"}, 2, 0);
    }
}
