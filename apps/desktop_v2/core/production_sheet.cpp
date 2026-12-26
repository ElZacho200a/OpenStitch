// SPDX-License-Identifier: Apache-2.0
#include "production_sheet.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch/timing.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/thread_palette/catalog.hpp"

namespace openstitch::desktop_v2 {

namespace {

double mm(Micrometers v) {
    return to_millimeters(v).value;
}

std::string threadLabel(const std::optional<thread_palette::ThreadKey>& key) {
    if (!key) {
        return {};
    }
    const auto thread = thread_palette::find_by_code(key->chart_id, key->code);
    if (!thread) {
        return key->chart_id + " " + key->code; // nuancier personnel : la référence telle quelle
    }
    std::string label;
    for (const auto& part : {thread->brand, thread->range, thread->key.code}) {
        if (!part.empty()) {
            label += (label.empty() ? "" : " ") + part;
        }
    }
    return thread->name.empty() ? label : label + " - " + thread->name;
}

} // namespace

Result<ProductionSheet> buildProductionSheet(const document::Project& project,
                                             const TaskContext& task) {
    ProductionSheet sheet;
    sheet.hoopWidthMm = mm(project.canvas.width);
    sheet.hoopHeightMm = mm(project.canvas.height);
    sheet.objects = project.embroidery_objects.size();
    const bool anyVisible = std::any_of(
        project.embroidery_objects.begin(), project.embroidery_objects.end(),
        [&](const document::EmbroideryObject& o) { return o.visible && project.calqueVisible(o); });
    if (!anyVisible && !project.imported_design) {
        return sheet; // document vide : fiche sans plan de fils
    }
    auto sequence = stitch_generation::effective_sequence(project, task);
    if (!sequence) {
        return std::unexpected(sequence.error());
    }
    const auto stats = stitch::compute_stats(*sequence);
    sheet.stitches = stats.stitches;
    sheet.jumps = stats.jumps;
    sheet.trims = stats.trims;
    sheet.colorChanges = stats.color_changes;
    sheet.threadMetres = stats.thread_length_um / 1.0e6;
    stitch::MachineTiming profile;
    profile.stitches_per_minute = 800.0;
    sheet.minutesAt800spm = stitch::estimate_timing(*sequence, profile).totals.seconds() / 60.0;
    if (stats.stitches > 0) {
        sheet.designWidthMm = mm(Micrometers{stats.bounds.max.x.value - stats.bounds.min.x.value});
        sheet.designHeightMm = mm(Micrometers{stats.bounds.max.y.value - stats.bounds.min.y.value});
    }
    const double usableW = sheet.hoopWidthMm - 2 * mm(project.canvas.margin);
    const double usableH = sheet.hoopHeightMm - 2 * mm(project.canvas.margin);
    sheet.fitsHoop =
        sheet.designWidthMm <= usableW + 1e-6 && sheet.designHeightMm <= usableH + 1e-6;

    // Plan de fils : un bloc par intervalle entre deux changements de couleur.
    ThreadBlock current;
    std::set<std::string> names;
    std::size_t nameCount = 0;
    bool open = false;
    bool havePrev = false;
    Vec2um prev{};
    std::size_t colour = 0; // rang de couleur d'un fichier machine (points sans objet)
    const auto flush = [&] {
        if (open && current.stitches > 0) {
            if (nameCount > 3) {
                current.objects += ", …";
            }
            sheet.blocks.push_back(current);
        }
        current = ThreadBlock{};
        names.clear();
        nameCount = 0;
        open = false;
    };
    for (const auto& c : sequence->commands) {
        if (c.type == stitch::CommandType::ColorChange || c.type == stitch::CommandType::End) {
            flush();
            ++colour;
            havePrev = false;
            continue;
        }
        if (c.type != stitch::CommandType::Stitch) {
            havePrev = false; // un saut ou une coupe ne compte pas dans la longueur cousue
            continue;
        }
        const auto* obj = project.findEmbroidery(c.source);
        if (!open) {
            open = true;
            if (obj != nullptr) {
                current.rgb = obj->rgb;
                current.thread = threadLabel(obj->thread);
            } else if (project.imported_design &&
                       colour < project.imported_design->color_blocks.size()) {
                const auto& known = project.imported_design->color_blocks[colour];
                current.rgb = known.rgb;
                current.thread = threadLabel(known.thread_key);
            }
        }
        if (obj != nullptr && names.insert(obj->name).second) {
            ++nameCount;
            if (nameCount <= 3) {
                current.objects += (current.objects.empty() ? "" : ", ") + obj->name;
            }
        }
        ++current.stitches;
        if (havePrev) {
            const double dx = mm(Micrometers{c.pos.x.value - prev.x.value});
            const double dy = mm(Micrometers{c.pos.y.value - prev.y.value});
            current.lengthMm += std::sqrt(dx * dx + dy * dy);
        }
        prev = c.pos;
        havePrev = true;
    }
    flush();
    return sheet;
}

} // namespace openstitch::desktop_v2
