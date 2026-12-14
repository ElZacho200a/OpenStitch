// SPDX-License-Identifier: Apache-2.0
#include "satin_dir_bars.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#include <variant>

#include "document_session.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"

namespace openstitch::desktop_v2 {
namespace {

namespace po = project_ops;

constexpr double kMaxCoordMm = 1000.0;

Vec2um toUm(PointMm p) {
    return {to_micrometers(Millimeters{p.x}), to_micrometers(Millimeters{p.y})};
}

PointMm toMm(Vec2um p) {
    return {to_millimeters(p.x).value, to_millimeters(p.y).value};
}

bool finitePoint(PointMm p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kMaxCoordMm &&
           std::fabs(p.y) <= kMaxCoordMm;
}

ServiceResult refuse(std::string message) {
    return {false, std::move(message)};
}

// Paramètres et forme source de l'objet, ou le refus à montrer.
struct Target {
    document::AutoSatinParams params;
    std::vector<geometry::PathSet> region;
};

std::optional<Target> target(const document::Project& project, std::uint64_t objectId,
                             std::string& why) {
    auto params = po::satin_dir_guide_params(project, ObjectId{objectId});
    if (!params) {
        why = params.error().message;
        return std::nullopt;
    }
    auto region = po::satin_dir_guide_region(project, ObjectId{objectId});
    if (!region) {
        why = region.error().message;
        return std::nullopt;
    }
    return Target{std::move(*params), std::move(*region)};
}

Vec2um snapped(const std::vector<geometry::PathSet>& region, PointMm p, double snapMm) {
    const Vec2um raw = toUm(p);
    const auto snap =
        po::snap_to_satin_dir_edge(region, raw, to_micrometers(Millimeters{std::max(snapMm, 0.0)}));
    return snap.value_or(raw);
}

ServiceResult commit(DocumentSession& session, std::uint64_t objectId,
                     Result<document::AutoSatinParams> next, std::string label,
                     bool selectDirectional = true) {
    if (!next) {
        return refuse(next.error().message);
    }
    if (selectDirectional) {
        // Les barreaux ne servent qu'à la méthode directionnelle : l'éditer la choisit, donc
        // le tracé change tout de suite (un barreau proposé automatiquement devient manuel).
        next->strategy = document::AutoSatinStrategy::Directional;
    }
    session.execute(
        po::make_satin_dir_guides_command(ObjectId{objectId}, std::move(*next), std::move(label)));
    return {true, {}};
}

} // namespace

bool canDirectionalBar(const document::Project& project, std::uint64_t objectId) {
    const auto* obj = project.findEmbroidery(ObjectId{objectId});
    return obj != nullptr && obj->is_auto_satin();
}

std::vector<DirBar> directionalBars(const document::Project& project, std::uint64_t objectId) {
    std::vector<DirBar> out;
    const auto* obj = project.findEmbroidery(ObjectId{objectId});
    const auto* params = obj ? std::get_if<document::AutoSatinParams>(&obj->params) : nullptr;
    if (params == nullptr) {
        return out;
    }
    for (const auto& g : params->guides) {
        if (!g.bar_end) {
            continue;
        }
        out.push_back(DirBar{g.id.value_or(0U), toMm(g.anchor), toMm(*g.bar_end),
                             g.origin == document::GuideOrigin::Automatic, g.terminal});
    }
    return out;
}

std::vector<DirBarIssue> directionalBarIssues(const document::Project& project,
                                              std::uint64_t objectId) {
    std::vector<DirBarIssue> out;
    std::string why;
    const auto t = target(project, objectId, why);
    if (!t) {
        return out;
    }
    for (const auto& issue : po::validate_satin_dir_guides(t->params, t->region)) {
        out.push_back(DirBarIssue{issue.id.value_or(0U), std::string(po::to_string(issue.code)),
                                  issue.message, toMm(issue.where)});
    }
    return out;
}

std::uint32_t directionalBarAt(const document::Project& project, std::uint64_t objectId, PointMm p,
                               double toleranceMm) {
    std::uint32_t best = 0;
    double bestD = toleranceMm * toleranceMm;
    for (const auto& bar : directionalBars(project, objectId)) {
        const double vx = bar.b.x - bar.a.x;
        const double vy = bar.b.y - bar.a.y;
        const double len2 = vx * vx + vy * vy;
        double t = len2 > 0.0 ? ((p.x - bar.a.x) * vx + (p.y - bar.a.y) * vy) / len2 : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double dx = bar.a.x + t * vx - p.x;
        const double dy = bar.a.y + t * vy - p.y;
        const double d = dx * dx + dy * dy;
        if (bar.id != 0 && d <= bestD) {
            bestD = d;
            best = bar.id;
        }
    }
    return best;
}

ServiceResult addDirectionalBar(DocumentSession& session, std::uint64_t objectId, PointMm a,
                                PointMm b, double snapMm) {
    if (!finitePoint(a) || !finitePoint(b)) {
        return refuse("Position du barreau hors limites.");
    }
    // Un remplissage (tatami, directionnel) devient d'abord un satin automatique : sans cela
    // l'outil restait muet sur tout objet qui n'en était pas déjà un.
    if (!canDirectionalBar(session.project(), objectId)) {
        const auto* emb = session.project().findEmbroidery(ObjectId{objectId});
        if (emb == nullptr || !(emb->is_tatami() || emb->is_directional())) {
            return refuse("Sélectionnez un satin automatique ou un remplissage à convertir.");
        }
        const auto converted = session.applyBatch(
            R"({"schema":"openstitch.batch/1","operations":[{"op":"auto_satin","object":)" +
                std::to_string(objectId) + R"(,"strategy":"skeleton"}]})",
            "Convertir en satin automatique");
        if (!converted.committed) {
            return refuse(converted.report.outcomes.empty() ||
                                  converted.report.outcomes.back().message.empty()
                              ? std::string("Cette forme ne peut pas devenir un satin automatique.")
                              : converted.report.outcomes.back().message);
        }
    }
    std::string why;
    const auto t = target(session.project(), objectId, why);
    if (!t) {
        return refuse(why);
    }
    auto next = po::add_satin_dir_guide(t->params, snapped(t->region, a, snapMm),
                                        snapped(t->region, b, snapMm));
    if (next) {
        // Le barreau ne sert qu'à la méthode directionnelle : on la choisit avec lui.
        next->strategy = document::AutoSatinStrategy::Directional;
    }
    return commit(session, objectId, std::move(next), "Ajouter un barreau directionnel");
}

ServiceResult moveDirectionalBarEnd(DocumentSession& session, std::uint64_t objectId,
                                    std::uint32_t barId, bool sideB, PointMm to, double snapMm) {
    if (!finitePoint(to)) {
        return refuse("Position du barreau hors limites.");
    }
    std::string why;
    const auto t = target(session.project(), objectId, why);
    if (!t) {
        return refuse(why);
    }
    for (const auto& g : t->params.guides) {
        if (!g.bar_end || g.id != barId) {
            continue;
        }
        const Vec2um moved = snapped(t->region, to, snapMm);
        const Vec2um a = sideB ? g.anchor : moved;
        const Vec2um b = sideB ? moved : *g.bar_end;
        if (a == g.anchor && b == *g.bar_end) {
            return {true, {}}; // aucun déplacement : pas d'étape fantôme
        }
        return commit(session, objectId, po::move_satin_dir_guide(t->params, barId, a, b),
                      "Déplacer un barreau directionnel");
    }
    return refuse("Barreau directionnel introuvable.");
}

ServiceResult reverseDirectionalBar(DocumentSession& session, std::uint64_t objectId,
                                    std::uint32_t barId) {
    std::string why;
    const auto t = target(session.project(), objectId, why);
    if (!t) {
        return refuse(why);
    }
    return commit(session, objectId, po::reverse_satin_dir_guide(t->params, barId),
                  "Inverser un barreau directionnel");
}

ServiceResult toggleDirectionalBarTerminal(DocumentSession& session, std::uint64_t objectId,
                                           std::uint32_t barId) {
    std::string why;
    const auto t = target(session.project(), objectId, why);
    if (!t) {
        return refuse(why);
    }
    bool terminal = false;
    for (const auto& g : t->params.guides) {
        if (g.bar_end && g.id == barId) {
            terminal = g.terminal;
        }
    }
    return commit(session, objectId, po::set_satin_dir_guide_terminal(t->params, barId, !terminal),
                  terminal ? "Barreau directionnel non terminal" : "Barreau directionnel terminal");
}

ServiceResult removeDirectionalBar(DocumentSession& session, std::uint64_t objectId,
                                   std::uint32_t barId) {
    std::string why;
    const auto t = target(session.project(), objectId, why);
    if (!t) {
        return refuse(why);
    }
    return commit(session, objectId, po::remove_satin_dir_guide(t->params, barId),
                  "Retirer un barreau directionnel", false);
}

ServiceResult proposeDirectionalBars(DocumentSession& session, std::uint64_t objectId) {
    const auto proposed = po::propose_satin_dir_bars(session.project(), ObjectId{objectId});
    // La méthode et les points restent ceux de l'objet : la proposition ne fait qu'afficher.
    return commit(session, objectId, proposed, "Proposer les barreaux", false);
}

} // namespace openstitch::desktop_v2
