// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <optional>

#include "openstitch/core/units.hpp"

namespace openstitch::document {

// Type de point d'arrêt (mêmes valeurs/ordre que `stitch_generation::LockType`).
enum class LockStitch { None, BackAndForth, Triangle, MicroZigzag };

// HP-SEQ-006.a -- ponts cachés : une coupe entre deux tracés est remplacée par un saut sans
// coupe ou par un trajet cousu quand ce trajet est PROUVÉ recouvert par des points de couche
// supérieure cousus plus tard (preuve calculée sur la séquence, jamais sur les objets). Passe
// finale de `finish_sequence` : aucun objet n'est réordonné. Activé par défaut depuis le
// 2026-11-20 (−29 % de coupes sur un corpus de 13 projets réels, voir
// `docs/veille-reduction-coupes-2026-10.md` §8) pour un NOUVEAU projet. Un projet déjà
// enregistré produit toujours le même fichier machine : sa valeur est relue telle quelle, et un
// projet antérieur au 2026-10-13 (sans la clé) reste sans ponts.
struct HiddenTravel {
    bool enabled{true};
    // Écart (distance directe) jusqu'auquel un saut recouvert reste un simple saut, sans coupe
    // ni point d'arrêt. 0 : jamais de saut sans coupe.
    Micrometers max_hidden_jump{2'000};
    // Longueur maximale du trajet cousu (mesurée le long du chemin).
    Micrometers max_bridge_length{50'000};
    // Longueur des points du trajet cousu.
    Micrometers bridge_stitch_length{2'500};
    // Largeur de fil supposée de la couche qui recouvre, et marge de sécurité ajoutée de chaque
    // côté du trajet : le trajet doit rester à plus de (largeur/2 + marge) de toute zone non
    // recouverte.
    Micrometers cover_thread_width{400};
    Micrometers cover_margin{150};
    // « Optimiser les trajets » : trois niveaux, tous appliqués en toute fin, sans jamais modifier
    // la couche supérieure (remplissage, satin visible) ni l'ordre des objets.
    //  1. entre deux objets : pont caché si le trajet est recouvert plus tard ;
    //  2. à l'intérieur d'un objet : liens sous-couche <-> remplissage cachés par le remplissage ;
    //  3. ordre et sens des passes de sous-couche d'un même objet (invisible : sous le
    //  remplissage).
    bool between_objects{true};
    bool within_object{true};
    bool reorder_underlay{true};
    // Mode avancé, plus invasif (désactivé par défaut) : réordonner les régions d'une MÊME couleur
    // pour raccourcir les déplacements. L'ordre relatif de deux régions dont les emprises se
    // touchent est conservé, les régions verrouillées restent en place, aucune région n'est
    // modifiée ni retournée. Appliqué avant les autres niveaux.
    bool reorder_regions{false};
    // HP-SEQ-006.b -- une surface déjà cousue plus tôt avec le MÊME fil compte aussi comme cachée
    // (le fil de liaison s'y confond ; léger relief possible). Désactivé par défaut.
    bool allow_same_color_surface{false};
    // Débord orienté (0 = désactivé, défaut) : chaque tatami / remplissage directionnel déborde de
    // cette distance, le long des frontières communes, UNIQUEMENT sous les remplissages opaques
    // cousus après lui. Le débord est donc toujours caché (jamais posé sur une zone déjà cousue ni
    // vers le tissu nu) et offre aux ponts une surface recouverte plus tard. Sans effet si
    // `enabled` est faux ou si `between_objects` l'est.
    Micrometers underlap{0};

    bool operator==(const HiddenTravel&) const = default;
};

// HP-SEQ-009 -- finitions de vitesse : moins de points, de sauts et de coupes sans changer ce qui
// se voit. Tout est désactivé par défaut (0 / faux) : un projet existant garde le même fichier
// machine. Posées en général par le plan « Vitesse maximale » (`project_ops::plan_speed`), qui ne
// garde que celles qui font réellement gagner du temps sur le motif. Jamais appliquées à un point
// retouché à la main (passe `Manual`) ni à un verrou (passe `Lock`).
struct SpeedFinishing {
    // Tracé plus court que cette longueur de fil : point d'arrêt d'une seule passe. 0 = jamais.
    Micrometers short_run_single_lock{0};
    // Écart de même fil jusqu'à cette distance : un point droit remplace le saut ou la coupe. 0 =
    // jamais. Plage [0 ; 2] mm ; 0,8 mm reste de l'ordre d'une ou deux largeurs de fil.
    Micrometers direct_link{0};
    // Points alignés d'une passe cachée (sous-couche, trajet) réunis jusqu'à cette longueur. 0 =
    // jamais. Plage [0 ; 7] mm.
    Micrometers hidden_max_stitch{0};
    // Points alignés d'un contour au point droit réunis jusqu'à cette longueur ; les courbes
    // gardent leurs points. 0 = jamais. Plage [0 ; 7] mm.
    Micrometers straight_max_stitch{0};
    // Passe de sous-couche isolée plus courte que cette longueur de fil : non cousue. 0 = jamais.
    Micrometers min_underlay_run{0};
    // Îlot visible isolé plus court que cette longueur de fil : non cousu, sauf si c'est tout ce
    // que coud l'objet, s'il s'étend sur plus de la moitié de cette valeur (un trait se voit) ou
    // s'il a un voisin du même objet à moins de 1 mm. 0 = jamais. CHANGE le rendu (poussières).
    Micrometers min_island{0};
    // Tracé entièrement recouvert plus tard par d'autres objets : non cousu.
    bool drop_hidden_runs{false};
    // Îlots d'un même remplissage ou contour : cousus au plus court, dans les deux sens.
    bool reorder_islands{false};

    bool operator==(const SpeedFinishing&) const = default;
};

// Finitions appliquées à la séquence de points APRÈS génération et retouches
// (`stitch_generation::finish_sequence`, Lots E et F de l'audit marine plein
// cadre, 2026-09-22). Réglages de projet : sérialisés dans le .osp, donc le
// même projet produit le même DST sur toute machine.
//
// Compatibilité : un .osp antérieur (sans ce bloc) est relu avec
// `enabled = false` -- séquence strictement identique à avant. Un projet
// NOUVEAU (valeurs par défaut ci-dessous) a les finitions activées.
struct SequenceFinishing {
    bool enabled{true};

    // Lot E -- coupes automatiques : un déplacement plus long que ce seuil
    // devient « point d'arrêt de sortie, coupe, déplacement, point d'arrêt
    // d'entrée ». Plus court : simple saut, sans coupe.
    Micrometers trim_threshold{3'000};
    // Coupe aussi avant chaque changement de fil.
    bool trim_before_color_change{true};

    // Lot E -- points d'arrêt : à l'entrée et à la sortie de chaque objet et
    // autour de chaque coupe (passe `StitchPass::Lock`). Un objet qui porte
    // déjà ses propres verrous (satin `lock_start`/`lock_end`) n'est pas
    // doublé.
    LockStitch lock_type{LockStitch::BackAndForth};
    Micrometers lock_length{800}; // borné à la longueur du point voisin
    int lock_passes{2};

    // Lot F -- points trop courts : un point cousu plus court que ce seuil est
    // fusionné avec le suivant (jamais une passe de verrou, jamais un point
    // retouché à la main, jamais une extrémité de tracé).
    bool filter_short_stitches{true};
    Micrometers min_stitch_length{500};

    // HP-ENG-008 -- longueur maximale de point cousu : un point plus long est découpé en
    // points égaux (même droite, mêmes passes). Désactivé par défaut (`false`) : aucun
    // projet existant ne change ; l'analyse signale de toute façon les points trop longs.
    bool split_long_stitches{false};
    Micrometers max_stitch_length{7'000};

    // HP-ENG-010 -- entrée/sortie automatiques : le sens de couture de chaque objet
    // (remplissage, contour, satin) est choisi pour minimiser le déplacement depuis la fin
    // de l'objet précédent et vers le début du suivant. Désactivé par défaut ; chaque objet
    // peut forcer (`JoinMode::Auto`) ou refuser (`JoinMode::Off`) ce réglage.
    bool auto_join{false};

    // HP-SEQ-006.a -- ponts cachés (activés par défaut depuis le 2026-11-20).
    HiddenTravel hidden_travel{};

    // HP-SEQ-009 -- finitions de vitesse (désactivées par défaut).
    SpeedFinishing speed{};

    // HP-SEQ-008 -- points de départ et d'arrivée du design (µm, repère document). Absents :
    // comportement historique. Servent à l'optimisation de l'ordre de couture (premier objet au
    // plus près du départ, dernier au plus près de l'arrivée) ; la séquence de points n'est pas
    // modifiée.
    std::optional<Vec2um> design_start{};
    std::optional<Vec2um> design_end{};

    // Point zéro machine : où l'aiguille est posée AVANT de lancer la broderie (origine du
    // fichier DST/PES/JEF), pour caler le motif sur le tissu par rapport à d'autres coutures.
    // Différent de `design_start`, qui fixe le premier point COUSU. Absent : centre de la
    // broderie. µm, repère document. N'influence pas les points : appliqué seulement à l'export
    // (`project_io::with_start_point`).
    std::optional<Vec2um> needle_origin{};

    bool operator==(const SequenceFinishing&) const = default;

    // Réglage d'un projet antérieur à ces finitions : rien n'est ajouté.
    [[nodiscard]] static SequenceFinishing legacy() {
        SequenceFinishing f;
        f.enabled = false;
        f.hidden_travel.enabled = false; // projet antérieur : même fichier machine qu'avant
        return f;
    }
};

} // namespace openstitch::document
