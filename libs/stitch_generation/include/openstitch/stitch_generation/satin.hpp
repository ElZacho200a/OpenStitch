// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "openstitch/core/units.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/stitch_generation/adaptive_pull.hpp"

namespace openstitch::stitch_generation {

// Barreau : segment transversal reliant un point du rail A à un point du rail B.
// Il définit une correspondance EXACTE entre les deux rails à cette station.
using SatinRungSeg = std::pair<Vec2um, Vec2um>;

// Points courts dans les virages : le rail intérieur reçoit des pénétrations
// rentrées (inset) pour ne pas s'entasser sur le bord (§7).
enum class ShortStitchMode { Disabled, RemoveAndRedistribute, SingleInset, MultiLevelInset };

// Points de fractionnement pour les traversées trop longues (§8). Le point
// intermédiaire est décalé (staggered/jitter) pour éviter une ligne centrale.
enum class SplitStitchMode { Disabled, Simple, Staggered, DeterministicJitter };

// Coins vifs de la colonne (HP-ENG-005, mêmes valeurs/ordre que `document::SatinCorner`) :
// onglet (une seule traversée en bissectrice), chevauchement (les branches se croisent sans
// traversée intermédiaire), coupe (saut au coin, la colonne repart sur la branche suivante).
enum class SatinCornerMode { None, Miter, Overlap, Cut };

// Bord irrégulier (HP-STI-022, mêmes valeurs/ordre que `document::SatinJagged`).
enum class SatinJaggedMode { None, SideA, SideB, Both };

// Terminaisons de colonne (§9).
enum class SatinCapType { Flat, Rounded, Tapered, Automatic };

// Paramètres d'une colonne satin (§5.3).
struct SatinConfig {
    // Le rendu standard n'alloue pas de tableau de bornes de traversées.
    // Seulement le satin multicolore en a besoin pour filtrer des stations entières.
    bool track_stations{false};
    Micrometers density{400};            // écart entre pénétrations le long d'un rail (0,4 mm)
    Micrometers pull_compensation{0};    // élargit la colonne pour compenser la traction du fil
    bool center_underlay{false};         // sous-couche : point droit sur l'axe central
    Micrometers underlay_spacing{2'000}; // longueur de point de la sous-couche centrale

    // --- Points courts (virages) ---
    ShortStitchMode short_stitch{ShortStitchMode::Disabled};
    double short_stitch_curvature{
        0.55}; // ratio avance intérieure/extérieure sous lequel c'est serré
    Micrometers short_stitch_min_gap{250}; // avance intérieure mini avant d'agir
    double short_stitch_inset{0.35};       // profondeur d'inset (fraction de demi-largeur)
    int short_stitch_levels{3};            // nombre de profondeurs (mode MultiLevel)
    double multi_level_inset{0.9};         // profondeur la plus grande (mode MultiLevel)

    // --- Split (traversées longues) ---
    SplitStitchMode split_stitch{SplitStitchMode::Disabled};
    Micrometers max_stitch_length{7'000}; // au-delà, on fractionne la traversée
    // Longueur maximale des segments après fractionnement (y). 0 = `max_stitch_length`
    // (comportement historique : seuil et longueur de segment confondus).
    Micrometers split_length{0};
    // Fractionne AUSSI le trajet retour B_i -> A_{i+1} du zigzag (un point de fil de pleine
    // largeur lui aussi). Faux = comportement historique (seules les traversées A_i -> B_i
    // sont fractionnées).
    bool split_connecting_throws{false};
    Micrometers wide_throw_width{10'000}; // au-delà, les splits zigzaguent le long de l'axe
    // 0 par défaut : à 0,25 mm d'écartement, ce décalage latéral rapproche les fils deux à deux
    // et dessine un bloc rayé au milieu des formes larges.
    double wide_throw_zigzag_amplitude{0.0};
    std::uint64_t split_seed{1}; // graine déterministe (jitter)

    // --- Espacement automatique (HP-ENG-003) ---
    // Vrai : le pas entre traversées dépend de la largeur locale (colonnes étroites plus lâches,
    // larges plus serrées), `density` valant pour une largeur de 4 mm. Faux = inchangé.
    bool auto_spacing{false};
    // Rails et barreaux d'auteur : jamais de saut dans la colonne (cf. `SatinParams::continuous`).
    bool continuous{false};
    // The sweep already samples physical rows. Do not remove/reinterpolate
    // them based on the centreline's apparent curvature or width changes.
    bool preserve_sweep_rows{false};

    // --- Coins vifs (HP-ENG-005) ---
    SatinCornerMode corner_mode{SatinCornerMode::None};
    double corner_angle_deg{60.0}; // changement de cap de l'axe au-delà duquel c'est un coin

    // --- Bord irrégulier (HP-STI-022) : raccourcit un côté de chaque fil d'une longueur
    // déterministe dans [0 ; amplitude] (hash de graine + indice) ; largeur résiduelle >= 0,4 mm.
    SatinJaggedMode jagged{SatinJaggedMode::None};
    Micrometers jagged_amplitude{1'500};
    std::uint32_t jagged_seed{1};

    // --- Terminaisons ---
    SatinCapType cap_start{SatinCapType::Flat};
    SatinCapType cap_end{SatinCapType::Flat};
    int cap_length{4}; // nombre de fils effilés/arrondis au bout

    // --- Sous-couches (Lot 4) : passes distinctes, ordre center -> edge -> zigzag ---
    bool underlay_edge{false};             // deux chemins internes près des rails
    bool underlay_zigzag{false};           // satin léger (largeur réduite, pas plus grand)
    Micrometers underlay_edge_inset{600};  // retrait des rails
    Micrometers underlay_end_retract{600}; // retrait aux extrémités (center/edge)
    Micrometers underlay_zigzag_spacing{1'500};
    double underlay_zigzag_width{0.65}; // fraction de la largeur

    // --- Compensation (Lot 4) : pull latérale asymétrique + push longitudinale ---
    Micrometers pull_left{0};
    Micrometers pull_right{0};
    double pull_left_prop{0.0}; // fraction de la largeur locale
    double pull_right_prop{0.0};
    Micrometers pull_max{5'000}; // borne de l'offset par côté
    Micrometers push_start{0};   // >0 étend la colonne au départ
    Micrometers push_end{0};     // >0 étend la colonne à la fin

    // --- Compensation adaptative (`PullMode::Adaptive`, AdaptivePullCompensation niveau 1) ---
    // Vrai : la pull latérale de base est calculée STATION PAR STATION (largeur, courbure,
    // extrémités, jonctions, variation de largeur, lissage) au lieu de `pull_compensation`
    // (ignoré). `pull_left`/`pull_right` et leurs parts proportionnelles restent additifs.
    bool adaptive_pull{false};
    AdaptiveSatinModel adaptive_model{};
};

// Une passe de couture (polyligne) — sous-couche ou trajet.
struct SatinPass {
    std::vector<Vec2um> points;
};

// Résultat d'une génération satin : sous-couches (dans l'ordre) + couche
// supérieure. Chaque passe est distincte (affichable/analysable séparément).
struct SatinResult {
    std::vector<SatinPass> underlays; // center, edge A, edge B, zigzag (selon config)
    std::vector<Vec2um> satin;        // points du zigzag principal
    // Fin (exclusive) de chaque traversée satin dans la séquence de points.
    // Permet le fondu multicolore par traversées complètes, y compris lorsque
    // des points de division ont été insérés entre les deux rails.
    std::vector<std::size_t> station_ends;
    double max_width_um{0.0}; // largeur maximale (pour l'avertissement)

    // Indices dans `satin` où le fil doit être LEVÉ (saut) plutôt qu'enchaîné
    // par un point continu depuis le point précédent -- la couture reprend
    // normalement à partir de ce point. Rempli par `fill_satin_columns`
    // quand deux barreaux consécutifs cessent localement de se comporter
    // comme un ruban (viennent de deux bords qui ne sont plus globalement
    // parallèles, ex. le coude intérieur d'une lettre en L/T) : plutôt que
    // de forcer un point continu disproportionné qui traverse visuellement
    // la forme en diagonale, le fil saute -- pratique standard en broderie
    // (cf. les logiciels commerciaux du métier) plutôt qu'un artefact à
    // masquer après coup. Vide dans le cas courant (ruban continu du début
    // à la fin, la grande majorité des colonnes).
    std::vector<std::size_t> jump_before;

    // Compensation effective par station, remplie seulement en mode adaptatif (diagnostic).
    std::vector<SatinPullSample> pull_profile;
};

// Station structurelle d'une colonne satin : un couple (point rail A, point
// rail B) — la « section transversale » de la colonne à cette abscisse, avant
// toute finition cosmétique (terminaisons, points courts, split, compensation
// pull/push, cf. `fill_satin_columns`). Utilisé par `satin_stations` pour
// exposer la correspondance ladder (cf. audit rails 2026-08-01) à des
// consommateurs externes qui ont besoin de la géométrie BRUTE des rails —
// notamment `satin_coverage`, qui compare la surface balayée par ces stations
// à la région source : la compensation pull/les terminaisons effilées
// répondent à des besoins de couture (physique du fil, esthétique), pas à la
// question structurelle « les rails couvrent-ils la forme ? ».
struct SatinStation {
    Vec2um a;           // point sur rail A
    Vec2um b;           // point sur rail B
    bool anchor{false}; // station exacte (barreau), par opposition à interpolée
    // Vrai si cette station est atteinte par un SAUT (aiguille levée) depuis
    // la précédente plutôt qu'un fil continu -- cf. `SatinResult::jump_before`.
    // Aucun quadrilatère de couverture ne doit relier deux stations séparées
    // par un saut : `non_ribbon_interval` a précisément jugé qu'aucune
    // interpolation continue n'a de sens géométrique sur cet intervalle.
    bool jump_before{false};
};

// Correspondance structurelle rail A <-> rail B (ladder + ré-échantillonnage
// médian, cf. audit rails 2026-08-01), SANS aucune des finitions cosmétiques
// appliquées par `fill_satin_columns` (terminaisons, points courts, split,
// compensation pull/push) : la géométrie brute des rails/barreaux, telle
// qu'elle définit la colonne -- utile à un consommateur qui a besoin de la
// forme réelle de la colonne (ex. `satin_coverage`) plutôt que de ce qui sera
// effectivement cousu. `rungs` suit exactement les mêmes règles que
// `fill_satin_columns` : non trié accepté, deux barreaux dont la projection
// avance de moins de la moitié de `density` sur les deux rails sont fusionnés.
// Même contrat de repli que `fill_satin_columns` : moins de 2 barreaux
// utilisables après fusion (ou rails trop courts/dégénérés) -> liste vide,
// l'appelant retombe alors sur `fill_satin`/`default_rungs` selon son besoin.
// `continuous` : aucun saut entre barreaux et rails pris dans le sens donné.
[[nodiscard]] std::vector<SatinStation> satin_stations(const geometry::Path& rail_a,
                                                       const geometry::Path& rail_b,
                                                       const std::vector<SatinRungSeg>& rungs,
                                                       Micrometers density,
                                                       bool continuous = false);

// Génère les points d'une colonne satin à partir de deux rails (polylignes
// ouvertes, censées être orientées dans le même sens : bout 0 <-> bout 0,
// bout N <-> bout N). Fournies tête-bêche, elles sont détectées et l'une des
// deux est ré-orientée en interne (cf. audit rails 2026-08-01) — l'appelant
// n'a pas à s'en soucier, mais orienter correctement en amont reste la voie
// normale (l'heuristique de détection n'est pas une garantie géométrique
// générale). Les rails sont appariés par une correspondance locale monotone,
// puis ré-échantillonnés selon l'avance de la ligne médiane : à chaque station,
// un point sur chaque rail et le fil zigzague d'un bord à l'autre. Densité =
// pas le long de la colonne.
[[nodiscard]] SatinResult fill_satin(const geometry::Path& rail_a, const geometry::Path& rail_b,
                                     const SatinConfig& config);

// Finitions d'une colonne satin à partir de STATIONS déjà calculées (couples
// A/B), indépendamment de la façon dont elles ont été obtenues (appariement de
// rails + barreaux pour `fill_satin_columns`, ou traversées calculées
// directement depuis la région). Applique, dans l'ordre : terminaisons, points
// courts, push, sous-couches (centre, bords, zigzag), puis l'émission du
// zigzag avec compensation pull, split et sauts (`SatinStation::jump_before`).
// Les stations doivent être consécutives le long de la colonne et avoir un côté
// A cohérent (même côté de l'axe) : l'émission est A0,B0,A1,B1,... sans
// alternance. Moins de 2 stations : résultat vide. Comportement strictement
// identique à celui qu'avait `fill_satin_columns` avant cette extraction.
[[nodiscard]] SatinResult finish_satin_stations(const std::vector<SatinStation>& stations,
                                                const SatinConfig& config);

// Génère une colonne satin en respectant des BARREAUX (correspondance par
// sections, cf. auto-satin). Chaque paire de barreaux consécutifs découpe les
// rails en intervalles correspondants, interpolés selon LEUR propre abscisse
// curviligne (rails de longueurs/courbures différentes autorisés). L'espacement
// est mesuré PERPENDICULAIREMENT (avance de la ligne médiane), pas le long d'un
// rail. Les barreaux sont traversés exactement. Séquence L0,R0,L1,R1,…
// déterministe. `rungs` n'a pas besoin d'être trié par l'appelant (chaque
// barreau est une station transversale, pas un élément de séquence — trié en
// interne par position projetée) ; deux barreaux dont la projection sur les
// deux rails est distante de moins de la moitié de `density` sont fusionnés
// (le premier après tri gagne), pour éviter un intervalle dégénéré entre eux.
// Si `rungs` a moins de 2 éléments (ou moins de 2 après fusion), retombe sur
// `fill_satin`.
[[nodiscard]] SatinResult fill_satin_columns(const geometry::Path& rail_a,
                                             const geometry::Path& rail_b,
                                             const std::vector<SatinRungSeg>& rungs,
                                             const SatinConfig& config);

// Génère des barreaux par défaut (correspondance ladder), à l'espacement
// donné, entre deux rails sans barreaux explicites — pour amener un satin créé
// manuellement (deux rails seuls, cf. `rails_from_contour`) sur le MÊME chemin
// de génération que le satin auto (barreaux) : seul `fill_satin_columns`
// implémente l'intégralité de `SatinConfig` (sous-couches de bord/zigzag,
// terminaisons, split, compensation push/pull asymétrique) ; `fill_satin`
// (utilisé quand `rungs` a moins de 2 éléments) n'en implémente qu'un
// sous-ensemble (densité, compensation symétrique, sous-couche centrale) —
// défaut trouvé par revue : l'inspecteur exposait ces réglages pour TOUT
// satin, y compris manuel, sans avertissement ni effet réel sur le résultat
// cousu dans ce cas. Retourne un vecteur vide si les rails sont trop
// courts/dégénérés (l'appelant retombe alors sur `fill_satin`, comportement
// inchangé).
[[nodiscard]] std::vector<SatinRungSeg>
default_rungs(const geometry::Path& rail_a, const geometry::Path& rail_b, Micrometers spacing);

// Découpe un contour fermé en deux rails, coupé aux deux sommets les plus
// éloignés (les « bouts » de la colonne). Convient aux formes allongées.
// Renvoie nullopt si le contour est trop petit.
[[nodiscard]] std::optional<std::pair<geometry::Path, geometry::Path>>
rails_from_contour(const geometry::Path& contour);

} // namespace openstitch::stitch_generation
