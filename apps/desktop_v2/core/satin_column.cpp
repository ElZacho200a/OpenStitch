// SPDX-License-Identifier: Apache-2.0
#include "satin_column.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/geometry/reshape.hpp"

namespace openstitch::desktop_v2 {

namespace {
constexpr double kMaxCoordMm = 1000.0;
constexpr std::size_t kMaxRungs = 500;
// Une extrémité de barreau à moins de 0,05 mm de son rail y est posée : elle suit le rail.
constexpr double kOnRailUm = 50.0;
constexpr double kAnywhereUm = 1e12;

ServiceResult refuse(std::string why) {
    return {false, std::move(why)};
}

bool inRange(PointMm p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kMaxCoordMm &&
           std::fabs(p.y) <= kMaxCoordMm;
}

Vec2um toUm(PointMm p) {
    return {to_micrometers(Millimeters{p.x}), to_micrometers(Millimeters{p.y})};
}

const document::SatinParams* satinOf(const document::Project& project, std::uint64_t id) {
    const auto* obj = project.findEmbroidery(ObjectId{id});
    return obj != nullptr ? std::get_if<document::SatinParams>(&obj->params) : nullptr;
}

const geometry::Path& railOf(const document::SatinParams& p, RailSide side) {
    return side == RailSide::A ? p.rail_a : p.rail_b;
}

commands::SatinRailSide engineSide(RailSide side) {
    return side == RailSide::A ? commands::SatinRailSide::RailA : commands::SatinRailSide::RailB;
}

SatinCreateResult failure(std::string why) {
    return {false, std::move(why), 0, false};
}

PointMm toMmPoint(Vec2um p) {
    return {to_millimeters(p.x).value, to_millimeters(p.y).value};
}

double distMm(PointMm a, PointMm b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Point du segment `segment` (droit ou cubique) au paramètre `t`.
Vec2um pointOnSegment(const geometry::Path& path, std::size_t segment, double t) {
    const auto& a = path.nodes[segment];
    const auto& b = path.nodes[(segment + 1) % path.nodes.size()];
    const double u = 1.0 - t;
    const auto axis = [&](auto get) {
        const double p0 = get(a.pos);
        const double p3 = get(b.pos);
        if (!a.tan_out && !b.tan_in) {
            return static_cast<std::int32_t>(std::lround(u * p0 + t * p3));
        }
        const double p1 = p0 + (a.tan_out ? get(*a.tan_out) : 0.0);
        const double p2 = p3 + (b.tan_in ? get(*b.tan_in) : 0.0);
        return static_cast<std::int32_t>(std::lround(u * u * u * p0 + 3.0 * u * u * t * p1 +
                                                     3.0 * u * t * t * p2 + t * t * t * p3));
    };
    return {Micrometers{axis([](Vec2um p) { return static_cast<double>(p.x.value); })},
            Micrometers{axis([](Vec2um p) { return static_cast<double>(p.y.value); })}};
}

// Abscisse curviligne (µm) du point de la polyligne le plus proche de `p`.
double lengthAt(const std::vector<Vec2um>& line, Vec2um p) {
    double best = 0.0;
    double bestD = -1.0;
    double walked = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double vx = static_cast<double>(line[i + 1].x.value) - line[i].x.value;
        const double vy = static_cast<double>(line[i + 1].y.value) - line[i].y.value;
        const double wx = static_cast<double>(p.x.value) - line[i].x.value;
        const double wy = static_cast<double>(p.y.value) - line[i].y.value;
        const double len2 = vx * vx + vy * vy;
        const double len = std::sqrt(len2);
        const double t = len2 > 0.0 ? std::clamp((wx * vx + wy * vy) / len2, 0.0, 1.0) : 0.0;
        const double d = std::hypot(wx - t * vx, wy - t * vy);
        if (bestD < 0.0 || d < bestD) {
            bestD = d;
            best = walked + t * len;
        }
        walked += len;
    }
    return best;
}

// Point du rail à mi-chemin (le long du rail) de deux points posés dessus.
PointMm halfwayOnRail(const geometry::Path& rail, Vec2um from, Vec2um to) {
    const auto flat = geometry::flatten(rail, Micrometers{50});
    const double s = (lengthAt(flat.points, from) + lengthAt(flat.points, to)) / 2.0;
    return toMmPoint(
        geometry::point_at_length(flat.points, geometry::cumulative_lengths(flat.points), s));
}

// Produit vectoriel (b-a)x(c-a) en entiers 64 bits : aucun flottant pour décider d'un croisement.
std::int64_t orient(Vec2um a, Vec2um b, Vec2um c) {
    return (static_cast<std::int64_t>(b.x.value) - a.x.value) *
               (static_cast<std::int64_t>(c.y.value) - a.y.value) -
           (static_cast<std::int64_t>(b.y.value) - a.y.value) *
               (static_cast<std::int64_t>(c.x.value) - a.x.value);
}

// Croisement STRICT de [p1 p2] et [q1 q2] (un contact aux extrémités n'est pas un croisement).
bool segmentsCross(Vec2um p1, Vec2um p2, Vec2um q1, Vec2um q2) {
    const auto d1 = orient(q1, q2, p1);
    const auto d2 = orient(q1, q2, p2);
    const auto d3 = orient(p1, p2, q1);
    const auto d4 = orient(p1, p2, q2);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}
} // namespace

SatinCreateResult createSatinColumn(DocumentSession& session,
                                    const std::vector<std::pair<PointMm, PointMm>>& rungs) {
    if (rungs.size() < 2) {
        return failure("Une colonne satin demande au moins deux paires de points.");
    }
    if (rungs.size() > kMaxRungs) {
        return failure("Trop de barreaux (500 au maximum).");
    }
    geometry::Path railA;
    geometry::Path railB;
    railA.closed = false;
    railB.closed = false;
    std::vector<document::SatinRung> rungList;
    for (const auto& [a, b] : rungs) {
        if (!inRange(a) || !inRange(b)) {
            return failure("Point hors limites (±1000 mm).");
        }
        const Vec2um ua = toUm(a);
        const Vec2um ub = toUm(b);
        if (ua == ub) {
            return failure("Les deux rails se touchent : écartez les points d'une paire.");
        }
        railA.nodes.push_back(geometry::PathNode{ua, geometry::NodeType::Corner, {}, {}});
        railB.nodes.push_back(geometry::PathNode{ub, geometry::NodeType::Corner, {}, {}});
        rungList.push_back(document::SatinRung{ua, ub, std::nullopt});
    }
    const auto flatA = geometry::flatten(railA, Micrometers{50});
    const auto flatB = geometry::flatten(railB, Micrometers{50});
    const bool cross = geometry::polylines_cross(flatA.points, flatB.points);

    // Contour source synthétique (rail A aller, rail B retour) : seulement le rattachement
    // `source_vector` exigé par l'objet ; les rails de SatinParams restent la géométrie réelle.
    geometry::Path outline;
    outline.closed = true;
    outline.nodes = railA.nodes;
    for (auto it = railB.nodes.rbegin(); it != railB.nodes.rend(); ++it) {
        outline.nodes.push_back(*it);
    }
    auto& ids = session.projectForIdAllocation().object_ids;
    document::VectorObject vec;
    vec.id = ids.next();
    vec.name = "Colonne satin (rails)";
    vec.rgb = {200, 90, 40};
    vec.visible = false;
    vec.paths.push_back(geometry::PathSet{std::move(outline), {}});

    document::EmbroideryObject emb;
    emb.id = ids.next();
    emb.name = "Colonne satin manuelle";
    emb.source_vector = vec.id;
    emb.rgb = {200, 90, 40};
    document::SatinParams params;
    params.rail_a = std::move(railA);
    params.rail_b = std::move(railB);
    params.rungs = std::move(rungList);
    params.split_stitch = document::SatinSplit::Staggered;
    emb.params = std::move(params);
    const auto newId = emb.id.value;

    std::vector<document::VectorObject> vectors;
    vectors.push_back(std::move(vec));
    std::vector<document::EmbroideryObject> embs;
    embs.push_back(std::move(emb));
    session.execute(std::make_unique<commands::AddObjectBatchCommand>(
        std::move(vectors), std::move(embs), "Colonne satin (création manuelle)"));
    return {true, {}, newId, cross};
}

int railNodeCount(const document::Project& project, std::uint64_t objectId, RailSide side) {
    const auto* satin = satinOf(project, objectId);
    return satin == nullptr ? -1 : static_cast<int>(railOf(*satin, side).nodes.size());
}

std::vector<PointMm> satinRailNodes(const document::Project& project, std::uint64_t objectId,
                                    RailSide side) {
    std::vector<PointMm> out;
    if (const auto* satin = satinOf(project, objectId); satin != nullptr) {
        for (const auto& node : railOf(*satin, side).nodes) {
            out.push_back(toMmPoint(node.pos));
        }
    }
    return out;
}

ServiceResult moveSatinRailNode(DocumentSession& session, std::uint64_t objectId, RailSide side,
                                std::size_t node, PointMm to) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    const auto& rail = railOf(*satin, side);
    if (node >= rail.nodes.size()) {
        return refuse("Nœud inconnu.");
    }
    if (!inRange(to)) {
        return refuse("Position hors limites (±1000 mm).");
    }
    const Vec2um from = rail.nodes[node].pos;
    if (from == toUm(to)) {
        return refuse("Le nœud est déjà à cette position."); // pas d'étape d'annulation fantôme
    }
    geometry::Path moved = rail;
    moved.nodes[node].pos = toUm(to);
    auto composite = std::make_unique<commands::CompositeCommand>("Déplacer un nœud de rail satin");
    composite->add(std::make_unique<commands::MoveSatinRailNodeCommand>(
        ObjectId{objectId}, engineSide(side), node, from, toUm(to)));
    composite->add(rungsFollowingRail(session.project(), objectId, side, moved));
    session.execute(std::move(composite));
    return {true, {}};
}

std::unique_ptr<commands::ICommand> rungsFollowingRail(const document::Project& project,
                                                       std::uint64_t objectId, RailSide side,
                                                       const geometry::Path& newRail) {
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr) {
        return nullptr;
    }
    const auto& oldRail = railOf(*satin, side);
    std::vector<commands::SatinGuideEdit> edits;
    for (std::size_t i = 0; i < satin->rungs.size(); ++i) {
        document::SatinRung rung = satin->rungs[i];
        Vec2um& end = side == RailSide::A ? rung.a : rung.b;
        const auto hit = geometry::nearest_segment(oldRail, end, kOnRailUm);
        if (!hit) {
            continue; // barreau volontairement détaché du rail : laissé tel quel
        }
        Vec2um next = end;
        if (newRail.nodes.size() == oldRail.nodes.size()) {
            next = pointOnSegment(newRail, hit->segment, hit->t);
            // Barreau posé sur un nœud : exactement sur le nœud, sans arrondi de projection.
            for (std::size_t n = 0; n < oldRail.nodes.size(); ++n) {
                if (oldRail.nodes[n].pos == end) {
                    next = newRail.nodes[n].pos;
                    break;
                }
            }
        } else if (const auto near = geometry::nearest_segment(newRail, end, kAnywhereUm)) {
            next = near->point;
        }
        const double shift = length_um(next - end);
        if (shift <= 1.0) {
            continue; // rail inchangé à cet endroit (arrondi de projection)
        }
        end = next;
        if (rung.a == rung.b) {
            continue; // les deux rails se touchent ici : ne pas créer de barreau nul
        }
        edits.push_back({ObjectId{objectId}, i, rung});
    }
    if (edits.empty()) {
        return nullptr;
    }
    return std::make_unique<commands::MoveSatinGuidesCommand>(std::move(edits));
}

ServiceResult removeSatinRailNode(DocumentSession& session, std::uint64_t objectId, RailSide side,
                                  std::size_t node) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    const auto& rail = railOf(*satin, side);
    if (node >= rail.nodes.size()) {
        return refuse("Nœud inconnu.");
    }
    if (rail.nodes.size() <= 2 || (!rail.closed && (node == 0 || node + 1 == rail.nodes.size()))) {
        return refuse("Un rail garde ses deux extrémités : déplacez ce nœud au lieu de le "
                      "retirer.");
    }
    geometry::Path shorter = rail;
    shorter.nodes.erase(shorter.nodes.begin() + static_cast<std::ptrdiff_t>(node));
    auto composite =
        std::make_unique<commands::CompositeCommand>("Supprimer un nœud de rail satin");
    composite->add(std::make_unique<commands::RemoveSatinRailNodeCommand>(ObjectId{objectId},
                                                                          engineSide(side), node));
    composite->add(rungsFollowingRail(session.project(), objectId, side, shorter));
    session.execute(std::move(composite));
    return {true, {}};
}

std::optional<PointMm> projectOnSatinRail(const document::Project& project, std::uint64_t objectId,
                                          RailSide side, PointMm p) {
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr || !inRange(p)) {
        return std::nullopt;
    }
    const auto hit = geometry::nearest_segment(railOf(*satin, side), toUm(p), kAnywhereUm);
    if (!hit) {
        return std::nullopt;
    }
    return toMmPoint(hit->point);
}

std::optional<RailHit> satinRailAt(const document::Project& project, std::uint64_t objectId,
                                   PointMm p, double toleranceMm) {
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr || !inRange(p)) {
        return std::nullopt;
    }
    std::optional<RailHit> best;
    double tolerance = toleranceMm * 1000.0;
    for (const auto side : {RailSide::A, RailSide::B}) {
        const auto hit = geometry::nearest_segment(railOf(*satin, side), toUm(p), tolerance);
        if (hit && (!best || hit->distance_um < tolerance)) {
            tolerance = hit->distance_um;
            best = RailHit{side, hit->segment, hit->t};
        }
    }
    return best;
}

ServiceResult insertSatinRailNode(DocumentSession& session, std::uint64_t objectId, RailSide side,
                                  std::size_t segment, double t) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    const auto& rail = railOf(*satin, side);
    if (rail.nodes.size() < 2) {
        return refuse("Segment inconnu.");
    }
    const std::size_t segments = rail.closed ? rail.nodes.size() : rail.nodes.size() - 1;
    if (segment >= segments) {
        return refuse("Segment inconnu.");
    }
    if (!(t > 0.0 && t < 1.0)) {
        return refuse("Le nœud doit tomber à l'intérieur du segment (0 < t < 1).");
    }
    session.execute(std::make_unique<commands::InsertSatinRailNodeCommand>(
        ObjectId{objectId}, engineSide(side), segment, t));
    return {true, {}};
}

} // namespace openstitch::desktop_v2

namespace openstitch::desktop_v2 {

int satinRungCount(const document::Project& project, std::uint64_t objectId) {
    const auto* satin = satinOf(project, objectId);
    return satin == nullptr ? -1 : static_cast<int>(satin->rungs.size());
}

std::vector<std::pair<PointMm, PointMm>> satinRungs(const document::Project& project,
                                                    std::uint64_t objectId) {
    std::vector<std::pair<PointMm, PointMm>> out;
    if (const auto* satin = satinOf(project, objectId); satin != nullptr) {
        for (const auto& rung : satin->rungs) {
            out.emplace_back(toMmPoint(rung.a), toMmPoint(rung.b));
        }
    }
    return out;
}

ServiceResult addSatinRung(DocumentSession& session, std::uint64_t objectId, std::size_t index,
                           PointMm a, PointMm b) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    if (index > satin->rungs.size()) {
        return refuse("Position de barreau inconnue.");
    }
    if (satin->rungs.size() >= kMaxRungs) {
        return refuse("Trop de barreaux (500 au maximum).");
    }
    if (!inRange(a) || !inRange(b)) {
        return refuse("Point hors limites (±1000 mm).");
    }
    if (toUm(a) == toUm(b)) {
        return refuse("Les deux extrémités du barreau sont confondues.");
    }
    session.execute(std::make_unique<commands::AddSatinGuideCommand>(
        ObjectId{objectId}, document::SatinRung{toUm(a), toUm(b), std::nullopt}, index));
    return {true, {}};
}

ServiceResult insertSatinRungBetween(DocumentSession& session, std::uint64_t objectId,
                                     std::size_t index) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    if (index + 1 >= satin->rungs.size()) {
        return refuse("Il faut deux barreaux consécutifs pour en insérer un entre eux.");
    }
    // À mi-chemin LE LONG de chaque rail : le milieu de la corde quittait le rail dans un virage,
    // et le générateur coud un barreau exactement là où il est posé.
    const auto& lo = satin->rungs[index];
    const auto& hi = satin->rungs[index + 1];
    return addSatinRung(session, objectId, index + 1, halfwayOnRail(satin->rail_a, lo.a, hi.a),
                        halfwayOnRail(satin->rail_b, lo.b, hi.b));
}

int satinRungAt(const document::Project& project, std::uint64_t objectId, PointMm p,
                double toleranceMm) {
    int best = -1;
    double bestD = toleranceMm;
    const auto rungs = satinRungs(project, objectId);
    for (std::size_t i = 0; i < rungs.size(); ++i) {
        const auto& [a, b] = rungs[i];
        const double vx = b.x - a.x;
        const double vy = b.y - a.y;
        const double len2 = vx * vx + vy * vy;
        const double t =
            len2 > 0.0 ? std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len2, 0.0, 1.0) : 0.0;
        const double d = distMm({a.x + t * vx, a.y + t * vy}, p);
        if (d <= bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::size_t placeDrawnRung(std::vector<std::pair<PointMm, PointMm>>& rungs, PointMm a, PointMm b) {
    const auto middle = [](const std::pair<PointMm, PointMm>& r) {
        return PointMm{(r.first.x + r.second.x) / 2.0, (r.first.y + r.second.y) / 2.0};
    };
    const PointMm m = middle({a, b});
    // Entre deux barreaux seulement si c'est presque sur leur chemin (détour de 10 % au plus) :
    // une colonne en U ou en boucle, tracée dans l'ordre, continue de s'allonger par le bout.
    std::size_t at = rungs.size();
    double least = 0.1;
    for (std::size_t i = 0; i + 1 < rungs.size(); ++i) {
        const PointMm p = middle(rungs[i]);
        const PointMm q = middle(rungs[i + 1]);
        const double direct = distMm(p, q);
        const double detour = direct > 0.0 ? (distMm(p, m) + distMm(m, q)) / direct - 1.0 : 1.0;
        if (detour < least) {
            least = detour;
            at = i + 1;
        }
    }
    if (!rungs.empty()) {
        // Même sens que le barreau voisin : sinon les deux rails se croisent.
        const auto& near = rungs[at > 0 ? at - 1 : 0];
        if (distMm(near.first, b) + distMm(near.second, a) <
            distMm(near.first, a) + distMm(near.second, b)) {
            std::swap(a, b);
        }
    }
    rungs.insert(rungs.begin() + static_cast<std::ptrdiff_t>(at), {a, b});
    return at;
}

ServiceResult moveSatinRung(DocumentSession& session, std::uint64_t objectId, std::size_t index,
                            PointMm a, PointMm b) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    if (index >= satin->rungs.size()) {
        return refuse("Barreau inconnu.");
    }
    if (!inRange(a) || !inRange(b)) {
        return refuse("Point hors limites (±1000 mm).");
    }
    if (toUm(a) == toUm(b)) {
        return refuse("Les deux extrémités du barreau sont confondues.");
    }
    const document::SatinRung moved{toUm(a), toUm(b), satin->rungs[index].link_id};
    if (moved == satin->rungs[index]) {
        return refuse("Le barreau est déjà à cette position.");
    }
    session.execute(
        std::make_unique<commands::MoveSatinGuideCommand>(ObjectId{objectId}, index, moved));
    return {true, {}};
}

ServiceResult removeSatinRung(DocumentSession& session, std::uint64_t objectId, std::size_t index) {
    const auto* satin = satinOf(session.project(), objectId);
    if (satin == nullptr) {
        return refuse("Cet objet n'est pas une colonne satin à rails.");
    }
    if (index >= satin->rungs.size()) {
        return refuse("Barreau inconnu.");
    }
    if (satin->rungs.size() <= 2) {
        return refuse("Une colonne satin garde au moins deux barreaux.");
    }
    session.execute(std::make_unique<commands::RemoveSatinGuideCommand>(ObjectId{objectId}, index));
    return {true, {}};
}

SatinDiagnosis diagnoseSatin(const document::Project& project, std::uint64_t objectId) {
    SatinDiagnosis d;
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr) {
        return d;
    }
    d.isSatin = true;
    d.rungCount = static_cast<int>(satin->rungs.size());
    const auto flatA = geometry::flatten(satin->rail_a, Micrometers{50});
    const auto flatB = geometry::flatten(satin->rail_b, Micrometers{50});
    d.railsCross = geometry::polylines_cross(flatA.points, flatB.points);
    const double maxUm = static_cast<double>(satin->max_width.value);
    for (std::size_t i = 0; i < satin->rungs.size(); ++i) {
        const auto& r = satin->rungs[i];
        const double widthMm = length_um(r.b - r.a) / 1000.0;
        d.widestMm = std::max(d.widestMm, widthMm);
        if (maxUm > 0.0 && length_um(r.b - r.a) > maxUm) {
            d.tooWide.push_back(i);
        }
        if (i + 1 < satin->rungs.size()) {
            const auto& n = satin->rungs[i + 1];
            if (segmentsCross(r.a, r.b, n.a, n.b)) {
                d.crossing.push_back(i);
            }
        }
    }
    return d;
}

std::string satinDiagnosisSummary(const SatinDiagnosis& d) {
    if (!d.isSatin) {
        return "Sélectionnez une colonne satin à rails.";
    }
    if (d.clean()) {
        return "Colonne saine : rails séparés, barreaux sans croisement, largeur dans la limite.";
    }
    std::string out;
    const auto add = [&out](const std::string& part) { out += out.empty() ? part : " ; " + part; };
    if (d.railsCross) {
        add("les deux rails se croisent");
    }
    if (!d.crossing.empty()) {
        add(d.crossing.size() == 1
                ? std::string("deux barreaux consécutifs se croisent (nœud papillon)")
                : std::to_string(d.crossing.size()) +
                      " paires de barreaux consécutifs se croisent (nœuds papillon)");
    }
    if (!d.tooWide.empty()) {
        char buffer[96];
        std::snprintf(buffer, sizeof buffer,
                      d.tooWide.size() == 1 ? "%zu barreau trop large (%.1f mm)"
                                            : "%zu barreaux trop larges (jusqu'à %.1f mm)",
                      d.tooWide.size(), d.widestMm);
        add(buffer);
    }
    return "À corriger : " + out + ".";
}

std::optional<std::size_t> widestRungGap(const document::Project& project, std::uint64_t objectId) {
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr || satin->rungs.size() < 2) {
        return std::nullopt;
    }
    std::size_t best = 0;
    double bestGap = -1.0;
    for (std::size_t i = 0; i + 1 < satin->rungs.size(); ++i) {
        const auto& p = satin->rungs[i];
        const auto& q = satin->rungs[i + 1];
        const double gap = length_um(q.a - p.a) + length_um(q.b - p.b);
        if (gap > bestGap) { // strict : le premier écart maximal l'emporte (déterministe)
            bestGap = gap;
            best = i;
        }
    }
    return best;
}

std::optional<std::size_t> redundantRung(const document::Project& project, std::uint64_t objectId) {
    const auto* satin = satinOf(project, objectId);
    if (satin == nullptr || satin->rungs.size() < 3) {
        return std::nullopt;
    }
    std::size_t best = 1;
    double bestSpan = -1.0;
    for (std::size_t i = 1; i + 1 < satin->rungs.size(); ++i) {
        const auto& p = satin->rungs[i - 1];
        const auto& q = satin->rungs[i + 1];
        const double span = length_um(q.a - p.a) + length_um(q.b - p.b);
        if (bestSpan < 0.0 || span < bestSpan) { // plus petit écart de part et d'autre
            bestSpan = span;
            best = i;
        }
    }
    return best;
}

} // namespace openstitch::desktop_v2
