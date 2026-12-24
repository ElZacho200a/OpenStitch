// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/segmentation/fine_structures.hpp"
#include "openstitch/segmentation/palette.hpp"

namespace openstitch::segmentation {

inline constexpr auto kTransparentImage = "E_SEGMENT_TRANSPARENT_IMAGE";

// Une région connexe issue de la quantification. Deux régions distinctes
// restent distinctes même si elles partagent la même couleur (§4.3).
struct Region {
    RegionId id;
    std::array<std::uint8_t, 3> rgb{}; // couleur représentative
    std::size_t pixel_count{0};
};

// Carte de régions d'une image.
// - labels[y*width+x] : 0 = fond (pixels transparents), sinon slot+1 ;
// - region_slots[slot] : la région, ou nullopt si elle a été fusionnée/supprimée.
// Les region_slots ne sont JAMAIS réutilisés : RegionId (= slot+1) est stable
// pendant toute la vie de la segmentation.
struct Segmentation {
    int width{0};
    int height{0};
    std::vector<std::uint32_t> labels;
    std::vector<std::optional<Region>> region_slots;

    [[nodiscard]] const Region* find(RegionId id) const;
    [[nodiscard]] Region* find(RegionId id);
    [[nodiscard]] std::size_t region_count() const;
};

// Carte « détail / aplat » peinte par l'utilisateur, à la taille de l'image de travail :
// 0 = aplat (lissage et nettoyage forts), 255 = détail (on préserve les petites formes), les
// valeurs intermédiaires (bord doux du pinceau) mélangent les deux réglages.
struct DetailMask {
    int width{0};
    int height{0};
    std::vector<std::uint8_t> weights; // width*height octets, ligne par ligne

    [[nodiscard]] bool empty() const { return weights.empty(); }
    [[nodiscard]] bool matches(int w, int h) const {
        return width == w && height == h &&
               weights.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    }
    [[nodiscard]] bool any_detail() const;
    bool operator==(const DetailMask&) const = default;
};

// Un pixel modifié par un coup de pinceau : indice et ancienne valeur (annulation).
struct DetailMaskChange {
    std::uint32_t index{0};
    std::uint8_t before{0};
};

// Peint un disque de rayon `radius_px` centré en (cx, cy) avec la valeur `value` (0 = gomme,
// 255 = détail). `hardness` dans [0,1] : 1 = bord franc, 0 = dégradé du centre au bord (peinture
// seulement). Peindre prend le maximum avec l'existant ; la gomme remet à 0 tout le disque. Crée le
// masque (à zéro) s'il n'a pas la taille (width, height). Renvoie les pixels effectivement
// modifiés, dans l'ordre de balayage (déterministe).
std::vector<DetailMaskChange> paint_detail_disc(DetailMask& mask, int width, int height, int cx,
                                                int cy, int radius_px, std::uint8_t value,
                                                double hardness);

// Rétablit les anciennes valeurs d'un coup de pinceau.
void revert_detail_changes(DetailMask& mask, const std::vector<DetailMaskChange>& changes);

// HP-AUTO-015 : pixels de transition des bords flous. Sur un bord anticrénelé ou flouté, les
// pixels de mélange entre deux aplats tombent dans une classe intermédiaire et forment une
// région-liseré de 1 à 2 px le long du bord. Un pixel est « de transition » si (1) sa classe est
// MINCE à cet endroit (il disparaît à l'ouverture morphologique du masque de sa classe par un carré
// de côté `max_width_px` + 1) et (2) sa couleur est un MÉLANGE des classes épaisses présentes
// autour de lui (fenêtre de rayon `max_width_px` + 1) : distance Lab au segment [centre a, centre
// b] (ou au centre d'une seule voisine) <= `max_delta_e`. Il rejoint alors l'extrémité la plus
// proche en ΔE (la voisine dominante dans le mélange). Un trait fin d'une autre couleur (rouge
// entre blanc et bleu) n'est pas un mélange : il reste. Les pixels protégés par
// `fine_structures` ne sont jamais réaffectés.
struct TransitionPixelOptions {
    int max_width_px{2};      // largeur maximale d'un liseré (1..8)
    double max_delta_e{12.0}; // écart toléré au mélange (ΔE76)
};

// HP-AUTO-016 : frange alpha. Sans cette option, un pixel d'alpha < `alpha_threshold` est du fond
// et la couleur des pixels semi-transparents (souvent assombrie par la prémultiplication ou mêlée
// au fond d'export) est quantifiée telle quelle : liserés sombres, trous et bandes vides le long
// des coutures. Avec cette option :
// - un pixel d'alpha >= `min_alpha` situé dans un interstice de l'opaque (fermeture morphologique
//   du masque `alpha >= alpha_threshold` par un carré couvrant `max_gap_px`) est rattaché à la
//   forme : couture semi-transparente entre deux aplats, rayure translucide dans une forme ;
// - la silhouette extérieure ne grossit pas (la fermeture ne comble que les creux étroits) ;
// - les pixels d'alpha < `solid_alpha` ne servent pas à la quantification ; ils prennent, de proche
//   en proche (au plus `max_fringe_px` pas, 8-voisinage, vote majoritaire, égalité -> plus petit
//   indice de classe), la classe de leurs voisins pleins. Au-delà, leur propre couleur décide.
struct AlphaFringeOptions {
    std::uint8_t min_alpha{16};    // en dessous : toujours du fond, même dans un interstice
    std::uint8_t solid_alpha{240}; // à partir de : pixel plein, quantifié sur sa propre couleur
    int max_gap_px{3};             // largeur des interstices comblés (0 = aucun)
    int max_fringe_px{4};          // portée du rattachement aux voisins pleins
};

struct SegmentationOptions {
    int max_colors{8};     // 2..64
    int min_region_px{16}; // régions plus petites absorbées par leur voisine
    // Lissage optionnel des frontières : après l'affectation initiale
    // pixel-à-pixel (au plus proche centre Lab, intrinsèquement bruitée —
    // effet « poivre et sel » sur les photos/dégradés/artefacts JPEG),
    // chaque pixel opaque est réaffecté à la couleur majoritaire dans son
    // voisinage (vote local, fenêtre de côté 2*rayon+1). 0 = désactivé,
    // comportement strictement identique à avant (déterminisme des tests,
    // pipelines existants). Un rayon plus grand donne des formes plus
    // lisses mais efface les détails plus fins que lui.
    int smoothing_radius_px{0};

    // Zones de détail (optionnelles). Sans masque (nullptr) ou sans pixel de détail, le
    // résultat est strictement celui d'avant. Avec un masque, les pixels de détail utilisent
    // `detail_smoothing_radius_px` et `detail_min_region_px` à la place des réglages ci-dessus
    // (mélange pondéré au bord du pinceau pour le lissage ; une région est « détail » si la
    // moyenne du masque sur ses pixels est >= 128). Le masque doit avoir la taille de l'image.
    const DetailMask* detail_mask{nullptr};
    int detail_smoothing_radius_px{0};
    int detail_min_region_px{2};

    // SEG-FINE-01 (expérimental, DÉSACTIVÉ par défaut) : protection des structures fines. Sans
    // valeur, le résultat est strictement celui d'avant (octet pour octet). Avec une valeur, les
    // traits détectés sur l'image non quantifiée (`detect_fine_structures`) sont : (1) affectés à
    // la palette élargie de couleurs rares (au plus `max_extra_colors` centres en plus de
    // `max_colors`, seulement si la couleur du trait est absente de la palette) ; (2) exclus du
    // vote de lissage ; (3) reliés en 8-connexité entre eux (une diagonale d'un pixel reste une
    // seule région) ; (4) jamais absorbés par le nettoyage des petites régions, qui se juge sur la
    // part de pixels protégés (>= 50 %) et non sur la seule aire.
    std::optional<FineStructureOptions> fine_structures{};

    // HP-AUTO-016 : seuil d'opacité (1..255 ; 0 vaut 128). Un pixel d'alpha < `alpha_threshold`
    // est du fond. 128 = comportement historique.
    std::uint8_t alpha_threshold{128};
    // HP-AUTO-016 (DÉSACTIVÉ par défaut) : traitement de la frange semi-transparente, voir
    // `AlphaFringeOptions`. Sans valeur, résultat strictement celui d'avant.
    std::optional<AlphaFringeOptions> alpha_fringe{};
    // HP-AUTO-015 (DÉSACTIVÉ par défaut) : rattachement des pixels de transition des bords flous,
    // voir `TransitionPixelOptions`. Sans valeur, résultat strictement celui d'avant.
    std::optional<TransitionPixelOptions> transition_pixels{};
    // SEG-PALETTE-01 : couleurs épinglées (voir palette.hpp). Vide : chemin automatique, octet
    // pour octet celui d'avant. Sinon : au plus `max_colors` références (erreur au-delà), leurs
    // couleurs sont conservées exactement, les `max_colors - N` places restantes sont complétées
    // automatiquement sans doublon perceptuel, et aucune couleur de trait fin n'est ajoutée
    // au-delà de `max_colors`.
    std::vector<ColorReference> references{};
};

// Quantifie l'image en CIELAB (k-means déterministe) puis extrait les
// composantes connexes (4-connexité). Les pixels d'alpha < `alpha_threshold` (128 par défaut)
// forment le fond (voir aussi `alpha_fringe`).
// Les couleurs rendues sont DÉFINITIVES : une région porte la couleur de sa classe, donc au plus
// `max_colors` teintes exactes (plus `max_extra_colors` avec `fine_structures`). Ne pas les
// remplacer par la moyenne de chaque région : une teinte par région romprait ce plafond et la
// recherche du fond, qui compare des couleurs exactes.
[[nodiscard]] Result<Segmentation> segment(const image::Image& img,
                                           const SegmentationOptions& options);

// Comme `segment`, et renvoie dans `fine_out` (si non nul) la carte des structures fines utilisée
// pour la protection (vide si `options.fine_structures` n'a pas de valeur).
[[nodiscard]] Result<Segmentation>
segment(const image::Image& img, const SegmentationOptions& options, FineStructureMap* fine_out);

[[nodiscard]] std::optional<RegionId> region_at(const Segmentation& seg, int x, int y);

// Fusionne `absorb` dans `keep` (la couleur de `keep` est conservée).
// Renvoie les indices de pixels réétiquetés — nécessaires à l'annulation.
[[nodiscard]] Result<std::vector<std::uint32_t>> merge_regions(Segmentation& seg, RegionId keep,
                                                               RegionId absorb);

// Vrai si `id` couvre plusieurs composantes connexes (4-connexité) — contrôle en LECTURE SEULE à
// faire avant de proposer/exécuter `split_region`, pour ne jamais empiler une commande sans effet.
// Faux (pas une erreur) si la région n'existe pas.
[[nodiscard]] bool region_has_multiple_components(const Segmentation& seg, RegionId id);

// Sépare une région en ses composantes connexes (4-connexité, inverse de `merge_regions` quand la
// fusion portait sur des régions non adjacentes) : si elle n'en a qu'une, refuse (rien à séparer :
// vérifier `region_has_multiple_components` avant d'appeler). Les nouvelles régions gardent la
// couleur d'origine ; la plus grande composante garde `id`, les autres reçoivent des identifiants
// neufs (jamais réutilisés). Renvoie tous les identifiants après séparation (`id` toujours en
// premier), plus grande composante d'abord.
[[nodiscard]] Result<std::vector<RegionId>> split_region(Segmentation& seg, RegionId id);

// Supprime une région en l'absorbant dans sa voisine majoritaire (choix
// déterministe), ou dans le fond si elle n'a aucune voisine.
// Renvoie {absorbeur (invalide = fond), indices réétiquetés}.
[[nodiscard]] Result<std::pair<RegionId, std::vector<std::uint32_t>>>
remove_region(Segmentation& seg, RegionId id);

// Change la couleur représentative. Renvoie l'ancienne couleur.
[[nodiscard]] Result<std::array<std::uint8_t, 3>> recolor_region(Segmentation& seg, RegionId id,
                                                                 std::array<std::uint8_t, 3> rgb);

// Clarté CIELAB L* (0 = noir, 100 = blanc, illuminant D65) d'une couleur
// sRGB 8 bits. Calcul analytique, sans OpenCV : réutilisable par tout
// appelant qui doit juger si une couleur est « claire ».
[[nodiscard]] double cielab_lightness(std::array<std::uint8_t, 3> rgb);

// Frontière partagée entre deux régions : `length` = nombre d'arêtes de
// pixels communes (4-connexité), donc une longueur en pixels. `a < b`.
struct RegionBorder {
    RegionId a;
    RegionId b;
    std::size_t length{0};

    bool operator==(const RegionBorder&) const = default;
};

// Toutes les frontières entre régions vivantes (le fond transparent, label
// 0, n'est jamais une région), triées par (a, b) -- déterministe. Base des
// règles de voisinage de l'auto-numérisation (angles, chevauchement,
// fusion des fragments).
[[nodiscard]] std::vector<RegionBorder> region_adjacency(const Segmentation& seg);

// Nettoyage des fragments avant auto-numérisation (Lot D, audit marine) --
// sur une COPIE de travail : les régions de l'utilisateur ne sont pas
// modifiées par ces fonctions quand l'appelant travaille sur une copie.
//
// Ouverture morphologique (noyau elliptique de `min_width_px` de diamètre)
// région par région : les isthmes et lamelles plus étroits que ce diamètre
// sont retirés de leur région et rendus, de proche en proche, à la région
// VOISINE majoritaire (4-connexité, égalité -> plus petit label). Une partie
// retirée qui ne touche aucune autre région (lamelle isolée dans le vide)
// reste à sa région d'origine. Une région entièrement retirée disparaît.
// `min_width_px` < 2 : sans effet. Renvoie le nombre de pixels réaffectés.
// Déterministe.
std::size_t remove_thin_parts(Segmentation& seg, int min_width_px);

// Couche de traits (HP-AUTO-005) : même ouverture morphologique que `remove_thin_parts`, mais
// SANS modifier la segmentation : renvoie le masque (1 = pixel d'une partie plus étroite que
// `min_width_px`) des seules régions pour lesquelles `include` est vrai (toutes si `include` est
// vide). Vide si `min_width_px` < 2. Déterministe.
[[nodiscard]] std::vector<char> thin_part_mask(const Segmentation& seg, int min_width_px,
                                               const std::function<bool(const Region&)>& include);

// Traits sombres lus sur l'IMAGE (HP-AUTO-005), pas sur les régions quantifiées : un trait fin
// anti-crénelé est découpé et mélangé aux voisines par la quantification, alors que sur l'image il
// reste continu. Renvoie le masque (1 = pixel opaque de clarté L* <= `max_lightness` appartenant à
// une partie plus étroite que `min_width_px` de l'ensemble des pixels sombres) ; `mean_rgb` reçoit
// la couleur moyenne des pixels du masque. Vide si `min_width_px` < 2. Déterministe.
[[nodiscard]] std::vector<char> dark_thin_mask(const image::Image& img, double max_lightness,
                                               int min_width_px,
                                               std::array<std::uint8_t, 3>* mean_rgb = nullptr);

// Traits par CONTRASTE LOCAL (lignes ouvertes, lot 2) : un pixel opaque appartient à un trait s'il
// est plus sombre d'au moins `min_contrast` (en clarté CIELAB L*) que la fermeture morphologique
// de l'image (disque de diamètre `min_width_px`), c'est-à-dire que son voisinage clair le plus
// proche — le « chapeau haut-de-forme noir ». Indépendant de la couleur absolue : un barreau bleu
// marine sur un fond crème, un treillis brun sur du beige, un hauban noir sur le ciel. Les
// structures plus larges que `min_width_px` (aplats, nuages) ne sont jamais prises. Les pixels
// transparents (alpha < 128) ne comptent ni comme trait ni comme fond clair. Déterministe.
[[nodiscard]] std::vector<char> contrast_thin_mask(const image::Image& img, int min_width_px,
                                                   double min_contrast);

// Rend les pixels du masque à leurs régions VOISINES (vote 4-connexe, passes synchrones, jamais
// la région d'origine du pixel). Si `leftover_to_background`, un pixel sans voisine passe au fond
// (label 0) ; sinon il garde son label. Recompte les pixels ; une région vidée disparaît.
// Renvoie le nombre de pixels réaffectés à une voisine.
std::size_t reassign_to_neighbours(Segmentation& seg, std::vector<char> pending,
                                   bool leftover_to_background);

// Fusionne chaque région de moins de `min_px` pixels avec la voisine qui
// partage la plus longue frontière (égalité -> plus petit identifiant), en
// traitant toujours la plus petite région restante d'abord ; la région
// absorbante garde sa couleur. Une région dont la couleur vaut `excluded`
// (fond ignoré) n'absorbe jamais : un fragment qui n'a pas d'autre voisine
// reste tel quel (isolé au milieu du fond). Renvoie le nombre de fusions.
// Déterministe.
//
// `boundary_weight` : la taille comparée à `min_px` est « pixels −
// boundary_weight × (longueur de frontière avec les autres régions − 2) ». La
// vectorisation trace les contours par les centres des pixels de bord : le
// polygone perd ~½ pixel par arête de frontière, et c'est son aire qui
// décide du type de point. 0,5 aligne donc le seuil sur l'aire vectorisée
// (audit marine : des régions de 3 mm² en pixels donnaient des contours de
// 2,5 mm²).
//
// `target` : voisine qui absorbe. `LongestBorder` (défaut) : la plus longue frontière commune.
// `ClosestColour` (nettoyage des îlots) : la voisine de couleur la plus proche en CIELAB (écart
// ΔE76), égalité -> frontière la plus longue puis plus petit identifiant ; `max_delta_e` > 0 refuse
// toute voisine plus éloignée (l'îlot reste alors tel quel), 0 = pas de limite.
enum class MergeTarget { LongestBorder, ClosestColour };

// `detail_mask` (optionnel, à la taille de la segmentation, sinon ignoré) : une région dont la
// moyenne du masque est >= 128 est comparée à `detail_min_px` (si plus petit que `min_px`) au lieu
// de `min_px` -- les petites formes de détail ne sont pas absorbées.
std::size_t merge_small_regions(Segmentation& seg, std::size_t min_px,
                                std::optional<std::array<std::uint8_t, 3>> excluded = {},
                                double boundary_weight = 0.0,
                                MergeTarget target = MergeTarget::LongestBorder,
                                double max_delta_e = 0.0, const DetailMask* detail_mask = nullptr,
                                std::size_t detail_min_px = 0);

// Nettoyage complet : après l'appel, plus aucune région de moins de `min_px` pixels. Chacune va
// dans la voisine de couleur la plus proche si l'écart est d'au plus `close_delta_e`, sinon dans
// celle qui partage la plus longue frontière. Une région sans voisine (seule dans le vide) est
// supprimée : ses pixels passent au label 0. Déterministe.
struct SmallRegionCleanup {
    std::size_t merged{0};
    std::size_t removed{0};
};
SmallRegionCleanup clear_small_regions(Segmentation& seg, std::size_t min_px, double close_delta_e);

// Écart de couleur CIELAB (ΔE76, illuminant D65) entre deux couleurs sRGB 8 bits.
[[nodiscard]] double cielab_delta_e(std::array<std::uint8_t, 3> a, std::array<std::uint8_t, 3> b);

// Seuils de la recommandation « ignorer le fond » (§ Lot A, audit marine).
struct BackgroundCandidateOptions {
    double min_lightness{90.0}; // L* au-dessus duquel la couleur est jugée quasi blanche
    int min_sides_touched{3};   // nombre minimal de bords de l'image touchés (sur 4)
    // Fond COLORÉ (papier beige, tissu, aplat) : une couleur, même sombre, qui occupe au moins
    // cette part du pourtour de l'image ET touche les quatre bords encadre le motif -- un ciel ou
    // une mer plein cadre ne remplit jamais le pourtour entier. > 1 : désactivé.
    double min_border_ratio{0.85};
};

// Fond présumé d'une image opaque : la couleur de la plus grande région
// (même critère que `autodigitize::AutoOptions::skip_largest_region`, qui
// exclut ensuite TOUTES les régions de cette couleur exacte). Les mesures
// portent donc sur l'ensemble des régions de cette couleur, pas seulement
// sur le plus gros morceau.
struct BackgroundCandidate {
    RegionId region; // plus grande région (la candidate)
    std::array<std::uint8_t, 3> rgb{};
    double area_ratio{0.0};   // part de l'image (0..1) couverte par cette couleur
    double lightness{0.0};    // L* CIELAB de la couleur
    int sides_touched{0};     // bords de l'image touchés (0..4)
    double border_ratio{0.0}; // part du pourtour de l'image (0..1) occupée par cette couleur
    // Vrai pour un fond quasi blanc qui encadre le motif, ou pour une couleur quelconque qui
    // occupe presque tout le pourtour (`min_border_ratio`) : sur une
    // image plein cadre, la plus grande région est un vrai élément du motif
    // (ciel, mer...) et ne doit JAMAIS être ignorée par défaut.
    bool recommended{false};
};

// Candidate au rôle de fond, ou nullopt si la segmentation est vide.
// Déterministe : à pixel_count égal, le plus petit identifiant l'emporte.
[[nodiscard]] std::optional<BackgroundCandidate>
background_candidate(const Segmentation& seg, const BackgroundCandidateOptions& options = {});

// Carte des régions en RGBA (fond transparent) ; la région `highlight`
// est éclaircie pour matérialiser la sélection.
[[nodiscard]] image::Image render_map(const Segmentation& seg,
                                      std::optional<RegionId> highlight = {});

// --- Aides de sélection et d'édition par groupes de régions (ergonomie de la segmentation) ---

// Toutes les régions vivantes, par identifiant croissant.
[[nodiscard]] std::vector<RegionId> all_regions(const Segmentation& seg);

// Régions vivantes dont la couleur représentative vaut exactement `rgb`, par identifiant
// croissant (« sélectionner tout ce qui a cette couleur »).
[[nodiscard]] std::vector<RegionId> regions_with_color(const Segmentation& seg,
                                                       std::array<std::uint8_t, 3> rgb);

// Régions vivantes ayant au moins un pixel sur le pourtour de l'image, par identifiant croissant.
// Sert à distinguer le fond EXTÉRIEUR (relié aux bords) d'une région de même couleur enfermée dans
// le motif (nuage blanc, soleil).
[[nodiscard]] std::vector<RegionId> border_touching_regions(const Segmentation& seg);

// Voisines de `id` (4-connexité), de la frontière commune la plus longue à la plus courte
// (égalité -> plus petit identifiant). Le fond n'est jamais une voisine.
[[nodiscard]] std::vector<RegionId> neighbors_of(const Segmentation& seg, RegionId id);

// Régions ayant au moins un pixel dans le rectangle [x0, x1] × [y0, y1] (bornes incluses, les
// coordonnées sont ramenées à l'image), par identifiant croissant (sélection au cadre).
[[nodiscard]] std::vector<RegionId> regions_in_rect(const Segmentation& seg, int x0, int y0, int x1,
                                                    int y1);

// Couleur moyenne, dans `original` (image de la même taille que la segmentation), des pixels de
// la région : permet de rendre à une région recolorée sa couleur d'origine.
[[nodiscard]] Result<std::array<std::uint8_t, 3>>
region_mean_color(const Segmentation& seg, const image::Image& original, RegionId id);

// Donne à chaque région vivante sa couleur moyenne dans `original`, en UNE passe sur l'image
// (même valeur que `region_mean_color` région par région, qui relit toute l'image à chaque appel :
// O(régions x pixels)). Sans effet si `original` n'a pas la taille de la segmentation.
void assign_region_mean_colors(Segmentation& seg, const image::Image& original);

// Comme `render_map`, avec plusieurs régions éclaircies (sélection multiple).
[[nodiscard]] image::Image render_map_multi(const Segmentation& seg,
                                            const std::vector<RegionId>& highlights);

} // namespace openstitch::segmentation
