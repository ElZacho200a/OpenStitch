// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/lettering/lettering.hpp"

namespace openstitch::lettering {

namespace {

using document::TextFill;

// Ordre = index des groupes dans `build_text_objects` (satin d'abord, comme la couture).
enum class Kind { Satin = 0, Tatami = 1, Contour = 2 };

// Petite forme pleine sans trou (point d'un i, tréma, point final) : ni squelette
// ni trait, cousue en tatami.
bool is_tiny_blob(const geometry::PathSet& set) {
    if (!set.holes.empty() || set.outer.nodes.empty()) {
        return false;
    }
    std::int32_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (const auto& n : set.outer.nodes) {
        x0 = std::min(x0, n.pos.x.value);
        x1 = std::max(x1, n.pos.x.value);
        y0 = std::min(y0, n.pos.y.value);
        y1 = std::max(y1, n.pos.y.value);
    }
    const double w = static_cast<double>(x1) - x0;
    const double h = static_cast<double>(y1) - y0;
    const double lo = std::min(w, h);
    const double hi = std::max(w, h);
    return hi <= 3'500.0 && lo >= 0.5 * static_cast<double>(document::kTextMinStrokeWidth.value) &&
           hi <= 2.0 * lo;
}

struct PieceCenter {
    double x;
    double y;
};

PieceCenter piece_center(const geometry::PathSet& set) {
    std::int32_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (const auto& n : set.outer.nodes) {
        x0 = std::min(x0, n.pos.x.value);
        x1 = std::max(x1, n.pos.x.value);
        y0 = std::min(y0, n.pos.y.value);
        y1 = std::max(y1, n.pos.y.value);
    }
    if (set.outer.nodes.empty()) {
        return {0.0, 0.0};
    }
    return {(static_cast<double>(x0) + x1) / 2.0, (static_cast<double>(y0) + y1) / 2.0};
}

// Ordre de couture des morceaux d'une même lettre (HP-TXT-004) : on part du morceau
// le plus à gauche (puis le plus bas) et on enchaîne toujours le plus proche non cousu,
// pour que les sauts internes à la lettre restent les plus courts. Égalités départagées
// par l'index d'origine : sortie déterministe.
void order_pieces(std::vector<geometry::PathSet>& pieces) {
    const std::size_t n = pieces.size();
    if (n < 3) {
        return; // 1 ou 2 morceaux : l'ordre de la police est déjà le bon
    }
    std::vector<PieceCenter> centers;
    centers.reserve(n);
    for (const auto& p : pieces) {
        centers.push_back(piece_center(p));
    }
    std::vector<bool> used(n, false);
    std::size_t current = 0;
    for (std::size_t i = 1; i < n; ++i) {
        if (centers[i].x < centers[current].x ||
            (centers[i].x == centers[current].x && centers[i].y < centers[current].y)) {
            current = i;
        }
    }
    std::vector<geometry::PathSet> ordered;
    ordered.reserve(n);
    for (std::size_t step = 0; step < n; ++step) {
        used[current] = true;
        ordered.push_back(std::move(pieces[current]));
        std::size_t next = n;
        double best = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            if (used[j]) {
                continue;
            }
            const double dx = centers[j].x - centers[current].x;
            const double dy = centers[j].y - centers[current].y;
            const double d = dx * dx + dy * dy;
            if (next == n || d < best) {
                next = j;
                best = d;
            }
        }
        if (next == n) {
            break;
        }
        current = next;
    }
    pieces = std::move(ordered);
}

std::string mm_fr(double um) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", um / 1000.0);
    std::string s = buf;
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

// Écart de densité d'un texte (HP-TXT-013) : sous kTextSmallLetterHeight, l'écart
// grandit linéairement jusqu'à +15 % à 4 mm de capitale (et en dessous), pour limiter
// l'accumulation de fil et la perforation du tissu dans des colonnes très étroites.
// Arrondi à 10 µm, jamais plus serré que le réglage demandé.
Micrometers small_letter_density(const document::TextObject& text) {
    const double h = static_cast<double>(text.cap_height.value);
    const double top = static_cast<double>(document::kTextSmallLetterHeight.value);
    constexpr double kFullAt = 4'000.0;
    if (h >= top) {
        return text.density;
    }
    const double t = std::clamp((top - h) / (top - kFullAt), 0.0, 1.0);
    const double adjusted = static_cast<double>(text.density.value) * (1.0 + 0.15 * t);
    const auto rounded = static_cast<std::int32_t>(std::lround(adjusted / 10.0) * 10);
    return Micrometers{std::max(rounded, text.density.value)};
}

// Réglages « petites lettres » (HP-TXT-013) : sous kTextSmallLetterHeight, la
// sous-couche centrale n'est gardée que si le trait est assez large pour la
// porter, et la compensation de tirage est supprimée (elle élargirait le trait
// jusqu'à boucher les contre-formes).
document::AutoSatinParams make_satin(const document::TextObject& text, double stroke_um) {
    document::AutoSatinParams p;
    p.spacing = small_letter_density(text);
    p.center_underlay = stroke_um >= 1'600.0;
    const bool small = text.cap_height < document::kTextSmallLetterHeight;
    p.pull_compensation = (small || stroke_um < 2'000.0) ? Micrometers{0} : Micrometers{150};
    return p;
}

document::TatamiParams make_tatami(const document::TextObject& text, double stroke_um) {
    document::TatamiParams p;
    p.angle = Angle{std::numbers::pi / 4.0};
    p.row_spacing = small_letter_density(text);
    const bool small = text.cap_height < document::kTextSmallLetterHeight;
    // Petites lettres : points plus courts, sinon un point de 3 mm enjambe la lettre.
    p.stitch_length = small ? Micrometers{std::clamp(text.cap_height.value / 3, 1'500, 3'000)}
                            : Micrometers{3'000};
    p.inset = small ? Micrometers{0} : Micrometers{200};
    p.underlay_edge = stroke_um >= 3'000.0 && !small; // sous-couche de bord : gros traits
    return p;
}

document::RunningStitchParams make_contour(const document::TextObject& text) {
    document::RunningStitchParams p;
    p.stitch_length = text.cap_height < document::kTextSmallLetterHeight ? Micrometers{1'500}
                                                                         : Micrometers{2'500};
    return p;
}

// Vrai si l'auto-satin couvre la lettre (squelette exploitable : pas un anneau pur
// ni une forme compacte omise).
bool satin_covers(const std::vector<geometry::PathSet>& shapes, Micrometers spacing,
                  double min_coverage, std::string* why) {
    double area = 0.0;
    double covered = 0.0;
    for (const auto& set : shapes) {
        auto_satin::SkeletonSatinParameters params;
        params.spacing = spacing;
        params.measure_coverage = true;
        const auto result = auto_satin::generate_skeleton_satin(set, params);
        const double a = geometry::path_set_area_um2(set);
        area += a;
        if (!result || result->columns.empty() || !result->diagnostics.coverage_measured) {
            if (why != nullptr) {
                *why = result ? "aucune colonne" : result.error().message;
            }
            return false;
        }
        covered += a * std::clamp(result->diagnostics.coverage_ratio, 0.0, 1.0);
    }
    if (area <= 0.0) {
        return false;
    }
    if (covered / area < min_coverage) {
        if (why != nullptr) {
            *why = "couverture " + std::to_string(static_cast<int>(100.0 * covered / area)) + " %";
        }
        return false;
    }
    return true;
}

// Densité demandée pour le texte, rapportée à la valeur par défaut (0,4 mm) et appliquée à celle
// que l'auteur de la police a choisie : le réglage neutre rend la police telle quelle.
void scale_density(document::StitchParams& params, double ratio) {
    const auto scaled = [ratio](Micrometers& spacing) {
        spacing = Micrometers{std::clamp(
            static_cast<std::int32_t>(std::lround(static_cast<double>(spacing.value) * ratio)), 200,
            2'000)};
    };
    if (auto* satin = std::get_if<document::SatinParams>(&params)) {
        scaled(satin->density);
    } else if (auto* tatami = std::get_if<document::TatamiParams>(&params)) {
        scaled(tatami->row_spacing);
    } else if (auto* autoSatin = std::get_if<document::AutoSatinParams>(&params)) {
        scaled(autoSatin->spacing);
    } else if (auto* fill = std::get_if<document::DirectionalFillParams>(&params)) {
        scaled(fill->row_spacing);
    }
}

std::vector<TextWarning> stitched_warnings(const EmbroideryFont& font,
                                           const document::TextObject& text) {
    std::vector<TextWarning> out;
    const auto lo = font.min_cap_height;
    const auto hi = font.max_cap_height;
    if ((lo.value > 0 && text.cap_height < lo) || (hi.value > 0 && text.cap_height > hi)) {
        std::string range = lo.value > 0 && hi.value > 0
                                ? "de " + mm_fr(lo.value) + " à " + mm_fr(hi.value) + " mm"
                            : lo.value > 0 ? "à partir de " + mm_fr(lo.value) + " mm"
                                           : "jusqu'à " + mm_fr(hi.value) + " mm";
        out.push_back(
            {"taille-hors-police", "La police « " + font.name + " » est prévue " + range + " ; à " +
                                       mm_fr(text.cap_height.value) +
                                       " mm, ses points seront trop serrés ou trop longs."});
    }
    if (lo.value == 0) { // l'auteur n'a rien précisé : règle générale
        auto general = check_text_size(text);
        out.insert(out.end(), general.begin(), general.end());
    }
    if (text.fill == TextFill::Tatami || text.fill == TextFill::Contour) {
        out.push_back(
            {"remplissage-police", "Les points viennent de la police de broderie « " + font.name +
                                       " » : le type de remplissage choisi est sans effet."});
    }
    return out;
}

// Police de broderie : les objets numérisés de chaque lettre, avec de nouveaux identifiants.
void append_stitched_letters(TextBuild& build, const document::TextObject& text,
                             IdGenerator<ObjectId>& ids) {
    const double ratio = static_cast<double>(text.density.value) /
                         static_cast<double>(document::TextObject{}.density.value);
    auto& glyphs = build.layout.glyphs;
    for (std::size_t gi = 0; gi < glyphs.size(); ++gi) {
        const PlacedGlyph& glyph = glyphs[gi];
        const auto rgb = glyph.rgb.value_or(text.rgb);
        const std::string letter = encode_utf8(glyph.code_point);
        std::vector<std::pair<ObjectId, ObjectId>> renamed;
        int index = 0;
        for (const auto& source : glyph.stitches.vectors) {
            document::VectorObject vector;
            vector.id = ids.next();
            // Même convention que les lettres TrueType : l'édition lettre par lettre s'y fie.
            vector.name =
                "Lettre " + letter + (index > 0 ? " (" + std::to_string(index + 1) + ")" : "");
            vector.rgb = rgb;
            vector.paths = source.paths;
            vector.text_owner = text.id;
            renamed.emplace_back(source.id, vector.id);
            build.vectors.push_back(std::move(vector));
            ++index;
        }
        for (const auto& source : glyph.stitches.embroideries) {
            const auto at = std::find_if(renamed.begin(), renamed.end(), [&](const auto& r) {
                return r.first == source.source_vector;
            });
            if (at == renamed.end()) {
                continue; // exclu à la lecture de la police
            }
            const auto position = static_cast<std::size_t>(at - renamed.begin());
            document::EmbroideryObject emb;
            emb.id = ids.next();
            emb.name = build.vectors[build.vectors.size() - renamed.size() + position].name;
            emb.source_vector = at->second;
            emb.rgb = rgb;
            emb.intent = document::EmbroideryIntent::ForcedUserChoice;
            emb.params = source.params;
            emb.join = source.join;
            emb.connector = source.connector;
            scale_density(emb.params, ratio);
            build.embroideries.push_back(std::move(emb));
        }
        if (gi + 1 < glyphs.size() && !build.embroideries.empty()) {
            build.embroideries.back().connector =
                glyphs[gi + 1].word != glyph.word ? text.word_connector : text.letter_connector;
        }
    }
}

} // namespace

std::vector<TextWarning> embroidery_font_warnings(const Font& font,
                                                  const document::TextObject& text) {
    return font.embroidery() != nullptr ? stitched_warnings(*font.embroidery(), text)
                                        : std::vector<TextWarning>{};
}

Result<TextBuild> build_text_objects(const Font& font, const document::TextObject& text,
                                     IdGenerator<ObjectId>& ids, const BuildOptions& options) {
    auto layout = layout_text(font, text, options.layout);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    TextBuild build;
    build.layout = std::move(*layout);
    build.warnings = build.layout.warnings;
    if (const EmbroideryFont* stitched = font.embroidery()) {
        for (auto& w : stitched_warnings(*stitched, text)) {
            build.warnings.push_back(std::move(w));
        }
        append_stitched_letters(build, text, ids);
        return build;
    }
    for (auto& w : check_text_size(text)) {
        build.warnings.push_back(std::move(w));
    }

    const double max_satin = static_cast<double>(text.max_satin_width.value);
    const double min_stroke = static_cast<double>(document::kTextMinStrokeWidth.value);
    // Lettres concernées par chaque repli, regroupées en UN avertissement chacun.
    std::string thin_letters;
    std::string wide_letters;
    std::string skeleton_letters;
    const auto note = [](std::string& list, const std::string& letter) {
        if (list.find(letter) == std::string::npos) {
            list += (list.empty() ? "" : " ") + letter;
        }
    };

    for (std::size_t gi = 0; gi < build.layout.glyphs.size(); ++gi) {
        const PlacedGlyph& glyph = build.layout.glyphs[gi];
        const auto glyph_rgb = glyph.rgb.value_or(text.rgb);
        const std::string letter = encode_utf8(glyph.code_point);

        // Un type de point PAR MORCEAU du glyphe : un « ä » est un corps (satin) et
        // deux points (tatami) -- le satin omet les formes compactes, jamais de zone
        // oubliée. Morceaux de même type regroupés en un seul objet.
        std::vector<geometry::PathSet> groups[3];
        for (const geometry::PathSet& set : glyph.shapes) {
            const std::vector<geometry::PathSet> one{set};
            const double stroke = mean_stroke_width_um(one);
            Kind kind = Kind::Tatami;
            switch (text.fill) {
            case TextFill::Contour:
                kind = Kind::Contour;
                break;
            case TextFill::Tatami:
                kind = Kind::Tatami;
                break;
            case TextFill::Satin:
            case TextFill::Auto:
                if (is_tiny_blob(set)) {
                    kind = Kind::Tatami; // point, tréma, point final : trop petit pour un squelette
                } else if (stroke < min_stroke) {
                    kind = Kind::Contour;
                    note(thin_letters, letter);
                } else if (stroke > max_satin) {
                    kind = Kind::Tatami;
                    if (text.fill == TextFill::Satin) {
                        note(wide_letters, letter);
                    }
                } else {
                    kind = Kind::Satin;
                    if (options.verify_satin &&
                        !satin_covers(one, small_letter_density(text), options.min_satin_coverage,
                                      nullptr)) {
                        kind = Kind::Tatami;
                        note(skeleton_letters, letter);
                    }
                }
                break;
            }
            groups[static_cast<int>(kind)].push_back(set);
        }

        int emitted = 0;
        for (int k = 0; k < 3; ++k) {
            if (groups[k].empty()) {
                continue;
            }
            order_pieces(groups[k]);
            const double stroke = mean_stroke_width_um(groups[k]);
            document::VectorObject vector;
            vector.id = ids.next();
            vector.name =
                "Lettre " + letter + (emitted > 0 ? " (" + std::to_string(emitted + 1) + ")" : "");
            vector.rgb = glyph_rgb;
            vector.paths = std::move(groups[k]);
            vector.text_owner = text.id;

            document::EmbroideryObject emb;
            emb.id = ids.next();
            emb.name = vector.name;
            emb.source_vector = vector.id;
            emb.rgb = glyph_rgb;
            emb.intent = document::EmbroideryIntent::ForcedUserChoice;
            switch (static_cast<Kind>(k)) {
            case Kind::Satin:
                emb.params = make_satin(text, stroke);
                break;
            case Kind::Tatami:
                emb.params = make_tatami(text, stroke);
                break;
            case Kind::Contour:
                emb.params = make_contour(text);
                break;
            }
            build.vectors.push_back(std::move(vector));
            build.embroideries.push_back(std::move(emb));
            ++emitted;
        }
        // Connecteur après la lettre (HP-TXT-014) : entre deux lettres d'un mot ou entre deux
        // mots/lignes ; posé sur le dernier objet de la lettre (celui qui précède le saut).
        if (emitted > 0 && gi + 1 < build.layout.glyphs.size()) {
            const bool word_gap = build.layout.glyphs[gi + 1].word != glyph.word;
            build.embroideries.back().connector =
                word_gap ? text.word_connector : text.letter_connector;
        }
    }

    if (!thin_letters.empty()) {
        build.warnings.push_back(
            {"trait-trop-fin",
             "Traits de moins de " + mm_fr(min_stroke) +
                 " mm, trop fins pour du satin : cousus en contour (" + thin_letters +
                 "). Agrandissez le texte ou choisissez une police plus grasse."});
    }
    if (!wide_letters.empty()) {
        build.warnings.push_back(
            {"lettre-trop-large", "Traits de plus de " + mm_fr(max_satin) +
                                      " mm, trop larges pour du satin : cousus en tatami (" +
                                      wide_letters + ")."});
    }
    if (!skeleton_letters.empty()) {
        build.warnings.push_back(
            {"satin-impossible",
             "L'auto-satin ne couvre pas ces lettres (boucles ou formes trop complexes) : "
             "cousues en tatami (" +
                 skeleton_letters + ")."});
    }
    return build;
}

std::optional<Vec2um> text_displacement(const document::Project& project,
                                        const document::TextObject& text, const Font& font,
                                        const LayoutOptions& options) {
    const auto layout = layout_text(font, text, options);
    if (!layout) {
        return std::nullopt;
    }
    struct Min {
        bool any{false};
        std::int32_t x{0};
        std::int32_t y{0};
        void add(const geometry::PathSet& set) {
            for (const auto& n : set.outer.nodes) {
                if (!any) {
                    x = n.pos.x.value;
                    y = n.pos.y.value;
                    any = true;
                } else {
                    x = std::min(x, n.pos.x.value);
                    y = std::min(y, n.pos.y.value);
                }
            }
        }
    };
    Min expected;
    for (const PlacedGlyph& glyph : layout->glyphs) {
        for (const auto& set : glyph.shapes) {
            expected.add(set);
        }
    }
    Min actual;
    for (const document::VectorObject& vector : project.vector_objects) {
        if (vector.text_owner && *vector.text_owner == text.id) {
            for (const auto& set : vector.paths) {
                actual.add(set);
            }
        }
    }
    if (!expected.any || !actual.any) {
        return std::nullopt;
    }
    return Vec2um{Micrometers{actual.x - expected.x}, Micrometers{actual.y - expected.y}};
}

} // namespace openstitch::lettering
