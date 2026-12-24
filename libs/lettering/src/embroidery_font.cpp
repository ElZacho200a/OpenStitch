// SPDX-License-Identifier: Apache-2.0
#include "openstitch/lettering/embroidery_font.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <variant>

#include <nlohmann/json.hpp>

#include "openstitch/core/atomic_file.hpp"
#include "openstitch/lettering/lettering.hpp"
#include "openstitch/project_io/project_io.hpp"

namespace openstitch::lettering {

namespace {

using nlohmann::json;

constexpr int kVersion = 1;
constexpr std::int32_t kMinCap = 1'000;
constexpr std::int32_t kMaxCap = 500'000;
constexpr std::size_t kMaxGlyphs = 5'000;
constexpr std::size_t kMaxObjects = 200; // par lettre

// Autre casse d'une lettre latine ; 0 si elle n'en a pas.
char32_t other_case(char32_t c) {
    if (c >= U'a' && c <= U'z') {
        return c - 32;
    }
    if (c >= U'A' && c <= U'Z') {
        return c + 32;
    }
    if (c >= 0x00E0 && c <= 0x00FE && c != 0x00F7) {
        return c - 32;
    }
    if (c >= 0x00C0 && c <= 0x00DE && c != 0x00D7) {
        return c + 32;
    }
    switch (c) {
    case 0x00FF:
        return 0x0178; // ÿ -> Ÿ
    case 0x0178:
        return 0x00FF;
    case 0x0152:
        return 0x0153; // Œ -> œ
    case 0x0153:
        return 0x0152;
    default:
        return 0;
    }
}

// Longueur en µm : nombre fini dans [lo ; hi], sinon refus nommé.
Result<Micrometers> read_length(const json& j, const char* key, std::int32_t def, std::int32_t lo,
                                std::int32_t hi) {
    if (!j.contains(key)) {
        return Micrometers{def};
    }
    const auto& v = j.at(key);
    const double d = v.is_number() ? v.get<double>() : NAN;
    if (!(d >= lo && d <= hi)) {
        return fail(ErrorCategory::InvalidFile,
                    std::string("Police de broderie : « ") + key + " » invalide.");
    }
    return Micrometers{static_cast<std::int32_t>(std::lround(d))};
}

bool path_fits(const geometry::Path& path, std::int64_t limit) {
    return std::all_of(path.nodes.begin(), path.nodes.end(), [&](const geometry::PathNode& n) {
        return std::abs(static_cast<std::int64_t>(n.pos.x.value)) <= limit &&
               std::abs(static_cast<std::int64_t>(n.pos.y.value)) <= limit;
    });
}

// Tout sauf les lettres et le crénage.
Result<void> read_header(const json& root, EmbroideryFont& font) {
    const int version = root.value("version", 0);
    if (version < 1) {
        return fail(ErrorCategory::InvalidFile, "Police de broderie : version absente.");
    }
    if (version > kVersion) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "Cette police de broderie vient d'une version plus récente d'OpenStitch.");
    }
    font.name = root.value("name", std::string());
    font.author = root.value("author", std::string());
    font.license = root.value("license", std::string());
    font.description = root.value("description", std::string());
    if (font.name.empty()) {
        return fail(ErrorCategory::InvalidFile, "Police de broderie : nom absent.");
    }
    auto cap = read_length(root, "capHeight", 0, kMinCap, kMaxCap);
    if (!cap || cap->value == 0) {
        return fail(ErrorCategory::InvalidFile,
                    "Police de broderie : « capHeight » absent ou invalide.");
    }
    font.cap_height = *cap;
    auto lo = read_length(root, "minCapHeight", 0, 0, kMaxCap);
    auto hi = read_length(root, "maxCapHeight", 0, 0, kMaxCap);
    auto space = read_length(root, "spaceAdvance", 0, 0, 20 * cap->value);
    for (const auto* r : {&lo, &hi, &space}) {
        if (!*r) {
            return std::unexpected(r->error());
        }
    }
    font.min_cap_height = *lo;
    font.max_cap_height = *hi;
    font.space_advance = *space;
    return {};
}

// `blank` : fragment vide au schéma courant, dont les deux listes d'objets sont remplacées.
Result<EmbroideryGlyph> read_glyph(const std::string& letter, const json& gj, std::int32_t cap,
                                   const json& blank) {
    const auto bad = [&](const std::string& why) {
        return fail(ErrorCategory::InvalidFile,
                    "Police de broderie : lettre « " + letter + " » " + why);
    };
    if (!gj.is_object() || !gj.contains("vectorObjects") || !gj.contains("embroideryObjects")) {
        return bad("incomplète.");
    }
    EmbroideryGlyph glyph;
    auto advance = read_length(gj, "advance", 0, 0, 20 * cap);
    if (!advance) {
        return bad("de chasse invalide.");
    }
    glyph.advance = *advance;
    // Même schéma (et mêmes migrations) que les objets d'un `.osp` : un seul format à maintenir.
    json carrier = blank;
    carrier["document"]["vectorObjects"] = gj.at("vectorObjects");
    carrier["document"]["embroideryObjects"] = gj.at("embroideryObjects");
    if (gj.contains("schemaVersion")) {
        carrier["schemaVersion"] = gj.at("schemaVersion");
    }
    auto fragment = project_io::fragment_from_json(carrier.dump());
    if (!fragment) {
        return bad("illisible : " + fragment.error().message + " " + fragment.error().detail);
    }
    if (fragment->embroideries.empty() || fragment->vectors.empty()) {
        return bad("sans aucun point à coudre.");
    }
    if (fragment->embroideries.size() > kMaxObjects || fragment->vectors.size() > kMaxObjects) {
        return bad("trop complexe (plus de 200 objets).");
    }
    const std::int64_t limit = 20LL * cap;
    for (const auto& vector : fragment->vectors) {
        for (const auto& set : vector.paths) {
            if (!path_fits(set.outer, limit) ||
                !std::all_of(set.holes.begin(), set.holes.end(),
                             [&](const auto& hole) { return path_fits(hole, limit); })) {
                return bad("de dimensions démesurées.");
            }
        }
    }
    for (const auto& emb : fragment->embroideries) {
        if (const auto* satin = std::get_if<document::SatinParams>(&emb.params);
            satin != nullptr &&
            (!path_fits(satin->rail_a, limit) || !path_fits(satin->rail_b, limit))) {
            return bad("de dimensions démesurées.");
        }
    }
    glyph.objects = std::move(*fragment);
    return glyph;
}

} // namespace

char32_t EmbroideryFont::resolve(char32_t code_point) const {
    if (glyphs.contains(code_point)) {
        return code_point;
    }
    const char32_t other = other_case(code_point);
    return other != 0 && glyphs.contains(other) ? other : char32_t{0};
}

const EmbroideryGlyph* EmbroideryFont::find(char32_t code_point) const {
    const auto it = glyphs.find(resolve(code_point));
    return it != glyphs.end() ? &it->second : nullptr;
}

Micrometers EmbroideryFont::space() const {
    return space_advance.value > 0 ? space_advance : Micrometers{cap_height.value * 35 / 100};
}

bool looks_like_embroidery_font(std::string_view bytes) {
    if (bytes.starts_with("\xEF\xBB\xBF")) {
        bytes.remove_prefix(3);
    }
    const auto at = bytes.find_first_not_of(" \t\r\n");
    return at != std::string_view::npos && bytes[at] == '{';
}

Result<EmbroideryFont> parse_embroidery_font(std::string_view text) {
    try {
        const json root = json::parse(text, nullptr, false);
        if (!root.is_object() || root.value("format", std::string()) != "openstitch-font") {
            return fail(ErrorCategory::InvalidFile,
                        "Ce fichier n'est pas une police de broderie OpenStitch (.osfont).");
        }
        EmbroideryFont font;
        if (const auto header = read_header(root, font); !header) {
            return std::unexpected(header.error());
        }
        const auto cap = font.cap_height;
        if (!root.contains("glyphs") || !root.at("glyphs").is_object() ||
            root.at("glyphs").empty()) {
            return fail(ErrorCategory::InvalidFile, "Police de broderie sans aucune lettre.");
        }
        if (root.at("glyphs").size() > kMaxGlyphs) {
            return fail(ErrorCategory::InvalidFile, "Police de broderie : trop de lettres.");
        }
        const json blank = json::parse(project_io::fragment_to_json({}));
        for (const auto& [key, gj] : root.at("glyphs").items()) {
            const auto cps = decode_utf8(key);
            if (cps.size() != 1 || cps[0] == 0xFFFD || cps[0] <= U' ') {
                return fail(ErrorCategory::InvalidFile,
                            "Police de broderie : « " + key + " » n'est pas un caractère.");
            }
            auto glyph = read_glyph(key, gj, cap.value, blank);
            if (!glyph) {
                return std::unexpected(glyph.error());
            }
            font.glyphs.emplace(cps[0], std::move(*glyph));
        }
        if (root.contains("kerning")) {
            for (const auto& [key, value] : root.at("kerning").items()) {
                const auto pair = decode_utf8(key);
                const double v = value.is_number() ? value.get<double>() : NAN;
                if (pair.size() != 2 || !(std::abs(v) <= 5.0 * cap.value)) {
                    return fail(ErrorCategory::InvalidFile,
                                "Police de broderie : crénage « " + key + " » invalide.");
                }
                font.kerning[{pair[0], pair[1]}] =
                    Micrometers{static_cast<std::int32_t>(std::lround(v))};
            }
        }
        return font;
    } catch (const std::exception& ex) {
        return fail(ErrorCategory::InvalidFile, "Police de broderie illisible.", ex.what());
    }
}

std::string embroidery_font_to_json(const EmbroideryFont& font) {
    json root{{"format", "openstitch-font"},
              {"version", kVersion},
              {"name", font.name},
              {"author", font.author},
              {"license", font.license},
              {"description", font.description},
              {"capHeight", font.cap_height.value}};
    if (font.min_cap_height.value > 0) {
        root["minCapHeight"] = font.min_cap_height.value;
    }
    if (font.max_cap_height.value > 0) {
        root["maxCapHeight"] = font.max_cap_height.value;
    }
    if (font.space_advance.value > 0) {
        root["spaceAdvance"] = font.space_advance.value;
    }
    // La fiche vient en tête du fichier, lettres et crénage à la fin : cf.
    // `read_embroidery_font_header`.
    const auto text = [](const json& j) {
        return j.dump(-1, ' ', false, json::error_handler_t::replace);
    };
    std::string tail;
    if (!font.kerning.empty()) {
        json pairs = json::object();
        for (const auto& [pair, adjust] : font.kerning) {
            pairs[encode_utf8(pair.first) + encode_utf8(pair.second)] = adjust.value;
        }
        tail += ",\"kerning\":" + text(pairs);
    }
    json glyphs = json::object();
    for (const auto& [cp, glyph] : font.glyphs) {
        json carrier = json::parse(project_io::fragment_to_json(glyph.objects));
        auto& doc = carrier.at("document");
        glyphs[encode_utf8(cp)] = {{"advance", glyph.advance.value},
                                   {"schemaVersion", carrier.at("schemaVersion")},
                                   {"vectorObjects", std::move(doc.at("vectorObjects"))},
                                   {"embroideryObjects", std::move(doc.at("embroideryObjects"))}};
    }
    tail += ",\"glyphs\":" + text(glyphs);
    std::string out = text(root);
    out.pop_back(); // « } » final, remis après les lettres
    return out + tail + "}\n";
}

namespace {

struct CacheEntry {
    std::filesystem::file_time_type stamp;
    std::uintmax_t size{0};
    std::shared_ptr<const EmbroideryFont> font;
};
std::mutex g_cache_mutex;
std::map<std::filesystem::path, CacheEntry> g_cache;
constexpr std::size_t kMaxCached = 16;

} // namespace

Result<std::shared_ptr<const EmbroideryFont>>
load_embroidery_font(const std::filesystem::path& path) {
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    const auto size = ec ? 0 : std::filesystem::file_size(path, ec);
    if (ec) {
        return fail(ErrorCategory::InvalidFile, "Police de broderie introuvable.");
    }
    {
        const std::scoped_lock lock(g_cache_mutex);
        if (const auto it = g_cache.find(path);
            it != g_cache.end() && it->second.stamp == stamp && it->second.size == size) {
            return it->second.font;
        }
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return fail(ErrorCategory::InvalidFile, "Police de broderie introuvable.");
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = parse_embroidery_font(text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    auto shared = std::make_shared<const EmbroideryFont>(std::move(*parsed));
    const std::scoped_lock lock(g_cache_mutex);
    if (g_cache.size() >= kMaxCached) {
        g_cache.clear();
    }
    g_cache[path] = {stamp, size, shared};
    return shared;
}

Result<EmbroideryFont> read_embroidery_font_header(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string head(16'384, '\0');
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(in.gcount()));
    // Un guillemet est toujours échappé dans une chaîne JSON : ces clés ne peuvent pas être du
    // texte.
    const auto end = std::min(head.find(",\"kerning\":{"), head.find(",\"glyphs\":{"));
    if (end != std::string::npos) {
        try {
            const json root = json::parse(head.substr(0, end) + "}", nullptr, false);
            EmbroideryFont font;
            if (root.is_object() && root.value("format", std::string()) == "openstitch-font" &&
                read_header(root, font)) {
                return font;
            }
        } catch (const std::exception&) { // fiche inattendue : la lecture complète dira pourquoi
        }
    }
    const auto full = load_embroidery_font(path); // fichier rangé autrement
    if (!full) {
        return std::unexpected(full.error());
    }
    EmbroideryFont font = **full;
    font.glyphs.clear();
    font.kerning.clear();
    return font;
}

Result<void> save_embroidery_font(const std::filesystem::path& path, const EmbroideryFont& font) {
    const auto written = write_file_atomic(path, embroidery_font_to_json(font));
    const std::scoped_lock lock(g_cache_mutex);
    g_cache.erase(path); // deux écritures dans le même tic d'horloge ont la même date
    return written;
}

} // namespace openstitch::lettering
