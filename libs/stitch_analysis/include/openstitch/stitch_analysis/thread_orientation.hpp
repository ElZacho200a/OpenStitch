// SPDX-License-Identifier: Apache-2.0
#pragma once

// Orientation des fils RÉELLEMENT ÉMIS d'un satin (SATIN-RECETTE-01, lot L0).
//
// Mesure, sur la séquence effective (points cousus, pas la géométrie prévue), la vitesse à
// laquelle l'angle des fils de la couche supérieure tourne : défaut central remonté sur les
// satins (« les angles changent trop vite »). Sert de référence commune aux chantiers
// SATIN-ORIENT-01, SATIN-VALID-01 et SATIN-DIR-01 ; aucune décision de génération n'en dépend.
//
// Définitions (toutes déterministes, angles modulo 180°) :
// - un FIL est une suite maximale de segments cousus consécutifs de la couche supérieure
//   (StitchPass::TopStitch) de même direction à `collinear_tolerance` près : un fil fractionné
//   (split stitch) compte pour un seul fil ;
// - une CHAÎNE est une suite de fils sans interruption (saut, coupe, changement de couleur,
//   passe autre que TopStitch, ou fil plus court que `min_thread_length`) ;
// - dans une chaîne, le fil i est comparé au fil i + 2 (même sens du zigzag), ce qui exclut
//   l'inclinaison aller/retour propre au zigzag ;
// - `deg_per_thread` = |Δθ| modulo 180° entre ces deux fils ; `deg_per_mm` = |Δθ| divisé par la
//   distance entre leurs milieux (non calculé sous `min_advance`).

#include <cstddef>
#include <map>
#include <vector>

#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/stitch/sequence.hpp"

namespace openstitch::stitch_analysis {

struct ThreadOrientationOptions {
    Micrometers min_thread_length{500};     // fil plus court : interrompt la chaîne (0,5 mm)
    double collinear_tolerance_deg{3.0};    // segments fusionnés en un fil fractionné
    Micrometers min_advance{50};            // avance minimale pour un taux en °/mm (0,05 mm)
    double rate_threshold_deg_per_mm{15.0}; // seuil de comptage (hypothèse à calibrer)
};

struct ThreadOrientationMetrics {
    std::size_t threads{0};     // fils analysés (après fusion des fractionnements)
    std::size_t chains{0};      // chaînes d'au moins trois fils
    std::size_t comparisons{0}; // paires (i, i + 2) comparées
    double max_deg_per_thread{0.0};
    double p95_deg_per_thread{0.0};
    double max_deg_per_mm{0.0};
    double p95_deg_per_mm{0.0};
    std::size_t over_threshold{0}; // paires au-delà de rate_threshold_deg_per_mm

    bool operator==(const ThreadOrientationMetrics&) const = default;
};

// Mesure sur les commandes d'UN objet (ordre de couture conservé).
[[nodiscard]] ThreadOrientationMetrics
thread_orientation(const std::vector<stitch::StitchCommand>& commands,
                   const ThreadOrientationOptions& options = {});

// Mesure de chaque objet source d'une séquence (commandes sans source ignorées), en une passe.
// Clé = identifiant de l'objet ; ordre de la std::map déterministe.
[[nodiscard]] std::map<std::uint64_t, ThreadOrientationMetrics>
thread_orientation_by_object(const stitch::StitchSequence& sequence,
                             const ThreadOrientationOptions& options = {});

} // namespace openstitch::stitch_analysis
