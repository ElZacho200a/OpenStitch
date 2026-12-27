// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "openstitch/core/units.hpp"

// HP-SEQ-009 -- parcours sous contraintes d'ordre. Contrairement à `optimize_order`, ces fonctions
// connaissent les superpositions : « a avant b » (a est dessous) n'est jamais inversé, donc le
// résultat cousu est le même. Pures et déterministes ; aucune borne en temps mur.
namespace openstitch::optimization {

struct PathNode {
    Vec2um start{};
    Vec2um end{};
    bool reversible{false}; // peut être cousu de `end` à `start`
};

struct PathStep {
    std::size_t node{0};
    bool reversed{false};

    bool operator==(const PathStep&) const = default;
};

struct PathProblem {
    std::vector<PathNode> nodes;
    // `preds[i]` : nœuds qui doivent rester AVANT i. Vide : aucune contrainte. Chaque prédécesseur
    // a un indice plus petit que i (l'ordre d'origine respecte donc toujours les contraintes).
    std::vector<std::vector<std::size_t>> preds;
    std::optional<Vec2um> before; // position de l'aiguille avant le premier nœud
    std::optional<Vec2um> after;  // point suivant, après le dernier nœud
    // Un déplacement plus long que `trim_threshold_um` est coupé : il coûte `trim_penalty_um` de
    // plus que sa longueur.
    double trim_threshold_um{0.0};
    double trim_penalty_um{500'000.0};
    std::size_t budget{2'000'000}; // candidats évalués au plus (chacun en temps constant)
};

// Coût d'un parcours (longueur des déplacements + pénalités de coupe).
[[nodiscard]] double path_cost(const PathProblem& problem, const std::vector<PathStep>& order);

// Meilleur parcours trouvé : plus proche voisin sous contraintes, puis déplacements de segments
// (Or-opt) et inversions (2-opt). Jamais plus cher que l'ordre d'origine, rendu tel quel s'il n'y a
// pas de gain strict.
[[nodiscard]] std::vector<PathStep> plan_path(const PathProblem& problem);

// Ordre qui réduit le nombre de blocs de couleur sans inverser aucune contrainte. `color[i]` :
// couleur du nœud i ; `preds` comme ci-dessus. `previous` : couleur déjà sur la machine avant ce
// groupe. Recherche en faisceau, déterministe ; l'ordre d'origine est rendu s'il n'y a pas moins de
// blocs.
[[nodiscard]] std::vector<std::size_t>
group_colors(const std::vector<std::size_t>& color,
             const std::vector<std::vector<std::size_t>>& preds,
             std::optional<std::size_t> previous = std::nullopt);

} // namespace openstitch::optimization
