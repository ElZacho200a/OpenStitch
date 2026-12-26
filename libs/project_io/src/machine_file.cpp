// SPDX-License-Identifier: Apache-2.0
#include "openstitch/project_io/machine_file.hpp"
#include "openstitch/core/atomic_file.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "archive.hpp"
#include "openstitch/formats/format_registry.hpp"
#include "openstitch/stitch_analysis/color_blocks.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::project_io {

namespace {

std::string lower_extension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    if (!ext.empty() && ext.front() == '.') {
        ext.erase(ext.begin());
    }
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

} // namespace

stitch::StitchSequence with_start_point(stitch::StitchSequence sequence,
                                        const formats::ExportStart& start) {
    if (start.mode == formats::StartMode::FirstPoint || sequence.commands.empty()) {
        return sequence;
    }
    Vec2um origin = start.point;
    if (start.mode == formats::StartMode::Center) {
        const auto bounds = stitch::compute_stats(sequence).bounds;
        origin = Vec2um{Micrometers{(bounds.min.x.value + bounds.max.x.value) / 2},
                        Micrometers{(bounds.min.y.value + bounds.max.y.value) / 2}};
    }
    // Deux sauts de tête : l'aiguille part de l'origine puis rejoint le premier point, de sorte
    // que le premier enregistrement du motif d'origine garde un delta nul (rien n'est cousu).
    const auto first = sequence.commands.front().pos;
    if (origin == first) {
        return sequence;
    }
    sequence.commands.insert(
        sequence.commands.begin(),
        {{origin, stitch::CommandType::Jump, ObjectId{}, stitch::StitchPass::Travel},
         {first, stitch::CommandType::Jump, ObjectId{}, stitch::StitchPass::Travel}});
    return sequence;
}

formats::ExportStart project_start(const document::Project& project) {
    formats::ExportStart start;
    if (const auto& origin = project.finishing.needle_origin) {
        start.mode = formats::StartMode::Custom;
        start.point = *origin;
    }
    return start;
}

Result<stitch_generation::FinishResult> export_sequence(const document::Project& project,
                                                        const ExportOptimizations& optimizations) {
    // Point d'entrée de production unique (jamais generate_sequence directement) :
    // retouches manuelles incluses.
    return stitch_generation::effective_sequence_report(
        project, optimizations.reduce_trims ? &optimizations.hidden_travel : nullptr);
}

Result<void> export_machine_file(const document::Project& project, const std::string& format_id,
                                 const std::filesystem::path& path,
                                 const formats::MachineExportOptions& options,
                                 const ExportOptimizations& optimizations,
                                 stitch_generation::TrimReport* report,
                                 ColorCompanionExport* companion) {
    const auto* info = formats::find_format(format_id);
    if (info == nullptr || !info->can_write || info->encode == nullptr) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "Format d'export non pris en charge en écriture : " + format_id);
    }
    auto finished = export_sequence(project, optimizations);
    if (!finished) {
        return std::unexpected(finished.error());
    }
    if (report != nullptr) {
        *report = finished->report;
    }
    auto sequence = std::move(finished->sequence);
    formats::MachineExportOptions effective = options;
    std::vector<formats::ThreadColor> companionColors;
    if (companion != nullptr && companion->write && !info->carries_colors) {
        for (const auto& block : stitch_analysis::color_blocks(project, sequence)) {
            companionColors.push_back(block.rgb);
        }
    }
    if (effective.block_colors.empty() && info->carries_colors) {
        for (const auto& block : stitch_analysis::color_blocks(project, sequence)) {
            effective.block_colors.push_back(block.rgb);
        }
    }
    // Après le calcul des blocs de couleur (indices de la séquence d'origine).
    sequence = with_start_point(std::move(sequence), options.start);
    auto bytes =
        info->encode_ex != nullptr ? info->encode_ex(sequence, effective) : info->encode(sequence);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    // Écriture atomique et durable (HP-QA-021) : un export existant n'est jamais détruit.
    if (auto written = write_file_atomic(path, std::span<const std::uint8_t>(*bytes)); !written) {
        return written;
    }
    if (companion != nullptr) {
        companion->written.clear();
        companion->error.clear();
        if (!companionColors.empty()) {
            const auto wroteCompanion =
                formats::write_color_companion_file(path, companionColors, companion->kind);
            if (wroteCompanion) {
                companion->written = formats::companion_path(path, companion->kind);
            } else {
                companion->error = wroteCompanion.error().message;
            }
        }
    }
    return {};
}

Result<document::ImportedDesign> import_machine_bytes(std::span<const std::uint8_t> bytes,
                                                      const std::string& format_id) {
    const auto* info = formats::find_format(format_id);
    if (info == nullptr || !info->can_read || info->decode == nullptr) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "Format d'import non pris en charge en lecture : " + format_id);
    }
    formats::DecodedDesign design;
    if (info->decode_ex != nullptr) {
        auto decoded = info->decode_ex(bytes);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        design = std::move(*decoded);
    } else {
        auto sequence = info->decode(bytes);
        if (!sequence) {
            return std::unexpected(sequence.error());
        }
        design.sequence = std::move(*sequence);
    }

    document::ImportedDesign imported;
    imported.source_format = info->id;
    imported.color_blocks = stitch_analysis::color_blocks(document::Project{}, design.sequence);
    // Couleurs lues dans le fichier (PES, JEF) : le bloc dont la première commande suit k
    // changements de couleur/arrêts reçoit la couleur du k-ième segment.
    if (!design.block_colors.empty()) {
        for (auto& block : imported.color_blocks) {
            std::size_t segment = 0;
            for (std::size_t i = 0; i < block.start && i < design.sequence.commands.size(); ++i) {
                const auto type = design.sequence.commands[i].type;
                segment +=
                    (type == stitch::CommandType::ColorChange || type == stitch::CommandType::Stop)
                        ? 1
                        : 0;
            }
            block.rgb = design.block_colors[std::min(segment, design.block_colors.size() - 1)];
        }
    }
    imported.sequence = std::move(design.sequence);
    return imported;
}

Result<document::ImportedDesign> import_machine_file(const std::filesystem::path& path,
                                                     std::string format_id) {
    if (format_id.empty()) {
        format_id = lower_extension(path);
    }
    const auto* info = formats::find_format(format_id);
    if (info == nullptr || !info->can_read || info->decode == nullptr) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "Format d'import non pris en charge en lecture : " + format_id);
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail(ErrorCategory::UserInput,
                    "Fichier introuvable ou illisible : " + detail::path_utf8(path));
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                          std::istreambuf_iterator<char>());
    auto imported = import_machine_bytes(bytes, format_id);
    // Fichier compagnon de couleurs (HP-FMT-009) : DST/EXP ne portent pas de couleurs de fil.
    // Un compagnon absent ou illisible n'empêche jamais l'import (couleurs par défaut).
    if (imported && !info->carries_colors) {
        if (const auto companion = formats::read_color_companion_for(path);
            companion && companion->has_value()) {
            const auto& colors = **companion;
            for (std::size_t i = 0; i < imported->color_blocks.size() && i < colors.size(); ++i) {
                imported->color_blocks[i].rgb = colors[i];
            }
        }
    }
    return imported;
}

} // namespace openstitch::project_io
