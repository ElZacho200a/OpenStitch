// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <numbers>
#include <string>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/embroidery_object.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/document/vector_object.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::autodigitize {

struct AutoOptions {
    Millimeters mm_per_px{25.4 / 96.0};
    Micrometers simplify_tolerance{200};
    // > 0 : contours des formes en courbes de Bézier (voir
    // `vectorization::VectorizeOptions::curve_tolerance`). 0 : polygones.
    Micrometers curve_tolerance{0};
    // Zones de détail (voir `vectorization::VectorizeOptions::detail_mask`) : les régions de détail
    // sont vectorisées plus finement. nullptr = aucune. Le pointeur doit rester valide pendant
    // l'appel.
    const segmentation::DetailMask* detail_mask{nullptr};
    // Largeur maximale d'une bande satinable (voir `satin_bands`). Ignoré
    // tant que `satin_bands` est faux.
    Micrometers satin_max_width{6'000};
    // Aire min (mm²) pour un remplissage ; en dessous, simple contour.
    double min_fill_area_mm2{4.0};
    // Avec `detail_mask` : seuil de remplissage (mm²) des régions de détail, à la place de
    // `min_fill_area_mm2` (si plus petit). Une petite forme de détail (oeil, lettre) est cousue en
    // tatami plutôt qu'en simple contour. 0 ou >= min_fill_area_mm2 : sans effet.
    double detail_min_fill_area_mm2{1.0};
    // Ignore le FOND présumé : la couleur du plus gros morceau segmenté, et
    // TOUTE autre région de cette même couleur exacte (pas seulement ce
    // morceau) -- un fond peut se fragmenter en plusieurs régions disjointes
    // de la même couleur (ex. les zones hors d'un motif rond inscrit dans une
    // image carrée). Particulièrement utile sur une image SANS canal alpha :
    // sans transparence, le fond devient une région opaque comme les autres.
    bool skip_largest_region{false};
    // Avec `skip_largest_region` : n'ignore que les régions de la couleur de fond qui touchent le
    // pourtour de l'image (le fond extérieur). Une région de même couleur enfermée dans le motif
    // (nuage blanc, soleil) reste cousue. Un blanc relié au fond par la quantification fait partie
    // du fond et reste ignoré.
    bool skip_background_outer_only{false};

    // --- Satin sur les bandes (anneaux, rubans, traits épais) ---
    // Vrai : une région ÉTROITE et allongée (largeur moyenne >= 0,8 mm, largeur
    // max <= `satin_max_width`) devient un auto-satin par squelette au lieu d'un
    // tatami -- anneaux et bandes courbes compris. Le satin n'est retenu que si
    // la génération essayée couvre au moins `satin_min_coverage` de la région ;
    // sinon repli sur le tatami (comportement historique). Les disques et formes
    // compactes restent en tatami. Désactivé par défaut.
    bool satin_bands{false};
    double satin_min_coverage{0.9};
    // Avec `satin_bands` : un disque ou une forme compacte (sans trou) dont la
    // largeur ne dépasse pas cette valeur est cousu en satin à cordes parallèles
    // (`AutoSatinParams::compact_axis`), sous les mêmes conditions de couverture.
    // 0 : les formes compactes restent en tatami.
    Micrometers satin_compact_max_width{12'000};
    // HP-ENG-009 : avec `satin_bands`, une forme large ou à trou refusée par les deux voies
    // ci-dessus (anneau > `satin_max_width`, disque ou ellipse > `satin_compact_max_width`) peut
    // être cousue en « satin guidé » (`AutoSatinStrategy::Guided`, ligne centrale automatique)
    // au lieu d'un tatami à angle fixe, SEULEMENT si la mesure `plan_wide_guided_satin` le donne
    // meilleur que ce tatami (bords plus francs, aucun croisement, direction régulière,
    // couverture >= `satin_min_coverage`). Sans effet si `satin_bands` est faux. Actif par défaut
    // car mesuré meilleur sur les anneaux larges (voir `docs/source/auto-numerisation.md`) ; les
    // disques et ellipses pleines gardent le tatami (la mesure ne donne aucun avantage).
    bool satin_wide_guided{true};
    // AUTO-SATIN-01 (expérimental, désactivé par défaut) : avec `satin_bands`, une bande ou une
    // forme compacte retenue pour le satin n'est plus cousue par le PREMIER squelette qui couvre,
    // mais par le meilleur candidat admissible parmi le squelette (normal ou compact), l'axe médian
    // vectoriel et le balayage parallèle, tous réellement générés et mesurés
    // (`auto_satin::measure_result`). Éliminatoires : génération refusée, couverture <
    // `satin_min_coverage`, traversées qui se croisent, traversée plus longue que la largeur
    // maximale d'un satin. Score : couverture, puis colonnes et épaisseur du zigzag par case de
    // 1 mm ; à score égal (écart < 1 point), l'ordre historique (squelette d'abord) l'emporte.
    // Faux : comportement historique inchangé.
    bool satin_compare{false};
    // Avec `satin_compare` : longueur maximale d'une traversée de satin. Au-delà, le fil accroche
    // et se détend : le candidat est éliminé (la forme repasse au satin guidé large ou au tatami).
    Micrometers satin_compare_max_stitch{10'000};
    // Largeur inscrite maximale d'une forme candidate au satin guidé large.
    Micrometers satin_wide_max_width{40'000};

    // --- Remplissages tatami (Lot B, audit marine plein cadre 2026-09-22) ---
    // Réglages appliqués aux tatami CRÉÉS par l'auto-numérisation, jamais aux
    // valeurs par défaut de `document::TatamiParams` (projets .osp existants
    // et objets manuels inchangés). Avant : tout à 0°, sans sous-couche.
    //
    // Orientation des rangées selon l'axe principal de la région (moments
    // d'inertie, `geometry::principal_axis`).
    bool auto_fill_angle{true};
    // Anisotropie (rapport des moments principaux) sous laquelle la forme est
    // jugée quasi isotrope : son axe n'a pas de sens stable, on prend
    // `isotropic_fill_angle`.
    double fill_isotropy_ratio{1.3};
    Angle isotropic_fill_angle{std::numbers::pi / 4.0}; // 45°
    // Deux tatami voisins (régions adjacentes) ne doivent pas avoir des
    // rangées presque parallèles (la frontière disparaît à l'œil) : la plus
    // petite des deux est décalée par pas de `fill_angle_search_step`.
    Angle min_neighbor_fill_angle_gap{std::numbers::pi / 9.0}; // 20°
    Angle fill_angle_search_step{std::numbers::pi / 36.0};     // 5°
    // Sous-couche selon l'aire nette de l'objet : aucune en dessous de
    // `underlay_edge_min_area_mm2`, contour seul jusqu'à
    // `underlay_parallel_min_area_mm2`, contour + rangées perpendiculaires
    // au-delà.
    bool auto_fill_underlay{true};
    double underlay_edge_min_area_mm2{20.0};
    double underlay_parallel_min_area_mm2{100.0};
    // Lot F : liaisons cousues cachées (underpath) plutôt que des sauts entre
    // les composantes de rangées d'un même tatami.
    bool fill_hidden_underpath{true};
    // HP-ENG-001.b : les tatamis et auto-satins créés reçoivent la compensation du tirage
    // AUTOMATIQUE (`PullMode::Auto`) : le moteur calcule le dépassement des rangées / la largeur
    // de colonne à la génération, sans réglage manuel. Faux = `Manual` à 0 (comportement
    // antérieur : zones voisines trop espacées après broderie).
    bool auto_pull_compensation{true};

    // --- Chevauchement et ordre (Lot C) ---
    // Débord de chaque tatami sur ses voisins BRODÉS, uniquement le long des
    // bords partagés. DÉSACTIVÉ PAR DÉFAUT (0) : la surface élargie était portée par
    // l'objet vectoriel lui-même, si bien que tout autre type de points créé ensuite sur
    // cette région (satin, contour, remplissage directionnel) débordait de sa zone
    // (+14 à +57 % d'aire mesurés). Les contours restent ceux de la segmentation ;
    // une valeur > 0 réactive le comportement historique (le paramètre `inset` des
    // tatamis voisins passe alors à 0).
    Micrometers fill_overlap{0};
    // Avec `fill_overlap` : le débord ne passe que SOUS les voisins cousus après. Le bord visible
    // d'une zone est alors celui de l'image, au lieu de gonfler la zone cousue en dernier.
    bool overlap_under_later{false};
    // Retrait du bord de chaque tatami créé (`TatamiParams::inset`). 0,2 mm par défaut, comme
    // `TatamiParams` : deux zones voisines laissent alors ~0,4 mm de vide (filet clair visible).
    // 0 ferme ces interstices (mesuré sur le navire : non-couvert 0,366 -> 0,325, +16 % de
    // points, coupes inchangées) ; sans effet sur les objets existants ni manuels.
    Micrometers fill_inset{200};
    // Ordre de couture du résultat en « couches » (`optimization::
    // OrderStrategy::LayeredColorThenProximity`) : grandes zones de fond
    // d'abord, détails posés dessus ensuite, couleurs toujours regroupées.
    // Les objets issus d'une meme couleur restent contigus (routage).
    bool order_by_layers{true};
    double layer_large_area_ratio{0.25};

    // --- Fragments (Lot D) ---
    // Nettoyage d'une copie de travail de la segmentation avant numérisation.
    // Isthmes et lamelles plus étroits que cette largeur (ouverture
    // morphologique) rendus à la région voisine. 0 = désactivé (défaut) : l'ouverture
    // arrondit les coins et découpe les réseaux de lignes fines (contours d'un dessin au
    // trait : 62 morceaux et -34 % de surface au lieu d'une pièce à 97 trous), donc le
    // vecteur obtenu différait de `vectorize_region` appliqué à la même région.
    double min_feature_width_mm{0.0};
    // Régions plus petites que cette aire fusionnées avec la voisine de plus
    // longue frontière (jamais avec le fond ignoré). Seules les régions sans
    // autre voisine restent, et deviennent un contour (sous
    // `min_fill_area_mm2`). Aire mesurée comme celle du polygone vectorisé
    // (demi-pixel perdu le long des frontières, cf. merge_small_regions).
    // 0 = désactivé.
    double min_region_area_mm2{3.0};
    // Nettoyage des îlots : les régions plus petites que cette aire (mm²) sont fusionnées dans la
    // voisine de COULEUR la plus proche (CIELAB), et non de plus longue frontière -- les petits
    // morceaux collés à un grand aplat y retournent au lieu de former des enclaves. Passe faite
    // AVANT `min_region_area_mm2`. `island_max_delta_e` > 0 refuse une voisine plus éloignée que
    // cet écart (ΔE76) ; 0 = pas de limite. 0 mm² = désactivé (défaut : sortie inchangée).
    double island_area_mm2{0.0};
    double island_max_delta_e{0.0};

    // --- Palette de fils (HP-THR-011) ---
    // Limite du nombre de COULEURS (donc de fils) du résultat : les couleurs de
    // régions les plus proches sont fusionnées (CIEDE2000, la plus grosse région
    // garde sa teinte) jusqu'à n'en garder que `max_threads`. Le fond ignoré ne
    // compte pas. 0 = pas de limite (comportement historique).
    std::size_t max_threads{0};
    // HP-AUTO-007 : fusion automatique des couleurs proches en fin de segmentation (ΔE2000 <=
    // cette valeur, ex. 6) ; 0 = désactivée (défaut, sortie inchangée). Les régions voisines
    // devenues de même couleur (ici comme avec `max_threads`, HP-AUTO-020) sont refusionnées.
    double merge_color_distance{0.0};
    // HP-AUTO-010 : les tatamis créés ne cousent pas sous les objets posés après (HP-ENG-011,
    // `EmbroideryObject::knockout`). Faux (défaut) : sortie inchangée.
    bool remove_overlaps{false};
};

// Mode « bloc uni » : le résultat doit former une seule pièce où seules les couleurs changent,
// sans jamais laisser voir le tissu entre deux zones voisines. Règle `fill_overlap` à au moins
// `overlap_mm` (les tatami débordent sous leurs voisins brodés ; le bord extérieur et le fond
// ignoré gardent le retrait) et relève `min_region_area_mm2` à au moins `min_fill_area_mm2` :
// une région fusionnée dans sa voisine ne laisse pas de trou, alors qu'un petit contour oui.
// Jamais de réglage à la baisse : une valeur déjà plus grande est conservée.
// 0,5 mm par défaut : en dessous d'environ un pixel d'image (0,3 mm sur une illustration de 300
// mm), le débord fragmente les remplissages (mesuré : 0,15 mm -> 25 000 sauts, 0,3 mm -> 8 500, 0,5
// mm -> 1 100 pour 1 900 sans l'option).
void apply_solid_block(AutoOptions& options, double overlap_mm = 0.5);

// Débord des tatamis sous leurs voisins brodés, sur un projet DÉJÀ converti (bouton « Convertir »,
// opération `overlap_fills`) : même règle que `fill_overlap` dans l'autonumérisation. Pour chaque
// tatami issu d'une région de l'image active : nouveau contour de sa forme = (forme rentrée de son
// `inset`) ∪ (bande de ±overlap sur les frontières partagées) ; l'appelant pose ensuite `inset` =
// 0. Les bords extérieurs et le contact avec le fond non brodé gardent le retrait. Un tatami dont
// `inset` vaut déjà 0 est sauté (idempotent) ; verrouillés ignorés. Ne modifie pas le projet.
struct FillOverlapChange {
    ObjectId vector;
    ObjectId embroidery;
    std::vector<geometry::PathSet> paths;
};
[[nodiscard]] std::vector<FillOverlapChange> plan_fill_overlap(const document::Project& project,
                                                               Micrometers overlap);

// Objets produits par l'autonumérisation : toujours EDITABLES (§13). Le type
// de chaque objet est choisi par la taille de sa region : tatami pour les zones
// remplissables, contour pour les petites regions.
struct AutoResult {
    std::vector<document::VectorObject> vectors;
    std::vector<document::EmbroideryObject> embroideries;
    // Avertissements non bloquants reportes a l'appelant (fragments ignores,
    // garde-fous des contours, etc.).
    std::vector<std::string> warnings;
};

// Construit les objets à partir d'une segmentation. Les identifiants sont
// alloués via `ids` (le générateur du document), donc jamais réutilisés.
[[nodiscard]] Result<AutoResult> auto_digitize(const segmentation::Segmentation& seg,
                                               IdGenerator<ObjectId>& ids,
                                               const AutoOptions& options);

// Même classification AutoChoice (tatami/contour selon la taille) et
// même moteur de construction que `auto_digitize`, mais à partir d'objets
// vectoriels DÉJÀ existants -- typiquement un import SVG direct
// (`formats::read_svg_file`), qui produit directement des `VectorObject`
// sans jamais passer par image/segmentation/vectorisation. `AutoResult::
// vectors` ne contient donc PAS les objets d'entrée (déjà dans le document
// de l'appelant). Une ligne ouverte (`document::is_open_line`) devient un point droit simple,
// ajouté après les surfaces du lot.
[[nodiscard]] Result<AutoResult>
auto_digitize_vectors(const std::vector<document::VectorObject>& vectors,
                      IdGenerator<ObjectId>& ids, const AutoOptions& options);

// `satin_params_from_column`, `BuiltSatinSection`, `SatinBuildReport` et
// `build_satin_sections` vivaient ici jusqu'au 2026-08-17 (§4 de la mission
// de durcissement du contrat SatinPlanner) : cet adaptateur generique
// (`SatinPlan` -> sections satin editables) ne dependait d'AUCUNE primitive
// d'auto-classification d'image, ce qui forçait pourtant tout appelant
// (notamment les creations satin manuelles du desktop) a lier ce module
// entier -- accident historique, corrige par le deplacement vers
// `openstitch::satin_planning` (`openstitch/satin_planning/satin_sections.hpp`,
// inclus par `autodigitize.cpp`, jamais par ce header -- ce module reste un
// simple appelant, sans raison d'exposer ce type a SES propres consommateurs).
// L'auto-broderie n'appelle plus ce planner : satin manuel uniquement.

} // namespace openstitch::autodigitize
