// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/stitch_analysis/satin_visual.hpp"

namespace openstitch::project_ops {

// Service Qt-free équivalent de ce que fait le bureau (`MainWindow::stitchParamsForType`,
// type « satin ») : même contour source (`pristine` = contour brut de la région quand il
// existe), même moteur (`auto_satin::generate_satin` avec ses diagnostics), mêmes
// refus nommés. AUCUNE seconde implémentation, aucun repli silencieux sur une géométrie de
// moindre qualité : si le moteur ne construit aucune colonne, le plan est refusé avec ses
// messages.
struct AutoSatinPlanRequest {
    // Réglages gardés (satin déjà posé) ; les champs ci-dessous l'emportent.
    document::AutoSatinParams base;
    std::optional<Micrometers> spacing; // défaut : celui d'`AutoSatinParams` (0,4 mm)
    bool compact_axis{false};           // formes compactes : axe synthétique (cf. moteur)
    document::AutoSatinStrategy strategy{document::kDefaultAutoSatinStrategy}; // méthode
    std::optional<Angle> sweep_angle; // balayage parallèle : angle explicite (sinon auto)
    bool use_pristine_contour{true};  // contour brut de la région source si disponible
    std::vector<document::AutoSatinGuide> guides;
};

struct AutoSatinPlan {
    bool accepted{false};             // faux : `refusal` dit pourquoi, `params` inutilisable
    document::AutoSatinParams params; // à poser avec ConvertFillGroupCommand / SetStitchParams
    // Contour à restaurer avant conversion (comme le bureau) ; absent = contour source inchangé.
    std::optional<std::vector<geometry::PathSet>> restored_contour;
    // Diagnostics du moteur et de la satinabilité (`auto_satin::evaluate_satinability`).
    std::string satinability_status; // « Suitable », « RequiresDecomposition », …
    std::size_t columns{0};
    double coverage_ratio{0.0}; // 0 si non mesurée
    bool coverage_measured{false};
    double max_crossing_mm{0.0};    // plus longue traversée de fil
    std::size_t crossing_pairs{0};  // paires de traversées qui se croisent
    std::size_t outside_threads{0}; // traversées qui sortent de la forme
    double pinched_ratio{0.0};      // part du fil en éventail (`auto_satin::SatinMetrics`)
    double slant_ratio{0.0};        // inclinaison moyenne des fils sur la ligne médiane
    // Ce que l'œil verrait des points réellement cousus ; rempli par `plan_best_auto_satin`.
    std::optional<stitch_analysis::SatinVisual> visual;
    std::vector<std::string> messages; // refus et avertissements nommés du moteur
    std::string refusal;               // phrase de refus (vide si accepté)

    // Refus ACTIONNABLE (renseigné seulement si `accepted == false`) : raison structurée, mesures
    // du rapport de satinabilité (omises si non calculées) et piste de correction ne citant que
    // des opérations du registre. `refusal` les reprend en texte. Information seule : aucun
    // algorithme de génération n'en dépend.
    // reason_code : no_source_contour | self_intersecting_contour | contour_too_complex |
    //               branched_shape | compact_shape | has_holes | too_narrow | width_out_of_range |
    //               invalid_geometry | engine_no_column
    std::string reason_code;
    std::string suggestion;
    std::optional<double> min_width_mm;
    std::optional<double> max_width_mm;
    std::optional<int> branch_count;
    std::optional<int> junction_count;
};

// `vector_object` = objet VECTORIEL source de l'objet de broderie visé. Erreur
// (`Result`) seulement pour un défaut d'appel (objet inconnu) ; un refus métier est un plan
// `accepted == false`.
[[nodiscard]] Result<AutoSatinPlan> plan_auto_satin(const document::Project& project,
                                                    ObjectId vector_object,
                                                    const AutoSatinPlanRequest& request = {});

// Coud réellement la forme avec chaque méthode (l'axe compact, et le balayage tous les 15° si aucun
// angle n'est imposé) et rend celle dont les points ont le moins de défauts visibles
// (`stitch_analysis::satin_severity`, plus un dixième de défaut par colonne en trop et trois pour
// un balayage parallèle, qui ne tourne pas avec la forme). À allure égale, `auto_satin_score`
// départage, puis l'ordre des méthodes. Une méthode qui couvre 10 points de moins que la plus
// couvrante, ou laisse un trou de 0,25 mm de plus que la mieux remplie, est écartée. `strategy` et
// `compact_axis` de la demande sont ignorés. Une forme d'un seul morceau que toutes découpent en
// `kChoppedColumns` colonnes ou plus, ou cousent avec un défaut, est aussi essayée d'un seul
// tenant, bords appariés
// (`auto_satin::pair_edges`) ou fils perpendiculaires à son axe (`auto_satin::axis_bars`) : le plan
// est alors un satin directionnel à barreaux AUTOMATIQUES. Jamais essayé si la demande porte des
// guides posés à la main. Aucune méthode ne construit de colonne : le refus de la première
// (squelette). Déterministe.
[[nodiscard]] Result<AutoSatinPlan> plan_best_auto_satin(const document::Project& project,
                                                         ObjectId vector_object,
                                                         const AutoSatinPlanRequest& request = {});

// Mesure les points d'un auto-satin (`stitch_analysis::satin_visual`). Un bord irrégulier voulu
// (`jagged`) laisse exprès du tissu nu : ce n'est pas un trou.
[[nodiscard]] std::optional<stitch_analysis::SatinVisual>
satin_look(const std::vector<stitch::StitchCommand>& commands,
           const std::vector<geometry::PathSet>& shape, const document::AutoSatinParams& params);

// Meilleure méthode pour un auto-satin déjà posé, seulement si elle se voit : absent s'il est sans
// défaut, orienté par des guides posés à la main, ou si aucune méthode ne fait nettement mieux.
// Espacement, sous-couches et compensation sont gardés. S'il reste un défaut et que ce satin est
// seul à utiliser sa forme, non verrouillée, deux retouches du contour sont essayées : lisser un
// escalier de pixels (écart d'environ un pixel), puis séparer les branches de leur tronc. Celles
// qui rendent le satin nettement meilleur sont dans `restored_contour`.
[[nodiscard]] Result<std::optional<AutoSatinPlan>>
plan_satin_improvement(const document::Project& project, const document::EmbroideryObject& object);

// Fils orientés par au moins un guide posé à la main : un choix de l'utilisateur, jamais remplacé.
[[nodiscard]] bool is_hand_guided(const document::AutoSatinParams& params);

// Forme à laquelle le satin ne convient pas.
struct SatinFallback {
    bool no_stitches{false};                       // aucun fil visible ; sinon il reste mauvais
    std::optional<document::StitchParams> instead; // absent si aucun autre point ne la couvre
};

// Juge un satin sur ses points dans le projet ; absent s'il convient. Aucun point : point droit si
// le contour couvre la forme (un filet), sinon tatami. Un défaut au-delà du double de son seuil,
// sans guide posé à la main : tatami. Il remplit `original`, le contour d'avant toute retouche, et
// n'est proposé que s'il ne laisse pas de trou plus grand que le satin.
[[nodiscard]] std::optional<SatinFallback>
plan_satin_fallback(const document::Project& project, const document::EmbroideryObject& object,
                    const std::vector<stitch::StitchCommand>& commands,
                    const document::VectorObject& original);

// À partir de ce nombre de colonnes, une forme se lit comme hachée (sauts, changements de sens).
inline constexpr std::size_t kChoppedColumns = 4;

// Note d'un plan accepté (plus haut = mieux).
[[nodiscard]] double auto_satin_score(const AutoSatinPlan& plan);

// Largeur de colonne d'une forme vectorielle (son plus grand morceau, celui qui décide de
// l'allure du satin), mesurée sur le squelette comme le moteur. Absent si la forme est inconnue
// ou non analysable. Sert à écarter les formes trop larges AVANT de comparer les stratégies : un
// satin au-delà de ~7 mm est fractionné et se lit comme un tatami raté.
struct SatinWidth {
    double mean_mm{0.0};
    double min_mm{0.0};
    double max_mm{0.0};
    bool elongated{false};
};
[[nodiscard]] std::optional<SatinWidth> satin_width(const document::Project& project,
                                                    ObjectId vector_object);

} // namespace openstitch::project_ops
