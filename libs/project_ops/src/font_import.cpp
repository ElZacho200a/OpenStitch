// SPDX-License-Identifier: Apache-2.0
#include "openstitch/project_ops/font_import.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

#include <nlohmann/json.hpp>

#include "openstitch/formats/inkstitch_svg.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/lettering/lettering.hpp"
#include "openstitch/project_ops/embroidery_fonts.hpp"

namespace openstitch::project_ops {

namespace {

namespace fs = std::filesystem;
using formats::InkstitchShape;
using nlohmann::json;

constexpr Micrometers kFlat{10}; // aplatissement servant aux mesures, jamais écrit
constexpr std::size_t kMaxObjects = 200;
constexpr double kUnitUm = formats::kInkstitchUnitMm * 1'000.0;

struct Pt {
    double x{0};
    double y{0};
};
Pt pt(Vec2um v) {
    return {static_cast<double>(v.x.value), static_cast<double>(v.y.value)};
}
Vec2um um(Pt p) {
    return {Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
            Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}
double dist(Pt a, Pt b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
double dist(Vec2um a, Vec2um b) {
    return dist(pt(a), pt(b));
}

Micrometers mm_between(double mm, double lo, double hi) {
    return to_micrometers(Millimeters{std::isfinite(mm) ? std::clamp(mm, lo, hi) : lo});
}

using Points = std::vector<Vec2um>;

// Points d'un tracé, premier point répété en fin de tracé fermé, sans doublons consécutifs.
Points points_of(const geometry::Path& path) {
    Points out;
    for (const Vec2um p : geometry::flatten(path, kFlat).points) {
        if (out.empty() || out.back() != p) {
            out.push_back(p);
        }
    }
    if (path.closed && out.size() > 1 && out.front() != out.back()) {
        out.push_back(out.front());
    }
    return out;
}

// Chemin ouvert équivalent : un rail est toujours ouvert. Le tour s'arrête 0,03 mm avant son
// départ, sinon le moteur, qui repère un barreau par sa position, confondrait les deux bouts.
geometry::Path opened(geometry::Path path) {
    if (path.closed && path.nodes.size() > 1) {
        auto last = path.nodes.front();
        last.tan_out.reset();
        path.nodes.front().tan_in.reset();
        path.nodes.push_back(last);
        path.closed = false;
    }
    path.closed = false;
    if (path.nodes.size() > 2 && dist(path.nodes.front().pos, path.nodes.back().pos) < 30.0) {
        const Points points = points_of(path);
        const auto at = geometry::cumulative_lengths(points);
        if (!at.empty() && at.back() > 300.0) {
            path.nodes.back().pos = geometry::point_at_length(points, at, at.back() - 30.0);
        }
    }
    return path;
}

geometry::Path reversed(geometry::Path path) {
    std::ranges::reverse(path.nodes);
    for (auto& node : path.nodes) {
        std::swap(node.tan_in, node.tan_out);
    }
    return path;
}

struct Rail {
    geometry::Path path;
    Points points;
    std::vector<double> at; // abscisses curvilignes

    explicit Rail(geometry::Path p) : path(std::move(p)), points(points_of(path)) {
        at = geometry::cumulative_lengths(points);
    }
    [[nodiscard]] double length() const { return at.empty() ? 0.0 : at.back(); }
};

struct Hit {
    double s{0};
    Vec2um p{};
};

// Croisements d'un barreau avec un rail ; à défaut, un bout du barreau posé tout près du rail.
std::vector<Hit> crossings(const Rail& rail, const Points& rung, bool* touch = nullptr) {
    std::vector<Hit> hits;
    for (std::size_t i = 0; i + 1 < rail.points.size(); ++i) {
        const Pt a = pt(rail.points[i]);
        const Pt b = pt(rail.points[i + 1]);
        for (std::size_t k = 0; k + 1 < rung.size(); ++k) {
            const Pt c = pt(rung[k]);
            const Pt d = pt(rung[k + 1]);
            const double det = (b.x - a.x) * (d.y - c.y) - (b.y - a.y) * (d.x - c.x);
            if (std::abs(det) < 1e-9) {
                continue;
            }
            const double t = ((c.x - a.x) * (d.y - c.y) - (c.y - a.y) * (d.x - c.x)) / det;
            const double u = ((c.x - a.x) * (b.y - a.y) - (c.y - a.y) * (b.x - a.x)) / det;
            if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0) {
                continue;
            }
            const Hit hit{rail.at[i] + t * dist(a, b),
                          um({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)})};
            if (hits.empty() || std::abs(hits.back().s - hit.s) > 1.0) {
                hits.push_back(hit);
            }
        }
    }
    if (!hits.empty()) {
        return hits;
    }
    if (touch != nullptr) {
        *touch = true;
    }
    constexpr double kNear = 250.0;
    double best = kNear;
    for (std::size_t i = 0; i < rail.points.size(); ++i) {
        for (const Vec2um end : {rung.front(), rung.back()}) {
            if (const double d = dist(rail.points[i], end); d < best) {
                best = d;
                hits.assign(1, {rail.at[i], rail.points[i]});
            }
        }
    }
    return hits;
}

struct Rung {
    Hit a;
    Hit b;
};

// Barreau commun aux deux rails : parmi plusieurs croisements, la traversée la plus courte.
std::optional<Rung> rung_between(const Rail& a, const Rail& b, const Points& rung) {
    std::optional<Rung> best;
    const auto on_b = crossings(b, rung);
    for (const Hit& ha : crossings(a, rung)) {
        for (const Hit& hb : on_b) {
            if (!best || dist(ha.p, hb.p) < dist(best->a.p, best->b.p)) {
                best = Rung{ha, hb};
            }
        }
    }
    return best;
}

document::SatinParams satin_settings(const InkstitchShape& shape) {
    document::SatinParams satin;
    satin.density = mm_between(shape.number("zigzag_spacing_mm", 0.4), 0.2, 3.0);
    satin.pull_compensation = mm_between(shape.number("pull_compensation_mm", 0.0), 0.0, 1.0);
    satin.center_underlay = shape.flag("center_walk_underlay", false);
    satin.underlay_edge = shape.flag("contour_underlay", false);
    satin.underlay_zigzag = shape.flag("zigzag_underlay", false);
    satin.short_stitch = document::SatinShortStitch::MultiLevelInset;
    satin.continuous = true; // rails et barreaux de l'auteur
    const auto split = shape.setting("split_method");
    satin.split_stitch =
        split == "simple" ? document::SatinSplit::Simple : document::SatinSplit::Staggered;
    satin.max_stitch_length = mm_between(shape.number("max_stitch_length_mm", 8.0), 2.0, 12.0);
    satin.entry_point = shape.start_point;
    satin.exit_point = shape.end_point;
    return satin;
}

struct Piece {
    std::vector<geometry::PathSet> outline;
    document::StitchParams params;
};

// Contour fermé de la colonne : la forme visible et sélectionnable de l'objet.
geometry::PathSet column_outline(const geometry::Path& a, const geometry::Path& b) {
    geometry::PathSet set;
    set.outer = a;
    const auto back = reversed(b);
    set.outer.nodes.insert(set.outer.nodes.end(), back.nodes.begin(), back.nodes.end());
    set.outer.closed = true;
    return set;
}

// Trait épais cousu en zigzag : deux rails parallèles au tracé, un barreau par sommet.
std::optional<Piece> column_from_stroke(const InkstitchShape& shape, const geometry::Path& line) {
    const double half = std::clamp(static_cast<double>(shape.stroke_width.value), 300.0, 12e3) / 2;
    const Points all = points_of(line);
    Points axis;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (axis.empty() || dist(axis.back(), all[i]) >= 150.0) {
            axis.push_back(all[i]);
        } else if (i + 1 == all.size() && axis.size() > 1) {
            axis.back() = all[i];
        }
    }
    if (axis.size() < 2) {
        return std::nullopt;
    }
    auto satin = satin_settings(shape);
    satin.rail_a.closed = satin.rail_b.closed = false;
    for (std::size_t i = 0; i < axis.size(); ++i) {
        const Pt before = pt(axis[i > 0 ? i - 1 : 0]);
        const Pt here = pt(axis[i]);
        const Pt after = pt(axis[std::min(i + 1, axis.size() - 1)]);
        const auto unit = [](Pt from, Pt to) {
            const double l = dist(from, to);
            return l > 0 ? Pt{(to.x - from.x) / l, (to.y - from.y) / l} : Pt{};
        };
        const Pt in = unit(before, here);
        const Pt out = unit(here, after);
        Pt along{in.x + out.x, in.y + out.y};
        const double l = std::hypot(along.x, along.y);
        along = l > 1e-6 ? Pt{along.x / l, along.y / l} : out;
        const Vec2um left = um({here.x - along.y * half, here.y + along.x * half});
        const Vec2um right = um({here.x + along.y * half, here.y - along.x * half});
        satin.rail_a.nodes.push_back({.pos = left, .type = {}, .tan_in = {}, .tan_out = {}});
        satin.rail_b.nodes.push_back({.pos = right, .type = {}, .tan_in = {}, .tan_out = {}});
        satin.rungs.push_back({left, right, std::nullopt});
    }
    return Piece{{column_outline(satin.rail_a, satin.rail_b)}, std::move(satin)};
}

// Colonne satin : deux rails, puis des barreaux qui les traversent, dans un ordre quelconque.
std::optional<Piece> convert_satin(const InkstitchShape& shape) {
    std::vector<Rail> lines;
    for (const auto& sub : shape.subpaths) {
        Rail line(opened(sub));
        if (line.points.size() >= 2 && line.length() > 1.0) {
            lines.push_back(std::move(line));
        }
    }
    if (lines.size() == 1) {
        return column_from_stroke(shape, lines.front().path);
    }
    if (lines.size() < 2) {
        return std::nullopt;
    }
    // Les rails sont la paire que tous les autres tracés traversent ; à égalité, la plus longue.
    std::size_t ia = 0;
    std::size_t ib = 1;
    if (lines.size() > 2) {
        // 2 = croisement franc, 1 = simple contact (deux rails se rejoignent souvent en pointe).
        std::vector<std::vector<int>> cross(lines.size(), std::vector<int>(lines.size(), 0));
        for (std::size_t i = 0; i < lines.size(); ++i) {
            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                bool touch = false;
                const auto hits = crossings(lines[i], lines[j].points, &touch);
                cross[i][j] = cross[j][i] = hits.empty() ? 0 : touch ? 1 : 2;
            }
        }
        std::tuple<int, bool, double> best{-1, false, 0.0};
        for (std::size_t i = 0; i < lines.size(); ++i) {
            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                int both = 0;
                for (std::size_t k = 0; k < lines.size(); ++k) {
                    both += k != i && k != j ? cross[i][k] * cross[j][k] : 0;
                }
                const std::tuple score{both, cross[i][j] < 2,
                                       lines[i].length() + lines[j].length()};
                if (score > best) {
                    best = score;
                    ia = i;
                    ib = j;
                }
            }
        }
    }
    const auto measure = [&](const Rail& a, const Rail& b) {
        std::vector<Rung> rungs;
        for (std::size_t k = 0; k < lines.size(); ++k) {
            if (k != ia && k != ib) {
                if (const auto rung = rung_between(a, b, lines[k].points)) {
                    rungs.push_back(*rung);
                }
            }
        }
        // total-order-ok: deux barreaux de même abscisse sur A sont départagés par B
        std::ranges::sort(rungs, [](const Rung& l, const Rung& r) {
            return std::pair{l.a.s, l.b.s} < std::pair{r.a.s, r.b.s};
        });
        return rungs;
    };

    geometry::Path pa = lines[ia].path;
    geometry::Path pb = lines[ib].path;
    const auto reverse = shape.setting("reverse_rails");
    if (reverse == "first" || reverse == "both") {
        pa = reversed(std::move(pa));
    }
    if (reverse == "second" || reverse == "both") {
        pb = reversed(std::move(pb));
    }
    if (shape.flag("swap_satin_rails", false)) {
        std::swap(pa, pb);
        std::swap(ia, ib);
    }
    Rail a(pa);
    Rail b(pb);
    auto rungs = measure(a, b);
    // Rails tête-bêche : l'ordre des barreaux le dit ; sans barreaux, les distances entre bouts.
    int same = 0;
    for (std::size_t i = 0; i + 1 < rungs.size(); ++i) {
        same += rungs[i + 1].b.s > rungs[i].b.s ? 1 : -1;
    }
    const bool guess = reverse.empty() || reverse == "automatic";
    const double straight =
        dist(a.points.front(), b.points.front()) + dist(a.points.back(), b.points.back());
    const double twisted =
        dist(a.points.front(), b.points.back()) + dist(a.points.back(), b.points.front());
    if (same < 0 || (same == 0 && guess && twisted < straight)) {
        b = Rail(reversed(std::move(b.path)));
        rungs = measure(a, b);
    }
    // Sans barreau, les nœuds de même rang se correspondent.
    if (rungs.empty() && a.path.nodes.size() == b.path.nodes.size()) {
        double sa = 0.0;
        double sb = 0.0;
        for (std::size_t i = 1; i + 1 < a.path.nodes.size(); ++i) {
            const auto along = [i](const Rail& rail) {
                geometry::Path head;
                head.closed = false;
                head.nodes = {rail.path.nodes[i - 1], rail.path.nodes[i]};
                return geometry::polyline_length(points_of(head));
            };
            sa += along(a);
            sb += along(b);
            rungs.push_back({{sa, a.path.nodes[i].pos}, {sb, b.path.nodes[i].pos}});
        }
    }

    auto satin = satin_settings(shape);
    double last_a = 0.0;
    double last_b = 0.0;
    double width = 0.0;
    satin.rungs.push_back({a.points.front(), b.points.front(), std::nullopt});
    constexpr double kStep = 50.0; // barreaux confondus ou qui se croiseraient : écartés
    for (const Rung& r : rungs) {
        if (r.a.s < last_a + kStep || r.b.s < last_b + kStep || r.a.s > a.length() - kStep ||
            r.b.s > b.length() - kStep) {
            continue;
        }
        satin.rungs.push_back({r.a.p, r.b.p, std::nullopt});
        last_a = r.a.s;
        last_b = r.b.s;
    }
    satin.rungs.push_back({a.points.back(), b.points.back(), std::nullopt});
    for (const auto& r : satin.rungs) {
        width = std::max(width, dist(r.a, r.b));
    }
    if (const double percent = shape.number("pull_compensation_percent", 0.0); percent > 0.0) {
        satin.pull_compensation = mm_between(to_millimeters(satin.pull_compensation).value +
                                                 width / 1'000.0 * percent / 100.0,
                                             0.0, 1.0);
    }
    satin.rail_a = std::move(a.path);
    satin.rail_b = std::move(b.path);
    return Piece{{column_outline(satin.rail_a, satin.rail_b)}, std::move(satin)};
}

Piece convert_running(const InkstitchShape& shape, bool manual) {
    document::RunningStitchParams run;
    run.min_length = mm_between(shape.number("min_stitch_length_mm", 0.3), 0.1, 1.0);
    if (manual) { // une pénétration par nœud
        run.stitch_length = Micrometers{7'000};
        run.min_length = Micrometers{100};
    } else {
        run.stitch_length = mm_between(shape.number("running_stitch_length_mm", 2.5), 0.5, 7.0);
        run.chord_tolerance =
            mm_between(shape.number("running_stitch_tolerance_mm", 0.1), 0.02, 0.5);
    }
    run.repeats = std::clamp(static_cast<int>(shape.number("repeats", 1.0)), 1, 3);
    if (shape.number("bean_stitch_repeats", 0.0) >= 1.0) {
        run.style = document::RunningStyle::Bean;
    }
    Piece piece{{}, run};
    for (const auto& sub : shape.subpaths) {
        geometry::PathSet set;
        set.outer = manual ? opened(sub) : sub;
        if (manual) {
            for (auto& node : set.outer.nodes) {
                node = {.pos = node.pos, .type = {}, .tan_in = {}, .tan_out = {}};
            }
        }
        piece.outline.push_back(std::move(set));
    }
    return piece;
}

Piece convert_fill(const InkstitchShape& shape) {
    const double row = shape.number("row_spacing_mm", 0.25);
    const double expand = shape.number("expand_mm", 0.0);
    const auto length = mm_between(shape.number("max_stitch_length_mm", 3.0), 1.0, 7.0);
    if (shape.setting("fill_method") == "contour_fill") {
        document::ContourFillParams contour;
        contour.row_spacing = mm_between(row, 0.2, 5.0);
        contour.stitch_length = length;
        contour.inset = mm_between(-expand, 0.0, 2.0);
        contour.pull_compensation = mm_between(expand, 0.0, 1.0);
        return {shape.regions, contour};
    }
    if (shape.setting("fill_method") == "circular_fill") {
        document::SpiralFillParams spiral;
        spiral.row_spacing = mm_between(row, 0.2, 5.0);
        spiral.stitch_length = length;
        spiral.inset = mm_between(-expand, 0.0, 2.0);
        spiral.pull_compensation = mm_between(expand, 0.0, 1.0);
        return {shape.regions, spiral};
    }
    document::TatamiParams fill;
    // Même convention des deux côtés : degrés dans le sens inverse des aiguilles d'une montre.
    fill.angle = Angle{std::fmod(shape.number("angle", 0.0), 360.0) * std::numbers::pi / 180.0};
    fill.row_spacing = mm_between(row, 0.2, 5.0);
    fill.stitch_length = length;
    fill.stagger = std::clamp(static_cast<int>(shape.number("staggers", 4.0)), 2, 8);
    fill.inset = mm_between(-expand, 0.0, 2.0);
    fill.pull_compensation = mm_between(expand, 0.0, 1.0);
    fill.underlay_parallel = shape.flag("fill_underlay", true);
    fill.hidden_underpath = shape.flag("underpath", true);
    fill.entry_point = shape.start_point;
    return {shape.regions, fill};
}

struct GlyphResult {
    lettering::EmbroideryGlyph glyph;
    std::string refusal; // non vide : lettre laissée de côté, et pourquoi
    std::size_t approximated{0};
    std::set<std::array<std::uint8_t, 3>> colors;
};

std::string refusal_name(std::string_view method) {
    static const std::map<std::string_view, std::string> names = {
        {"cross_stitch", "point de croix"},   {"tartan_fill", "tartan"},
        {"guided_fill", "remplissage guidé"}, {"meander_fill", "méandres"},
        {"linear_gradient_fill", "dégradé"},  {"ripple_stitch", "ondulations"}};
    const auto it = names.find(method);
    return it != names.end() ? it->second : "« " + std::string(method) + " »";
}

GlyphResult convert_glyph(const formats::InkstitchLayer& layer) {
    GlyphResult out;
    std::uint64_t next = 1;
    auto& objects = out.glyph.objects;
    const auto add = [&](Piece piece, const InkstitchShape& shape) {
        document::VectorObject vector;
        vector.id = ObjectId{next++};
        vector.paths = std::move(piece.outline);
        document::EmbroideryObject emb;
        emb.id = ObjectId{next++};
        emb.source_vector = vector.id;
        emb.params = std::move(piece.params);
        emb.intent = document::EmbroideryIntent::ForcedUserChoice;
        emb.join = document::JoinMode::Off;
        if (shape.trim_after) {
            emb.connector = document::ConnectorMode::AlwaysTrim;
        }
        objects.vectors.push_back(std::move(vector));
        objects.embroideries.push_back(std::move(emb));
    };
    for (const auto& shape : layer.shapes) {
        if (shape.flag("satin_column", false)) {
            auto piece = convert_satin(shape);
            if (!piece) {
                ++out.approximated; // tracé vide ou réduit à un point : rien à coudre
                continue;
            }
            const auto method = shape.setting("satin_method");
            const bool other = shape.flag("e_stitch", false) || method == "e_stitch" ||
                               method == "s_stitch" || method == "zigzag";
            out.approximated += other ? 1 : 0;
            if (shape.stroke) {
                out.colors.insert(*shape.stroke);
            }
            add(std::move(*piece), shape);
            continue;
        }
        if (shape.fill) {
            const auto method = shape.setting("fill_method");
            static const std::set<std::string, std::less<>> known = {
                "", "auto_fill", "tatami_fill", "legacy_fill", "contour_fill", "circular_fill"};
            if (!known.contains(method)) {
                out.refusal = refusal_name(method);
                return out;
            }
            if (shape.clipped) {
                out.refusal = "forme découpée";
                return out;
            }
            out.colors.insert(*shape.fill);
            if (!shape.regions.empty()) {
                add(convert_fill(shape), shape);
            }
        }
        if (shape.stroke) {
            const auto method = shape.setting("stroke_method");
            if (method == "ripple_stitch") {
                out.refusal = refusal_name(method);
                return out;
            }
            out.colors.insert(*shape.stroke);
            if (method == "zigzag_stitch") {
                for (const auto& sub : shape.subpaths) {
                    if (auto piece = column_from_stroke(shape, sub)) {
                        add(std::move(*piece), shape);
                    }
                }
            } else {
                add(convert_running(shape, method == "manual_stitch" ||
                                               shape.flag("manual_stitch", false)),
                    shape);
            }
        }
    }
    if (objects.embroideries.empty()) {
        out.refusal = "aucun point";
    } else if (objects.embroideries.size() > kMaxObjects) {
        out.refusal = "plus de 200 tracés";
    }
    return out;
}

struct Extent {
    double min_x{1e18}, max_x{-1e18}, min_y{1e18}, max_y{-1e18};
};
Extent extent_of(const formats::InkstitchLayer& layer) {
    Extent e;
    for (const auto& shape : layer.shapes) {
        for (const auto& sub : shape.subpaths) {
            for (const Vec2um p : points_of(sub)) {
                e.min_x = std::min(e.min_x, pt(p).x);
                e.max_x = std::max(e.max_x, pt(p).x);
                e.min_y = std::min(e.min_y, pt(p).y);
                e.max_y = std::max(e.max_y, pt(p).y);
            }
        }
    }
    return e;
}

fs::path font_folder(const fs::path& source) {
    std::error_code ec;
    fs::path dir = fs::is_directory(source, ec) ? source : source.parent_path();
    for (int up = 0; up < 2; ++up) {
        if (fs::is_regular_file(dir / "font.json", ec)) {
            return dir;
        }
        if (fs::is_directory(source, ec)) {
            break; // un dossier désigné est la police elle-même, ou rien
        }
        dir = dir.parent_path();
    }
    return {};
}

std::vector<fs::path> variant_files(const fs::path& dir, const std::string& wanted) {
    // Noms récents, puis flèches des polices plus anciennes.
    std::vector<fs::path> stems;
    if (!wanted.empty() && wanted.find_first_of("/\\.") == std::string::npos) {
        stems.emplace_back(std::u8string(wanted.begin(), wanted.end()));
    }
    for (const auto* stem : {u8"ltr", u8"\u2192", u8"rtl", u8"\u2190"}) {
        stems.emplace_back(stem);
    }
    std::error_code ec;
    for (const auto& stem : stems) {
        fs::path file = dir / stem;
        file += ".svg";
        if (fs::is_regular_file(file, ec)) {
            return {file};
        }
        if (fs::is_directory(dir / stem, ec)) {
            std::vector<fs::path> files;
            for (const auto& entry : fs::directory_iterator(dir / stem, ec)) {
                if (entry.path().extension() == ".svg") {
                    files.push_back(entry.path());
                }
            }
            if (!files.empty()) {
                std::ranges::sort(files);
                return files;
            }
        }
    }
    return {};
}

std::string text_of(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}
double number_of(const json& j, const char* key, double fallback) {
    const auto it = j.find(key);
    const double v = it != j.end() && it->is_number() ? it->get<double>() : fallback;
    return std::isfinite(v) ? v : fallback;
}

Micrometers units(double svg_units) {
    return Micrometers{
        static_cast<std::int32_t>(std::lround(std::clamp(svg_units * kUnitUm, -1e7, 1e7)))};
}

std::string file_stem(const std::string& name) {
    std::string out;
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        out +=
            u < 0x20 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos ? '_' : c;
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) {
        out.pop_back();
    }
    return out.empty() ? "police" : out;
}

} // namespace

bool is_inkstitch_font(const fs::path& source) {
    return !font_folder(source).empty();
}

std::vector<fs::path> find_inkstitch_fonts(const fs::path& folder) {
    if (is_inkstitch_font(folder)) {
        return {folder};
    }
    std::vector<fs::path> out;
    std::error_code ec;
    auto it =
        fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
    for (const fs::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
        if (it.depth() > 3) {
            it.disable_recursion_pending();
        }
        if (it->path().filename() == "font.json") {
            out.push_back(it->path().parent_path());
        }
    }
    std::ranges::sort(out);
    return out;
}

Result<FontImportReport> import_inkstitch_font(const FontImportRequest& request) {
    const fs::path dir = font_folder(request.source);
    if (dir.empty()) {
        return fail(ErrorCategory::UserInput,
                    "Aucune police Ink/Stitch ici : choisissez le fichier font.json de la police.");
    }
    json meta;
    {
        std::ifstream in(dir / "font.json", std::ios::binary);
        meta = json::parse(in, nullptr, false);
    }
    if (!meta.is_object()) {
        return fail(ErrorCategory::InvalidFile, "Le fichier font.json de la police est illisible.");
    }

    lettering::EmbroideryFont font;
    font.name = text_of(meta, "name");
    if (font.name.empty()) {
        const auto stem = dir.filename().u8string();
        font.name.assign(stem.begin(), stem.end());
    }
    font.license = text_of(meta, "font_license");
    const auto original = text_of(meta, "original_font");
    font.author = original.empty() ? "Police Ink/Stitch" : "Police Ink/Stitch, d'après " + original;
    font.description = text_of(meta, "description");
    if (const auto url = text_of(meta, "original_font_url"); !url.empty()) {
        font.description += (font.description.empty() ? "" : " ") + url;
    }

    FontImportReport report;
    report.name = font.name;
    report.license = font.license;
    report.font = request.output;
    if (report.font.empty()) {
        const auto folder = user_fonts_dir();
        if (folder.empty()) {
            return fail(ErrorCategory::UserInput,
                        "Le dossier des polices de l'utilisateur est introuvable.");
        }
        const auto stem = file_stem(font.name);
        report.font = folder / fs::path(std::u8string(stem.begin(), stem.end()));
        report.font += lettering::kEmbroideryFontExtension;
    }
    std::error_code ec;
    if (!request.replace && fs::exists(report.font, ec)) {
        const auto info = embroidery_font_info(report.font);
        if (!info) {
            return std::unexpected(info.error());
        }
        report.already_present = true;
        report.glyphs = info->glyphs;
        report.cap_height = info->cap_height;
        report.min_cap_height = info->min_cap_height;
        report.max_cap_height = info->max_cap_height;
        report.notes.push_back(
            "Cette police est déjà dans votre liste ; elle n'a pas été changée.");
        return report;
    }

    const auto files = variant_files(dir, text_of(meta, "default_variant"));
    if (files.empty()) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "La police « " + font.name +
                        " » ne contient aucun fichier de lettres SVG lisible.");
    }
    std::vector<formats::InkstitchLayer> layers;
    for (const auto& file : files) {
        auto read = formats::read_inkstitch_glyphs(file);
        if (!read) {
            return std::unexpected(read.error());
        }
        std::ranges::move(read->layers, std::back_inserter(layers));
    }

    const json advances = meta.value("horiz_adv_x", json::object());
    const double default_advance = number_of(meta, "horiz_adv_x_default", 0.0);
    std::map<std::string, std::size_t> refusals;
    std::map<char32_t, double> heights;
    std::size_t contextual = 0;
    std::size_t joined = 0; // formes liées d'une lettre arabe
    std::size_t multicolor = 0;
    for (const auto& layer : layers) {
        const auto cps = lettering::decode_utf8(layer.label);
        if (cps.size() != 1 || cps[0] <= U' ' || cps[0] == 0x00A0 || cps[0] == 0xFFFD) {
            contextual += layer.label.starts_with('.') || layer.label == "notdef" ? 0 : 1;
            joined += cps.size() > 1 && cps[0] >= 0x0600 && cps[0] <= 0x08FF ? 1 : 0;
            continue;
        }
        if (layer.shapes.empty() || font.glyphs.contains(cps[0])) {
            continue;
        }
        auto made = convert_glyph(layer);
        if (!made.refusal.empty()) {
            ++refusals[made.refusal];
            ++report.skipped;
            report.skipped_characters += layer.label;
            continue;
        }
        const Extent box = extent_of(layer);
        heights[cps[0]] = box.max_y - box.min_y;
        const double advance =
            number_of(advances, layer.label.c_str(),
                      default_advance > 0.0 ? default_advance : std::max(0.0, box.max_x) / kUnitUm);
        made.glyph.advance = Micrometers{std::max(0, units(advance).value)};
        report.approximated += made.approximated;
        report.objects += made.glyph.objects.embroideries.size();
        multicolor += made.colors.size() > 1 ? 1 : 0;
        font.glyphs.emplace(cps[0], std::move(made.glyph));
    }
    std::string reasons;
    for (const auto& [why, count] : refusals) {
        reasons += (reasons.empty() ? "" : ", ") + why;
    }
    // Quelques signes isolés ne font pas une police : mieux vaut le dire que l'installer.
    if (font.glyphs.empty() || font.glyphs.size() * 4 < font.glyphs.size() + report.skipped) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "La police « " + font.name +
                        " » ne peut pas être importée : OpenStitch ne sait pas encore reproduire "
                        "ses points" +
                        (reasons.empty() ? "." : " (" + reasons + ")."));
    }

    if (joined > font.glyphs.size()) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "La police « " + font.name +
                        " » ne peut pas être importée : OpenStitch ne sait pas encore lier ses "
                        "lettres entre elles (écriture arabe).");
    }

    // Hauteur de capitale : mesurée de bas en haut sur des lettres à sommet plat (celles d'un
    // monogramme sont centrées sur la ligne de base), sinon la taille annoncée.
    const double announced = std::max(0.0, number_of(meta, "size", 0.0)) * 1'000.0;
    std::vector<double> caps;
    for (const char32_t c : std::u32string_view(U"HEITXZFLNM")) {
        if (const auto it = heights.find(c); it != heights.end() && it->second > 0.0) {
            caps.push_back(it->second);
        }
    }
    std::ranges::sort(caps);
    double cap = caps.empty() ? announced : caps[caps.size() / 2];
    if (cap < 1'000.0) {
        cap = std::max(announced, 1'000.0);
    }
    font.cap_height = Micrometers{static_cast<std::int32_t>(std::lround(std::min(cap, 5e5)))};
    const auto scaled = [&](const char* key) {
        const double v = font.cap_height.value * std::clamp(number_of(meta, key, 1.0), 0.05, 20.0);
        return Micrometers{static_cast<std::int32_t>(std::lround(std::clamp(v, 1.0, 5e5)))};
    };
    font.min_cap_height = scaled("min_scale");
    font.max_cap_height = std::max(scaled("max_scale"), font.min_cap_height);
    font.space_advance =
        Micrometers{std::max(0, units(number_of(meta, "horiz_adv_x_space", 0.0)).value)};

    // Crénage : « A V » (récent) prime sur « AV » (ancien) ; une valeur positive rapproche.
    // Copie nommée : `items()` ne garde qu'une référence, un temporaire mourrait avant la boucle.
    const json pairs = meta.value("kerning_pairs", json::object());
    for (const bool spaced : {true, false}) {
        for (const auto& [key, value] : pairs.items()) {
            const auto cps = lettering::decode_utf8(key);
            if (!value.is_number() || cps.size() != (spaced ? 3U : 2U) ||
                (spaced && cps[1] != U' ')) {
                continue;
            }
            const std::pair pair{cps.front(), cps.back()};
            const Micrometers adjust{-units(value.get<double>()).value};
            if (adjust.value != 0 && std::abs(adjust.value) < 5LL * font.cap_height.value &&
                font.glyphs.contains(pair.first) && font.glyphs.contains(pair.second)) {
                font.kerning.emplace(pair, adjust);
            }
        }
    }

    if (report.skipped > 0) {
        report.notes.push_back(std::to_string(report.skipped) +
                               " lettre(s) laissée(s) de côté, car leurs points n'ont pas "
                               "d'équivalent (" +
                               reasons + ") : " + report.skipped_characters);
    }
    if (contextual > 0) {
        report.notes.push_back(std::to_string(contextual) +
                               " variante(s) de lettre non reprise(s) (ligatures, formes de "
                               "début ou de fin de mot).");
    }
    if (multicolor * 2 > font.glyphs.size()) {
        report.notes.push_back(
            "Police en plusieurs couleurs : chaque lettre sera cousue avec un seul fil.");
    }
    if (report.approximated > 0) {
        report.notes.push_back(std::to_string(report.approximated) +
                               " tracé(s) convertis avec un point voisin de l'original.");
    }
    if (font.license.find("NC") != std::string::npos) {
        report.notes.push_back("Licence « " + font.license + " » : usage commercial interdit.");
    } else if (font.license.find("ND") != std::string::npos) {
        report.notes.push_back("Licence « " + font.license +
                               " » : la police convertie ne doit pas être redistribuée.");
    }

    // Relecture avant écriture : un fichier que l'application refuserait n'est jamais produit.
    if (auto check = lettering::parse_embroidery_font(lettering::embroidery_font_to_json(font));
        !check) {
        return std::unexpected(check.error());
    }
    if (report.font.has_parent_path()) {
        fs::create_directories(report.font.parent_path(), ec);
    }
    if (auto written = lettering::save_embroidery_font(report.font, font); !written) {
        return std::unexpected(written.error());
    }
    report.glyphs = font.glyphs.size();
    report.cap_height = font.cap_height;
    report.min_cap_height = font.min_cap_height;
    report.max_cap_height = font.max_cap_height;
    return report;
}

} // namespace openstitch::project_ops
