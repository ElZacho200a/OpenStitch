// SPDX-License-Identifier: Apache-2.0
#include "axis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace openstitch::auto_satin::detail {

namespace {

std::vector<double> cumulative_length(const std::vector<P2>& pts) {
    std::vector<double> cum(pts.size(), 0.0);
    for (std::size_t i = 1; i < pts.size(); ++i) {
        cum[i] = cum[i - 1] + norm(pts[i] - pts[i - 1]);
    }
    return cum;
}

// Point d'abscisse `s` sur la polyligne (s borné à [0, total]).
P2 point_at(const std::vector<P2>& pts, const std::vector<double>& cum, double s) {
    if (s <= 0.0) {
        return pts.front();
    }
    if (s >= cum.back()) {
        return pts.back();
    }
    const auto it = std::upper_bound(cum.begin(), cum.end(), s);
    const std::size_t hi = static_cast<std::size_t>(it - cum.begin());
    const std::size_t lo = hi - 1;
    const double seg = cum[hi] - cum[lo];
    const double f = seg > 1e-12 ? (s - cum[lo]) / seg : 0.0;
    return pts[lo] + (pts[hi] - pts[lo]) * f;
}

} // namespace

Axis Axis::build(const std::vector<P2>& raw, const AxisParams& params) {
    Axis axis;
    axis.tangent_window_um_ = std::max(params.resample_step_um, params.tangent_window_um);
    if (raw.size() < 2) {
        return axis;
    }
    const auto rawCum = cumulative_length(raw);
    const double total = rawCum.back();
    if (total < 1e-6) {
        return axis;
    }

    // Rééchantillonnage uniforme.
    const double step = std::max(1.0, params.resample_step_um);
    const int n = std::max(2, static_cast<int>(std::ceil(total / step)) + 1);
    std::vector<P2> pts;
    pts.reserve(static_cast<std::size_t>(n));
    for (int k = 0; k < n; ++k) {
        pts.push_back(point_at(raw, rawCum, total * k / (n - 1)));
    }

    // Moyenne mobile symétrique tronquée : les extrémités ne bougent pas, aucun
    // biais n'est introduit près d'elles (la fenêtre rétrécit des deux côtés).
    const double actualStep = total / (n - 1);
    const int radius =
        std::max(0, static_cast<int>(std::lround(params.smooth_radius_um / actualStep)));
    for (int pass = 0; pass < params.smooth_passes && radius > 0; ++pass) {
        std::vector<P2> next(pts.size());
        const int last = static_cast<int>(pts.size()) - 1;
        for (int i = 0; i <= last; ++i) {
            const int r = std::min({radius, i, last - i});
            P2 acc{0.0, 0.0};
            for (int j = i - r; j <= i + r; ++j) {
                acc = acc + pts[static_cast<std::size_t>(j)];
            }
            next[static_cast<std::size_t>(i)] = acc * (1.0 / (2 * r + 1));
        }
        pts = std::move(next);
    }

    axis.points_ = std::move(pts);
    axis.cumulative_ = cumulative_length(axis.points_);
    return axis;
}

Axis Axis::build_closed(const std::vector<P2>& raw, const AxisParams& params) {
    Axis axis;
    axis.tangent_window_um_ = std::max(params.resample_step_um, params.tangent_window_um);
    if (raw.size() < 3) {
        return axis;
    }
    // Polyligne fermée : on ajoute le premier point pour le calcul des longueurs.
    std::vector<P2> loop = raw;
    loop.push_back(raw.front());
    const auto loopCum = cumulative_length(loop);
    const double total = loopCum.back();
    if (total < 1e-6) {
        return axis;
    }
    const double step = std::max(1.0, params.resample_step_um);
    const int n = std::max(3, static_cast<int>(std::ceil(total / step))); // points distincts
    std::vector<P2> pts;
    pts.reserve(static_cast<std::size_t>(n));
    for (int k = 0; k < n; ++k) {
        pts.push_back(point_at(loop, loopCum, total * k / n));
    }
    // Moyenne mobile circulaire (fenêtre complète : pas de bord).
    const double actualStep = total / n;
    const int radius =
        std::min(std::max(0, static_cast<int>(std::lround(params.smooth_radius_um / actualStep))),
                 (n - 1) / 2);
    for (int pass = 0; pass < params.smooth_passes && radius > 0; ++pass) {
        std::vector<P2> next(pts.size());
        for (int i = 0; i < n; ++i) {
            P2 acc{0.0, 0.0};
            for (int j = -radius; j <= radius; ++j) {
                acc = acc + pts[static_cast<std::size_t>(((i + j) % n + n) % n)];
            }
            next[static_cast<std::size_t>(i)] = acc * (1.0 / (2 * radius + 1));
        }
        pts = std::move(next);
    }
    pts.push_back(pts.front()); // clôture
    axis.points_ = std::move(pts);
    axis.cumulative_ = cumulative_length(axis.points_);
    axis.closed_ = true;
    return axis;
}

P2 Axis::position(double s) const {
    if (closed_) {
        const double total = cumulative_.back();
        s = std::fmod(s, total);
        if (s < 0.0) {
            s += total;
        }
    }
    return point_at(points_, cumulative_, s);
}

double Axis::alpha(double s) const {
    if (smoothed_alpha_.empty()) {
        return raw_alpha(s);
    }
    const double total = length();
    if (closed_) {
        s = std::fmod(s, total);
        if (s < 0.0) {
            s += total;
        }
    }
    const double x = std::clamp(s, 0.0, total) / smoothed_step_um_;
    const std::size_t i = std::min(static_cast<std::size_t>(x), smoothed_alpha_.size() - 2);
    const double f = x - static_cast<double>(i);
    const double a = smoothed_alpha_[i] + (smoothed_alpha_[i + 1] - smoothed_alpha_[i]) * f;
    return std::remainder(a, 2.0 * std::numbers::pi);
}

void Axis::smooth_direction(double half_window_um) {
    smoothed_alpha_.clear();
    const double total = length();
    constexpr double kStep = 100.0;
    const int n = std::max(1, static_cast<int>(std::ceil(total / kStep)));
    const double step = total / n;
    // Deux moyennes mobiles de demi-largeur moitié composent le noyau triangulaire.
    int radius = empty() ? 0 : static_cast<int>(std::lround(0.5 * half_window_um / step));
    radius = std::min(radius, closed_ ? (n - 1) / 2 : n);
    if (radius <= 0) {
        return;
    }
    std::vector<double> angle(static_cast<std::size_t>(n) + 1);
    angle[0] = raw_alpha(0.0);
    for (int i = 1; i <= n; ++i) {
        const auto k = static_cast<std::size_t>(i);
        angle[k] = angle[k - 1] +
                   std::remainder(raw_alpha(step * i) - angle[k - 1], 2.0 * std::numbers::pi);
    }
    const double turn = angle.back() - angle.front(); // axe fermé : un tour entier par période

    // Près d'un bout ouvert, le squelette crochète vers un coin du contour : sur la dernière
    // demi-largeur, la direction est remplacée par le prolongement de la droite ajustée juste
    // avant. Un arc y garde sa rotation.
    if (!closed_) {
        const int trim = std::min(radius, n / 4);
        const int span = std::min(2 * radius, n - 2 * trim);
        const auto extrapolate = [&](int end, int dir) {
            double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
            for (int j = trim; j <= trim + span; ++j) {
                const double y = angle[static_cast<std::size_t>(end + dir * j)];
                sx += j;
                sy += y;
                sxx += static_cast<double>(j) * j;
                sxy += j * y;
            }
            const double count = span + 1.0;
            const double den = count * sxx - sx * sx;
            const double slope = den > 0.0 ? (count * sxy - sx * sy) / den : 0.0;
            const double intercept = (sy - slope * sx) / count;
            for (int j = 0; j < trim; ++j) {
                angle[static_cast<std::size_t>(end + dir * j)] = intercept + slope * j;
            }
        };
        extrapolate(0, 1);
        extrapolate(n, -1);
    }

    for (int pass = 0; pass < 2; ++pass) {
        std::vector<double> next(angle.size());
        const auto at = [&](int i) {
            if (closed_) {
                const int w = ((i % n) + n) % n;
                return angle[static_cast<std::size_t>(w)] + turn * ((i - w) / n);
            }
            // Au-delà d'un bout : symétrie centrale, qui conserve une rotation régulière.
            if (i < 0) {
                return 2.0 * angle.front() - angle[static_cast<std::size_t>(std::min(-i, n))];
            }
            if (i > n) {
                return 2.0 * angle.back() - angle[static_cast<std::size_t>(std::max(2 * n - i, 0))];
            }
            return angle[static_cast<std::size_t>(i)];
        };
        for (int i = 0; i <= n; ++i) {
            double sum = 0.0;
            for (int j = i - radius; j <= i + radius; ++j) {
                sum += at(j);
            }
            next[static_cast<std::size_t>(i)] = sum / (2 * radius + 1);
        }
        angle = std::move(next);
    }
    smoothed_alpha_ = std::move(angle);
    smoothed_step_um_ = step;
}

double Axis::raw_alpha(double s) const {
    if (closed_) {
        const double half = tangent_window_um_ * 0.5;
        const P2 d = position(s + half) - position(s - half);
        return std::atan2(d.y, d.x);
    }
    const double total = length();
    const double sc = std::clamp(s, 0.0, total);
    // Fenêtre symétrique, réduite près des extrémités mais jamais nulle.
    const double half = tangent_window_um_ * 0.5;
    double lo = std::max(0.0, sc - half);
    double hi = std::min(total, sc + half);
    if (hi - lo < 1e-9) {
        lo = std::max(0.0, sc - half);
        hi = std::min(total, lo + tangent_window_um_);
    }
    const P2 d = position(hi) - position(lo);
    return std::atan2(d.y, d.x);
}

} // namespace openstitch::auto_satin::detail
