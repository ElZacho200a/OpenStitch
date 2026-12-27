// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/footprint.hpp"

#include <algorithm>
#include <cmath>

namespace openstitch::stitch_generation {

namespace {

using stitch::CommandType;
using stitch::StitchCommand;

constexpr std::int32_t kCell = 250; // µm : grille d'emprise (grossière, volontairement)

std::int32_t floor_div(std::int64_t a, std::int32_t b) {
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) {
        --q;
    }
    return static_cast<std::int32_t>(q);
}

} // namespace

Footprint build_footprint(const std::vector<StitchCommand>& cmds, std::size_t begin,
                          std::size_t end, double radius) {
    Footprint c;
    std::int32_t minx = INT32_MAX, miny = INT32_MAX, maxx = INT32_MIN, maxy = INT32_MIN;
    bool any = false;
    for (std::size_t i = begin; i < end; ++i) {
        if (cmds[i].type != CommandType::Stitch) {
            continue;
        }
        any = true;
        minx = std::min(minx, cmds[i].pos.x.value);
        maxx = std::max(maxx, cmds[i].pos.x.value);
        miny = std::min(miny, cmds[i].pos.y.value);
        maxy = std::max(maxy, cmds[i].pos.y.value);
    }
    if (!any) {
        return c;
    }
    const auto pad = static_cast<std::int32_t>(std::ceil(radius));
    c.cx0 = floor_div(static_cast<std::int64_t>(minx) - pad, kCell);
    c.cy0 = floor_div(static_cast<std::int64_t>(miny) - pad, kCell);
    c.cw = floor_div(static_cast<std::int64_t>(maxx) + pad, kCell) - c.cx0 + 1;
    c.ch = floor_div(static_cast<std::int64_t>(maxy) + pad, kCell) - c.cy0 + 1;
    c.bits.assign(static_cast<std::size_t>(c.cw) * static_cast<std::size_t>(c.ch), 0);
    const std::int32_t r = static_cast<std::int32_t>(std::ceil(radius / kCell));
    const auto mark = [&](double x, double y) {
        const std::int32_t ix = floor_div(static_cast<std::int64_t>(std::floor(x)), kCell) - c.cx0;
        const std::int32_t iy = floor_div(static_cast<std::int64_t>(std::floor(y)), kCell) - c.cy0;
        for (std::int32_t dy = -r; dy <= r; ++dy) {
            for (std::int32_t dx = -r; dx <= r; ++dx) {
                const std::int32_t x2 = ix + dx;
                const std::int32_t y2 = iy + dy;
                if (x2 >= 0 && y2 >= 0 && x2 < c.cw && y2 < c.ch) {
                    c.bits[static_cast<std::size_t>(y2) * c.cw + x2] = 1;
                }
            }
        }
    };
    for (std::size_t i = begin; i < end; ++i) {
        if (cmds[i].type != CommandType::Stitch) {
            continue;
        }
        const double bx = cmds[i].pos.x.value;
        const double by = cmds[i].pos.y.value;
        if (i > begin && cmds[i - 1].type == CommandType::Stitch) {
            const double ax = cmds[i - 1].pos.x.value;
            const double ay = cmds[i - 1].pos.y.value;
            const double len = std::hypot(bx - ax, by - ay);
            const int steps = std::max(1, static_cast<int>(std::ceil(len / (kCell / 2.0))));
            for (int s = 0; s <= steps; ++s) {
                const double t = static_cast<double>(s) / steps;
                mark(ax + (bx - ax) * t, ay + (by - ay) * t);
            }
        } else {
            mark(bx, by);
        }
    }
    return c;
}

bool footprints_touch(const Footprint& a, const Footprint& b) {
    if (a.bits.empty() || b.bits.empty()) {
        return false;
    }
    const std::int32_t x0 = std::max(a.cx0, b.cx0);
    const std::int32_t y0 = std::max(a.cy0, b.cy0);
    const std::int32_t x1 = std::min(a.cx0 + a.cw, b.cx0 + b.cw);
    const std::int32_t y1 = std::min(a.cy0 + a.ch, b.cy0 + b.ch);
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            if (a.bits[static_cast<std::size_t>(y - a.cy0) * a.cw + (x - a.cx0)] != 0 &&
                b.bits[static_cast<std::size_t>(y - b.cy0) * b.cw + (x - b.cx0)] != 0) {
                return true;
            }
        }
    }
    return false;
}

} // namespace openstitch::stitch_generation
