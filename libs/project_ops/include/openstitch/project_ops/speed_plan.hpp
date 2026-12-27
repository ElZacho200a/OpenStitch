// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/commands/command.hpp"
#include "openstitch/core/error.hpp"
#include "openstitch/core/task_control.hpp"
#include "openstitch/document/project.hpp"

// HP-SEQ-009 -- plan « Vitesse maximale » : un catalogue d'optimisations nommées, essayées l'une
// après l'autre sur une copie du projet. Chacune est mesurée sur la séquence réelle
// (`effective_sequence` + `stitch::estimate_timing`) et gardée seulement si elle fait gagner du
// temps, des points ou des coupes sans dégrader le reste. Déterministe.
namespace openstitch::project_ops {

enum class SpeedLevel : std::uint8_t {
    SameLook, // ne change que ce qui ne se voit pas (ordre sûr, trajets cachés, points superflus)
    Lighter,  // en plus : moins de points visibles (densité, longueur de point, sous-couches)
};

struct SpeedMetrics {
    double seconds{0.0}; // temps machine estimé (modèle générique, 700 points/min)
    std::size_t stitches{0};
    std::size_t jumps{0};
    std::size_t trims{0};
    std::size_t color_changes{0};
    double jump_mm{0.0};
    double thread_m{0.0};

    bool operator==(const SpeedMetrics&) const = default;
};

struct SpeedStep {
    std::string id;    // stable, ex. « group_colors »
    std::string label; // phrase courte pour l'utilisateur
    SpeedLevel level{SpeedLevel::SameLook};
    bool applied{false}; // gardée dans le plan
    bool tried{false};   // faux : sans objet sur ce motif, ou déjà en place
    SpeedMetrics before; // juste avant cette étape
    SpeedMetrics after;  // juste après (essai, même s'il est refusé)
};

struct SpeedPlan {
    SpeedLevel level{SpeedLevel::SameLook};
    SpeedMetrics before;
    SpeedMetrics after;
    std::vector<SpeedStep> steps; // tout le catalogue du niveau, dans l'ordre d'essai

    // Changements à appliquer (vides : rien à changer).
    std::vector<ObjectId> order;
    bool order_changed{false};
    document::SequenceFinishing finishing;
    bool finishing_changed{false};
    std::vector<std::pair<ObjectId, document::StitchParams>> params;
    std::vector<ObjectId> knockout; // objets dont les points cachés sont retirés

    [[nodiscard]] bool changes() const {
        return order_changed || finishing_changed || !params.empty() || !knockout.empty();
    }
    [[nodiscard]] std::size_t applied_count() const;
};

// Mesure d'un projet tel quel.
[[nodiscard]] Result<SpeedMetrics> measure_speed(const document::Project& project,
                                                 const TaskContext& task = {});

// Calcule le plan sans modifier `project`. Les objets verrouillés, appliqués ou à connecteur choisi
// ne changent pas de place ; les objets verrouillés ou retouchés à la main gardent leurs réglages.
[[nodiscard]] Result<SpeedPlan> plan_speed(const document::Project& project, SpeedLevel level,
                                           const TaskContext& task = {});

// Commande unique (une étape d'annulation) qui applique le plan ; nulle s'il ne change rien.
[[nodiscard]] std::unique_ptr<commands::ICommand>
make_speed_command(const document::Project& project, const SpeedPlan& plan);

} // namespace openstitch::project_ops
