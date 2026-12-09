// SPDX-License-Identifier: Apache-2.0
#pragma once

// Contrat de données des guides du satin directionnel (SATIN-DIR-01, lot L1).
//
// Un guide directionnel est un BARREAU transversal posé bord à bord sur la région d'un
// auto-satin (`document::AutoSatinGuide` avec `bar_end`). Ce module fournit les opérations
// pures sur ces guides — création, édition, inversion, suppression, validation structurelle,
// réassociation après modification du contour et migration explicite d'un guide historique —
// toutes adressées par l'identifiant stable du guide, jamais par son index.
//
// Toutes les fonctions sont pures et déterministes : elles rendent de NOUVEAUX
// `AutoSatinParams` que l'appelant pose avec une commande annulable
// (`make_satin_dir_guides_command`), jamais une mutation directe du document. Aucune ne
// génère de points : la génération directionnelle relève du lot L2.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openstitch/commands/command.hpp"
#include "openstitch/commands/satin_guide_follow.hpp"
#include "openstitch/core/error.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::project_ops {

// Longueur minimale d'un barreau (0,1 mm) : en dessous, sa direction n'est pas définie.
inline constexpr Micrometers kMinGuideBarLength{100};
// Tolérance par défaut entre une extrémité et le bord de la région (0,25 mm).
inline constexpr Micrometers kGuideEdgeTolerance{250};
// Tolérance par défaut de réassociation après modification du contour (1 mm).
inline constexpr Micrometers kGuideReassociationTolerance{1'000};

[[nodiscard]] bool is_guide_bar(const document::AutoSatinGuide& guide);

// Nombre maximal de guides d'un objet (même plafond que set_params et Studio).
inline constexpr std::size_t kMaxSatinDirGuides = 64;

// Prochain identifiant libre : un de plus que le plus grand identifiant présent. Un identifiant
// n'est donc jamais réattribué tant qu'un identifiant supérieur existe ; après suppression du
// plus grand, le suivant peut le reprendre (l'annulation restaure l'objet entier, sans référence
// périmée). Absent si l'espace uint32 est saturé.
[[nodiscard]] std::optional<std::uint32_t>
next_satin_dir_guide_id(const document::AutoSatinParams& params);

// Décodage CLI/MCP : refuse les identifiants en double ou saturés, puis attribue dans l'ordre
// un identifiant libre à chaque barreau qui n'en a pas. Partagé par set_params et auto_satin.
[[nodiscard]] Result<void>
assign_satin_dir_guide_ids(std::vector<document::AutoSatinGuide>& guides);

// Barreau normalisé : angle = direction a → b modulo π, absolu, sans courbe. Erreur si le
// barreau est plus court que `kMinGuideBarLength`.
[[nodiscard]] Result<document::AutoSatinGuide>
make_satin_dir_bar(Vec2um edge_a, Vec2um edge_b, std::uint32_t id,
                   document::GuideOrigin origin = document::GuideOrigin::Manual,
                   bool terminal = false);

// Ajoute un barreau avec un nouvel identifiant ; `out_id` reçoit l'identifiant attribué. Refus
// au-delà de kMaxSatinDirGuides guides.
[[nodiscard]] Result<document::AutoSatinParams>
add_satin_dir_guide(const document::AutoSatinParams& params, Vec2um edge_a, Vec2um edge_b,
                    document::GuideOrigin origin = document::GuideOrigin::Manual,
                    bool terminal = false, std::uint32_t* out_id = nullptr);

// Remplace les deux extrémités d'un barreau existant (identité, provenance et terminalité
// conservées). Éditer un guide automatique le rend manuel : la main de l'utilisateur prime.
[[nodiscard]] Result<document::AutoSatinParams>
move_satin_dir_guide(const document::AutoSatinParams& params, std::uint32_t id, Vec2um edge_a,
                     Vec2um edge_b);

// Inverse le sens du barreau (échange des extrémités A et B ; même angle modulo π).
[[nodiscard]] Result<document::AutoSatinParams>
reverse_satin_dir_guide(const document::AutoSatinParams& params, std::uint32_t id);

// Marque ou démarque un barreau comme terminal.
[[nodiscard]] Result<document::AutoSatinParams>
set_satin_dir_guide_terminal(const document::AutoSatinParams& params, std::uint32_t id,
                             bool terminal);

[[nodiscard]] Result<document::AutoSatinParams>
remove_satin_dir_guide(const document::AutoSatinParams& params, std::uint32_t id);

// Défauts structurels d'un jeu de guides. Les défauts qui demandent la topologie des rails
// (ordre incompatible, topologie ramifiée, correspondance non monotone) relèvent du lot L2.
enum class SatinDirGuideIssueCode : std::uint8_t {
    MissingId,     // barreau sans identifiant (édité hors API)
    DuplicateId,   // deux guides portent le même identifiant
    Degenerate,    // barreau plus court que kMinGuideBarLength
    Inconsistent,  // angle/absolu/courbe en désaccord avec le barreau
    Crossing,      // deux barreaux se croisent
    OffEdge,       // une extrémité est loin de tout bord de la région
    OutsideRegion, // le milieu du barreau sort de la région (traverse un vide)
    SplitRegion,   // les deux extrémités sont sur des morceaux différents de la forme
};

[[nodiscard]] std::string_view to_string(SatinDirGuideIssueCode code);

struct SatinDirGuideIssue {
    SatinDirGuideIssueCode code{};
    std::size_t index{};              // index du guide dans AutoSatinParams::guides
    std::optional<std::uint32_t> id;  // identifiant du guide, s'il en a un
    std::optional<std::size_t> other; // second guide en cause (DuplicateId, Crossing)
    Vec2um where{};                   // point à montrer à l'utilisateur
    std::string message;              // phrase française montrable telle quelle

    bool operator==(const SatinDirGuideIssue&) const = default;
};

// Validation structurelle, déterministe, triée par index puis par code. `region` vide : seuls
// les défauts internes au jeu de guides sont cherchés (pas OffEdge/OutsideRegion/SplitRegion).
// Les guides historiques (sans `bar_end`) ne sont contrôlés que pour l'unicité d'identifiant.
[[nodiscard]] std::vector<SatinDirGuideIssue>
validate_satin_dir_guides(const document::AutoSatinParams& params,
                          const std::vector<geometry::PathSet>& region = {},
                          Micrometers edge_tolerance = kGuideEdgeTolerance);

// Résultat de la réassociation (identifiants : 0 pour un barreau sans identifiant) des barreaux sur
// un contour modifié. Défini dans libs/commands : les commandes qui réécrivent un contour
// l'appliquent elles-mêmes (`commands::SatinGuideFollower`).
using SatinDirReassociation = commands::SatinGuideReassociation;
// Après modification du contour : recolle chaque extrémité de barreau sur le point le plus
// proche du nouveau bord si elle en est à moins de `tolerance`, les deux extrémités devant
// rester sur le même morceau de la forme. Sinon, le barreau n'est PAS
// modifié et figure dans `invalidated` (jamais de déplacement silencieux au-delà de la
// tolérance, jamais de suppression). Les guides historiques ne sont pas touchés.
[[nodiscard]] SatinDirReassociation
reassociate_satin_dir_guides(const document::AutoSatinParams& params,
                             const std::vector<geometry::PathSet>& region,
                             Micrometers tolerance = kGuideReassociationTolerance);

// Aimantation d'une extrémité tracée à la main : point du bord de la région (tous morceaux,
// trous compris) le plus proche de `p` s'il en est à moins de `tolerance`, sinon absent (l'appelant
// garde alors le point tel quel et la validation le signale `OffEdge`).
[[nodiscard]] std::optional<Vec2um>
snap_to_satin_dir_edge(const std::vector<geometry::PathSet>& region, Vec2um p,
                       Micrometers tolerance);

// Migration EXPLICITE d'un guide historique (ancre + angle absolu, droit) en barreau : la droite
// passant par l'ancre selon l'angle est coupée par le bord de la région, et les deux
// intersections les plus proches de part et d'autre de l'ancre deviennent les extrémités A et
// B. Refus codés : guide relatif (dépend de l'axe calculé par le moteur), guide en courbe, déjà
// barreau, ancre hors région, aucune intersection. Rien n'est migré automatiquement à la
// lecture d'un .osp.
[[nodiscard]] Result<document::AutoSatinParams>
migrate_satin_dir_guide(const document::AutoSatinParams& params, std::size_t guide_index,
                        const std::vector<geometry::PathSet>& region);

// --- Accès projet ----------------------------------------------------------------------------

// Région (morceaux du contour vectoriel source) d'un objet auto-satin. Erreur si l'objet est
// introuvable, n'est pas un auto-satin, ou si son objet vectoriel source a disparu.
[[nodiscard]] Result<std::vector<geometry::PathSet>>
satin_dir_guide_region(const document::Project& project, ObjectId embroidery);

// Paramètres auto-satin actuels d'un objet. Erreur codée s'il n'en est pas un.
[[nodiscard]] Result<document::AutoSatinParams>
satin_dir_guide_params(const document::Project& project, ObjectId embroidery);

// Barreaux que le calcul actuel (méthode squelette) utilise déjà, proposés comme barreaux
// AUTOMATIQUES éditables : une traversée toutes les `spacing` environ (au plus
// kMaxSatinDirGuides, au moins 2), validée contre la région ; une traversée en défaut est
// écartée. Ne propose rien s'il y a déjà des barreaux. La méthode n'est pas modifiée : éditer
// un barreau (qui le rend manuel) choisit le directionnel côté Studio. Erreur si aucune
// traversée n'est exploitable.
[[nodiscard]] Result<document::AutoSatinParams>
propose_satin_dir_bars(const document::Project& project, ObjectId embroidery,
                       Micrometers spacing = Micrometers{3'000});

// Commande annulable qui pose `params` sur l'objet (un geste = un pas d'historique). `label`
// est le libellé français du geste (« Ajouter un guide directionnel »…).
[[nodiscard]] std::unique_ptr<commands::ICommand>
make_satin_dir_guides_command(ObjectId embroidery, document::AutoSatinParams params,
                              std::string label);

} // namespace openstitch::project_ops
