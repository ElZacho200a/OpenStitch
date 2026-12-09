// SPDX-License-Identifier: Apache-2.0
#pragma once
// Suivi des barreaux du satin directionnel quand le contour source change (SATIN-DIR-01 L4).
//
// Un barreau (`document::AutoSatinGuide` avec `bar_end`) est posé bord à bord sur la région
// d'un auto-satin. Toute commande qui réécrit les chemins d'un objet vectoriel (édition de
// nœuds, lissage, re-vectorisation, booléens, suppression de trous, nettoyage…) appelle
// `SatinGuideFollower::follow` après avoir posé la nouvelle géométrie :
//  - chaque extrémité à moins de la tolérance du nouveau bord y est recollée (point le plus
//    proche, les deux extrémités sur le même morceau) ;
//  - au-delà, le barreau est laissé INCHANGÉ et déclaré invalidé (jamais déplacé ni supprimé
//    en silence) ; la génération directionnelle le refuse ensuite par son nom (« extrémité
//    loin du bord ») et `validate_satin_dir_guides` le localise (OffEdge) ;
//  - `restore` rend exactement les paramètres d'avant (annulation exacte).
// Les guides historiques (sans `bar_end`) ne sont jamais touchés. Déterministe.
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::commands {

// Tolérance de recollage d'une extrémité sur le contour modifié (1 mm).
inline constexpr Micrometers kSatinGuideFollowTolerance{1'000};
// Barreau plus court que 0,1 mm après recollage : direction indéfinie, invalidé.
inline constexpr Micrometers kSatinBarMinLength{100};

// --- Géométrie partagée avec project_ops/satin_dir_guides -------------------------------------
using SatinRing = std::vector<Vec2um>;
struct SatinRegionPiece {
    std::vector<SatinRing> rings; // contour extérieur puis trous, fermés implicitement
};
// Morceaux de la région aplatis (courbes à 0,05 mm), sommets consécutifs dédoublonnés.
[[nodiscard]] std::vector<SatinRegionPiece>
flatten_satin_region(const std::vector<geometry::PathSet>& region);
// Pair-impair sur tous les anneaux du morceau.
[[nodiscard]] bool satin_piece_contains(const SatinRegionPiece& piece, double x, double y);
struct SatinEdgePoint {
    Vec2um point{};
    double distance{std::numeric_limits<double>::infinity()};
    std::size_t piece{};
};
// Point du bord (tous morceaux, trous compris) le plus proche ; premier minimum strict.
[[nodiscard]] SatinEdgePoint nearest_satin_edge(const std::vector<SatinRegionPiece>& pieces,
                                                Vec2um p);

// Résultat de la réassociation (identifiants : 0 pour un barreau sans identifiant).
struct SatinGuideReassociation {
    document::AutoSatinParams params;       // extrémités recollées sur le nouveau bord
    std::vector<std::uint32_t> moved;       // barreaux dont au moins une extrémité a bougé
    std::vector<std::uint32_t> invalidated; // barreaux hors tolérance, laissés INCHANGÉS
};
[[nodiscard]] SatinGuideReassociation
reassociate_satin_bars(const document::AutoSatinParams& params,
                       const std::vector<geometry::PathSet>& region,
                       Micrometers tolerance = kSatinGuideFollowTolerance);

// Bilan d'un suivi, par objet de broderie touché.
struct SatinGuideFollowReport {
    ObjectId embroidery{};
    std::vector<std::uint32_t> moved;
    std::vector<std::uint32_t> invalidated;
};
// Phrase française montrable telle quelle ; vide si aucun barreau n'est invalidé.
[[nodiscard]] std::string
describe_satin_guide_follow(const std::vector<SatinGuideFollowReport>& reports);

class SatinGuideFollower {
public:
    // Oublie l'état du dernier passage ; à appeler en tête de `apply`.
    void begin() {
        before_.clear();
        reports_.clear();
    }
    // À appeler APRÈS avoir posé la nouvelle géométrie de `vector`. Peut être appelé pour
    // plusieurs objets vectoriels dans la même commande ; `restore` les défait tous.
    void follow(document::Project& project, ObjectId vector);
    // Rend les paramètres d'avant (ordre inverse) ; à appeler dans `revert`.
    void restore(document::Project& project);
    // Bilan du dernier `apply` (vide après `restore`).
    [[nodiscard]] const std::vector<SatinGuideFollowReport>& reports() const { return reports_; }

private:
    std::vector<std::pair<ObjectId, document::AutoSatinParams>> before_;
    std::vector<SatinGuideFollowReport> reports_;
};

} // namespace openstitch::commands
