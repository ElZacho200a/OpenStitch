// SPDX-License-Identifier: Apache-2.0
#include "json_serialize.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "openstitch/document/boundary_blend.hpp"
#include "openstitch/document/multi_blend.hpp"

namespace openstitch::project_io::detail {

namespace {

using nlohmann::json;

Result<std::uint32_t> strict_uint32(const json& j, const char* field);

// --- Types géométriques ------------------------------------------------------

json vec_to_json(Vec2um v) {
    return json::array({v.x.value, v.y.value});
}

Vec2um vec_from_json(const json& j) {
    return Vec2um{Micrometers{j.at(0).get<std::int32_t>()},
                  Micrometers{j.at(1).get<std::int32_t>()}};
}

// Grille de parts d'un fondu (2026-11-17) : octets en base64 standard (RFC 4648, avec
// remplissage), dimensions en clair. Écrite seulement si présente.
constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_encode(const std::vector<std::uint8_t>& bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t b0 = bytes[i];
        const std::uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0u;
        const std::uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0u;
        const std::uint32_t v = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kBase64[(v >> 18) & 63]);
        out.push_back(kBase64[(v >> 12) & 63]);
        out.push_back(i + 1 < bytes.size() ? kBase64[(v >> 6) & 63] : '=');
        out.push_back(i + 2 < bytes.size() ? kBase64[v & 63] : '=');
    }
    return out;
}

int base64_digit(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

std::optional<std::vector<std::uint8_t>> base64_decode(const std::string& text) {
    if (text.size() % 4 != 0) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> out;
    out.reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        const bool last = i + 4 == text.size();
        int pad = 0;
        if (last && text[i + 3] == '=') {
            pad = text[i + 2] == '=' ? 2 : 1;
        }
        std::uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            const int d = k >= 4 - pad ? 0 : base64_digit(text[i + static_cast<std::size_t>(k)]);
            if (d < 0) {
                return std::nullopt;
            }
            v = (v << 6) | static_cast<std::uint32_t>(d);
        }
        out.push_back(static_cast<std::uint8_t>(v >> 16));
        if (pad < 2) {
            out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
        }
        if (pad < 1) {
            out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
        }
    }
    return out;
}

json weight_grid_to_json(const document::WeightGrid& g) {
    return {{"originX", g.origin.x.value},
            {"originY", g.origin.y.value},
            {"cell", g.cell.value},
            {"columns", g.columns},
            {"rows", g.rows},
            {"channels", g.channels},
            {"data", base64_encode(g.values)}};
}

// nullopt si la grille est mal formée ou hors bornes (pas de 0,1 à 20 mm, au plus
// 1 million de cases, 1 à 8 canaux, taille des données exacte).
std::optional<document::WeightGrid> weight_grid_from_json(const json& j) {
    if (!j.is_object()) {
        return std::nullopt;
    }
    for (const char* key : {"originX", "originY", "cell", "columns", "rows", "channels"}) {
        if (!j.contains(key) || !j.at(key).is_number_integer()) {
            return std::nullopt;
        }
    }
    if (!j.contains("data") || !j.at("data").is_string()) {
        return std::nullopt;
    }
    const auto cell = j.at("cell").get<std::int64_t>();
    const auto columns = j.at("columns").get<std::int64_t>();
    const auto rows = j.at("rows").get<std::int64_t>();
    const auto channels = j.at("channels").get<std::int64_t>();
    const auto ox = j.at("originX").get<std::int64_t>();
    const auto oy = j.at("originY").get<std::int64_t>();
    constexpr std::int64_t kCoord = 10'000'000; // 10 m
    if (cell < 100 || cell > 20'000 || columns < 1 || rows < 1 || columns > 1'000'000 ||
        rows > 1'000'000 || columns * rows > 1'000'000 || channels < 1 || channels > 8 ||
        ox < -kCoord || ox > kCoord || oy < -kCoord || oy > kCoord) {
        return std::nullopt;
    }
    document::WeightGrid g;
    g.origin = Vec2um{Micrometers{static_cast<std::int32_t>(ox)},
                      Micrometers{static_cast<std::int32_t>(oy)}};
    g.cell = Micrometers{static_cast<std::int32_t>(cell)};
    g.columns = static_cast<std::int32_t>(columns);
    g.rows = static_cast<std::int32_t>(rows);
    g.channels = static_cast<std::uint8_t>(channels);
    auto data = base64_decode(j.at("data").get<std::string>());
    if (!data) {
        return std::nullopt;
    }
    g.values = std::move(*data);
    if (!g.valid()) {
        return std::nullopt;
    }
    return g;
}

json rgb_to_json(const std::array<std::uint8_t, 3>& rgb) {
    return json::array({rgb[0], rgb[1], rgb[2]});
}

std::array<std::uint8_t, 3> rgb_from_json(const json& j) {
    return {j.at(0).get<std::uint8_t>(), j.at(1).get<std::uint8_t>(), j.at(2).get<std::uint8_t>()};
}

json node_to_json(const geometry::PathNode& n) {
    json j;
    j["pos"] = vec_to_json(n.pos);
    j["smooth"] = (n.type == geometry::NodeType::Smooth);
    if (n.tan_in) {
        j["tanIn"] = vec_to_json(*n.tan_in);
    }
    if (n.tan_out) {
        j["tanOut"] = vec_to_json(*n.tan_out);
    }
    return j;
}

geometry::PathNode node_from_json(const json& j) {
    geometry::PathNode n;
    n.pos = vec_from_json(j.at("pos"));
    n.type = j.value("smooth", false) ? geometry::NodeType::Smooth : geometry::NodeType::Corner;
    if (j.contains("tanIn")) {
        n.tan_in = vec_from_json(j.at("tanIn"));
    }
    if (j.contains("tanOut")) {
        n.tan_out = vec_from_json(j.at("tanOut"));
    }
    return n;
}

json path_to_json(const geometry::Path& p) {
    json j;
    j["closed"] = p.closed;
    j["nodes"] = json::array();
    for (const auto& n : p.nodes) {
        j["nodes"].push_back(node_to_json(n));
    }
    return j;
}

geometry::Path path_from_json(const json& j) {
    geometry::Path p;
    p.closed = j.value("closed", true);
    for (const auto& n : j.at("nodes")) {
        p.nodes.push_back(node_from_json(n));
    }
    return p;
}

json path_set_to_json(const geometry::PathSet& ps) {
    json j;
    j["outer"] = path_to_json(ps.outer);
    j["holes"] = json::array();
    for (const auto& h : ps.holes) {
        j["holes"].push_back(path_to_json(h));
    }
    return j;
}

geometry::PathSet path_set_from_json(const json& j) {
    geometry::PathSet ps;
    ps.outer = path_from_json(j.at("outer"));
    for (const auto& h : j.at("holes")) {
        ps.holes.push_back(path_from_json(h));
    }
    return ps;
}

// --- Opérations d'image ------------------------------------------------------

json op_to_json(const image::ImageOp& op) {
    return std::visit(
        [](const auto& o) -> json {
            using T = std::decay_t<decltype(o)>;
            json j;
            if constexpr (std::is_same_v<T, image::CropOp>) {
                j = {{"type", "crop"}, {"x", o.x}, {"y", o.y}, {"w", o.width}, {"h", o.height}};
            } else if constexpr (std::is_same_v<T, image::FlipOp>) {
                j = {{"type", "flip"}, {"horizontal", o.horizontal}};
            } else if constexpr (std::is_same_v<T, image::Rotate90Op>) {
                j = {{"type", "rotate90"}, {"quarterTurns", o.quarter_turns}};
            } else if constexpr (std::is_same_v<T, image::GrayscaleOp>) {
                j = {{"type", "grayscale"}};
            } else if constexpr (std::is_same_v<T, image::BrightnessContrastOp>) {
                j = {{"type", "brightnessContrast"},
                     {"brightness", o.brightness},
                     {"contrast", o.contrast}};
            } else if constexpr (std::is_same_v<T, image::MedianDenoiseOp>) {
                j = {{"type", "medianDenoise"}, {"strength", o.strength}};
            } else if constexpr (std::is_same_v<T, image::QuantizeOp>) {
                j = {{"type", "quantize"}, {"colors", o.colors}};
            } else if constexpr (std::is_same_v<T, image::BilateralDenoiseOp>) {
                j = {{"type", "bilateralDenoise"}, {"strength", o.strength}};
            } else if constexpr (std::is_same_v<T, image::CoherentLinesOp>) {
                j = {{"type", "coherentLines"},
                     {"sigmaC", o.sigma_c},
                     {"sigmaM", o.sigma_m},
                     {"rho", o.rho},
                     {"tau", o.tau},
                     {"etfIterations", o.etf_iterations},
                     {"etfRadius", o.etf_radius}};
            } else if constexpr (std::is_same_v<T, image::FlattenOp>) {
                j = {{"type", "flatten"}, {"strength", o.strength}};
            } else if constexpr (std::is_same_v<T, image::ClaheOp>) {
                j = {{"type", "clahe"}, {"clipLimit", o.clip_limit}};
            } else if constexpr (std::is_same_v<T, image::SharpenOp>) {
                j = {{"type", "sharpen"}, {"amount", o.amount}};
            } else if constexpr (std::is_same_v<T, image::ColorToAlphaOp>) {
                j = {{"type", "colorToAlpha"},
                     {"r", o.r},
                     {"g", o.g},
                     {"b", o.b},
                     {"tolerance", o.tolerance},
                     {"contiguous", o.contiguous},
                     {"seedX", o.seed_x},
                     {"seedY", o.seed_y}};
            }
            return j;
        },
        op);
}

Result<image::ImageOp> op_from_json(const json& j) {
    const std::string type = j.at("type").get<std::string>();
    if (type == "crop") {
        return image::CropOp{j.at("x"), j.at("y"), j.at("w"), j.at("h")};
    }
    if (type == "flip") {
        return image::FlipOp{j.at("horizontal")};
    }
    if (type == "rotate90") {
        return image::Rotate90Op{j.at("quarterTurns")};
    }
    if (type == "grayscale") {
        return image::GrayscaleOp{};
    }
    if (type == "brightnessContrast") {
        return image::BrightnessContrastOp{j.at("brightness"), j.at("contrast")};
    }
    if (type == "medianDenoise") {
        return image::MedianDenoiseOp{j.at("strength")};
    }
    if (type == "quantize") {
        return image::QuantizeOp{j.at("colors")};
    }
    if (type == "bilateralDenoise") {
        return image::BilateralDenoiseOp{j.value("strength", 2)};
    }
    if (type == "coherentLines") {
        const image::CoherentLinesOp d;
        return image::CoherentLinesOp{j.value("sigmaC", d.sigma_c),
                                      j.value("sigmaM", d.sigma_m),
                                      j.value("rho", d.rho),
                                      j.value("tau", d.tau),
                                      j.value("etfIterations", d.etf_iterations),
                                      j.value("etfRadius", d.etf_radius)};
    }
    if (type == "flatten") {
        return image::FlattenOp{j.value("strength", 2)};
    }
    if (type == "clahe") {
        return image::ClaheOp{j.value("clipLimit", 2.0)};
    }
    if (type == "sharpen") {
        return image::SharpenOp{j.value("amount", 1.0)};
    }
    if (type == "colorToAlpha") {
        const image::ColorToAlphaOp d;
        return image::ColorToAlphaOp{j.value("r", d.r),
                                     j.value("g", d.g),
                                     j.value("b", d.b),
                                     j.value("tolerance", d.tolerance),
                                     j.value("contiguous", d.contiguous),
                                     j.value("seedX", d.seed_x),
                                     j.value("seedY", d.seed_y)};
    }
    return fail(ErrorCategory::InvalidFile, "Opération d'image inconnue : " + type);
}

// --- Paramètres de points ----------------------------------------------------

json params_to_json(const document::StitchParams& params) {
    return std::visit(
        [](const auto& p) -> json {
            using T = std::decay_t<decltype(p)>;
            json j;
            if constexpr (std::is_same_v<T, document::RunningStitchParams>) {
                j = {{"type", "running"},
                     {"stitchLength", p.stitch_length.value},
                     {"minLength", p.min_length.value},
                     {"repeats", p.repeats},
                     {"style", static_cast<int>(p.style)},
                     {"stemOffset", p.stem_offset.value},
                     {"chordTolerance", p.chord_tolerance.value}};
            } else if constexpr (std::is_same_v<T, document::TatamiParams>) {
                j = {{"type", "tatami"},
                     {"angle", p.angle.radians},
                     {"rowSpacing", p.row_spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"inset", p.inset.value},
                     {"stagger", p.stagger},
                     {"underlayEdge", p.underlay_edge},
                     {"underlayParallel", p.underlay_parallel},
                     {"underlayInset", p.underlay_inset.value},
                     {"underlaySpacing", p.underlay_spacing.value},
                     {"hiddenUnderpath", p.hidden_underpath}};
                // HP-ENG-001/002 : écrits seulement hors défaut, un .osp inchangé reste inchangé.
                if (p.pull_compensation.value != 0) {
                    j["pullCompensation"] = p.pull_compensation.value;
                }
                if (p.underlay_mode != document::UnderlayMode::Manual) {
                    j["underlayMode"] = static_cast<int>(p.underlay_mode);
                }
                // HP-ENG-001.b : écrit seulement hors défaut (un .osp inchangé reste inchangé).
                if (p.pull_mode != document::PullMode::Manual) {
                    j["pullMode"] = static_cast<int>(p.pull_mode);
                }
                if (p.underlay_zigzag) {
                    j["underlayZigzag"] = true;
                }
                if (p.row_end_clip.value != 0) {
                    j["rowEndClip"] = p.row_end_clip.value;
                }
                if (p.edge_outline) {
                    j["edgeOutline"] = true;
                }
                if (p.couching_spacing.value != 0) {
                    j["couchingSpacing"] = p.couching_spacing.value;
                    j["couchingTieSpacing"] = p.couching_tie_spacing.value;
                }
                if (p.entry_point) {
                    j["entryPoint"] = {{"x", p.entry_point->x.value},
                                       {"y", p.entry_point->y.value}};
                }
            } else if constexpr (std::is_same_v<T, document::SatinParams>) {
                json rungs = json::array();
                for (const auto& r : p.rungs) {
                    json rung = {{"ax", r.a.x.value},
                                 {"ay", r.a.y.value},
                                 {"bx", r.b.x.value},
                                 {"by", r.b.y.value}};
                    if (r.link_id) {
                        rung["linkId"] = *r.link_id;
                    }
                    rungs.push_back(std::move(rung));
                }
                j = {{"type", "satin"},
                     {"railA", path_to_json(p.rail_a)},
                     {"railB", path_to_json(p.rail_b)},
                     {"rungs", std::move(rungs)},
                     {"density", p.density.value},
                     {"pullCompensation", p.pull_compensation.value},
                     {"centerUnderlay", p.center_underlay},
                     {"maxWidth", p.max_width.value},
                     {"maxWidthHard", p.max_width_hard.value},
                     {"shortStitch", static_cast<int>(p.short_stitch)},
                     {"splitStitch", static_cast<int>(p.split_stitch)},
                     {"capStart", static_cast<int>(p.cap_start)},
                     {"capEnd", static_cast<int>(p.cap_end)},
                     {"maxStitchLength", p.max_stitch_length.value},
                     {"underlayEdge", p.underlay_edge},
                     {"underlayZigzag", p.underlay_zigzag},
                     {"pullLeft", p.pull_left.value},
                     {"pullRight", p.pull_right.value},
                     {"pushStart", p.push_start.value},
                     {"pushEnd", p.push_end.value},
                     {"lockStart", static_cast<int>(p.lock_start)},
                     {"lockEnd", static_cast<int>(p.lock_end)},
                     {"lockLength", p.lock_length.value},
                     {"lockPasses", p.lock_passes}};
                if (p.entry_point) {
                    j["entryPoint"] = {{"x", p.entry_point->x.value},
                                       {"y", p.entry_point->y.value}};
                }
                if (p.exit_point) {
                    j["exitPoint"] = {{"x", p.exit_point->x.value}, {"y", p.exit_point->y.value}};
                }
                if (p.underlay_mode != document::UnderlayMode::Manual) {
                    j["underlayMode"] = static_cast<int>(p.underlay_mode);
                }
                // HP-ENG-001.b : écrit seulement hors défaut (un .osp inchangé reste inchangé).
                if (p.pull_mode != document::PullMode::Manual) {
                    j["pullMode"] = static_cast<int>(p.pull_mode);
                }
                if (p.auto_spacing) {
                    j["autoSpacing"] = true;
                }
                if (p.continuous) {
                    j["continuous"] = true;
                }
                if (p.corner_mode != document::SatinCorner::None) {
                    j["cornerMode"] = static_cast<int>(p.corner_mode);
                }
                if (p.corner_threshold != document::SatinParams{}.corner_threshold) {
                    j["cornerThreshold"] = p.corner_threshold.radians;
                }
                // HP-STI-022 : bord irrégulier, écrit seulement hors défaut.
                if (p.jagged != document::SatinJagged::None) {
                    j["jagged"] = static_cast<int>(p.jagged);
                }
                if (p.jagged_amplitude != document::SatinParams{}.jagged_amplitude) {
                    j["jaggedAmplitude"] = p.jagged_amplitude.value;
                }
                if (p.jagged_seed != document::SatinParams{}.jagged_seed) {
                    j["jaggedSeed"] = p.jagged_seed;
                }
                if (p.border) {
                    j["border"] = {{"width", p.border->width.value},
                                   {"side", static_cast<int>(p.border->side)},
                                   {"corner", static_cast<int>(p.border->corner)},
                                   {"pathSet", p.border->path_set},
                                   {"ring", p.border->ring}};
                }
                if (p.topology) {
                    json topology = {{"sectionIndex", p.topology->section_index},
                                     {"sectionCount", p.topology->section_count}};
                    if (p.topology->start_junction) {
                        topology["startJunction"] = *p.topology->start_junction;
                    }
                    if (p.topology->end_junction) {
                        topology["endJunction"] = *p.topology->end_junction;
                    }
                    j["topology"] = std::move(topology);
                }
            } else if constexpr (std::is_same_v<T, document::DirectionalFillParams>) {
                json guides = json::array();
                for (const auto& g : p.guides) {
                    guides.push_back(path_to_json(g));
                }
                json breaks = json::array();
                for (const auto& b : p.break_lines) {
                    breaks.push_back(path_to_json(b));
                }
                j = {{"type", "directional"},
                     {"guides", std::move(guides)},
                     {"breakLines", std::move(breaks)},
                     {"rowSpacing", p.row_spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"edgeWeight", p.edge_weight},
                     {"inset", p.inset.value},
                     {"stagger", p.stagger},
                     {"underlayEdge", p.underlay_edge},
                     {"underlayParallel", p.underlay_parallel},
                     {"underlayInset", p.underlay_inset.value},
                     {"underlaySpacing", p.underlay_spacing.value},
                     {"hiddenUnderpath", p.hidden_underpath},
                     {"sectorOverlap", p.sector_overlap.value},
                     {"handmade", p.handmade},
                     {"handmadeIntensity", p.handmade_intensity},
                     {"seed", p.seed}};
                if (p.underlay_mode != document::UnderlayMode::Manual) {
                    j["underlayMode"] = static_cast<int>(p.underlay_mode);
                }
                // HP-ENG-001.b : écrit seulement hors défaut (un .osp inchangé reste inchangé).
                if (p.pull_mode != document::PullMode::Manual) {
                    j["pullMode"] = static_cast<int>(p.pull_mode);
                }
                if (p.edge_outline) {
                    j["edgeOutline"] = true;
                }
                if (p.pull_compensation.value != 0) {
                    j["pullCompensation"] = p.pull_compensation.value;
                }
                if (p.underlay_zigzag) {
                    j["underlayZigzag"] = true;
                }
                if (p.spacing_regularity != 0.0) {
                    j["spacingRegularity"] = p.spacing_regularity;
                }
                if (p.smooth_field) {
                    j["smoothField"] = true;
                }
                if (p.density_gradient) {
                    const auto& g = *p.density_gradient;
                    j["densityGradient"] = {{"fromX", g.from.x.value},
                                            {"fromY", g.from.y.value},
                                            {"toX", g.to.x.value},
                                            {"toY", g.to.y.value},
                                            {"spacingFrom", g.spacing_from.value},
                                            {"spacingTo", g.spacing_to.value}};
                    if (g.interpolate_density) {
                        j["densityGradient"]["interpolateDensity"] = true;
                    }
                    // Absent = linéaire : un .osp sans courbe reste identique octet pour octet.
                    if (g.curve != document::DensityCurve::Linear) {
                        j["densityGradient"]["curve"] = static_cast<int>(g.curve);
                    }
                    if (g.texture != document::DensityTexture::None) {
                        j["densityGradient"]["texture"] = static_cast<int>(g.texture);
                        j["densityGradient"]["textureStrength"] =
                            std::clamp(g.texture_strength, 0.0, 1.0);
                        j["densityGradient"]["textureSeed"] = g.texture_seed;
                    }
                    if (g.geometry != document::DensityGeometry::Linear) {
                        j["densityGradient"]["geometry"] = static_cast<int>(g.geometry);
                    }
                    if (g.curve_bend != 0.0) {
                        j["densityGradient"]["bend"] = g.curve_bend;
                    }
                    if (!g.density_stops.empty()) {
                        auto stops = json::array();
                        for (const auto& stop : g.density_stops) {
                            // Grille partagée : [position, poids, début de tranche].
                            stops.push_back(
                                g.shared_rows
                                    ? json::array({stop.position, stop.weight, stop.lower})
                                    : json::array({stop.position, stop.weight}));
                        }
                        j["densityGradient"]["densityStops"] = std::move(stops);
                        if (g.shared_rows) {
                            j["densityGradient"]["sharedRows"] = true;
                        }
                    }
                    if (g.slice_grid) {
                        // Tranche lue dans une grille (fondu à parts image) : grille partagée
                        // (`sharedRows`) ou rangées continues à écart selon la part.
                        if (g.shared_rows) {
                            j["densityGradient"]["sharedRows"] = true;
                        }
                        j["densityGradient"]["sliceGrid"] = weight_grid_to_json(*g.slice_grid);
                    }
                }
            } else if constexpr (std::is_same_v<T, document::AutoSatinParams>) {
                json guides = json::array();
                for (const auto& g : p.guides) {
                    json guide = {{"x", g.anchor.x.value},
                                  {"y", g.anchor.y.value},
                                  {"angle", g.angle.radians},
                                  {"absolute", g.absolute}};
                    // Absent = guide droit : un .osp sans courbe reste identique octet pour octet.
                    if (!g.path.empty()) {
                        json path = json::array();
                        for (const Vec2um& point : g.path) {
                            path.push_back(json::array({point.x.value, point.y.value}));
                        }
                        guide["path"] = std::move(path);
                    }
                    // SATIN-DIR-01 : clés écrites seulement hors défaut (guide historique
                    // inchangé octet pour octet).
                    if (g.bar_end) {
                        guide["barEnd"] = json::array({g.bar_end->x.value, g.bar_end->y.value});
                    }
                    if (g.id) {
                        guide["id"] = *g.id;
                    }
                    if (g.origin == document::GuideOrigin::Automatic) {
                        guide["origin"] = "automatic";
                    }
                    if (g.terminal) {
                        guide["terminal"] = true;
                    }
                    guides.push_back(std::move(guide));
                }
                j = {{"type", "autoSatin"},
                     {"guides", std::move(guides)},
                     {"spacing", p.spacing.value},
                     {"splitStitch", static_cast<int>(p.split_stitch)},
                     {"splitThreshold", p.split_threshold.value},
                     {"splitLength", p.split_length.value},
                     {"shortStitch", static_cast<int>(p.short_stitch)},
                     {"pullCompensation", p.pull_compensation.value},
                     {"centerUnderlay", p.center_underlay},
                     {"underlayEdge", p.underlay_edge},
                     {"underlayZigzag", p.underlay_zigzag},
                     {"pullLeft", p.pull_left.value},
                     {"pullRight", p.pull_right.value},
                     {"pushStart", p.push_start.value},
                     {"pushEnd", p.push_end.value},
                     {"capStart", static_cast<int>(p.cap_start)},
                     {"capEnd", static_cast<int>(p.cap_end)},
                     {"lockStart", static_cast<int>(p.lock_start)},
                     {"lockEnd", static_cast<int>(p.lock_end)},
                     {"lockLength", p.lock_length.value},
                     {"lockPasses", p.lock_passes}};
                if (p.underlay_mode != document::UnderlayMode::Manual) {
                    j["underlayMode"] = static_cast<int>(p.underlay_mode);
                }
                // HP-ENG-001.b : écrit seulement hors défaut (un .osp inchangé reste inchangé).
                if (p.pull_mode != document::PullMode::Manual) {
                    j["pullMode"] = static_cast<int>(p.pull_mode);
                }
                if (p.compact_axis) {
                    j["compactAxis"] = true;
                }
                if (p.auto_spacing) {
                    j["autoSpacing"] = true;
                }
                if (p.corner_mode != document::SatinCorner::None) {
                    j["cornerMode"] = static_cast<int>(p.corner_mode);
                }
                if (p.corner_threshold != document::AutoSatinParams{}.corner_threshold) {
                    j["cornerThreshold"] = p.corner_threshold.radians;
                }
                // HP-STI-022 : bord irrégulier, écrit seulement hors défaut.
                if (p.jagged != document::SatinJagged::None) {
                    j["jagged"] = static_cast<int>(p.jagged);
                }
                if (p.jagged_amplitude != document::AutoSatinParams{}.jagged_amplitude) {
                    j["jaggedAmplitude"] = p.jagged_amplitude.value;
                }
                if (p.jagged_seed != document::AutoSatinParams{}.jagged_seed) {
                    j["jaggedSeed"] = p.jagged_seed;
                }
                // Méthode : par nom, seulement si elle n'est pas le défaut (le fichier reste
                // lisible par une version antérieure tant que le squelette est utilisé).
                if (p.strategy != document::AutoSatinStrategy::Skeleton) {
                    j["strategy"] = std::string(document::auto_satin_strategy_id(p.strategy));
                }
                if (p.sweep_angle) {
                    j["sweepAngle"] = p.sweep_angle->radians;
                }
                if (p.entry_point) {
                    j["entryPoint"] = {{"x", p.entry_point->x.value},
                                       {"y", p.entry_point->y.value}};
                }
                if (p.exit_point) {
                    j["exitPoint"] = {{"x", p.exit_point->x.value}, {"y", p.exit_point->y.value}};
                }
            } else if constexpr (std::is_same_v<T, document::BlanketStitchParams>) {
                j = {{"type", "blanket"},
                     {"style", static_cast<int>(p.style)},
                     {"width", p.width.value},
                     {"spacing", p.spacing.value},
                     {"side", static_cast<int>(p.side)}};
            } else if constexpr (std::is_same_v<T, document::AppliqueParams>) {
                j = {{"type", "applique"},
                     {"placementLength", p.placement_length.value},
                     {"tack", static_cast<int>(p.tack)},
                     {"tackWidth", p.tack_width.value},
                     {"tackSpacing", p.tack_spacing.value},
                     {"coverWidth", p.cover_width.value},
                     {"coverDensity", p.cover_density.value},
                     {"cutOffset", p.cut_offset.value},
                     {"stops", p.stops}};
            } else if constexpr (std::is_same_v<T, document::ContourFillParams>) {
                j = {{"type", "contourFill"},
                     {"rowSpacing", p.row_spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"minLength", p.min_length.value},
                     {"inset", p.inset.value},
                     {"spiral", p.spiral},
                     {"hiddenUnderpath", p.hidden_underpath}};
                if (p.center) { // FILL-CENTER : absent = anneaux décalés du bord
                    j["center"] = {{"x", p.center->x.value}, {"y", p.center->y.value}};
                }
            } else if constexpr (std::is_same_v<T, document::MotifRunParams>) {
                j = {{"type", "motifRun"},
                     {"motif", static_cast<int>(p.motif)},
                     {"size", p.size.value},
                     {"spacing", p.spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"minLength", p.min_length.value},
                     {"alternate", p.alternate}};
            } else if constexpr (std::is_same_v<T, document::MotifFillParams>) {
                j = {{"type", "motifFill"},
                     {"motif", static_cast<int>(p.motif)},
                     {"size", p.size.value},
                     {"spacing", p.spacing.value},
                     {"angle", p.angle.radians},
                     {"stagger", p.stagger},
                     {"inset", p.inset.value},
                     {"stitchLength", p.stitch_length.value},
                     {"minLength", p.min_length.value},
                     {"hiddenUnderpath", p.hidden_underpath}};
                if (p.scatter != 0.0) {
                    j["scatter"] = p.scatter;
                }
            } else if constexpr (std::is_same_v<T, document::RadialFillParams> ||
                                 std::is_same_v<T, document::SpiralFillParams>) {
                // HP-STI-008 / 009 : mêmes clés, `type` distinct.
                j = {{"type",
                      std::is_same_v<T, document::RadialFillParams> ? "radialFill" : "spiralFill"},
                     {"rowSpacing", p.row_spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"minLength", p.min_length.value},
                     {"inset", p.inset.value},
                     {"hiddenUnderpath", p.hidden_underpath}};
                if (p.center) {
                    j["center"] = {{"x", p.center->x.value}, {"y", p.center->y.value}};
                }
                if constexpr (std::is_same_v<T, document::SpiralFillParams>) {
                    j["clockwise"] = p.clockwise;
                }
            } else if constexpr (std::is_same_v<T, document::CrosshatchFillParams>) {
                j = {{"type", "crosshatchFill"},
                     {"angle", p.angle.radians},
                     {"layers", p.layers},
                     {"rowSpacing", p.row_spacing.value},
                     {"stitchLength", p.stitch_length.value},
                     {"inset", p.inset.value},
                     {"hiddenUnderpath", p.hidden_underpath}};
                if (p.tie_down.value != 0) {
                    j["tieDown"] = p.tie_down.value;
                }
            } else if constexpr (std::is_same_v<T, document::CrossStitchParams>) {
                j = {{"type", "crossStitch"},
                     {"cell", p.cell.value},
                     {"gridAngle", p.grid_angle.radians},
                     {"fullCross", p.full_cross},
                     {"passes", p.passes},
                     {"hiddenUnderpath", p.hidden_underpath}};
            } else if constexpr (std::is_same_v<T, document::MulticolorGradientParams>) {
                // Fondu multicolore (mission 2026-11-14) : ancre sans point propre. `palette` et
                // `transition` sont la seule source de vérité documentaire ; les couches
                // physiques (satin/tatami/directionnel tagués MultiBlendLink) sont régénérées,
                // jamais relues pour reconstruire l'ancre (comme `density_stops`, jamais écrits
                // ici : reconstruits par le moteur pour chaque couche).
                json palette = json::array();
                for (const auto& thread : p.palette) {
                    json entry = {{"rgb", rgb_to_json(thread.rgb)}};
                    if (thread.curve != document::DensityCurve::Linear) {
                        entry["curve"] = static_cast<int>(thread.curve);
                    }
                    if (thread.thread) {
                        entry["thread"] = {{"chart", thread.thread->chart_id},
                                           {"code", thread.thread->code}};
                    }
                    palette.push_back(std::move(entry));
                }
                const auto& g = p.transition;
                json transition = {{"fromX", g.from.x.value},
                                   {"fromY", g.from.y.value},
                                   {"toX", g.to.x.value},
                                   {"toY", g.to.y.value},
                                   {"spacingFrom", g.spacing_from.value},
                                   {"spacingTo", g.spacing_to.value}};
                if (g.interpolate_density) {
                    transition["interpolateDensity"] = true;
                }
                if (g.curve != document::DensityCurve::Linear) {
                    transition["curve"] = static_cast<int>(g.curve);
                }
                if (g.texture != document::DensityTexture::None) {
                    transition["texture"] = static_cast<int>(g.texture);
                    transition["textureStrength"] = std::clamp(g.texture_strength, 0.0, 1.0);
                    transition["textureSeed"] = g.texture_seed;
                }
                if (g.geometry != document::DensityGeometry::Linear) {
                    transition["geometry"] = static_cast<int>(g.geometry);
                }
                if (g.curve_bend != 0.0) {
                    transition["bend"] = g.curve_bend;
                }
                j = {{"type", "multicolorGradient"},
                     {"method", std::string(document::gradient_method_id(p.method))},
                     {"palette", std::move(palette)},
                     {"transition", std::move(transition)},
                     {"complementary", p.complementary}};
                if (p.satin_density.value != 400) {
                    j["satinDensity"] = p.satin_density.value;
                }
                if (p.crosshatch_layers != 2) {
                    j["crosshatchLayers"] = p.crosshatch_layers;
                }
                if (p.crosshatch_angle.radians != 0.0) {
                    j["crosshatchAngle"] = p.crosshatch_angle.radians;
                }
                if (p.stitch_angle) {
                    j["stitchAngle"] = p.stitch_angle->radians;
                }
                if (p.end_density != 0.15) {
                    j["endDensity"] = p.end_density;
                }
                if (p.image_weights) {
                    j["imageWeights"] = weight_grid_to_json(*p.image_weights);
                }
            }
            // HP-STI-033 : compensation du tirage (clés écrites seulement hors défaut).
            if constexpr (std::is_same_v<T, document::ContourFillParams> ||
                          std::is_same_v<T, document::MotifFillParams> ||
                          std::is_same_v<T, document::RadialFillParams> ||
                          std::is_same_v<T, document::SpiralFillParams> ||
                          std::is_same_v<T, document::CrosshatchFillParams>) {
                if (p.pull_compensation.value != 0) {
                    j["pullCompensation"] = p.pull_compensation.value;
                }
                if (p.pull_mode != document::PullMode::Manual) {
                    j["pullMode"] = static_cast<int>(p.pull_mode);
                }
            }
            return j;
        },
        params);
}

// HP-STI-033 : lecture de la compensation du tirage des remplissages radial, spirale, concentrique,
// motif et croisé (clés optionnelles ; Adaptive/Predicted n'existent pas ici : repli Manual).
template <class P> void read_simple_pull(const json& j, P& p) {
    p.pull_compensation =
        Micrometers{std::clamp(j.value("pullCompensation", p.pull_compensation.value), 0, 3'000)};
    const int mode = std::clamp(j.value("pullMode", 0), 0, 3);
    p.pull_mode = mode == static_cast<int>(document::PullMode::Auto) ? document::PullMode::Auto
                                                                     : document::PullMode::Manual;
}

Result<document::StitchParams> params_from_json(const json& j) {
    const std::string type = j.at("type").get<std::string>();
    if (type == "running") {
        document::RunningStitchParams p;
        p.stitch_length = Micrometers{j.at("stitchLength")};
        p.min_length = Micrometers{j.at("minLength")};
        p.repeats = j.at("repeats");
        // HP-STI-001 : champs optionnels (anciens .osp : point droit, décalage par défaut).
        const int style = j.value("style", 0);
        p.style = (style >= 0 && style <= 3) ? static_cast<document::RunningStyle>(style)
                                             : document::RunningStyle::Run;
        p.stem_offset = Micrometers{j.value("stemOffset", p.stem_offset.value)};
        // Longueur adaptative à la courbure : absente des anciens .osp (0 = longueur fixe).
        p.chord_tolerance = Micrometers{j.value("chordTolerance", p.chord_tolerance.value)};
        return document::StitchParams{p};
    }
    if (type == "tatami") {
        document::TatamiParams p;
        p.angle = Angle{j.at("angle")};
        p.row_spacing = Micrometers{j.at("rowSpacing")};
        p.stitch_length = Micrometers{j.at("stitchLength")};
        p.inset = Micrometers{j.at("inset")};
        p.stagger = j.at("stagger");
        // Tatami avancé (Lot 7) : clés optionnelles, rétrocompatibles.
        p.underlay_edge = j.value("underlayEdge", false);
        p.underlay_parallel = j.value("underlayParallel", false);
        p.underlay_inset = Micrometers{j.value("underlayInset", 600)};
        p.underlay_spacing = Micrometers{j.value("underlaySpacing", 2'000)};
        p.hidden_underpath = j.value("hiddenUnderpath", false);
        // HP-ENG-001/002 : absents d'un .osp antérieur -> défauts du modèle. Valeurs bornées :
        // un fichier édité à la main ne doit pas produire une compensation absurde.
        p.pull_compensation = Micrometers{std::clamp(j.value("pullCompensation", 0), 0, 3'000)};
        p.underlay_mode =
            static_cast<document::UnderlayMode>(std::clamp(j.value("underlayMode", 0), 0, 1));
        p.pull_mode = static_cast<document::PullMode>(std::clamp(j.value("pullMode", 0), 0, 3));
        p.underlay_zigzag = j.value("underlayZigzag", false);
        p.row_end_clip = Micrometers{std::clamp(j.value("rowEndClip", 0), 0, 5'000)};
        p.edge_outline = j.value("edgeOutline", false);
        p.couching_spacing = Micrometers{std::clamp(j.value("couchingSpacing", 0), 0, 20'000)};
        p.couching_tie_spacing =
            Micrometers{std::clamp(j.value("couchingTieSpacing", 3'000), 1'000, 7'000)};
        if (j.contains("entryPoint")) {
            p.entry_point = Vec2um{Micrometers{j.at("entryPoint").at("x")},
                                   Micrometers{j.at("entryPoint").at("y")}};
        }
        return document::StitchParams{p};
    }
    if (type == "satin") {
        document::SatinParams p;
        p.rail_a = path_from_json(j.at("railA"));
        p.rail_b = path_from_json(j.at("railB"));
        // Barreaux : optionnels (projets antérieurs au schéma v2 -> aucun).
        if (j.contains("rungs")) {
            for (const auto& r : j.at("rungs")) {
                document::SatinRung rung{Vec2um{Micrometers{r.at("ax")}, Micrometers{r.at("ay")}},
                                         Vec2um{Micrometers{r.at("bx")}, Micrometers{r.at("by")}}};
                if (r.contains("linkId")) {
                    auto linkId = strict_uint32(r.at("linkId"), "linkId");
                    if (!linkId) {
                        return std::unexpected(linkId.error());
                    }
                    rung.link_id = *linkId;
                }
                p.rungs.push_back(std::move(rung));
            }
        }
        p.density = Micrometers{j.at("density")};
        p.pull_compensation = Micrometers{j.at("pullCompensation")};
        p.center_underlay = j.at("centerUnderlay");
        p.max_width = Micrometers{j.at("maxWidth")};
        p.max_width_hard = Micrometers{j.value("maxWidthHard", 48'000)};
        // Finitions Lot 3 : optionnelles (projets antérieurs -> défauts).
        p.short_stitch = static_cast<document::SatinShortStitch>(j.value("shortStitch", 0));
        p.split_stitch = static_cast<document::SatinSplit>(j.value("splitStitch", 0));
        p.cap_start = static_cast<document::SatinCap>(j.value("capStart", 0));
        p.cap_end = static_cast<document::SatinCap>(j.value("capEnd", 0));
        p.max_stitch_length = Micrometers{j.value("maxStitchLength", 7'000)};
        p.underlay_edge = j.value("underlayEdge", false);
        p.underlay_zigzag = j.value("underlayZigzag", false);
        p.pull_left = Micrometers{j.value("pullLeft", 0)};
        p.pull_right = Micrometers{j.value("pullRight", 0)};
        p.push_start = Micrometers{j.value("pushStart", 0)};
        p.push_end = Micrometers{j.value("pushEnd", 0)};
        p.lock_start = static_cast<document::SatinLock>(j.value("lockStart", 0));
        p.lock_end = static_cast<document::SatinLock>(j.value("lockEnd", 0));
        p.lock_length = Micrometers{j.value("lockLength", 800)};
        p.lock_passes = j.value("lockPasses", 2);
        p.underlay_mode =
            static_cast<document::UnderlayMode>(std::clamp(j.value("underlayMode", 0), 0, 1));
        p.pull_mode = static_cast<document::PullMode>(std::clamp(j.value("pullMode", 0), 0, 3));
        p.auto_spacing = j.value("autoSpacing", false);
        p.continuous = j.value("continuous", false);
        p.corner_mode =
            static_cast<document::SatinCorner>(std::clamp(j.value("cornerMode", 0), 0, 3));
        p.corner_threshold =
            Angle{std::clamp(j.value("cornerThreshold", p.corner_threshold.radians),
                             0.2617993877991494, 2.6179938779914940)};
        p.jagged = static_cast<document::SatinJagged>(std::clamp(j.value("jagged", 0), 0, 3));
        p.jagged_amplitude = Micrometers{std::clamp<std::int32_t>(
            j.value("jaggedAmplitude", p.jagged_amplitude.value), 200, 6'000)};
        p.jagged_seed = j.value("jaggedSeed", p.jagged_seed);
        if (j.contains("border") && j.at("border").is_object()) {
            const auto& bj = j.at("border");
            document::BorderSatinSpec spec;
            spec.width = Micrometers{std::clamp(bj.value("width", 3'000), 500, 20'000)};
            spec.side = static_cast<document::BorderSide>(std::clamp(bj.value("side", 0), 0, 2));
            spec.corner =
                static_cast<document::BorderCorner>(std::clamp(bj.value("corner", 0), 0, 1));
            spec.path_set =
                static_cast<std::uint32_t>(std::clamp(bj.value("pathSet", 0), 0, 100'000));
            spec.ring = static_cast<std::uint32_t>(std::clamp(bj.value("ring", 0), 0, 100'000));
            p.border = spec;
        }
        if (j.contains("entryPoint")) {
            p.entry_point = Vec2um{Micrometers{j.at("entryPoint").at("x")},
                                   Micrometers{j.at("entryPoint").at("y")}};
        }
        if (j.contains("exitPoint")) {
            p.exit_point = Vec2um{Micrometers{j.at("exitPoint").at("x")},
                                  Micrometers{j.at("exitPoint").at("y")}};
        }
        if (j.contains("topology")) {
            const auto& topology = j.at("topology");
            document::SatinSectionTopology section;
            auto sectionIndex = strict_uint32(topology.at("sectionIndex"), "sectionIndex");
            auto sectionCount = strict_uint32(topology.at("sectionCount"), "sectionCount");
            if (!sectionIndex) {
                return std::unexpected(sectionIndex.error());
            }
            if (!sectionCount) {
                return std::unexpected(sectionCount.error());
            }
            section.section_index = *sectionIndex;
            section.section_count = *sectionCount;
            if (section.section_count == 0 || section.section_index >= section.section_count) {
                return fail(ErrorCategory::InvalidFile,
                            "Topologie satin invalide : index de section hors réseau");
            }
            if (topology.contains("startJunction")) {
                auto start = strict_uint32(topology.at("startJunction"), "startJunction");
                if (!start) {
                    return std::unexpected(start.error());
                }
                section.start_junction = *start;
            }
            if (topology.contains("endJunction")) {
                auto end = strict_uint32(topology.at("endJunction"), "endJunction");
                if (!end) {
                    return std::unexpected(end.error());
                }
                section.end_junction = *end;
            }
            p.topology = section;
        }
        return document::StitchParams{p};
    }
    if (type == "directional") {
        // Remplissage directionnel : toutes les clés sauf `type` sont
        // optionnelles (défauts du modèle), pour qu'un fichier écrit par une
        // version ultérieure ajoutant des réglages reste lisible.
        document::DirectionalFillParams p;
        if (j.contains("guides")) {
            for (const auto& g : j.at("guides")) {
                p.guides.push_back(path_from_json(g));
            }
        }
        if (j.contains("breakLines")) {
            for (const auto& b : j.at("breakLines")) {
                p.break_lines.push_back(path_from_json(b));
            }
        }
        p.row_spacing = Micrometers{j.value("rowSpacing", 400)};
        p.stitch_length = Micrometers{j.value("stitchLength", 3'000)};
        p.edge_weight = j.value("edgeWeight", 0.0);
        p.inset = Micrometers{j.value("inset", 200)};
        p.stagger = j.value("stagger", 2);
        p.underlay_edge = j.value("underlayEdge", false);
        p.underlay_parallel = j.value("underlayParallel", false);
        p.underlay_inset = Micrometers{j.value("underlayInset", 600)};
        p.underlay_spacing = Micrometers{j.value("underlaySpacing", 2'000)};
        p.hidden_underpath = j.value("hiddenUnderpath", true);
        p.sector_overlap = Micrometers{j.value("sectorOverlap", 250)};
        p.handmade = j.value("handmade", false);
        p.handmade_intensity = j.value("handmadeIntensity", 50);
        p.underlay_mode =
            static_cast<document::UnderlayMode>(std::clamp(j.value("underlayMode", 0), 0, 1));
        p.pull_mode = static_cast<document::PullMode>(std::clamp(j.value("pullMode", 0), 0, 3));
        p.edge_outline = j.value("edgeOutline", false);
        p.pull_compensation = Micrometers{std::clamp(j.value("pullCompensation", 0), 0, 3'000)};
        p.underlay_zigzag = j.value("underlayZigzag", false);
        // Valeur hors [0 ; 1] ou non finie : bornée (fichier édité à la main).
        p.spacing_regularity = std::clamp(j.value("spacingRegularity", 0.0), 0.0, 1.0);
        p.smooth_field = j.value("smoothField", false);
        if (j.contains("densityGradient") && j.at("densityGradient").is_object()) {
            const auto& g = j.at("densityGradient");
            document::DensityGradient grad;
            grad.from = Vec2um{Micrometers{g.value("fromX", 0)}, Micrometers{g.value("fromY", 0)}};
            grad.to = Vec2um{Micrometers{g.value("toX", 0)}, Micrometers{g.value("toY", 0)}};
            grad.spacing_from = Micrometers{g.value("spacingFrom", 400)};
            grad.spacing_to = Micrometers{g.value("spacingTo", 400)};
            grad.interpolate_density = g.value("interpolateDensity", false);
            // Valeur inconnue (fichier édité à la main ou plus récent) : linéaire.
            const int curve = g.value("curve", 0);
            // Conserver les identifiants historiques 0..4 ; les profils 5..8
            // sont optionnels. Les valeurs inconnues sont toujours rejetees.
            grad.curve = document::DensityCurve::Linear;
            if (curve >= 0 && curve <= static_cast<int>(document::DensityCurve::ConcaveConvex)) {
                grad.curve = static_cast<document::DensityCurve>(curve);
            }
            const int texture = g.value("texture", 0);
            grad.texture = texture == 1   ? document::DensityTexture::Feathered
                           : texture == 2 ? document::DensityTexture::Stippled
                           : texture == 3 ? document::DensityTexture::LongShort
                                          : document::DensityTexture::None;
            // Les valeurs indéfinies ne doivent pas provoquer de calcul non borné.
            if (grad.texture != document::DensityTexture::None) {
                const double raw = g.value("textureStrength", 0.35);
                grad.texture_strength = std::isfinite(raw) ? std::clamp(raw, 0.0, 1.0) : 0.35;
                auto textureSeed =
                    strict_uint32(g.value("textureSeed", json(1)), "densityGradient.textureSeed");
                if (!textureSeed)
                    return std::unexpected(textureSeed.error());
                grad.texture_seed = *textureSeed;
            }
            const int geometry = g.value("geometry", 0);
            grad.geometry = document::is_valid_density_geometry(geometry)
                                ? static_cast<document::DensityGeometry>(geometry)
                                : document::DensityGeometry::Linear;
            const double bend = g.value("bend", 0.0);
            grad.curve_bend = std::isfinite(bend) ? std::clamp(bend, -1.0, 1.0) : 0.0;
            if (g.contains("densityStops")) {
                const auto& stops = g.at("densityStops");
                grad.shared_rows = g.value("sharedRows", false);
                // Jusqu'à 7 transitions × 8 échantillons + 1 arrêts (profils courbes).
                const std::size_t maxStops = 64;
                const std::size_t arity = grad.shared_rows ? 3 : 2;
                if (!stops.is_array() || stops.size() < 2 || stops.size() > maxStops) {
                    return fail(ErrorCategory::InvalidFile, "Fondu : profil de densité invalide.");
                }
                double previous = -1.0;
                for (const auto& point : stops) {
                    if (!point.is_array() || point.size() != arity || !point[0].is_number() ||
                        !point[1].is_number() || (arity == 3 && !point[2].is_number())) {
                        return fail(ErrorCategory::InvalidFile,
                                    "Fondu : arrêt de densité invalide.");
                    }
                    const double position = point[0].get<double>();
                    const double weight = point[1].get<double>();
                    const double lower = arity == 3 ? point[2].get<double>() : 0.0;
                    if (!std::isfinite(position) || !std::isfinite(weight) ||
                        !std::isfinite(lower) || position < 0.0 || position > 1.0 || weight < 0.0 ||
                        weight > 1.0 || lower < 0.0 || lower + weight > 1.0 + 1e-6 ||
                        position <= previous) {
                        return fail(ErrorCategory::InvalidFile, "Fondu : poids hors limites.");
                    }
                    grad.density_stops.push_back({position, weight, lower});
                    previous = position;
                }
            }
            if (g.contains("sliceGrid")) {
                auto slice = weight_grid_from_json(g.at("sliceGrid"));
                if (!slice || slice->channels != 2) {
                    return fail(ErrorCategory::InvalidFile,
                                "Fondu : grille de tranche invalide (sliceGrid).");
                }
                for (std::size_t i = 0; i < slice->values.size(); i += 2) {
                    if (slice->values[i] > slice->values[i + 1]) {
                        return fail(ErrorCategory::InvalidFile,
                                    "Fondu : tranche inversée dans sliceGrid.");
                    }
                }
                grad.shared_rows = g.value("sharedRows", false);
                grad.slice_grid = std::move(*slice);
            }
            p.density_gradient = grad;
        }
        if (j.contains("seed")) {
            auto seed = strict_uint32(j.at("seed"), "seed");
            if (!seed) {
                return std::unexpected(seed.error());
            }
            p.seed = *seed;
        }
        return document::StitchParams{p};
    }
    if (type == "autoSatin") {
        // Auto-satin : toutes les clés sauf `type` sont optionnelles (défauts du
        // modèle), pour qu'un fichier écrit par une version ultérieure reste lisible.
        document::AutoSatinParams p;
        // Un fichier édité à la main ou corrompu ne doit jamais figer la génération
        // (espacement nul), tronquer une coordonnée ni fabriquer une énumération invalide.
        const auto badNumber = [](const json& v, const char* name, std::int64_t lo,
                                  std::int64_t hi) -> std::optional<std::string> {
            if (v.is_null()) {
                return std::nullopt; // absent : valeur par défaut
            }
            if (!v.is_number_integer()) {
                return std::string("autoSatin : « ") + name + " » doit être un entier";
            }
            const auto n =
                v.is_number_unsigned()
                    ? static_cast<std::int64_t>(std::min<std::uint64_t>(
                          v.get<std::uint64_t>(),
                          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())))
                    : v.get<std::int64_t>();
            if (n < lo || n > hi) {
                return std::string("autoSatin : « ") + name + " » hors limites";
            }
            return std::nullopt;
        };
        constexpr std::int64_t kCoordMax = 1'000'000'000;
        const auto field = [&](const char* name) {
            return j.contains(name) ? j.at(name) : json(nullptr);
        };
        struct Range {
            const char* name;
            std::int64_t lo, hi;
        };
        for (const Range& r :
             {Range{"spacing", 50, 5'000}, Range{"splitThreshold", 500, 1'000'000},
              Range{"splitLength", 500, 1'000'000}, Range{"splitStitch", 0, 3},
              Range{"shortStitch", 0, 3}, Range{"capStart", 0, 3}, Range{"capEnd", 0, 3},
              Range{"lockStart", 0, 3}, Range{"lockEnd", 0, 3}, Range{"lockPasses", 0, 10},
              Range{"lockLength", 0, 20'000}, Range{"pullCompensation", -5'000, 5'000},
              Range{"pullLeft", -5'000, 5'000}, Range{"pullRight", -5'000, 5'000},
              Range{"pushStart", -5'000, 5'000}, Range{"pushEnd", -5'000, 5'000},
              Range{"underlayMode", 0, 1}, Range{"pullMode", 0, 3}, Range{"cornerMode", 0, 3}}) {
            if (const auto err = badNumber(field(r.name), r.name, r.lo, r.hi)) {
                return fail(ErrorCategory::InvalidFile, *err);
            }
        }
        if (j.contains("guides")) {
            for (const auto& g : j.at("guides")) {
                for (const char* axis : {"x", "y"}) {
                    if (const auto err = badNumber(g.contains(axis) ? g.at(axis) : json(nullptr),
                                                   axis, -kCoordMax, kCoordMax)) {
                        return fail(ErrorCategory::InvalidFile, *err);
                    }
                }
            }
        }
        if (j.contains("guides")) {
            for (const auto& g : j.at("guides")) {
                document::AutoSatinGuide guide;
                guide.anchor = Vec2um{Micrometers{g.at("x")}, Micrometers{g.at("y")}};
                guide.angle = Angle{g.value("angle", 0.0)};
                guide.absolute = g.value("absolute", false);
                if (g.contains("path")) {
                    for (const auto& point : g.at("path")) {
                        guide.path.push_back(
                            Vec2um{Micrometers{point.at(0)}, Micrometers{point.at(1)}});
                    }
                }
                if (g.contains("barEnd")) {
                    const auto& end = g.at("barEnd");
                    guide.bar_end = Vec2um{Micrometers{end.at(0)}, Micrometers{end.at(1)}};
                }
                if (g.contains("id")) {
                    guide.id = g.at("id").get<std::uint32_t>();
                }
                guide.origin = g.value("origin", std::string{"manual"}) == "automatic"
                                   ? document::GuideOrigin::Automatic
                                   : document::GuideOrigin::Manual;
                guide.terminal = g.value("terminal", false);
                p.guides.push_back(guide);
            }
        }
        p.spacing = Micrometers{j.value("spacing", 400)};
        p.split_stitch = static_cast<document::SatinSplit>(
            j.value("splitStitch", static_cast<int>(p.split_stitch)));
        p.split_threshold = Micrometers{j.value("splitThreshold", 7'000)};
        p.split_length = Micrometers{j.value("splitLength", 4'000)};
        p.short_stitch = static_cast<document::SatinShortStitch>(
            j.value("shortStitch", static_cast<int>(p.short_stitch)));
        p.pull_compensation = Micrometers{j.value("pullCompensation", 0)};
        p.center_underlay = j.value("centerUnderlay", true);
        p.underlay_edge = j.value("underlayEdge", false);
        p.underlay_zigzag = j.value("underlayZigzag", false);
        p.pull_left = Micrometers{j.value("pullLeft", 0)};
        p.pull_right = Micrometers{j.value("pullRight", 0)};
        p.push_start = Micrometers{j.value("pushStart", 0)};
        p.push_end = Micrometers{j.value("pushEnd", 0)};
        p.cap_start = static_cast<document::SatinCap>(j.value("capStart", 0));
        p.cap_end = static_cast<document::SatinCap>(j.value("capEnd", 0));
        p.lock_start = static_cast<document::SatinLock>(j.value("lockStart", 0));
        p.lock_end = static_cast<document::SatinLock>(j.value("lockEnd", 0));
        p.lock_length = Micrometers{j.value("lockLength", 800)};
        p.lock_passes = j.value("lockPasses", 2);
        p.underlay_mode = static_cast<document::UnderlayMode>(j.value("underlayMode", 0));
        p.pull_mode = static_cast<document::PullMode>(std::clamp(j.value("pullMode", 0), 0, 3));
        p.compact_axis = j.value("compactAxis", false);
        p.auto_spacing = j.value("autoSpacing", false);
        p.corner_mode =
            static_cast<document::SatinCorner>(std::clamp(j.value("cornerMode", 0), 0, 3));
        p.corner_threshold =
            Angle{std::clamp(j.value("cornerThreshold", p.corner_threshold.radians),
                             0.2617993877991494, 2.6179938779914940)};
        p.jagged = static_cast<document::SatinJagged>(std::clamp(j.value("jagged", 0), 0, 3));
        p.jagged_amplitude = Micrometers{std::clamp<std::int32_t>(
            j.value("jaggedAmplitude", p.jagged_amplitude.value), 200, 6'000)};
        p.jagged_seed = j.value("jaggedSeed", p.jagged_seed);
        if (j.contains("strategy")) {
            // Une méthode inconnue (fichier d'une version plus récente) est REFUSÉE : la
            // remplacer par le squelette ferait changer le satin à l'insu de l'utilisateur.
            const auto id = j.at("strategy");
            const auto parsed = id.is_string()
                                    ? document::parse_auto_satin_strategy(id.get<std::string>())
                                    : std::nullopt;
            if (!parsed) {
                return fail(ErrorCategory::UnsupportedFormat,
                            "Méthode d'auto-satin inconnue dans le projet (" +
                                (id.is_string() ? "« " + id.get<std::string>() + " »"
                                                : std::string("valeur invalide")) +
                                "). Ce projet vient peut-être d'une version plus récente "
                                "d'OpenStitch.");
            }
            p.strategy = *parsed;
        }
        if (j.contains("sweepAngle")) {
            const auto& a = j.at("sweepAngle");
            if (!a.is_number() || !std::isfinite(a.get<double>())) {
                return fail(ErrorCategory::InvalidFile, "sweepAngle : angle invalide");
            }
            p.sweep_angle = Angle{a.get<double>()};
        }
        if (j.contains("entryPoint")) {
            p.entry_point = Vec2um{Micrometers{j.at("entryPoint").at("x")},
                                   Micrometers{j.at("entryPoint").at("y")}};
        }
        if (j.contains("exitPoint")) {
            p.exit_point = Vec2um{Micrometers{j.at("exitPoint").at("x")},
                                  Micrometers{j.at("exitPoint").at("y")}};
        }
        return document::StitchParams{p};
    }
    if (type == "blanket") {
        // Blanket / zigzag (HP-STI-003) : toutes les clés sauf `type` sont optionnelles.
        document::BlanketStitchParams p;
        const int style = j.value("style", static_cast<int>(p.style));
        const int side = j.value("side", static_cast<int>(p.side));
        if (style < 0 || style > 1 || side < 0 || side > 2) {
            return fail(ErrorCategory::InvalidFile, "blanket : style ou côté hors limites");
        }
        p.style = static_cast<document::BlanketStyle>(style);
        p.side = static_cast<document::BlanketSide>(side);
        p.width = Micrometers{j.value("width", p.width.value)};
        p.spacing = Micrometers{j.value("spacing", p.spacing.value)};
        return document::StitchParams{p};
    }
    if (type == "applique") {
        // Appliqué (HP-SPEC-001) : toutes les clés sauf `type` sont optionnelles ; valeurs bornées.
        document::AppliqueParams p;
        const int tack = j.value("tack", static_cast<int>(p.tack));
        if (tack < 0 || tack > 2) {
            return fail(ErrorCategory::InvalidFile, "applique : point de maintien hors limites");
        }
        p.tack = static_cast<document::AppliqueTack>(tack);
        p.placement_length = Micrometers{
            std::clamp(j.value("placementLength", p.placement_length.value), 1'000, 7'000)};
        p.tack_width =
            Micrometers{std::clamp(j.value("tackWidth", p.tack_width.value), 200, 20'000)};
        p.tack_spacing =
            Micrometers{std::clamp(j.value("tackSpacing", p.tack_spacing.value), 300, 20'000)};
        p.cover_width =
            Micrometers{std::clamp(j.value("coverWidth", p.cover_width.value), 500, 20'000)};
        p.cover_density =
            Micrometers{std::clamp(j.value("coverDensity", p.cover_density.value), 200, 1'500)};
        p.cut_offset =
            Micrometers{std::clamp(j.value("cutOffset", p.cut_offset.value), -5'000, 5'000)};
        p.stops = j.value("stops", p.stops);
        return document::StitchParams{p};
    }
    if (type == "contourFill") {
        // Remplissage concentrique : toutes les clés sauf `type` sont optionnelles (défauts du
        // modèle) ; valeurs bornées (fichier édité à la main).
        document::ContourFillParams p;
        p.row_spacing = Micrometers{std::clamp(j.value("rowSpacing", 400), 100, 10'000)};
        p.stitch_length = Micrometers{std::clamp(j.value("stitchLength", 3'000), 1'000, 7'000)};
        p.min_length = Micrometers{std::clamp(j.value("minLength", 500), 0, 7'000)};
        p.inset = Micrometers{std::clamp(j.value("inset", 200), 0, 10'000)};
        p.spiral = j.value("spiral", true);
        p.hidden_underpath = j.value("hiddenUnderpath", true);
        read_simple_pull(j, p);
        if (j.contains("center")) {
            p.center =
                Vec2um{Micrometers{j.at("center").at("x")}, Micrometers{j.at("center").at("y")}};
        }
        return document::StitchParams{p};
    }
    if (type == "motifRun") {
        // Motif le long d'un chemin (HP-STI-002) : clés optionnelles, valeurs bornées.
        document::MotifRunParams p;
        const int motif = j.value("motif", static_cast<int>(p.motif));
        if (motif < 0 || motif > static_cast<int>(document::MotifId::Seed)) {
            return fail(ErrorCategory::InvalidFile, "motifRun : motif inconnu");
        }
        p.motif = static_cast<document::MotifId>(motif);
        p.size = Micrometers{std::clamp(j.value("size", p.size.value), 500, 40'000)};
        p.spacing = Micrometers{std::clamp(j.value("spacing", p.spacing.value), 1'000, 100'000)};
        p.stitch_length =
            Micrometers{std::clamp(j.value("stitchLength", p.stitch_length.value), 1'000, 7'000)};
        p.min_length = Micrometers{std::clamp(j.value("minLength", p.min_length.value), 0, 7'000)};
        p.alternate = j.value("alternate", p.alternate);
        return document::StitchParams{p};
    }
    if (type == "motifFill") {
        // Remplissage à motif (HP-STI-006) : clés optionnelles, valeurs bornées.
        document::MotifFillParams p;
        const int motif = j.value("motif", static_cast<int>(p.motif));
        if (motif < 0 || motif > static_cast<int>(document::MotifId::Seed)) {
            return fail(ErrorCategory::InvalidFile, "motifFill : motif inconnu");
        }
        p.motif = static_cast<document::MotifId>(motif);
        p.size = Micrometers{std::clamp(j.value("size", p.size.value), 500, 40'000)};
        p.spacing = Micrometers{std::clamp(j.value("spacing", p.spacing.value), 1'000, 100'000)};
        p.angle = Angle{j.value("angle", p.angle.radians)};
        p.stagger = j.value("stagger", p.stagger);
        p.inset = Micrometers{std::clamp(j.value("inset", p.inset.value), 0, 10'000)};
        p.stitch_length =
            Micrometers{std::clamp(j.value("stitchLength", p.stitch_length.value), 1'000, 7'000)};
        p.min_length = Micrometers{std::clamp(j.value("minLength", p.min_length.value), 0, 7'000)};
        p.hidden_underpath = j.value("hiddenUnderpath", p.hidden_underpath);
        const double scatter = j.value("scatter", 0.0);
        p.scatter = std::isfinite(scatter) ? std::clamp(scatter, 0.0, 1.0) : 0.0;
        read_simple_pull(j, p);
        return document::StitchParams{p};
    }
    if (type == "radialFill" || type == "spiralFill") {
        // HP-STI-008 / 009 : clés optionnelles (défauts du modèle), valeurs bornées.
        const auto common = [&](auto& p) {
            p.row_spacing = Micrometers{std::clamp(j.value("rowSpacing", 400), 100, 10'000)};
            p.stitch_length = Micrometers{std::clamp(j.value("stitchLength", 3'000), 1'000, 7'000)};
            p.min_length = Micrometers{std::clamp(j.value("minLength", 500), 0, 7'000)};
            p.inset = Micrometers{std::clamp(j.value("inset", 200), 0, 10'000)};
            p.hidden_underpath = j.value("hiddenUnderpath", true);
            read_simple_pull(j, p);
            if (j.contains("center")) {
                p.center = Vec2um{Micrometers{j.at("center").at("x")},
                                  Micrometers{j.at("center").at("y")}};
            }
        };
        if (type == "radialFill") {
            document::RadialFillParams p;
            common(p);
            return document::StitchParams{p};
        }
        document::SpiralFillParams p;
        common(p);
        p.clockwise = j.value("clockwise", false);
        return document::StitchParams{p};
    }
    if (type == "crosshatchFill") {
        document::CrosshatchFillParams p;
        const double angle = j.value("angle", 0.0);
        if (!std::isfinite(angle)) {
            return fail(ErrorCategory::InvalidFile, "crosshatchFill : angle invalide");
        }
        p.angle = Angle{angle};
        p.layers = std::clamp(j.value("layers", 2), 2, 3);
        p.row_spacing = Micrometers{std::clamp(j.value("rowSpacing", 1'500), 300, 10'000)};
        p.stitch_length = Micrometers{std::clamp(j.value("stitchLength", 3'000), 1'000, 7'000)};
        p.inset = Micrometers{std::clamp(j.value("inset", 200), 0, 10'000)};
        p.hidden_underpath = j.value("hiddenUnderpath", true);
        p.tie_down = Micrometers{std::clamp(j.value("tieDown", 0), 0, 4'000)};
        read_simple_pull(j, p);
        return document::StitchParams{p};
    }
    if (type == "crossStitch") {
        document::CrossStitchParams p;
        const double angle = j.value("gridAngle", 0.0);
        if (!std::isfinite(angle)) {
            return fail(ErrorCategory::InvalidFile, "crossStitch : gridAngle invalide");
        }
        p.grid_angle = Angle{angle};
        p.cell = Micrometers{std::clamp(j.value("cell", 2'500), 1'000, 8'000)};
        p.full_cross = j.value("fullCross", true);
        p.passes = std::clamp(j.value("passes", 1), 1, 3);
        p.hidden_underpath = j.value("hiddenUnderpath", true);
        return document::StitchParams{p};
    }
    if (type == "multicolorGradient") {
        // Ancre du fondu multicolore (mission 2026-11-14) : `method` obligatoire et persisté par
        // nom (jamais par entier, comme `AutoSatinStrategy`) -- une méthode inconnue (fichier
        // d'une version plus récente) est REFUSÉE, jamais substituée.
        if (!j.contains("method") || !j.at("method").is_string()) {
            return fail(ErrorCategory::InvalidFile, "multicolorGradient : « method » manquant");
        }
        const auto method = document::parse_gradient_method(j.at("method").get<std::string>());
        if (!method) {
            return fail(ErrorCategory::InvalidFile,
                        "multicolorGradient : méthode « " + j.at("method").get<std::string>() +
                            " » inconnue (fichier d'une version plus récente de OpenStitch)");
        }
        document::MulticolorGradientParams p;
        p.method = *method;
        p.complementary = j.value("complementary", true);
        if (!j.contains("palette") || !j.at("palette").is_array() || j.at("palette").empty() ||
            j.at("palette").size() > 8) {
            return fail(ErrorCategory::InvalidFile,
                        "multicolorGradient : « palette » doit porter de 1 à 8 fils");
        }
        for (const auto& pj : j.at("palette")) {
            if (!pj.is_object() || !pj.contains("rgb")) {
                return fail(ErrorCategory::InvalidFile,
                            "multicolorGradient : fil de palette mal formé");
            }
            document::GradientThread thread;
            thread.rgb = rgb_from_json(pj.at("rgb"));
            const int curve = pj.value("curve", 0);
            if (curve < 0 || curve > static_cast<int>(document::DensityCurve::ConcaveConvex)) {
                return fail(ErrorCategory::InvalidFile,
                            "multicolorGradient : courbe de fil inconnue");
            }
            thread.curve = static_cast<document::DensityCurve>(curve);
            if (pj.contains("thread")) {
                const auto& tj = pj.at("thread");
                if (!tj.is_object() || !tj.contains("chart") || !tj.contains("code")) {
                    return fail(ErrorCategory::InvalidFile,
                                "multicolorGradient : fil de nuancier mal formé");
                }
                thread.thread = thread_palette::ThreadKey{tj.at("chart").get<std::string>(),
                                                          tj.at("code").get<std::string>()};
            }
            p.palette.push_back(std::move(thread));
        }
        if (j.contains("transition")) {
            const auto& tj = j.at("transition");
            for (const char* key : {"fromX", "fromY", "toX", "toY", "spacingFrom", "spacingTo"}) {
                if (!tj.contains(key)) {
                    return fail(ErrorCategory::InvalidFile,
                                std::string("multicolorGradient : transition.") + key +
                                    " manquant");
                }
            }
            document::DensityGradient g;
            g.from = Vec2um{Micrometers{tj.at("fromX").get<std::int32_t>()},
                            Micrometers{tj.at("fromY").get<std::int32_t>()}};
            g.to = Vec2um{Micrometers{tj.at("toX").get<std::int32_t>()},
                          Micrometers{tj.at("toY").get<std::int32_t>()}};
            g.spacing_from = Micrometers{tj.at("spacingFrom").get<std::int32_t>()};
            g.spacing_to = Micrometers{tj.at("spacingTo").get<std::int32_t>()};
            g.interpolate_density = tj.value("interpolateDensity", false);
            if (tj.contains("curve")) {
                const int curve = tj.at("curve").get<int>();
                if (curve < 0 || curve > static_cast<int>(document::DensityCurve::ConcaveConvex)) {
                    return fail(ErrorCategory::InvalidFile,
                                "multicolorGradient : transition.curve inconnue");
                }
                g.curve = static_cast<document::DensityCurve>(curve);
            }
            if (tj.contains("texture")) {
                const int texture = tj.at("texture").get<int>();
                if (texture < 0 ||
                    texture > static_cast<int>(document::DensityTexture::LongShort)) {
                    return fail(ErrorCategory::InvalidFile,
                                "multicolorGradient : transition.texture inconnue");
                }
                g.texture = static_cast<document::DensityTexture>(texture);
                g.texture_strength =
                    std::clamp(tj.value("textureStrength", g.texture_strength), 0.0, 1.0);
                g.texture_seed = tj.value("textureSeed", g.texture_seed);
            }
            if (tj.contains("geometry")) {
                const int geometry = tj.at("geometry").get<int>();
                if (!document::is_valid_density_geometry(geometry)) {
                    return fail(ErrorCategory::InvalidFile,
                                "multicolorGradient : transition.geometry inconnue");
                }
                g.geometry = static_cast<document::DensityGeometry>(geometry);
            }
            g.curve_bend = tj.value("bend", 0.0);
            p.transition = g;
        }
        p.satin_density = Micrometers{std::clamp(j.value("satinDensity", 400), 100, 2'000)};
        p.crosshatch_layers = std::clamp(j.value("crosshatchLayers", 2), 2, 3);
        const double crosshatchAngle = j.value("crosshatchAngle", 0.0);
        if (!std::isfinite(crosshatchAngle)) {
            return fail(ErrorCategory::InvalidFile,
                        "multicolorGradient : crosshatchAngle invalide");
        }
        p.crosshatch_angle = Angle{crosshatchAngle};
        if (j.contains("stitchAngle")) {
            const double stitchAngle = j.at("stitchAngle").get<double>();
            if (!std::isfinite(stitchAngle)) {
                return fail(ErrorCategory::InvalidFile,
                            "multicolorGradient : stitchAngle invalide");
            }
            p.stitch_angle = Angle{stitchAngle};
        }
        const double endDensity = j.value("endDensity", 0.15);
        p.end_density = std::isfinite(endDensity) ? std::clamp(endDensity, 0.0, 1.0) : 0.15;
        if (j.contains("imageWeights")) {
            auto weights = weight_grid_from_json(j.at("imageWeights"));
            if (!weights || weights->channels != p.palette.size()) {
                return fail(ErrorCategory::InvalidFile,
                            "multicolorGradient : grille de parts invalide (imageWeights).");
            }
            p.image_weights = std::move(*weights);
        }
        return document::StitchParams{p};
    }
    return fail(ErrorCategory::InvalidFile, "Type de point inconnu : " + type);
}

// --- Retouches manuelles (Lot 8.1, ADR-014) ----------------------------------
//
// Validation stricte : un JSON malformé ou hors bornes renvoie une erreur
// utile (`ErrorCategory::InvalidFile`), jamais un comportement indéfini
// (troncature silencieuse d'un entier hors plage, par exemple). `nlohmann`
// stocke un entier positif dépassant l'`int64` comme `number_unsigned`
// (`std::uint64_t` exact, pas de conversion par `double`) : `editedFingerprint`
// peut donc dépasser 2^53 sans perte de bits, comme les `ObjectId`/`RegionId`
// existants (cf. `vo["id"]`/`ObjectId{...get<std::uint64_t>()}` ci-dessus).

Result<std::int32_t> strict_int32(const json& j, const char* field) {
    if (j.is_number_unsigned()) {
        const auto v = j.get<std::uint64_t>();
        if (v > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return fail(ErrorCategory::InvalidFile,
                        std::string("Retouche invalide : coordonnée hors limites (") + field + ")");
        }
        return static_cast<std::int32_t>(v);
    }
    if (j.is_number_integer()) {
        const auto v = j.get<std::int64_t>();
        if (v < std::numeric_limits<std::int32_t>::min() ||
            v > std::numeric_limits<std::int32_t>::max()) {
            return fail(ErrorCategory::InvalidFile,
                        std::string("Retouche invalide : coordonnée hors limites (") + field + ")");
        }
        return static_cast<std::int32_t>(v);
    }
    return fail(ErrorCategory::InvalidFile,
                std::string("Retouche invalide : coordonnée non entière (") + field + ")");
}

Result<std::int32_t> canvas_int32(const json& canvas, const char* field, std::int32_t fallback) {
    if (!canvas.contains(field)) {
        return fallback;
    }
    const auto parsed = strict_int32(canvas.at(field), field);
    if (!parsed) {
        return fail(ErrorCategory::InvalidFile, std::string("Cadre invalide : ") + field);
    }
    return *parsed;
}

Result<std::size_t> strict_index(const json& j) {
    // Verifie explicitement la borne avant cast : sur une plateforme ou
    // size_t < uint64_t (32 bits), un index JSON valide en uint64 pourrait
    // sinon tronquer silencieusement lors du static_cast.
    constexpr auto kMaxIndex = static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max());
    if (j.is_number_unsigned()) {
        const auto v = j.get<std::uint64_t>();
        if (v > kMaxIndex) {
            return fail(ErrorCategory::InvalidFile, "Retouche invalide : index hors limites");
        }
        return static_cast<std::size_t>(v);
    }
    if (j.is_number_integer()) {
        const auto v = j.get<std::int64_t>();
        if (v < 0) {
            return fail(ErrorCategory::InvalidFile, "Retouche invalide : index négatif");
        }
        if (static_cast<std::uint64_t>(v) > kMaxIndex) {
            return fail(ErrorCategory::InvalidFile, "Retouche invalide : index hors limites");
        }
        return static_cast<std::size_t>(v);
    }
    return fail(ErrorCategory::InvalidFile, "Retouche invalide : index non entier");
}

Result<std::uint64_t> strict_uint64(const json& j, const char* field) {
    if (j.is_number_unsigned()) {
        return j.get<std::uint64_t>();
    }
    if (j.is_number_integer()) {
        const auto v = j.get<std::int64_t>();
        if (v < 0) {
            return fail(ErrorCategory::InvalidFile,
                        std::string("Champ invalide (négatif) : ") + field);
        }
        return static_cast<std::uint64_t>(v);
    }
    return fail(ErrorCategory::InvalidFile, std::string("Champ non entier : ") + field);
}

Result<std::uint32_t> strict_uint32(const json& j, const char* field) {
    auto v = strict_uint64(j, field);
    if (!v) {
        return std::unexpected(v.error());
    }
    if (*v > std::numeric_limits<std::uint32_t>::max()) {
        return fail(ErrorCategory::InvalidFile, std::string("Champ hors limites : ") + field);
    }
    return static_cast<std::uint32_t>(*v);
}

Result<Vec2um> override_pos_from_json(const json& j) {
    if (!j.is_object() || !j.contains("x") || !j.contains("y")) {
        return fail(ErrorCategory::InvalidFile, "Retouche invalide : position malformée");
    }
    auto x = strict_int32(j.at("x"), "x");
    if (!x) {
        return std::unexpected(x.error());
    }
    auto y = strict_int32(j.at("y"), "y");
    if (!y) {
        return std::unexpected(y.error());
    }
    return Vec2um{Micrometers{*x}, Micrometers{*y}};
}

json override_to_json(const document::StitchOverride& ov) {
    json j;
    j["index"] = static_cast<std::uint64_t>(ov.base_index);
    if (ov.moved_to) {
        j["pos"] = {{"x", ov.moved_to->x.value}, {"y", ov.moved_to->y.value}};
    }
    if (ov.forced_type) {
        j["type"] = (*ov.forced_type == document::StitchPointType::Jump) ? "jump" : "stitch";
    }
    j["trimAfter"] = ov.trim_after;
    if (ov.deleted) {
        j["deleted"] = true;
    }
    if (!ov.inserted_after.empty()) {
        j["insertedAfter"] = json::array();
        for (const Vec2um& p : ov.inserted_after) {
            j["insertedAfter"].push_back({{"x", p.x.value}, {"y", p.y.value}});
        }
    }
    return j;
}

// Un `index` en double dans le tableau JSON est refusé (InvalidFile), il
// n'est PAS fusionné champ à champ avec l'entrée déjà lue. Décision revue
// (2026-08-01, audit) : le cadrage Lot 8 (SS4) proposait initialement de
// fusionner pour tolérer un outil tiers scindant les champs d'un même
// `base_index` sur plusieurs entrées JSON -- mais aucun producteur réel de ce
// format ne fait ça : les commandes (`begin_stitch_edit`,
// `project_commands.hpp`) et `override_to_json` ci-dessus garantissent chacun
// UNE seule entrée JSON par `base_index`. Un doublon ne peut donc venir que
// d'une écriture manuelle ou d'une corruption -- le rejeter explicitement
// suit la même politique de validation stricte que le reste de ce fichier
// (jamais de réinterprétation silencieuse d'un JSON suspect). Voir
// `docs/lot8-manual-editing-design.md` §4 (exemple mis à jour en conséquence).
Result<std::vector<document::StitchOverride>> overrides_from_json(const json& arr) {
    std::vector<document::StitchOverride> result;
    std::unordered_map<std::size_t, bool> seen_index;

    for (const auto& entry : arr) {
        if (!entry.is_object() || !entry.contains("index")) {
            return fail(ErrorCategory::InvalidFile, "Retouche invalide : index manquant");
        }
        auto idx = strict_index(entry.at("index"));
        if (!idx) {
            return std::unexpected(idx.error());
        }
        if (!seen_index.emplace(*idx, true).second) {
            return fail(ErrorCategory::InvalidFile,
                        "Retouche invalide : index en double (" + std::to_string(*idx) + ")");
        }

        document::StitchOverride ov;
        ov.base_index = *idx;

        if (entry.contains("pos")) {
            auto pos = override_pos_from_json(entry.at("pos"));
            if (!pos) {
                return std::unexpected(pos.error());
            }
            ov.moved_to = *pos;
        }
        if (entry.contains("type")) {
            const auto& t = entry.at("type");
            if (!t.is_string()) {
                return fail(ErrorCategory::InvalidFile, "Retouche invalide : type non textuel");
            }
            const std::string ts = t.get<std::string>();
            if (ts == "stitch") {
                ov.forced_type = document::StitchPointType::Stitch;
            } else if (ts == "jump") {
                ov.forced_type = document::StitchPointType::Jump;
            } else {
                return fail(ErrorCategory::InvalidFile,
                            "Retouche invalide : type inconnu (" + ts + ")");
            }
        }
        if (entry.contains("trimAfter")) {
            const auto& ta = entry.at("trimAfter");
            if (!ta.is_boolean()) {
                return fail(ErrorCategory::InvalidFile,
                            "Retouche invalide : trimAfter non booléen");
            }
            ov.trim_after = ta.get<bool>();
        }

        // Une entrée qui ne porte aucune modification effective (ni position,
        // ni type forcé, ni coupe demandée) est un no-op déguisé en retouche :
        // aucune commande du Lot 8.1 n'en produit (cf. Point 5,
        // `SetStitchTrimCommand`), donc seul un JSON malformé/hand-écrit peut
        // en contenir un -- refusé plutôt que silencieusement absorbé.
        if (entry.contains("deleted")) {
            const auto& d = entry.at("deleted");
            if (!d.is_boolean()) {
                return fail(ErrorCategory::InvalidFile, "Retouche invalide : deleted non booléen");
            }
            ov.deleted = d.get<bool>();
        }
        if (entry.contains("insertedAfter")) {
            const auto& ins = entry.at("insertedAfter");
            if (!ins.is_array()) {
                return fail(ErrorCategory::InvalidFile,
                            "Retouche invalide : insertedAfter doit être un tableau");
            }
            for (const auto& p : ins) {
                auto pos = override_pos_from_json(p);
                if (!pos) {
                    return std::unexpected(pos.error());
                }
                ov.inserted_after.push_back(*pos);
            }
        }

        if (!ov.moved_to.has_value() && !ov.forced_type.has_value() && !ov.trim_after &&
            !ov.deleted && ov.inserted_after.empty()) {
            return fail(ErrorCategory::InvalidFile,
                        "Retouche invalide : entrée sans modification effective (index " +
                            std::to_string(*idx) + ")");
        }

        result.push_back(ov);
    }
    return result;
}

// --- Lettrage (HP-TXT-001) ---------------------------------------------------

json text_to_json(const document::TextObject& t) {
    json j;
    j["id"] = t.id.value;
    j["text"] = t.text;
    j["fontFamily"] = t.font.family;
    j["fontFile"] = t.font.file;
    j["fontBuiltin"] = t.font.builtin;
    j["faceIndex"] = t.font.face_index;
    j["capHeight"] = t.cap_height.value;
    j["letterSpacing"] = t.letter_spacing.value;
    j["wordSpacing"] = t.word_spacing.value;
    j["lineSpacing"] = t.line_spacing;
    j["kerning"] = t.kerning;
    j["align"] = static_cast<int>(t.align);
    j["justifyWidth"] = t.justify_width.value;
    j["origin"] = vec_to_json(t.origin);
    j["rotation"] = t.rotation.radians;
    j["rgb"] = rgb_to_json(t.rgb);
    j["fill"] = static_cast<int>(t.fill);
    j["maxSatinWidth"] = t.max_satin_width.value;
    j["density"] = t.density.value;
    // Typographie fine (schéma v8) : écrite SEULEMENT si elle sort des valeurs par défaut,
    // pour que les textes existants se réécrivent à l'identique.
    if (!t.kerning_pairs.empty()) {
        json pairs = json::array();
        for (const auto& p : t.kerning_pairs) {
            pairs.push_back({{"left", static_cast<std::uint32_t>(p.left)},
                             {"right", static_cast<std::uint32_t>(p.right)},
                             {"adjust", p.adjust.value}});
        }
        j["kerningPairs"] = std::move(pairs);
    }
    if (t.ligatures) {
        j["ligatures"] = true;
    }
    // Bases de texte, éditions par lettre et connecteurs (HP-TXT-005/008/014) : mêmes règles.
    if (t.base.kind != document::TextBaseKind::Line) {
        json base;
        base["kind"] = static_cast<int>(t.base.kind);
        base["radius"] = t.base.radius.value;
        base["inside"] = t.base.inside;
        if (!t.base.path.empty()) {
            json pts = json::array();
            for (const auto& p : t.base.path) {
                pts.push_back(vec_to_json(p));
            }
            base["path"] = std::move(pts);
        }
        j["base"] = std::move(base);
    }
    if (!t.glyph_edits.empty()) {
        json edits = json::array();
        for (const auto& e : t.glyph_edits) {
            json ej{{"index", e.index},
                    {"dx", e.dx.value},
                    {"dy", e.dy.value},
                    {"rotation", e.rotation.radians},
                    {"scale", e.scale}};
            if (e.rgb) {
                ej["rgb"] = rgb_to_json(*e.rgb);
            }
            edits.push_back(std::move(ej));
        }
        j["glyphEdits"] = std::move(edits);
    }
    if (t.letter_connector != document::ConnectorMode::Inherit) {
        j["letterConnector"] = static_cast<int>(t.letter_connector);
    }
    if (t.word_connector != document::ConnectorMode::Inherit) {
        j["wordConnector"] = static_cast<int>(t.word_connector);
    }
    return j;
}

document::TextObject text_from_json(const json& j) {
    const document::TextObject d;
    document::TextObject t;
    t.id = ObjectId{j.at("id").get<std::uint64_t>()};
    t.text = j.value("text", std::string{});
    t.font.family = j.value("fontFamily", std::string{});
    t.font.file = j.value("fontFile", std::string{});
    t.font.builtin = j.value("fontBuiltin", std::string{});
    t.font.face_index = j.value("faceIndex", 0);
    t.cap_height = Micrometers{j.value("capHeight", d.cap_height.value)};
    t.letter_spacing = Micrometers{j.value("letterSpacing", d.letter_spacing.value)};
    t.word_spacing = Micrometers{j.value("wordSpacing", d.word_spacing.value)};
    t.line_spacing = j.value("lineSpacing", d.line_spacing);
    t.kerning = j.value("kerning", d.kerning);
    t.align = static_cast<document::TextAlign>(std::clamp(j.value("align", 0), 0, 3));
    t.justify_width = Micrometers{j.value("justifyWidth", d.justify_width.value)};
    if (j.contains("origin")) {
        t.origin = vec_from_json(j.at("origin"));
    }
    t.rotation = Angle{j.value("rotation", 0.0)};
    if (j.contains("rgb")) {
        t.rgb = rgb_from_json(j.at("rgb"));
    }
    t.fill = static_cast<document::TextFill>(std::clamp(j.value("fill", 0), 0, 3));
    t.max_satin_width = Micrometers{j.value("maxSatinWidth", d.max_satin_width.value)};
    t.density = Micrometers{j.value("density", d.density.value)};
    if (const auto it = j.find("kerningPairs"); it != j.end() && it->is_array()) {
        for (const auto& pj : *it) {
            document::KerningPair pair;
            pair.left = static_cast<char32_t>(pj.value("left", 0U));
            pair.right = static_cast<char32_t>(pj.value("right", 0U));
            pair.adjust = Micrometers{pj.value("adjust", 0)};
            if (pair.left != 0 && pair.right != 0) {
                t.kerning_pairs.push_back(pair);
            }
        }
    }
    t.ligatures = j.value("ligatures", d.ligatures);
    if (const auto it = j.find("base"); it != j.end() && it->is_object()) {
        t.base.kind = static_cast<document::TextBaseKind>(std::clamp(it->value("kind", 0), 0, 3));
        t.base.radius = Micrometers{std::max(1, it->value("radius", d.base.radius.value))};
        t.base.inside = it->value("inside", false);
        if (const auto pit = it->find("path"); pit != it->end() && pit->is_array()) {
            for (const auto& pj : *pit) {
                t.base.path.push_back(vec_from_json(pj));
            }
        }
    }
    if (const auto it = j.find("glyphEdits"); it != j.end() && it->is_array()) {
        for (const auto& ej : *it) {
            document::GlyphEdit e;
            e.index = ej.value("index", 0U);
            e.dx = Micrometers{ej.value("dx", 0)};
            e.dy = Micrometers{ej.value("dy", 0)};
            e.rotation = Angle{ej.value("rotation", 0.0)};
            e.scale = ej.value("scale", 1.0);
            if (ej.contains("rgb")) {
                e.rgb = rgb_from_json(ej.at("rgb"));
            }
            t.glyph_edits.push_back(e);
        }
    }
    const auto connector = [&](const char* key) {
        return static_cast<document::ConnectorMode>(std::clamp(j.value(key, 0), 0, 2));
    };
    t.letter_connector = connector("letterConnector");
    t.word_connector = connector("wordConnector");
    return t;
}

} // namespace

namespace {

void write_image_source(json& j, const document::ImageSource& source) {
    j["mmPerPx"] = source.mm_per_px.value;
    if (source.preserve_linework) { // clé absente par défaut : fichiers existants identiques
        j["preserveLinework"] = true;
    }
    j["ops"] = json::array();
    for (const auto& op : source.ops) {
        j["ops"].push_back(op_to_json(op));
    }

    if (source.segmentation) {
        const auto& seg = *source.segmentation;
        json s;
        s["width"] = seg.width;
        s["height"] = seg.height;
        s["regions"] = json::array();
        for (const auto& slot : seg.region_slots) {
            if (slot) {
                s["regions"].push_back({{"id", slot->id.value},
                                        {"rgb", rgb_to_json(slot->rgb)},
                                        {"pixels", slot->pixel_count}});
            } else {
                s["regions"].push_back(nullptr);
            }
        }
        j["segmentation"] = s;
    }
    if (source.palette) { // clé absente par défaut : fichiers existants identiques
        json references = json::array();
        for (const auto& reference : source.palette->references) {
            json samples = json::array();
            for (const auto& sample : reference.samples) {
                samples.push_back(rgb_to_json(sample));
            }
            references.push_back({{"id", reference.id},
                                  {"rgb", rgb_to_json(reference.rgb)},
                                  {"samples", std::move(samples)}});
        }
        j["segmentationPalette"] = {{"maxColors", source.palette->max_colors},
                                    {"references", std::move(references)}};
    }
}

Result<void> read_image_source(const json& j, document::ImageSource& source) {
    source.mm_per_px = Millimeters{j.at("mmPerPx").get<double>()};
    source.preserve_linework = j.value("preserveLinework", false);
    for (const auto& op : j.at("ops")) {
        auto parsed = op_from_json(op);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        source.ops.push_back(std::move(*parsed));
    }

    if (j.contains("segmentation")) {
        const auto& s = j.at("segmentation");
        segmentation::Segmentation seg;
        seg.width = s.at("width");
        seg.height = s.at("height");
        for (const auto& r : s.at("regions")) {
            if (r.is_null()) {
                seg.region_slots.push_back(std::nullopt);
            } else {
                segmentation::Region region;
                region.id = RegionId{r.at("id").get<std::uint64_t>()};
                region.rgb = rgb_from_json(r.at("rgb"));
                region.pixel_count = r.at("pixels").get<std::size_t>();
                seg.region_slots.push_back(region);
            }
        }
        // labels remplis plus tard par project_io (binaire).
        source.segmentation = std::move(seg);
    }
    if (j.contains("segmentationPalette")) {
        const auto& p = j.at("segmentationPalette");
        segmentation::SegmentationPalette palette;
        palette.max_colors = std::clamp(p.value("maxColors", 8), 2, 64);
        for (const auto& r : p.at("references")) {
            segmentation::ColorReference reference;
            reference.id = r.at("id").get<std::uint32_t>();
            reference.rgb = rgb_from_json(r.at("rgb"));
            for (const auto& sample : r.value("samples", json::array())) {
                reference.samples.push_back(rgb_from_json(sample));
            }
            palette.references.push_back(std::move(reference));
        }
        source.palette = std::move(palette);
    }
    return {};
}

// Fondu à la frontière (docs/studio-fondu-frontiere-spec.md §4.3) : un lien en JSON. Champs
// facultatifs absents des anciens projets (génération inchangée).
json boundary_blend_to_json(const document::BoundaryBlendLink& link) {
    json j = {{"partner", link.partner.value},
              {"width", link.width_self.value},
              {"curve", static_cast<int>(link.curve)}};
    // Sens des rangées (§6.3) : absent = par zone (fichiers antérieurs inchangés).
    if (link.rows != document::BoundaryBlendRows::PerZone) {
        j["rows"] = link.rows == document::BoundaryBlendRows::Shared     ? "shared"
                    : link.rows == document::BoundaryBlendRows::Rotating ? "rotating"
                                                                         : "interlaced";
    }
    if (!link.manual_frontier.empty()) {
        json pts = json::array();
        for (const Vec2um p : link.manual_frontier) {
            pts.push_back(json::array({p.x.value, p.y.value}));
        }
        j["frontier"] = std::move(pts);
    }
    return j;
}

Result<document::BoundaryBlendLink> boundary_blend_from_json(const json& link) {
    if (!link.is_object() || !link.contains("partner") || !link.contains("width") ||
        !link.at("width").is_number_integer()) {
        return fail(ErrorCategory::InvalidFile,
                    "Fondu à la frontière invalide : boundaryBlend doit porter partner "
                    "et width");
    }
    auto partner = strict_uint64(link.at("partner"), "boundaryBlend.partner");
    if (!partner) {
        return std::unexpected(partner.error());
    }
    document::BoundaryBlendLink b;
    b.partner = ObjectId{*partner};
    b.width_self = Micrometers{link.at("width").get<std::int32_t>()};
    // Courbe inconnue (fichier plus récent ou édité à la main) : linéaire, comme les
    // dégradés de densité. Largeur hors bornes : conservée, le lien est alors sans
    // effet (`document::find_boundary_blend`).
    const int curve = link.value("curve", 0);
    if (curve >= 0 && curve <= static_cast<int>(document::DensityCurve::ConcaveConvex)) {
        b.curve = static_cast<document::DensityCurve>(curve);
    }
    // Sens des rangées : valeur inconnue (fichier plus récent) = par zone.
    if (link.contains("rows") && link.at("rows").is_string()) {
        const auto rows = link.at("rows").get<std::string>();
        if (rows == "shared") {
            b.rows = document::BoundaryBlendRows::Shared;
        } else if (rows == "rotating") {
            b.rows = document::BoundaryBlendRows::Rotating;
        } else if (rows == "interlaced") {
            b.rows = document::BoundaryBlendRows::Interlaced;
        }
    }
    // Frontière tracée (lot L4) : [[x, y], …] en µm ; absente = calculée.
    if (link.contains("frontier")) {
        const auto& pts = link.at("frontier");
        if (!pts.is_array()) {
            return fail(ErrorCategory::InvalidFile,
                        "Fondu à la frontière invalide : frontier doit être une liste");
        }
        for (const auto& pt : pts) {
            if (!pt.is_array() || pt.size() != 2 || !pt.at(0).is_number_integer() ||
                !pt.at(1).is_number_integer()) {
                return fail(ErrorCategory::InvalidFile,
                            "Fondu à la frontière invalide : point de frontier attendu "
                            "[x, y] en µm entiers");
            }
            b.manual_frontier.push_back(Vec2um{Micrometers{pt.at(0).get<std::int32_t>()},
                                               Micrometers{pt.at(1).get<std::int32_t>()}});
        }
    }
    return b;
}

} // namespace

json project_to_json(const document::Project& project) {
    json j;
    j["objectIdLast"] = project.object_ids.last();
    j["canvas"] = {{"width", project.canvas.width.value}, {"height", project.canvas.height.value}};
    if (project.canvas.margin.value > 0) {
        j["canvas"]["margin"] = project.canvas.margin.value; // absente = 0 (projets antérieurs)
    }
    // HP-HOOP-001/002 : forme du cadre et profil machine, absents = rectangle / aucune machine
    // (les .osp antérieurs se relisent à l'identique, et un rectangle s'écrit comme avant).
    if (project.canvas.shape != document::HoopShape::Rectangle) {
        j["canvas"]["shape"] =
            project.canvas.shape == document::HoopShape::Ellipse ? "ellipse" : "rounded";
        if (project.canvas.shape == document::HoopShape::RoundedRectangle) {
            j["canvas"]["cornerRadius"] = project.canvas.corner_radius.value;
        }
    }
    if (!project.machine_id.empty()) {
        j["machine"] = project.machine_id;
    }

    write_image_source(j, project);
    if (!project.image_sources.empty()) {
        j["imageSources"] = json::array();
        for (const auto& layer : project.image_sources) {
            json source = {{"calque", layer.calque.value}};
            write_image_source(source, layer.source);
            j["imageSources"].push_back(std::move(source));
        }
    }

    if (!project.calques.empty()) {
        j["calques"] = json::array();
        for (const auto& calque : project.calques) {
            json co;
            co["id"] = calque.id.value;
            co["name"] = calque.name;
            co["visible"] = calque.visible;
            co["locked"] = calque.locked;
            j["calques"].push_back(std::move(co));
        }
    }

    if (!project.groups.empty()) {
        // Groupes d'objets (HP-OBJ-009) : clé facultative sans montée de schéma ; un lecteur
        // plus ancien l'ignore (les formes restent présentes, simplement non groupées).
        j["groups"] = json::array();
        for (const auto& group : project.groups) {
            json go;
            go["id"] = group.id.value;
            go["name"] = group.name;
            if (group.parent.valid()) {
                go["parent"] = group.parent.value;
            }
            j["groups"].push_back(std::move(go));
        }
    }

    if (!project.colorways.empty()) {
        // Coloris multiples (HP-THR-006) : clé facultative, un lecteur plus ancien l'ignore (les
        // objets portent déjà les couleurs du coloris actif).
        json cw;
        cw["active"] = project.active_colorway;
        cw["items"] = json::array();
        for (const auto& colorway : project.colorways) {
            json item;
            item["name"] = colorway.name;
            item["entries"] = json::array();
            for (const auto& entry : colorway.entries) {
                json e;
                e["object"] = entry.object.value;
                e["rgb"] = rgb_to_json(entry.rgb);
                if (entry.thread) {
                    e["thread"] = {{"chart", entry.thread->chart_id}, {"code", entry.thread->code}};
                }
                item["entries"].push_back(std::move(e));
            }
            cw["items"].push_back(std::move(item));
        }
        j["colorways"] = std::move(cw);
    }
    if (!project.stitch_presets.empty()) {
        // Préréglages de points (HP-ENG-013) : clé facultative, absente = aucun préréglage.
        json presets = json::array();
        for (const auto& preset : project.stitch_presets) {
            presets.push_back({{"name", preset.name}, {"params", params_to_json(preset.params)}});
        }
        j["stitchPresets"] = std::move(presets);
    }
    if (!(project.fabric == document::FabricSettings{})) {
        // Tissu de fond (HP-THR-008) : clé facultative, absente = blanc.
        json fabric = {{"rgb", rgb_to_json(project.fabric.color)}, {"name", project.fabric.name}};
        if (!project.fabric.material.empty()) {
            fabric["material"] = project.fabric.material;
        }
        if (!project.fabric.stabilizer.empty()) {
            fabric["stabilizer"] = project.fabric.stabilizer;
        }
        if (project.fabric.grain_angle.radians != 0.0) {
            fabric["grainAngleRad"] = project.fabric.grain_angle.radians;
        }
        if (project.fabric.weft_softness != 1.0) {
            fabric["weftSoftness"] = project.fabric.weft_softness;
        }
        j["fabric"] = std::move(fabric);
    }

    j["vectorObjects"] = json::array();
    for (const auto& v : project.vector_objects) {
        json vo;
        vo["id"] = v.id.value;
        vo["name"] = v.name;
        vo["rgb"] = rgb_to_json(v.rgb);
        vo["visible"] = v.visible;
        if (v.locked) { // clé absente quand déverrouillé : les anciens fichiers restent identiques
            vo["locked"] = true;
        }
        if (v.source_region) {
            vo["sourceRegion"] = v.source_region->value;
        }
        // Découplé de sourceRegion : un trait ouvert (sans région) garde son calque image.
        if (v.source_image.valid()) {
            vo["sourceImage"] = v.source_image.value;
        }
        if (v.linework) {
            vo["linework"] = true;
        }
        if (v.text_owner) {
            vo["textOwner"] = v.text_owner->value;
        }
        if (v.calque.valid()) {
            vo["calque"] = v.calque.value;
        }
        if (v.group.valid()) {
            vo["group"] = v.group.value;
        }
        vo["paths"] = json::array();
        for (const auto& ps : v.paths) {
            vo["paths"].push_back(path_set_to_json(ps));
        }
        j["vectorObjects"].push_back(vo);
    }

    // Objets texte (schéma v6) : clé absente quand le projet n'en a pas.
    if (!project.text_objects.empty()) {
        j["textObjects"] = json::array();
        for (const auto& t : project.text_objects) {
            j["textObjects"].push_back(text_to_json(t));
        }
    }

    j["embroideryObjects"] = json::array();
    for (const auto& e : project.embroidery_objects) {
        json eo;
        eo["id"] = e.id.value;
        eo["name"] = e.name;
        if (e.semantic) {
            eo["semantic"] = {{"role", e.semantic->role},
                              {"family", e.semantic->family},
                              {"confidence", e.semantic->confidence},
                              {"geometryFingerprint", e.semantic->geometry_fingerprint}};
        }
        eo["sourceVector"] = e.source_vector.value;
        eo["rgb"] = rgb_to_json(e.rgb);
        eo["visible"] = e.visible;
        // §21/§24 du plan de refonte satin (2026-08-14) : AutoChoice=0,
        // ForcedUserChoice=1 -- même convention que les autres enums de ce
        // fichier (int brut, jamais une table de correspondance texte).
        eo["intent"] = static_cast<int>(e.intent);
        if (e.join != document::JoinMode::Inherit) {
            eo["join"] = static_cast<int>(e.join); // HP-ENG-010 : absent = Inherit
        }
        if (e.connector != document::ConnectorMode::Inherit) {
            eo["connector"] = static_cast<int>(e.connector); // HP-SEQ-005 : absent = Inherit
        }
        if (e.knockout) { // HP-ENG-011 : absent = désactivé
            eo["knockout"] = true;
            eo["knockoutMargin"] = e.knockout_margin.value;
        }
        eo["params"] = params_to_json(e.params);
        // Schéma v6 (HP-THR-004) : fil de nuancier assigné, écrit seulement s'il existe.
        if (e.thread) {
            eo["thread"] = {{"chart", e.thread->chart_id}, {"code", e.thread->code}};
        }
        if (e.color_blend) {
            eo["colorBlend"] = {{"partner", e.color_blend->partner.value},
                                {"foreground", e.color_blend->foreground}};
        }
        // Fondu à la frontière (docs/studio-fondu-frontiere-spec.md §4.3) : champ facultatif,
        // absent des anciens projets (génération inchangée).
        // Un seul fondu : objet `boundaryBlend` (format historique, octet pour octet) ; plusieurs
        // fondus (un par voisine) : tableau `boundaryBlends` d'objets au même format.
        if (e.boundary_blends.size() == 1) {
            eo["boundaryBlend"] = boundary_blend_to_json(e.boundary_blends.front());
        } else if (e.boundary_blends.size() > 1) {
            json links = json::array();
            for (const auto& link : e.boundary_blends) {
                links.push_back(boundary_blend_to_json(link));
            }
            eo["boundaryBlends"] = std::move(links);
        }
        if (e.multi_blend) {
            eo["multiBlend"] = {{"group", e.multi_blend->group.value},
                                {"index", e.multi_blend->index},
                                {"count", e.multi_blend->count},
                                {"complementary", e.multi_blend->complementary}};
        }
        if (!e.overrides.empty()) {
            eo["overrides"] = json::array();
            for (const auto& ov : e.overrides) {
                eo["overrides"].push_back(override_to_json(ov));
            }
            eo["editedFingerprint"] = e.edited_fingerprint;
            eo["editedPointCount"] = e.edited_point_count;
        }
        j["embroideryObjects"].push_back(eo);
    }

    // Finitions de la séquence (Lots E/F). Toujours écrites ; absentes à la
    // lecture (projet antérieur) -> SequenceFinishing::legacy().
    const auto& f = project.finishing;
    j["finishing"] = {{"enabled", f.enabled},
                      {"trimThreshold", f.trim_threshold.value},
                      {"trimBeforeColorChange", f.trim_before_color_change},
                      {"lockType", static_cast<int>(f.lock_type)},
                      {"lockLength", f.lock_length.value},
                      {"lockPasses", f.lock_passes},
                      {"filterShortStitches", f.filter_short_stitches},
                      {"minStitchLength", f.min_stitch_length.value},
                      {"splitLongStitches", f.split_long_stitches},
                      {"maxStitchLength", f.max_stitch_length.value},
                      {"autoJoin", f.auto_join},
                      {"hiddenTravel",
                       {{"enabled", f.hidden_travel.enabled},
                        {"maxHiddenJump", f.hidden_travel.max_hidden_jump.value},
                        {"maxBridgeLength", f.hidden_travel.max_bridge_length.value},
                        {"bridgeStitchLength", f.hidden_travel.bridge_stitch_length.value},
                        {"coverThreadWidth", f.hidden_travel.cover_thread_width.value},
                        {"coverMargin", f.hidden_travel.cover_margin.value},
                        {"allowSameColorSurface", f.hidden_travel.allow_same_color_surface},
                        {"betweenObjects", f.hidden_travel.between_objects},
                        {"withinObject", f.hidden_travel.within_object},
                        {"reorderUnderlay", f.hidden_travel.reorder_underlay},
                        {"reorderRegions", f.hidden_travel.reorder_regions},
                        {"underlap", f.hidden_travel.underlap.value}}}};
    // HP-SEQ-009 : écrit seulement si au moins une finition de vitesse est réglée.
    if (f.speed != document::SpeedFinishing{}) {
        j["finishing"]["speed"] = {{"shortRunSingleLock", f.speed.short_run_single_lock.value},
                                   {"directLink", f.speed.direct_link.value},
                                   {"hiddenMaxStitch", f.speed.hidden_max_stitch.value},
                                   {"straightMaxStitch", f.speed.straight_max_stitch.value},
                                   {"minUnderlayRun", f.speed.min_underlay_run.value},
                                   {"minIsland", f.speed.min_island.value},
                                   {"dropHiddenRuns", f.speed.drop_hidden_runs},
                                   {"reorderIslands", f.speed.reorder_islands}};
    }
    // HP-SEQ-008 : écrits seulement s'ils existent (fichier identique sinon).
    if (f.design_start) {
        j["finishing"]["designStart"] = vec_to_json(*f.design_start);
    }
    if (f.design_end) {
        j["finishing"]["designEnd"] = vec_to_json(*f.design_end);
    }
    if (f.needle_origin) {
        j["finishing"]["needleOrigin"] = vec_to_json(*f.needle_origin);
    }

    // AD-04 : design importé (DST aujourd'hui) -- donnée source immuable,
    // absente d'un projet qui n'en a pas (comportement historique inchangé).
    // `source` de chaque commande est délibérément omis : toujours
    // `ObjectId{}` pour un design importé (0 = manuel/importé, cf.
    // `stitch/sequence.hpp`), jamais relu.
    if (project.imported_design) {
        const auto& im = *project.imported_design;
        json id;
        id["sourceFormat"] = im.source_format;
        id["sequence"] = json::array();
        for (const auto& cmd : im.sequence.commands) {
            id["sequence"].push_back({{"pos", vec_to_json(cmd.pos)},
                                      {"type", static_cast<int>(cmd.type)},
                                      {"pass", static_cast<int>(cmd.pass)}});
        }
        id["colorBlocks"] = json::array();
        for (const auto& b : im.color_blocks) {
            json bj{{"rgb", rgb_to_json(b.rgb)}, {"start", b.start}, {"end", b.end}};
            if (b.thread_key) {
                bj["threadChart"] = b.thread_key->chart_id;
                bj["threadCode"] = b.thread_key->code;
            }
            id["colorBlocks"].push_back(bj);
        }
        j["importedDesign"] = id;
    }

    return j;
}

Result<document::Project> project_from_json(const json& j) {
    document::Project project;
    try {
        project.object_ids.reset(j.value("objectIdLast", std::uint64_t{0}));
        // Cadre : optionnel (les projets antérieurs n'en avaient pas -> 100x100).
        if (j.contains("canvas")) {
            const auto& c = j.at("canvas");
            // QA-STUDIO-001 ROB-006: never narrow unchecked JSON numbers to int32_t.
            // A forged canvas must not load and subsequently export as a valid DST.

            const auto width = canvas_int32(c, "width", 100'000);
            if (!width) {
                return std::unexpected(width.error());
            }
            const auto height = canvas_int32(c, "height", 100'000);
            if (!height) {
                return std::unexpected(height.error());
            }
            const auto margin = canvas_int32(c, "margin", 0);
            if (!margin) {
                return std::unexpected(margin.error());
            }
            const auto radius = canvas_int32(c, "cornerRadius", 0);
            if (!radius) {
                return std::unexpected(radius.error());
            }
            if (*width <= 0 || *height <= 0 || *margin < 0 || *radius < 0) {
                return fail(ErrorCategory::InvalidFile, "Cadre invalide : dimensions ou marges");
            }
            project.canvas.width = Micrometers{*width};
            project.canvas.height = Micrometers{*height};
            project.canvas.margin = Micrometers{*margin};
            const std::string shape = c.value("shape", std::string("rectangle"));
            project.canvas.shape = shape == "ellipse"   ? document::HoopShape::Ellipse
                                   : shape == "rounded" ? document::HoopShape::RoundedRectangle
                                                        : document::HoopShape::Rectangle;
            project.canvas.corner_radius = Micrometers{*radius};
        }
        project.machine_id = j.value("machine", std::string());

        if (auto read = read_image_source(j, project); !read) {
            return std::unexpected(read.error());
        }

        if (j.contains("imageSources")) {
            for (const auto& entry : j.at("imageSources")) {
                document::ImageSourceLayer layer;
                layer.calque = ObjectId{entry.at("calque").get<std::uint64_t>()};
                if (auto read = read_image_source(entry, layer.source); !read) {
                    return std::unexpected(read.error());
                }
                if (!layer.calque.valid() || project.findImageSource(layer.calque) != nullptr) {
                    return fail(ErrorCategory::InvalidFile,
                                "Identifiant de source image invalide ou duplique");
                }
                project.image_sources.push_back(std::move(layer));
            }
        }

        if (j.contains("groups")) {
            for (const auto& go : j.at("groups")) {
                document::ObjectGroup group;
                group.id = ObjectId{go.at("id").get<std::uint64_t>()};
                group.name = go.value("name", std::string{});
                group.parent = ObjectId{go.value("parent", std::uint64_t{0})};
                project.groups.push_back(std::move(group));
            }
        }
        if (j.contains("calques")) {
            for (const auto& co : j.at("calques")) {
                document::Calque calque;
                calque.id = ObjectId{co.at("id").get<std::uint64_t>()};
                calque.name = co.value("name", std::string{});
                calque.visible = co.value("visible", true);
                calque.locked = co.value("locked", false);
                project.calques.push_back(std::move(calque));
            }
        }

        if (j.contains("colorways")) {
            const auto& cw = j.at("colorways");
            if (cw.contains("items")) {
                for (const auto& item : cw.at("items")) {
                    document::Colorway colorway;
                    colorway.name = item.value("name", std::string{});
                    for (const auto& e : item.at("entries")) {
                        document::ColorwayEntry entry;
                        entry.object = ObjectId{e.at("object").get<std::uint64_t>()};
                        entry.rgb = rgb_from_json(e.at("rgb"));
                        if (e.contains("thread")) {
                            const auto& tj = e.at("thread");
                            if (!tj.is_object() || !tj.contains("chart") || !tj.contains("code") ||
                                !tj.at("chart").is_string() || !tj.at("code").is_string()) {
                                return fail(ErrorCategory::InvalidFile,
                                            "Coloris invalide : « thread » doit porter « chart » "
                                            "et « code »");
                            }
                            entry.thread =
                                thread_palette::ThreadKey{tj.at("chart").get<std::string>(),
                                                          tj.at("code").get<std::string>()};
                        }
                        colorway.entries.push_back(std::move(entry));
                    }
                    project.colorways.push_back(std::move(colorway));
                }
            }
            const int active = cw.value("active", -1);
            project.active_colorway =
                (active >= 0 && static_cast<std::size_t>(active) < project.colorways.size())
                    ? active
                    : -1;
        }
        if (j.contains("stitchPresets") && j.at("stitchPresets").is_array()) {
            for (const auto& pj : j.at("stitchPresets")) {
                if (!pj.is_object() || !pj.contains("params")) {
                    continue; // entrée illisible : ignorée (lecture tolérante)
                }
                auto params = params_from_json(pj.at("params"));
                if (!params) {
                    continue;
                }
                document::StitchPreset preset;
                preset.name = pj.value("name", std::string{});
                preset.params = std::move(*params);
                project.stitch_presets.push_back(std::move(preset));
            }
        }
        if (j.contains("fabric")) {
            const auto& fj = j.at("fabric");
            project.fabric.color = rgb_from_json(fj.at("rgb"));
            project.fabric.name = fj.value("name", std::string{});
            project.fabric.material = fj.value("material", std::string{});
            project.fabric.stabilizer = fj.value("stabilizer", std::string{});
            project.fabric.grain_angle = Angle{fj.value("grainAngleRad", 0.0)};
            project.fabric.weft_softness = fj.value("weftSoftness", 1.0);
        }

        for (const auto& vo : j.at("vectorObjects")) {
            document::VectorObject v;
            v.id = ObjectId{vo.at("id").get<std::uint64_t>()};
            v.name = vo.at("name");
            v.rgb = rgb_from_json(vo.at("rgb"));
            v.visible = vo.value("visible", true);
            v.locked = vo.value("locked", false);
            if (vo.contains("sourceRegion")) {
                v.source_region = RegionId{vo.at("sourceRegion").get<std::uint64_t>()};
            }
            v.source_image = ObjectId{vo.value("sourceImage", std::uint64_t{0})};
            v.linework = vo.value("linework", false);
            if (vo.contains("textOwner")) {
                v.text_owner = ObjectId{vo.at("textOwner").get<std::uint64_t>()};
            }
            if (vo.contains("group")) {
                v.group = ObjectId{vo.at("group").get<std::uint64_t>()};
            }
            if (vo.contains("calque")) {
                v.calque = ObjectId{vo.at("calque").get<std::uint64_t>()};
            }
            for (const auto& ps : vo.at("paths")) {
                v.paths.push_back(path_set_from_json(ps));
            }
            project.vector_objects.push_back(std::move(v));
        }

        if (j.contains("textObjects")) {
            for (const auto& tj : j.at("textObjects")) {
                project.text_objects.push_back(text_from_json(tj));
            }
        }

        for (const auto& eo : j.at("embroideryObjects")) {
            document::EmbroideryObject e;
            e.id = ObjectId{eo.at("id").get<std::uint64_t>()};
            e.name = eo.at("name");
            if (eo.contains("semantic")) {
                const auto& semantic = eo.at("semantic");
                if (!semantic.is_object() || !semantic.contains("role") ||
                    !semantic.at("role").is_string() || !semantic.contains("family") ||
                    !semantic.at("family").is_string() || !semantic.contains("confidence") ||
                    !semantic.at("confidence").is_number() ||
                    !semantic.contains("geometryFingerprint")) {
                    return fail(ErrorCategory::InvalidFile, "Mémoire sémantique invalide");
                }
                document::SemanticAnnotation annotation;
                annotation.role = semantic.at("role").get<std::string>();
                annotation.family = semantic.at("family").get<std::string>();
                annotation.confidence = semantic.at("confidence").get<double>();
                if (annotation.role.empty() || annotation.role.size() > 200 ||
                    annotation.family.size() > 120 || !std::isfinite(annotation.confidence) ||
                    annotation.confidence < 0.0 || annotation.confidence > 1.0) {
                    return fail(ErrorCategory::InvalidFile, "Champs sémantiques hors limites");
                }
                auto fingerprint = strict_uint64(semantic.at("geometryFingerprint"),
                                                 "semantic.geometryFingerprint");
                if (!fingerprint) {
                    return std::unexpected(fingerprint.error());
                }
                annotation.geometry_fingerprint = *fingerprint;
                e.semantic = std::move(annotation);
            }
            e.source_vector = ObjectId{eo.at("sourceVector").get<std::uint64_t>()};
            e.rgb = rgb_from_json(eo.at("rgb"));
            e.visible = eo.value("visible", true);
            // Absent (projets antérieurs au §21/§24, 2026-08-14) -> AutoChoice
            // (valeur 0, comportement historique implicite désormais explicite).
            e.intent = static_cast<document::EmbroideryIntent>(eo.value("intent", 0));
            e.join = static_cast<document::JoinMode>(std::clamp(eo.value("join", 0), 0, 2));
            e.connector =
                static_cast<document::ConnectorMode>(std::clamp(eo.value("connector", 0), 0, 2));
            e.knockout = eo.value("knockout", false);
            e.knockout_margin = Micrometers{std::clamp(eo.value("knockoutMargin", 300), 0, 5'000)};
            auto params = params_from_json(eo.at("params"));
            if (!params) {
                return std::unexpected(params.error());
            }
            e.params = std::move(*params);

            // Métadonnée facultative : entier uint64 exact (jamais via double) et rôle
            // strictement booléen. Les liens orphelins restent lisibles mais ne se résolvent pas.
            if (eo.contains("multiBlend")) {
                const auto& link = eo.at("multiBlend");
                if (!link.is_object() || !link.contains("group") || !link.contains("index") ||
                    !link.contains("count") || !link["index"].is_number_integer() ||
                    !link["count"].is_number_integer() ||
                    (link.contains("complementary") && !link["complementary"].is_boolean())) {
                    return fail(ErrorCategory::InvalidFile, "Fondu multicolore mal formé.");
                }
                const auto group = strict_uint64(link.at("group"), "multiBlend.group");
                if (!group) {
                    return std::unexpected(group.error());
                }
                const int index = link["index"].get<int>();
                const int count = link["count"].get<int>();
                if (*group == 0 || count < 1 || count > 8 || index < 0 || index >= count) {
                    return fail(ErrorCategory::InvalidFile,
                                "Indices de fondu multicolore invalides.");
                }
                e.multi_blend = document::MultiBlendLink{
                    ObjectId{*group}, static_cast<std::uint8_t>(index),
                    static_cast<std::uint8_t>(count), link.value("complementary", true)};
            }
            if (eo.contains("colorBlend")) {
                const auto& link = eo.at("colorBlend");
                if (!link.is_object() || !link.contains("partner") ||
                    !link.contains("foreground") || !link.at("foreground").is_boolean()) {
                    return fail(ErrorCategory::InvalidFile,
                                "Fondu invalide : colorBlend doit porter partner et foreground");
                }
                auto partner = strict_uint64(link.at("partner"), "colorBlend.partner");
                if (!partner) {
                    return std::unexpected(partner.error());
                }
                e.color_blend =
                    document::ColorBlendLink{ObjectId{*partner}, link.at("foreground").get<bool>()};
            }
            // Fondus à la frontière : `boundaryBlend` (objet, un seul fondu) et/ou `boundaryBlends`
            // (tableau, plusieurs fondus). Un partenaire en double est une erreur de lecture.
            if (eo.contains("boundaryBlend")) {
                auto link = boundary_blend_from_json(eo.at("boundaryBlend"));
                if (!link) {
                    return std::unexpected(link.error());
                }
                e.boundary_blends.push_back(std::move(*link));
            }
            if (eo.contains("boundaryBlends")) {
                const auto& links = eo.at("boundaryBlends");
                if (!links.is_array()) {
                    return fail(
                        ErrorCategory::InvalidFile,
                        "Fondu à la frontière invalide : boundaryBlends doit être une liste");
                }
                for (const auto& lj : links) {
                    auto link = boundary_blend_from_json(lj);
                    if (!link) {
                        return std::unexpected(link.error());
                    }
                    e.boundary_blends.push_back(std::move(*link));
                }
            }
            document::sort_boundary_blend_links(e.boundary_blends);
            for (std::size_t i = 1; i < e.boundary_blends.size(); ++i) {
                if (e.boundary_blends[i].partner == e.boundary_blends[i - 1].partner) {
                    return fail(ErrorCategory::InvalidFile,
                                "Fondu à la frontière invalide : deux fondus vers la même zone "
                                "(partner " +
                                    std::to_string(e.boundary_blends[i].partner.value) + ")");
                }
            }

            // Fil de nuancier (schéma v6) : absent dans un projet v1..v5 -> couleur libre.
            if (eo.contains("thread")) {
                const auto& tj = eo.at("thread");
                if (!tj.is_object() || !tj.contains("chart") || !tj.contains("code") ||
                    !tj.at("chart").is_string() || !tj.at("code").is_string()) {
                    return fail(ErrorCategory::InvalidFile,
                                "Fil invalide : « thread » doit porter « chart » et « code »");
                }
                e.thread = thread_palette::ThreadKey{tj.at("chart").get<std::string>(),
                                                     tj.at("code").get<std::string>()};
            }

            // Retouches manuelles (Lot 8.1) : champs absents = Clean, comportement
            // v1/v2 inchangé (overrides vide, fingerprint/compteur à zéro).
            if (eo.contains("overrides")) {
                const auto& overridesJson = eo.at("overrides");
                if (!overridesJson.is_array()) {
                    return fail(ErrorCategory::InvalidFile,
                                "Retouche invalide : overrides doit être un tableau");
                }
                auto overrides = overrides_from_json(overridesJson);
                if (!overrides) {
                    return std::unexpected(overrides.error());
                }
                e.overrides = std::move(*overrides);
                if (!e.overrides.empty()) {
                    // Présence explicite exigée : un tableau non vide sans ces
                    // deux clés est un document malformé (une empreinte/compteur
                    // à zéro par défaut masquerait la corruption au lieu de la
                    // signaler -- cf. §1 de la revue). Contraste volontaire avec
                    // le tableau vide (Clean), où ces mêmes clés sont ignorées
                    // sans erreur si présentes (normalisation Clean déterministe,
                    // voir test dédié).
                    if (!eo.contains("editedFingerprint") || !eo.contains("editedPointCount")) {
                        return fail(ErrorCategory::InvalidFile,
                                    "Retouche invalide : editedFingerprint/editedPointCount "
                                    "manquant pour un tableau overrides non vide");
                    }
                    auto fp = strict_uint64(eo.at("editedFingerprint"), "editedFingerprint");
                    if (!fp) {
                        return std::unexpected(fp.error());
                    }
                    auto count = strict_uint32(eo.at("editedPointCount"), "editedPointCount");
                    if (!count) {
                        return std::unexpected(count.error());
                    }
                    e.edited_fingerprint = *fp;
                    e.edited_point_count = *count;
                }
            }

            project.embroidery_objects.push_back(std::move(e));
        }

        // Rupture de compatibilité acceptée (mission 2026-11-14) : un fondu multicolore est
        // désormais un objet ANCRE autonome (`MulticolorGradientParams`), jamais une propriété
        // implicite de la première couche. Un groupe `multiBlend` dont l'ancre ne résout pas
        // (projet d'avant cette refonte, ou fichier corrompu) est REFUSÉ explicitement -- jamais
        // silencieusement tronqué ou rechargé comme orphelin. Les projets sans fondu multicolore
        // ne sont pas concernés.
        {
            std::vector<ObjectId> seenGroups;
            for (const auto& object : project.embroidery_objects) {
                if (!object.multi_blend) {
                    continue;
                }
                const ObjectId group = object.multi_blend->group;
                if (std::find(seenGroups.begin(), seenGroups.end(), group) != seenGroups.end()) {
                    continue;
                }
                seenGroups.push_back(group);
                if (!document::find_gradient_group(project, object.id)) {
                    return fail(ErrorCategory::InvalidFile,
                                "Ce projet utilise un ancien format de fondu multicolore non pris "
                                "en charge par cette version d'OpenStitch. Ouvrez-le avec une "
                                "version antérieure, ou recréez le fondu multicolore.");
                }
            }
        }

        // Finitions (Lots E/F) : bloc absent = projet antérieur, aucune
        // finition (séquence identique à avant). Champ absent dans un bloc
        // présent = valeur par défaut actuelle.
        if (j.contains("finishing")) {
            const auto& fj = j.at("finishing");
            const document::SequenceFinishing d;
            auto& f = project.finishing;
            f.enabled = fj.value("enabled", d.enabled);
            f.trim_threshold = Micrometers{fj.value("trimThreshold", d.trim_threshold.value)};
            f.trim_before_color_change =
                fj.value("trimBeforeColorChange", d.trim_before_color_change);
            f.lock_type = static_cast<document::LockStitch>(
                std::clamp(fj.value("lockType", static_cast<int>(d.lock_type)), 0, 3));
            f.lock_length = Micrometers{fj.value("lockLength", d.lock_length.value)};
            f.lock_passes = fj.value("lockPasses", d.lock_passes);
            f.filter_short_stitches = fj.value("filterShortStitches", d.filter_short_stitches);
            f.min_stitch_length =
                Micrometers{fj.value("minStitchLength", d.min_stitch_length.value)};
            // HP-ENG-008/010 : absents d'un projet antérieur -> désactivés (défauts du modèle).
            f.split_long_stitches = fj.value("splitLongStitches", d.split_long_stitches);
            f.max_stitch_length = Micrometers{
                std::clamp(fj.value("maxStitchLength", d.max_stitch_length.value), 1'000, 12'100)};
            f.auto_join = fj.value("autoJoin", d.auto_join);
            // HP-SEQ-006.a : une valeur enregistrée, `enabled: false` compris, est conservée ;
            // absent d'un projet antérieur -> ponts désactivés (même fichier machine qu'avant),
            // bien que le défaut d'un NOUVEAU projet soit activé depuis le 2026-11-20. Bornes
            // cohérentes avec la grille de preuve (largeur de fil >= 100 µm, longueurs positives).
            if (fj.contains("hiddenTravel")) {
                const auto& hj = fj.at("hiddenTravel");
                const document::HiddenTravel hd;
                auto& h = f.hidden_travel;
                h.enabled = hj.value("enabled", hd.enabled);
                h.max_hidden_jump = Micrometers{
                    std::clamp(hj.value("maxHiddenJump", hd.max_hidden_jump.value), 0, 20'000)};
                h.max_bridge_length = Micrometers{std::clamp(
                    hj.value("maxBridgeLength", hd.max_bridge_length.value), 0, 100'000)};
                h.bridge_stitch_length = Micrometers{std::clamp(
                    hj.value("bridgeStitchLength", hd.bridge_stitch_length.value), 500, 12'100)};
                h.cover_thread_width = Micrometers{std::clamp(
                    hj.value("coverThreadWidth", hd.cover_thread_width.value), 100, 2'000)};
                h.cover_margin = Micrometers{
                    std::clamp(hj.value("coverMargin", hd.cover_margin.value), 0, 2'000)};
                h.allow_same_color_surface =
                    hj.value("allowSameColorSurface", hd.allow_same_color_surface);
                h.between_objects = hj.value("betweenObjects", hd.between_objects);
                h.within_object = hj.value("withinObject", hd.within_object);
                h.reorder_underlay = hj.value("reorderUnderlay", hd.reorder_underlay);
                h.reorder_regions = hj.value("reorderRegions", hd.reorder_regions);
                h.underlap =
                    Micrometers{std::clamp(hj.value("underlap", hd.underlap.value), 0, 3'000)};
            } else {
                f.hidden_travel.enabled = false;
            }
            // HP-SEQ-009 : absent -> tout désactivé (même fichier machine qu'avant).
            if (fj.contains("speed")) {
                const auto& sj = fj.at("speed");
                auto& s = f.speed;
                const auto length = [&](const char* key, int max) {
                    return Micrometers{std::clamp(sj.value(key, 0), 0, max)};
                };
                s.short_run_single_lock = length("shortRunSingleLock", 50'000);
                s.direct_link = length("directLink", 2'000);
                s.hidden_max_stitch = length("hiddenMaxStitch", 7'000);
                s.straight_max_stitch = length("straightMaxStitch", 7'000);
                s.min_underlay_run = length("minUnderlayRun", 20'000);
                s.min_island = length("minIsland", 20'000);
                s.drop_hidden_runs = sj.value("dropHiddenRuns", false);
                s.reorder_islands = sj.value("reorderIslands", false);
            }
            if (fj.contains("designStart")) {
                f.design_start = vec_from_json(fj.at("designStart"));
            }
            if (fj.contains("designEnd")) {
                f.design_end = vec_from_json(fj.at("designEnd"));
            }
            if (fj.contains("needleOrigin")) {
                f.needle_origin = vec_from_json(fj.at("needleOrigin"));
            }
        } else {
            project.finishing = document::SequenceFinishing::legacy();
        }

        // Design importé (AD-04) : absent d'un projet antérieur -> nullopt,
        // comportement historique inchangé (régénération normale depuis
        // `embroidery_objects`). `source` de chaque commande reconstruite
        // est toujours `ObjectId{}` (0 = manuel/importé) : jamais lu du JSON.
        if (j.contains("importedDesign")) {
            const auto& idj = j.at("importedDesign");
            document::ImportedDesign imported;
            imported.source_format = idj.value("sourceFormat", std::string{});
            for (const auto& cj : idj.at("sequence")) {
                stitch::StitchCommand cmd;
                cmd.pos = vec_from_json(cj.at("pos"));
                cmd.type = static_cast<stitch::CommandType>(cj.at("type").get<int>());
                cmd.pass = static_cast<stitch::StitchPass>(cj.value("pass", 0));
                cmd.source = ObjectId{};
                imported.sequence.commands.push_back(cmd);
            }
            for (const auto& bj : idj.at("colorBlocks")) {
                stitch::ColorBlock block;
                block.rgb = rgb_from_json(bj.at("rgb"));
                block.start = bj.at("start").get<std::size_t>();
                block.end = bj.at("end").get<std::size_t>();
                if (bj.contains("threadChart") && bj.contains("threadCode")) {
                    block.thread_key =
                        thread_palette::ThreadKey{bj.at("threadChart"), bj.at("threadCode")};
                }
                imported.color_blocks.push_back(block);
            }
            project.imported_design = std::move(imported);
        }
    } catch (const json::exception& ex) {
        return fail(ErrorCategory::InvalidFile, "Projet illisible (JSON invalide)", ex.what());
    }
    return project;
}

} // namespace openstitch::project_io::detail
