// SPDX-License-Identifier: Apache-2.0
#include "thumbnail.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

#include "openstitch/core/task_control.hpp"
#include "openstitch/formats/format_registry.hpp"
#include "openstitch/project_io/machine_file.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/stitch_render/presentation.hpp"
#include "openstitch/stitch_render/raster.hpp"
#include "openstitch/stitch_render/segments.hpp"

namespace openstitch::shell_thumbnails {

namespace {

using Rgb = std::array<std::uint8_t, 3>;

constexpr const char* kProjectFormat = "osp";
constexpr std::size_t kDstHeaderBytes = 512;
// Fond clair : un fil noir y ressort, un fil blanc aussi grâce à son ombre, quel que soit le thème
// de l'Explorateur. Un fond transparent perdrait l'un des deux.
constexpr Rgb kFabric{238, 236, 231};
constexpr double kMarginRatio = 0.04; // de chaque côté
constexpr double kMinSideMm = 3.0;    // un motif minuscule n'est pas grossi sans limite
// En dessous de cette résolution, les fils se confondent : l'image est calculée plus grande, puis
// réduite par moyenne.
constexpr double kDetailPxPerMm = 5.0;
constexpr int kMaxRenderSide = 2048;

bool starts_with(std::span<const std::uint8_t> bytes, std::string_view signature) {
    return bytes.size() >= signature.size() &&
           std::equal(signature.begin(), signature.end(), bytes.begin(),
                      [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}

// Objet COFF (x86, x64, ARM64) : Visual Studio produit des fichiers .exp sans rapport avec le
// format Melco, qui n'a pas de signature.
bool is_coff(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 2) {
        return false;
    }
    const unsigned machine = bytes[0] | (static_cast<unsigned>(bytes[1]) << 8);
    return machine == 0x014CU || machine == 0x8664U || machine == 0xAA64U;
}

using Drawing = std::vector<stitch_render::ThreadSegment>;

Result<Drawing> draw_sequence(const stitch::StitchSequence& sequence,
                              const stitch_render::ThreadColorFn& color_of) {
    if (sequence.commands.size() > kMaxCommands) {
        return fail(ErrorCategory::OperationImpossible, "Trop de points pour une vignette");
    }
    return stitch_render::build_thread_segments(sequence, sequence.commands.size(), color_of);
}

// Couleur n° `source - 1` de la table (voir stitch_render::assign_color_blocks).
stitch_render::ThreadColorFn block_colors(std::vector<Rgb> colors) {
    return [colors = std::move(colors)](ObjectId id) -> std::optional<Rgb> {
        if (id.value == 0 || id.value > colors.size()) {
            return Rgb{130, 130, 130};
        }
        return colors[static_cast<std::size_t>(id.value - 1)];
    };
}

Result<Drawing> draw_machine_file(std::span<const std::uint8_t> bytes, const std::string& format) {
    if (bytes.size() > kMaxMachineBytes) {
        return fail(ErrorCategory::InvalidFile, "Fichier machine trop grand pour une vignette");
    }
    auto design = project_io::import_machine_bytes(bytes, format);
    if (!design) {
        return std::unexpected(design.error());
    }
    // DST et EXP ne portent pas de couleurs de fil : palette de repli du rendu, un ton par bloc.
    const bool real_colors = formats::find_format(format)->carries_colors;
    std::vector<Rgb> colors;
    for (std::size_t i = 0; i < design->color_blocks.size(); ++i) {
        const auto& block = design->color_blocks[i];
        colors.push_back(real_colors ? block.rgb : stitch_render::block_palette_color(i));
        for (std::size_t c = block.start; c < block.end; ++c) {
            design->sequence.commands[c].source = ObjectId{i + 1};
        }
    }
    return draw_sequence(design->sequence, block_colors(std::move(colors)));
}

// Demande l'arrêt d'un calcul après un délai ; le destructeur rend la main tout de suite.
class Deadline {
public:
    explicit Deadline(std::chrono::milliseconds budget)
        : timer_([this, budget](std::stop_token done) {
              std::unique_lock lock(mutex_);
              if (!wake_.wait_for(lock, done, budget, [&] { return done.stop_requested(); })) {
                  source_.request_stop();
              }
          }) {}

    [[nodiscard]] TaskContext task() const { return {source_.get_token(), {}}; }

private:
    std::stop_source source_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::jthread timer_; // en dernier : arrêté avant la destruction du reste
};

Result<Drawing> draw_project(std::span<const std::uint8_t> bytes,
                             std::chrono::milliseconds budget) {
    if (bytes.size() > kMaxProjectBytes) {
        return fail(ErrorCategory::InvalidFile, "Projet trop grand pour une vignette");
    }
    const Deadline deadline(budget);
    const auto project = project_io::load_project_design(bytes);
    if (!project) {
        return std::unexpected(project.error());
    }
    const auto sequence = stitch_generation::effective_sequence(*project, deadline.task());
    if (!sequence) {
        return std::unexpected(sequence.error());
    }
    if (project->imported_design) {
        // Comme la vue du Studio : les changements de couleur suivent les blocs du fichier importé.
        std::vector<Rgb> colors;
        for (const auto& block : project->imported_design->color_blocks) {
            colors.push_back(block.rgb);
        }
        return draw_sequence(stitch_render::assign_color_blocks(*sequence),
                             block_colors(std::move(colors)));
    }
    std::map<std::uint64_t, Rgb> colors;
    for (const auto& object : project->embroidery_objects) {
        colors.emplace(object.id.value, object.rgb);
    }
    return draw_sequence(*sequence, [&colors](ObjectId id) -> std::optional<Rgb> {
        const auto it = colors.find(id.value);
        return it == colors.end() ? std::nullopt : std::optional<Rgb>(it->second);
    });
}

// Fenêtre carrée centrée sur le motif, puis réduction par moyenne de blocs `factor` x `factor`.
Result<Thumbnail> rasterize(const Drawing& drawing, int size) {
    if (drawing.empty()) {
        return fail(ErrorCategory::OperationImpossible, "Aucun point cousu : rien à dessiner");
    }
    stitch_render::RenderParams params;
    params.fabric_rgb = kFabric;
    params.fabric_texture = stitch_render::FabricTexture::Plain;

    const stitch_render::RectMm box = stitch_render::segments_bounds(drawing);
    const double extent = std::max(box.width(), box.height()) + params.thread_width_mm;
    const double side = std::max(kMinSideMm, extent) / (1.0 - 2.0 * kMarginRatio);
    if (!std::isfinite(side)) {
        return fail(ErrorCategory::InvalidFile, "Dimensions invalides");
    }
    const double wanted = std::ceil(kDetailPxPerMm * side / size);
    const int factor =
        static_cast<int>(std::clamp(wanted, 1.0, static_cast<double>(kMaxRenderSide / size)));

    stitch_render::RasterView view;
    view.width = view.height = size * factor;
    view.px_per_mm = view.width / side;
    view.rect.x0 = (box.x0 + box.x1 - side) / 2.0;
    view.rect.y0 = (box.y0 + box.y1 - side) / 2.0;
    view.rect.x1 = view.rect.x0 + side;
    view.rect.y1 = view.rect.y0 + side;
    auto raster = stitch_render::render_threads(drawing, params, view);

    Thumbnail out;
    out.size = size;
    if (factor == 1) {
        out.rgba = std::move(raster.rgba); // fond opaque : prémultiplié ou non, mêmes octets
        return out;
    }
    const auto n = static_cast<std::size_t>(size);
    const auto f = static_cast<std::size_t>(factor);
    const auto area = static_cast<unsigned>(f * f);
    out.rgba.resize(n * n * 4);
    for (std::size_t y = 0; y < n; ++y) {
        for (std::size_t x = 0; x < n; ++x) {
            std::array<unsigned, 4> sum{};
            for (std::size_t dy = 0; dy < f; ++dy) {
                const std::uint8_t* px = raster.rgba.data() + ((y * f + dy) * n * f + x * f) * 4;
                for (std::size_t i = 0; i < f * 4; ++i) {
                    sum[i % 4] += px[i];
                }
            }
            for (std::size_t c = 0; c < 4; ++c) {
                out.rgba[(y * n + x) * 4 + c] =
                    static_cast<std::uint8_t>((sum[c] + area / 2) / area);
            }
        }
    }
    return out;
}

} // namespace

std::string detect_format(std::span<const std::uint8_t> bytes, std::string_view file_name) {
    if (starts_with(bytes, "PK\x03\x04")) {
        return kProjectFormat;
    }
    if (starts_with(bytes, "#PES")) {
        return "pes";
    }
    if (starts_with(bytes, "%vsm%")) {
        return "vp3";
    }
    if (const auto dot = file_name.rfind('.'); dot != std::string_view::npos) {
        const auto* format = formats::find_format_for_extension(file_name.substr(dot + 1));
        if (format != nullptr && format->can_read) {
            return format->id == "exp" && is_coff(bytes) ? std::string{} : format->id;
        }
    }
    // Nom absent ou inconnu : seul le DST se reconnaît encore, à son en-tête de texte.
    return bytes.size() > kDstHeaderBytes && starts_with(bytes, "LA:") ? "dst" : std::string{};
}

Result<Thumbnail> render_thumbnail(std::span<const std::uint8_t> bytes, std::string_view file_name,
                                   int size, std::chrono::milliseconds budget) {
    try {
        const std::string format = detect_format(bytes, file_name);
        if (format.empty()) {
            return fail(ErrorCategory::UnsupportedFormat, "Format de broderie non reconnu");
        }
        const auto drawing = format == kProjectFormat ? draw_project(bytes, budget)
                                                      : draw_machine_file(bytes, format);
        if (!drawing) {
            return std::unexpected(drawing.error());
        }
        return rasterize(*drawing, std::clamp(size, kMinSize, kMaxSize));
    } catch (const std::exception& ex) {
        return fail(ErrorCategory::Internal, "Vignette impossible", ex.what());
    }
}

} // namespace openstitch::shell_thumbnails
