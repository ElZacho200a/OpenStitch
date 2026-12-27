# Fiche de production

Public : utilisateur, développeur. État : **Implémenté** (HP-PROD-001 ; durée estimée : première
version de HP-PROD-002).

## But

Une page A4 portrait à imprimer ou à joindre à un devis / un ordre de broderie : tout ce
qu'un brodeur doit savoir avant de lancer la machine, sans ouvrir OpenStitch.

## Contenu

1. **En-tête** : nom du projet et date.
2. **Aperçu du motif** : rendu réaliste (`libs/stitch_render`, mêmes réglages que
   *Affichage ▸ Rendu réaliste*) ; sur un très grand motif, où le fil texturé serait
   illisible, des lignes colorées. L'image porte un **texte alternatif** complet.
3. **Caractéristiques** : dimensions réelles en mm (largeur × hauteur), taille du cadre et
   indication « le motif tient dans le cadre / dépasse du cadre », nombre de points, de
   sauts, de coupes, de changements de couleur, de couleurs, longueur de fil estimée, temps
   de broderie estimé.
4. **Blocs de couleur dans l'ordre de couture** : n°, pastille **et code hexadécimal** (la
   couleur n'est jamais portée par la seule teinte), référence de fil, points, sauts,
   longueur de fil, objets concernés.
5. **Avertissements** : résultats de `stitch_analysis::analyze` (gravité en toutes lettres,
   objet nommé, piste de correction ; les problèmes au-delà du plafond par catégorie sont
   comptés).
6. **Notes** : texte libre saisi dans le dialogue.
7. **Consommation de fil** (HP-PROD-005, entre les blocs et les avertissements) : une ligne
   par fil (pastille et hexadécimal, référence, longueur cousue, fil du dessus, fil de
   canette), le total et le **nombre de canettes** nécessaires, avec la capacité supposée
   (réglable dans le dialogue, 100 m par défaut) et le remplissage de la dernière canette.
   Ce sont des ordres de grandeur (coefficients de `ThreadConsumptionOptions`), dits comme
   tels sur la fiche ; la section est absente d'un motif sans fil.

## Hypothèses du temps estimé

```
minutes = points / vitesse + changements de fil × 30 s + coupes × 2 s
```

La vitesse par défaut est de **700 points/min** (plage usuelle 600–800), réglable dans le
dialogue (100–2000) ou par `--speed` en ligne de commande ; les 30 s et 2 s sont les valeurs
de `ProductionOptions`. Les hypothèses sont **rappelées sur la fiche**. C'est un ordre de
grandeur : la vitesse réelle dépend de la machine, du fil et du motif. La **longueur de fil**
est le fil du dessus (somme des segments cousus de chaque bloc) : ni canette, ni fil de saut.

## Référence de fil

Le bloc affiche « marque gamme code - nom » quand son `ColorBlock::thread_key` est connu
(nuancier de `libs/thread_palette`). Aujourd'hui les objets du document ne portent que leur
couleur RVB : le champ reste vide (« — ») et la fiche n'invente jamais de référence. Il se
remplira sans changement de format dès que les blocs porteront leur clé de fil.

## Architecture

- `libs/stitch_analysis/…/production_sheet.hpp` : `make_production_sheet(project, sequence,
  options)` produit un `ProductionSheet` pur (aucun Qt, aucune horloge : la date est fournie)
  à partir de la séquence **effective** et de `color_blocks` (la table de blocs unique).
  `production_to_json` (JSON stable, schéma 1) et `production_to_html` (page autonome écrite
  dans le sous-ensemble de HTML/CSS de `QTextDocument`) vivent dans la même bibliothèque.
  La consommation de fil vient de `thread_consumption` (donc de `thread_usage`) : la fiche ne
  recalcule rien. Le JSON gagne une clé `consumption` (`total_top_m`, `total_bobbin_m`,
  `bobbin_capacity_m`, `bobbins_needed`, `last_bobbin_fill`, `threads[]`), **ajoutée en fin
  d'objet** : toutes les clés existantes restent inchangées (schéma 1).
- `apps/desktop/production_dialog.*`, `main_window_production.cpp` : dialogue **Fichier ▸
  Fiche de production…**. Il édite nom, date, vitesse, notes, affiche le document HTML,
  l'**imprime** (`QPrinter`, avec aperçu `QPrintPreviewDialog`) ou l'**exporte en PDF**
  (`QPdfWriter`, A4 portrait, marges 15 mm). Le document imprimé est celui de la bibliothèque :
  aucun calcul dans l'interface.
- `openstitch-cli production` : voir [ligne de commande](cli.md).

## Dans OpenStitch Studio

La fiche se lit dans la fenêtre, sans passer par un PDF :

- mode Expert : **Fichier ▸ Fiche de production…** ;
- mode Simple : bouton **Fiche de production…** du panneau « Votre broderie », visible quand aucune
  zone n'est sélectionnée.

La vue montre les pages A4 telles qu'elles seront exportées : aperçu, dimensions, cadre, points,
durée, coupes, sauts, puis les fils dans l'ordre de couture avec leur référence. Zoom par les
boutons ou Ctrl + molette, défilement à la molette ou aux flèches, fermeture par Échap ou la croix.
**Exporter en PDF…** écrit le fichier depuis cette vue. Studio n'imprime pas lui-même : imprimer
passe par le PDF.

La fiche de Studio est distincte de celle décrite plus haut (`desktop_v2/core/production_sheet`,
800 points/min, sans notes, consommation ni avertissements). Fonctionnement :

- `studio/production_sheet_document.*` met la fiche en page **une seule fois** et la peint. Le PDF
  et la vue appellent la même fonction : ils ne peuvent pas diverger.
- `ProductionSheetController` calcule en tâche de fond, seulement quand la vue est ouverte. Une
  modification du document relance le calcul ; l'ancienne fiche reste affichée avec « Mise à
  jour… » jusqu'au résultat. Un échec efface la fiche et affiche la raison.
- Texte et tableaux sont repeints à l'échelle affichée, donc nets à tout zoom. L'aperçu du motif
  est une image de 4 à 12 pixels par millimètre selon le cadre : il finit par s'adoucir à 300 %.
- Un fichier machine (DST, PES…) a maintenant une fiche remplie ; elle était vide auparavant.

La zone des pages reste visible même vide : un élément caché ne reçoit pas le clavier, et les
flèches ne feraient plus défiler un grand motif dont les pages arrivent après l'ouverture.

**Banc de test « offscreen »** : appeler `QLocale::system().uiLanguages()` avant tout calcul. Qt
garde en cache un objet WinRT ; si un fil d'OpenCV (ConcRT) tenait COM à ce moment puis s'arrête,
Windows décharge la DLL et le `QQmlApplicationEngine::load()` suivant plante dans
`QSystemLocale::query`. L'application charge son interface une seule fois, avant tout calcul, et le
module d'affichage Windows de Qt tient COM : elle n'est pas concernée.

Test : `tests/unit/desktop_v2/test_studio_production_sheet.cpp`. Capture sans affichage :
`openstitch.exe projet.osp --screenshot fiche.png --open-panels fiche` (`simple,fiche` en mode
Simple).

## Limites

- Le PDF n'est produit que par le bureau (Qt) ; le CLI écrit du HTML autonome (aperçu SVG
  intégré), imprimable depuis un navigateur.
- Pas de champ « client » dédié : à écrire dans les notes.
- Un design importé (DST) n'a ni couleur ni référence de fil : tous les blocs sont noirs.
- Gabarit 1:1 (HP-PROD-003) : non fait. La consommation de fil (HP-PROD-005, voir
  [analyse et validation](analysis-and-validation.md)) est une estimation : la consommation
  réelle dépend du fil, de la tension, du type de point et du tissu.

## Tests

`tests/unit/stitch_analysis/test_production_sheet.cpp` (totaux, blocs, temps, cadre,
référence de fil, JSON/HTML déterministes et échappés, consommation de fil et canettes,
séquence vide) ; `tests/unit/desktop/test_production_dialog.cpp` (champs → fiche, PDF écrit,
consommation et canettes affichées) ; `tests/cli/check_cli.cmake` (clé JSON `consumption`).
