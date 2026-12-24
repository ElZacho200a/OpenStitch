// SPDX-License-Identifier: Apache-2.0
#include "openstitch/project_ops/embroidery_fonts.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/lettering/lettering.hpp"

namespace openstitch::project_ops {

namespace {

namespace fs = std::filesystem;

std::string env_var(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

Micrometers scaled(Micrometers v, double factor) {
    return Micrometers{
        static_cast<std::int32_t>(std::lround(static_cast<double>(v.value) * factor))};
}

} // namespace

Result<FontGlyphReport> save_font_glyph(const document::Project& project,
                                        const FontGlyphRequest& request) {
    const auto refuse = [](std::string why) {
        return fail(ErrorCategory::UserInput, std::move(why));
    };
    const auto cps = lettering::decode_utf8(request.character);
    if (cps.size() != 1 || cps[0] <= U' ' || cps[0] == 0x00A0 || cps[0] == 0xFFFD) {
        return refuse("Indiquez un seul caractère (la lettre à enregistrer).");
    }
    if (request.cap_height.value < 1'000 || request.cap_height.value > 500'000) {
        return refuse("La hauteur de capitale doit être comprise entre 1 et 500 mm.");
    }
    if (request.font.empty()) {
        return refuse("Indiquez le fichier de la police (.osfont).");
    }

    const auto wanted = [&](const document::EmbroideryObject& emb) {
        return request.objects.empty() || std::ranges::any_of(request.objects, [&](ObjectId id) {
                   return id == emb.id || id == emb.source_vector;
               });
    };
    FontGlyphReport report;
    document::Project carrier; // objets de la lettre seulement, dans leur ordre de couture
    for (const auto& source : project.embroidery_objects) {
        if (!wanted(source)) {
            continue;
        }
        const auto* vector = project.findObject(source.source_vector);
        if (vector == nullptr) {
            continue;
        }
        if (source.is_multicolor_gradient() || source.multi_blend || source.color_blend ||
            !source.boundary_blends.empty()) {
            return refuse("Un fondu de couleurs ne peut pas faire partie d'une lettre : une "
                          "police se coud avec un seul fil.");
        }
        if (carrier.findObject(vector->id) == nullptr) {
            document::VectorObject shape;
            shape.id = vector->id;
            shape.name = vector->name;
            shape.paths = vector->paths;
            carrier.vector_objects.push_back(std::move(shape));
        }
        document::EmbroideryObject emb;
        emb.id = source.id;
        emb.name = source.name;
        emb.source_vector = source.source_vector;
        emb.params = source.params;
        emb.join = source.join;
        emb.connector = source.connector;
        emb.intent = document::EmbroideryIntent::ForcedUserChoice;
        report.dropped_overrides += source.overrides.empty() ? 0 : 1;
        carrier.embroidery_objects.push_back(std::move(emb));
    }
    if (carrier.embroidery_objects.empty()) {
        return refuse("La sélection ne contient aucun objet de broderie à enregistrer.");
    }
    const auto ids = commands::all_object_ids(carrier);
    const auto box = commands::objects_bounds(carrier, ids);
    if (!box) {
        return refuse("La sélection n'a aucune forme.");
    }

    lettering::EmbroideryFont font;
    std::error_code ec;
    if (fs::exists(request.font, ec)) {
        auto existing = lettering::load_embroidery_font(request.font);
        if (!existing) {
            return std::unexpected(existing.error()); // jamais écrasé
        }
        font = **existing;
    } else {
        report.created_font = true;
        font.cap_height = request.cap_height;
        const auto stem = request.font.stem().u8string();
        font.name.assign(reinterpret_cast<const char*>(stem.data()), stem.size());
    }
    for (const auto& [from, to] :
         {std::pair{&request.name, &font.name}, std::pair{&request.author, &font.author},
          std::pair{&request.license, &font.license}}) {
        if (!from->empty()) {
            *to = *from;
        }
    }

    const Micrometers bearing =
        request.bearing.value_or(Micrometers{request.cap_height.value * 8 / 100});
    const Micrometers baseline = request.baseline.value_or(box->min.y);
    const Micrometers advance = request.advance.value_or(
        Micrometers{box->max.x.value - box->min.x.value + 2 * bearing.value});
    if (advance.value < 0) {
        return refuse("La chasse de la lettre doit être positive.");
    }
    // Repère de la lettre : début de chasse sur la ligne de base, à la taille de la police.
    const double factor = static_cast<double>(font.cap_height.value) / request.cap_height.value;
    commands::AffineTransform place;
    place.m00 = factor;
    place.m11 = factor;
    place.pivot = Vec2um{Micrometers{box->min.x.value - bearing.value}, baseline};
    place.translation = Vec2um{Micrometers{-place.pivot.x.value}, Micrometers{-baseline.value}};
    if (auto command = commands::make_transform_command(carrier, ids, place, {})) {
        command->apply(carrier);
    }

    lettering::EmbroideryGlyph glyph;
    glyph.advance = scaled(advance, factor);
    glyph.objects.vectors = std::move(carrier.vector_objects);
    glyph.objects.embroideries = std::move(carrier.embroidery_objects);
    report.objects = glyph.objects.embroideries.size();
    report.advance = glyph.advance;
    report.replaced = font.glyphs.contains(cps[0]);
    font.glyphs[cps[0]] = std::move(glyph);
    report.glyphs = font.glyphs.size();
    report.font_name = font.name;

    // Relecture avant écriture : un fichier que l'application refuserait n'est jamais produit.
    if (auto check = lettering::parse_embroidery_font(lettering::embroidery_font_to_json(font));
        !check) {
        return std::unexpected(check.error());
    }
    if (request.font.has_parent_path()) {
        fs::create_directories(request.font.parent_path(), ec);
    }
    if (auto written = lettering::save_embroidery_font(request.font, font); !written) {
        return std::unexpected(written.error());
    }
    return report;
}

Result<FontInfo> embroidery_font_info(const fs::path& path) {
    const auto font = lettering::load_embroidery_font(path);
    if (!font) {
        return std::unexpected(font.error());
    }
    const auto& f = **font;
    FontInfo info{.name = f.name,
                  .author = f.author,
                  .license = f.license,
                  .description = f.description,
                  .characters = {},
                  .glyphs = f.glyphs.size(),
                  .kerning_pairs = f.kerning.size(),
                  .cap_height = f.cap_height,
                  .min_cap_height = f.min_cap_height,
                  .max_cap_height = f.max_cap_height};
    for (const auto& [cp, glyph] : f.glyphs) {
        info.characters += lettering::encode_utf8(cp);
    }
    return info;
}

fs::path user_fonts_dir() {
    if (const auto dir = env_var("OPENSTITCH_USER_FONTS_DIR"); !dir.empty()) {
        return fs::path(dir);
    }
#ifdef _WIN32
    if (const auto dir = env_var("APPDATA"); !dir.empty()) {
        return fs::path(dir) / "OpenStitch" / "polices";
    }
#else
    if (const auto dir = env_var("XDG_DATA_HOME"); !dir.empty()) {
        return fs::path(dir) / "openstitch" / "polices";
    }
    if (const auto dir = env_var("HOME"); !dir.empty()) {
        return fs::path(dir) / ".local" / "share" / "openstitch" / "polices";
    }
#endif
    return {};
}

} // namespace openstitch::project_ops
