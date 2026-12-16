// SPDX-License-Identifier: Apache-2.0
#include "joint_route.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <utility>

#include "hidden_travel.hpp"
#include "openstitch/core/parallel.hpp"
#include "openstitch/stitch_generation/length_bounds.hpp"

namespace openstitch::stitch_generation {
namespace {
using Command = stitch::StitchCommand;
using Commands = std::vector<Command>;
using Type = stitch::CommandType;
using Pass = stitch::StitchPass;

// Deterministic upper bounds on additional work, independent of CPU speed.
constexpr std::size_t kMaxTrials = 32000;
constexpr std::size_t kMaxFillPoints = 12000;
using Cost = std::pair<std::size_t, double>;

struct Option {
    Vec2um entry, exit;
    Commands replacement{};
    bool regenerated{};
    Cost cost{};
    std::size_t parent{};
};
struct Span {
    std::size_t begin, end;
    std::vector<Option> options;
};

void add_option(Span& span, Commands body, bool regenerated = false) {
    const auto a = body.front().pos;
    const auto b = body.back().pos;
    if (std::none_of(span.options.begin(), span.options.end(),
                     [&](const Option& o) { return o.entry == a && o.exit == b; })) {
        span.options.push_back({a, b, std::move(body), regenerated});
    }
}

// Regenerate actual rows from opposite corners, never synthesize stitches by
// reflecting geometry. For a linked underlay, regenerate the whole continuous
// run including the underlay. The ordinary generator must match it exactly.
void add_fills(Span& span, const Commands& v, const document::Project& project,
               const document::EmbroideryObject& obj, const document::TatamiParams& params,
               const document::SequenceFinishing& f) {
    if (span.end - span.begin > kMaxFillPoints ||
        params.pull_mode == document::PullMode::Predicted || obj.knockout ||
        f.hidden_travel.underlap.value > 0)
        return;
    const auto* source = project.findObject(obj.source_vector);
    if (!source || source->paths.size() != 1)
        return;
    // Length filtering indexes every object in the project. Limit the trial
    // to the one source being regenerated, independently of document size.
    document::Project local;
    local.vector_objects.push_back(*source);
    local.embroidery_objects.push_back(obj);
    const auto top = [&](const document::TatamiParams& settings) {
        const auto generated = tatami_trial(*source, obj, settings);
        auto bounded = enforce_length_bounds(generated.commands, local, f);
        auto& cmds = bounded.commands;
        if (params.hidden_underpath) {
            if (cmds.size() < 3 || cmds.front().type != Type::Jump ||
                cmds.front().pos != cmds[1].pos ||
                !std::all_of(cmds.begin() + 1, cmds.end(),
                             [](const Command& c) { return c.type == Type::Stitch; }))
                return Commands{};
            return Commands(cmds.begin() + 1, cmds.end());
        }
        const auto first = std::find_if(cmds.begin(), cmds.end(), [](const Command& c) {
            return c.type == Type::Stitch && c.pass == Pass::TopStitch;
        });
        if (first == cmds.end() || first == cmds.begin() || (first - 1)->type != Type::Jump ||
            !std::all_of(first, cmds.end(), [](const Command& c) {
                return c.type == Type::Stitch && c.pass == Pass::TopStitch;
            }))
            return Commands{};
        return Commands(first, cmds.end());
    };
    const auto original = top(params);
    if (!std::equal(original.begin(), original.end(), v.begin() + span.begin, v.begin() + span.end))
        return;
    Vec2um lo = original.front().pos, hi = lo;
    for (const auto& c : original) {
        lo.x.value = std::min(lo.x.value, c.pos.x.value);
        lo.y.value = std::min(lo.y.value, c.pos.y.value);
        hi.x.value = std::max(hi.x.value, c.pos.x.value);
        hi.y.value = std::max(hi.y.value, c.pos.y.value);
    }
    for (const auto anchor : {lo, Vec2um{hi.x, lo.y}, Vec2um{lo.x, hi.y}, hi}) {
        if (anchor == original.front().pos)
            continue;
        auto settings = params;
        settings.entry_point = anchor;
        auto candidate = top(settings);
        if (candidate.size() < 2)
            continue;
        add_option(span, std::move(candidate), true);
    }
}

void alternatives(Span& span, const Commands& v, const document::Project& project,
                  const document::SequenceFinishing& f, const std::set<std::uint64_t>& fixed) {
    const auto i = span.begin, j = span.end;
    const auto id = v[i].source;
    if (!i || j - i < 3 || fixed.contains(id.value) || v[i - 1].type != Type::Jump ||
        v[i - 1].source != id || v[i - 1].pos != v[i].pos || v[i - 1].pass == Pass::Manual ||
        !std::all_of(v.begin() + i, v.begin() + j, [&](const Command& c) {
            return c.source == id && c.pass != Pass::Manual && c.pass != Pass::Lock;
        }))
        return;
    const auto* obj = project.findEmbroidery(id);
    if (!obj || obj->locked || project.shapeLockedByCalque(obj->source_vector) ||
        obj->join == document::JoinMode::Off || !obj->overrides.empty() ||
        !obj->boundary_blends.empty() || obj->connector != document::ConnectorMode::Inherit)
        return;
    const auto* tatami = std::get_if<document::TatamiParams>(&obj->params);
    const auto* run = std::get_if<document::RunningStitchParams>(&obj->params);
    if (tatami) {
        if (tatami->entry_point || tatami->edge_outline || tatami->couching_spacing.value > 0 ||
            tatami->pull_mode == document::PullMode::Predicted)
            return;
    } else if (!run || run->style != document::RunningStyle::Run)
        return;
    const bool topOnly = std::all_of(v.begin() + i, v.begin() + j,
                                     [](const Command& c) { return c.pass == Pass::TopStitch; });
    if (topOnly && v[i].pos != v[j - 1].pos) {
        Commands body(v.begin() + i, v.begin() + j);
        std::reverse(body.begin(), body.end());
        add_option(span, std::move(body));
    } else if (topOnly && run && run->repeats != 2) {
        for (std::size_t k = 1; k < 5; ++k) {
            Commands body(v.begin() + i, v.begin() + j);
            // Preserve a complete bean repeat at the seam.
            const auto repeat =
                static_cast<std::size_t>(std::max(1, run->repeats)) | std::size_t{1};
            if ((body.size() - 1) % repeat != 0)
                break;
            const auto offset = ((body.size() - 1) / repeat * k / 5) * repeat;
            std::rotate(body.begin(), body.begin() + offset, body.end() - 1);
            body.back().pos = body.front().pos;
            add_option(span, std::move(body));
        }
    }
    if (tatami &&
        (!tatami->hidden_underpath || i < 2 || v[i - 2].source != id ||
         v[i - 2].type != Type::Stitch) &&
        (j == v.size() || v[j].source != id || v[j].type != Type::Jump))
        add_fills(span, v, project, *obj, *tatami, f);
}

} // namespace

JointPlan plan_joint_routes(const Commands& v, const document::Project& project,
                            const document::SequenceFinishing& f) {
    std::set<std::uint64_t> fixed;
    std::optional<ObjectId> last;
    bool protectArrival = false;
    for (const auto& c : v) {
        if (c.type == Type::Trim || c.pass == Pass::Manual) {
            protectArrival = true;
            fixed.insert(c.source.value);
            if (last)
                fixed.insert(last->value);
        }
        if (c.type != Type::Stitch)
            continue;
        if (protectArrival) {
            fixed.insert(c.source.value);
            protectArrival = false;
        }
        if (last && *last != c.source) {
            const auto* prev = project.findEmbroidery(*last);
            if (prev && prev->connector != document::ConnectorMode::Inherit)
                fixed.insert(c.source.value);
        }
        last = c.source;
    }
    std::vector<Span> spans;
    std::size_t trials = 0;
    for (std::size_t i = 0; i < v.size();) {
        if (v[i].type != Type::Stitch) {
            ++i;
            continue;
        }
        std::size_t j = i + 1;
        while (j < v.size() && v[j].type == Type::Stitch)
            ++j;
        Span span{i, j, {{v[i].pos, v[j - 1].pos}}};
        alternatives(span, v, project, f, fixed);
        if (!spans.empty())
            trials += spans.back().options.size() * span.options.size();
        if (trials > kMaxTrials)
            return {};
        spans.push_back(std::move(span));
        i = j;
    }
    if (spans.size() < 2 || trials == spans.size() - 1)
        return {};
    // Price independent transitions on a shared, immutable coverage grid.
    struct Link {
        std::size_t gap;
        Vec2um from, to;
        bool probe;
        Cost cost;
    };
    std::vector<Link> links;
    links.reserve(trials);
    for (std::size_t k = 1; k < spans.size(); ++k) {
        const auto& prev = spans[k - 1];
        const auto& current = spans[k];
        const bool direct = current.begin == prev.end + 1 && v[prev.end].type == Type::Jump &&
                            v[prev.end].pass != Pass::Manual;
        const bool inter = v[prev.end - 1].source != v[current.begin].source;
        const bool scope = inter ? f.hidden_travel.between_objects : f.hidden_travel.within_object;
        for (const auto& next : current.options) {
            for (const auto& a : prev.options) {
                const double distance = length_um(next.entry - a.exit);
                const bool cut =
                    direct && distance > 0 && (inter || distance > f.trim_threshold.value);
                const bool variable = prev.options.size() > 1 || current.options.size() > 1;
                links.push_back({prev.end - 1,
                                 a.exit,
                                 next.entry,
                                 cut && scope && variable,
                                 {cut ? 1U : 0U, distance}});
            }
        }
    }
    HiddenTravelPlanner grid(v, f);
    const auto price = [&](std::size_t i) {
        auto& link = links[i];
        if (!link.probe)
            return;
        const auto plan = grid.plan(link.gap, link.from, link.to);
        if (plan.decision != TravelDecision::Keep)
            link.cost.first = 0;
        if (plan.decision == TravelDecision::Bridge) {
            Vec2um prev = link.from;
            double length = 0;
            for (const auto p : plan.via) {
                length += length_um(p - prev);
                prev = p;
            }
            link.cost.second = length + length_um(link.to - prev);
        }
    };
    if (links.size() > 32) {
        grid.prepare();
        parallel_for(links.size(), price);
    } else {
        for (std::size_t i = 0; i < links.size(); ++i)
            price(i);
    }
    // Shortest path on the layered graph for this order. The mask is only
    // an estimate here. Finish recomputes coverage from the chosen stitches.
    std::size_t index = 0;
    for (std::size_t k = 1; k < spans.size(); ++k) {
        const auto& prev = spans[k - 1].options;
        for (auto& next : spans[k].options) {
            next.cost = {std::numeric_limits<std::size_t>::max(), 0};
            for (std::size_t z = 0; z < prev.size(); ++z) {
                auto cost = prev[z].cost;
                const auto& edge = links[index++].cost;
                cost.first += edge.first;
                cost.second += edge.second;
                if (cost < next.cost) {
                    next.cost = cost;
                    next.parent = z;
                }
            }
        }
    }
    auto& tail = spans.back().options;
    const auto best = std::min_element(
        tail.begin(), tail.end(), [](const auto& a, const auto& b) { return a.cost < b.cost; });
    std::size_t choice = static_cast<std::size_t>(best - tail.begin());
    JointPlan result;
    for (std::size_t k = spans.size(); k-- > 0;) {
        auto& options = spans[k].options;
        const auto parent = options[choice].parent;
        if (choice) {
            ++result.changed;
            result.regenerated += options[choice].regenerated ? 1 : 0;
            options.front() = std::move(options[choice]);
        }
        choice = parent;
    }
    if (!result.changed)
        return {};
    auto& out = result.commands;
    out.reserve(v.size());
    std::size_t cursor = 0;
    for (const auto& s : spans) {
        const auto& o = s.options.front();
        if (o.replacement.empty())
            continue;
        out.insert(out.end(), v.begin() + cursor, v.begin() + s.begin);
        out.back().pos = o.entry;
        out.insert(out.end(), o.replacement.begin(), o.replacement.end());
        cursor = s.end;
    }
    out.insert(out.end(), v.begin() + cursor, v.end());
    return result;
}
} // namespace openstitch::stitch_generation
