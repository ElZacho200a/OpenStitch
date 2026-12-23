// SPDX-License-Identifier: Apache-2.0
#pragma once

// Desktop V2 -- barreaux directionnels d'un auto-satin (SATIN-DIR-01, lot L3) : tracer un barreau
// d'un bord de la forme à l'autre, déplacer une extrémité, inverser le sens, marquer terminal,
// retirer, et lister les défauts localisés. Adaptateur sans logique géométrique propre : tout passe
// par `project_ops::satin_dir_guides` et UNE commande annulable par geste. Sans Qt.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "document_services.hpp"
#include "shape_batch.hpp"

namespace openstitch::desktop_v2 {

class DocumentSession;

// Rayon d'aimantation par défaut d'une extrémité sur le bord de la forme (mm).
inline constexpr double kDirBarSnapMm = 1.5;

// Barreau tel qu'affiché (mm modèle, Y vers le haut). `a` est sur le bord A, `b` sur le bord B.
struct DirBar {
    std::uint32_t id{};
    PointMm a;
    PointMm b;
    bool automatic{false};
    bool terminal{false};
};

// Défaut localisé d'un barreau (même code que project_ops::SatinDirGuideIssueCode, en clair).
struct DirBarIssue {
    std::uint32_t id{};  // 0 : guide sans identifiant
    std::string code;    // « crossing », « off_edge »…
    std::string message; // phrase montrable telle quelle
    PointMm where;
};

// Vrai si l'objet est un auto-satin (seul type qui porte des barreaux directionnels).
[[nodiscard]] bool canDirectionalBar(const document::Project& project, std::uint64_t objectId);

// Barreaux de l'objet dans l'ordre du document ; vide si ce n'est pas un auto-satin. Les guides
// historiques (ancre + angle) n'y figurent pas.
[[nodiscard]] std::vector<DirBar> directionalBars(const document::Project& project,
                                                  std::uint64_t objectId);

// Défauts des barreaux de l'objet contre sa forme source (vide si aucun ou si ce n'est pas un
// auto-satin).
[[nodiscard]] std::vector<DirBarIssue> directionalBarIssues(const document::Project& project,
                                                            std::uint64_t objectId);

// Identifiant du barreau dont le segment passe à moins de `toleranceMm` de `p` (le plus proche),
// 0 si aucun.
[[nodiscard]] std::uint32_t directionalBarAt(const document::Project& project,
                                             std::uint64_t objectId, PointMm p, double toleranceMm);

// Propose comme barreaux automatiques éditables les traversées du calcul actuel (rien si l'objet
// a déjà des barreaux, sauf `replace` : ils sont alors remplacés). La méthode n'est pas changée ;
// une étape d'annulation.
ServiceResult proposeDirectionalBars(DocumentSession& session, std::uint64_t objectId,
                                     bool replace = false);
// Retire tous les barreaux en une étape (les guides en courbe restent).
ServiceResult clearDirectionalBars(DocumentSession& session, std::uint64_t objectId);

// Point où une extrémité lâchée en `p` serait posée (bord de la forme à moins de `snapMm`, sinon
// `p`) : aperçu du geste.
[[nodiscard]] PointMm snapDirectionalPoint(const document::Project& project, std::uint64_t objectId,
                                           PointMm p, double snapMm = kDirBarSnapMm);

// Trace un barreau de `a` à `b` ; chaque extrémité est aimantée sur le bord de la forme si elle en
// est à moins de `snapMm`. Un tatami ou un remplissage directionnel est converti en satin dans la
// même étape ; un refus ne change rien.
ServiceResult addDirectionalBar(DocumentSession& session, std::uint64_t objectId, PointMm a,
                                PointMm b, double snapMm = kDirBarSnapMm);

// Déplace l'extrémité A (`sideB == false`) ou B du barreau `barId`, aimantée comme au tracé.
ServiceResult moveDirectionalBarEnd(DocumentSession& session, std::uint64_t objectId,
                                    std::uint32_t barId, bool sideB, PointMm to,
                                    double snapMm = kDirBarSnapMm);

// Barreau glissé en entier de `deltaMm` : même angle, extrémités reposées sur les deux bords.
// Absent si son milieu sortirait de la forme.
[[nodiscard]] std::optional<DirBar> movedDirectionalBar(const document::Project& project,
                                                        std::uint64_t objectId, std::uint32_t barId,
                                                        PointMm deltaMm);
ServiceResult moveDirectionalBar(DocumentSession& session, std::uint64_t objectId,
                                 std::uint32_t barId, PointMm deltaMm);

ServiceResult reverseDirectionalBar(DocumentSession& session, std::uint64_t objectId,
                                    std::uint32_t barId);
ServiceResult toggleDirectionalBarTerminal(DocumentSession& session, std::uint64_t objectId,
                                           std::uint32_t barId);
ServiceResult removeDirectionalBar(DocumentSession& session, std::uint64_t objectId,
                                   std::uint32_t barId);

} // namespace openstitch::desktop_v2
