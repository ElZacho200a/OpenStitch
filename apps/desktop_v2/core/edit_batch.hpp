// SPDX-License-Identifier: Apache-2.0
#pragma once

// Desktop V2 -- édition d'objets par lots `project_ops` : supprimer, dupliquer, pivoter, miroir,
// ordre d'empilement. Même chemin que Claude et la CLI ; une seule étape d'annulation pour toute la
// sélection. Sans Qt. Repère : mm « modèle » (voir `shape_batch.hpp`).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "shape_batch.hpp"

namespace openstitch::desktop_v2 {

enum class MirrorAxis { Horizontal, Vertical };

// Hors limites du catalogue ou aucun objet : chaîne vide (rien à faire), jamais de valeur corrigée.
// `withSource` : la forme source part avec sa DERNIÈRE couche de points (`remove_object`
// with_source) ; sinon elle reste toujours, sans points.
[[nodiscard]] std::string batchRemove(const std::vector<std::uint64_t>& ids,
                                      bool withSource = false);
// Copie décalée de `offset` (|coord| <= 1000 mm) ; l'original est conservé.
[[nodiscard]] std::string batchDuplicate(const std::vector<std::uint64_t>& ids, PointMm offset);
// Angle en degrés, sens antihoraire dans le repère modèle (Y vers le haut), [-360 ; 360].
[[nodiscard]] std::string batchRotate(const std::vector<std::uint64_t>& ids, double angleDeg,
                                      PointMm pivot);
// Miroir par rapport à l'axe passant par `pivot` : Horizontal = gauche/droite échangés.
[[nodiscard]] std::string batchMirror(const std::vector<std::uint64_t>& ids, MirrorAxis axis,
                                      PointMm pivot);
// `move` : "front" | "back" | "forward" | "backward" (ordre de couture, donc de recouvrement).
[[nodiscard]] std::string batchStack(const std::vector<std::uint64_t>& ids, std::string_view move);

// Découpe chaque objet le long de la droite (p0, p1) (mm modèle, deux points distincts, |coord| <=
// 1000) : chaque morceau devient un objet.
[[nodiscard]] std::string batchSplit(const std::vector<std::uint64_t>& ids, PointMm p0, PointMm p1);
// Allège un tracé main levée (Douglas-Peucker, tolérance en mm) en gardant extrémités et forme.
// Déterministe ; un tracé de moins de 3 points est rendu tel quel.
[[nodiscard]] std::vector<PointMm> simplifyPath(const std::vector<PointMm>& path,
                                                double toleranceMm);
// Découpe le long d'un tracé libre (polyligne en mm modèle). Vide si le tracé est dégénéré ou
// dépasse 2000 points.
[[nodiscard]] std::string batchSplitPath(const std::vector<std::uint64_t>& ids,
                                         const std::vector<PointMm>& path);

// Identifiants créés par chaque opération du rapport (un par opération qui en crée un).
[[nodiscard]] std::vector<std::uint64_t> createdObjectIds(const project_ops::BatchReport& report);
// Nombre d'objets convertis en satin par le repli micro-satin (petite forme sans axe).
[[nodiscard]] int microSatinCount(const project_ops::BatchReport& report);

} // namespace openstitch::desktop_v2
