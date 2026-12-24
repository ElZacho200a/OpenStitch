# Satin directionnel : matrice d'intégration aux outils existants (SATIN-DIR-01 L4)

*État au 2026-12-09, PR d'intégration #521 (branche `integ/satin-2026-12`). Les tests cités ont
été exécutés en build Linux sans Qt (cœur, CLI, `desktop_v2_core`). Les QTest Studio ne sont pas
exécutés localement : la CI Windows de #521 les exécutera la première. Aucune ligne ne vaut recette
textile.*

Le satin directionnel est une méthode d'auto-satin (`AutoSatinStrategy::Directional`,
`directional_satin`) pilotée par des barreaux bord à bord (`AutoSatinGuide::bar_end`). Cette page
dit, outil par outil, s'il s'applique, comment il se comporte, quel test le prouve et ce qui
reste. Légende : **intégré** (comportement défini et testé), **non applicable** (motif donné),
**restant** (à faire ou à prouver).

## Règle commune : contour source modifié

Toute commande qui réécrit les chemins d'un objet vectoriel appelle
`commands::SatinGuideFollower` (`libs/commands/include/openstitch/commands/satin_guide_follow.hpp`) :

- une extrémité de barreau à moins de **1 mm** du nouveau bord y est recollée (point le plus
  proche, les deux extrémités sur le même morceau) ; l'angle est recalculé depuis les extrémités ;
- au-delà, le barreau reste **inchangé** et il est déclaré invalidé. Il n'est jamais déplacé ni
  supprimé en silence. La génération le refuse ensuite par son nom (« extrémité loin du bord »),
  `validate_satin_dir_guides` le localise (`off_edge`), et le geste le signale :
  - Studio V2 : message après l'édition de nœuds ;
  - CLI/MCP : clé `satin_guides` dans le résultat de `set_geometry`, `merge` et `remove_holes` ;
- l'annulation rend exactement les paramètres d'avant (instantané), la réexécution recalcule
  le même résultat (déterministe) ;
- les guides historiques (sans `bar_end`) ne sont jamais touchés.

Commandes couvertes : `SetVectorPathsCommand` (remplacement de contour, re-vectorisation,
booléens, suppression de trous, comblement, nettoyage, découpe), `RewriteVectorPathsCommand`
(lisser, convertir en courbes, remodeler un segment, translater une arête, transformer des nœuds,
pinceau, insérer un nœud, retirer un trou), `MoveNodeCommand`, `SetNodeHandleCommand`,
`SetNodeTypeCommand`, `RemoveNodeCommand`.

## Matrice

| Outil | État | Comportement | Test automatisé |
|---|---|---|---|
| Conversion d'une région en satin directionnel | intégré | Opération `auto_satin` (CLI/MCP) avec `strategy` = `directional_satin` et des barreaux en `guides` ; Studio : sélecteur de méthode et outil « Barreaux directionnels » (L1-L3). Sans barreau : refus nommé, document inchangé. | `test_geometry_ops` « auto_satin directional strategy… » ; `test_satin_dir_integration` (parité) |
| Multisélection | non applicable | Les barreaux sont propres à une région : on ne peut pas poser les mêmes sur plusieurs formes. Le changement de méthode reste possible objet par objet. | — |
| Conservation couleur, calque, ordre, contour | intégré | Mêmes règles que pour tout auto-satin : la conversion garde l'objet vectoriel source ; le contour n'est jamais modifié par la génération. | hérité de l'auto-satin (`test_geometry_ops`) ; pas de test propre au directionnel |
| Réédition du contour (`set_geometry`) | intégré | Règle commune ; résultat `satin_guides` {moved, invalidated, message}. | `test_satin_dir_integration` « contour edits report… » |
| Re-vectorisation (étape Vecteurs) | intégré | Passe par `SetVectorPathsCommand`, donc par la règle commune. | indirect (même commande que `test_satin_guide_follow`) ; pas de test de bout en bout du flux image |
| Déplacement | intégré | Barreaux, extrémités B et guides en courbe suivent la forme. **Correctif** : `TranslateVectorObjectCommand` ne déplaçait que l'ancre (les barreaux se cassaient au déplacement, au collage décalé et à la duplication). | `test_satin_guide_follow` « moving or scaling… », `test_transform_ops` |
| Rotation, miroir, mise à l'échelle | intégré | `transform_ops` (L1) ; **correctif** : `ScaleVectorObjectCommand` ignorait `bar_end` ; angle recalculé depuis les extrémités arrondies. Guides en courbe transformés aussi. | `test_transform_ops`, `test_satin_guide_follow` |
| Édition de nœuds (déplacer, poignée, type, supprimer, insérer, remodeler, lisser, courbes, pinceau) | intégré | Règle commune ; Studio V2 affiche l'avertissement du cœur. | `test_satin_guide_follow` (nœud, arête, suppression), `test_node_edit` (Studio V2 core) |
| Découpe (`split`, `split_path`, `break_apart`) | intégré | Un barreau n'est gardé que sur le morceau qui le contient entièrement, jamais à cheval (L1, `keep_guides_inside`) ; puis la règle commune. | `test_vector_ops` (barreau à cheval) |
| Fusion booléenne (`merge`) | intégré | Les barreaux de l'objet retenu sont recollés ou invalidés. Les objets absorbés perdent leurs broderies, donc leurs barreaux (règle existante pour tous les paramètres, annulable). | `test_satin_guide_follow` « boolean union… » |
| Suppression de trous, comblement, nettoyage | intégré | Règle commune (`SetVectorPathsCommand`) ; `remove_holes` rend `satin_guides`. Une forme trouée reste refusée par le moteur. | indirect (même commande) |
| Duplication, copier-coller | intégré | Copie des barreaux avec leurs identifiants (uniques par objet), décalés avec la forme ; original intact ; annulable. | `test_satin_guide_follow` « paste with offset… », `test_satin_dir_integration` « duplicate… » |
| Regroupement | intégré | Un groupe ne change pas la géométrie ; ses transformations passent par `transform_ops`. | `test_transform_ops` ; pas de test de groupe propre au directionnel |
| Conversion réversible entre méthodes | intégré | Les barreaux restent dans l'objet sous les autres méthodes, qui les lisent comme des guides absolus (L1). Revenir au directionnel redonne exactement les mêmes points. | `test_satin_dir_integration` « switching method and back… » |
| Rails A/B | non applicable | L'auto-satin n'a pas de rails éditables : le directionnel les déduit du contour et des barreaux. Pour modifier un bord, on édite les nœuds du contour (ligne ci-dessus). | — |
| Guides historiques (absolus/relatifs) | intégré | Ignorés par le directionnel, avec un message ; migration explicite d'un guide absolu en barreau (`migrate_satin_dir_guide`). | `test_directional_satin` « other pieces, legacy guides… », `test_satin_dir_guides` |
| Jonctions | non applicable | Une seule colonne par morceau ; une topologie ramifiée est refusée par son nom (L2). | `test_directional_satin` (refus) |
| Embouts (caps), densité, compensation (globale, gauche), push, split, sous-couches (centre, bord, zigzag), points d'arrêt, dentelé | intégré | Mêmes finitions que tous les auto-satins (`finish_satin_stations`). Chaque réglage modifie réellement les points du directionnel. **Correctif** : le push d'extrémité était sans effet, car des fils de largeur nulle posés le long d'un embout plat restaient en tête de colonne. | `test_satin_dir_integration` « every common satin setting… » |
| Points courts | intégré | Réglage appliqué ; sans effet néfaste sur une bande droite. Pas de mesure dédiée sur courbe serrée. | `test_satin_dir_integration` |
| Fondus et couches superposées | non applicable | Le contrat des fondus de couleur couvre le tatami et le remplissage directionnel, pas l'auto-satin (toutes méthodes confondues). | contrat existant (`color_blend_commands.hpp`) |
| Ordre de couture, optimisation des sauts et coupes | intégré | Pipeline commun de `effective_sequence` ; aucune règle propre au directionnel. | `test_satin_dir_integration` (séquence, DST) |
| Aperçu réaliste | intégré | `render_realistic_png` sur la séquence effective, déterministe. | `test_satin_dir_integration` « realistic preview… » |
| Simulation pas à pas | intégré par construction | Lit `effective_sequence` (garde CTest `check_no_raw_sequence_bypass`). | aucun QTest dédié (restant) |
| Estimation temps et points, statistiques | intégré | `make_production_sheet`, `sequence_metrics` ; mêmes comptes avant et après export DST. | `test_satin_dir_integration` |
| Diagnostics | intégré | Refus et défauts nommés du moteur ; validation localisée des barreaux ; avertissement de contour modifié. | `test_directional_satin`, `test_satin_dir_guides` |
| Export DST | intégré | Octets reproductibles ; relecture : mêmes points et coupes. | `test_satin_dir_integration` « DST export… » |
| Sauvegarde `.osp` | intégré | Clés hors défaut, relues à l'identique (L1). | `test_auto_satin_strategy_persistence`, `test_satin_dir_guides` |
| Parcours novice : barreaux proposés automatiquement | intégré | Proposés à la prise de l'outil sur un satin sans barreau, puis par **Barreaux auto** ou **Remplacer par auto** ; une étape annulable. | `directionalBarsByMouse`, `satinAuditBarsHaveTheirOptions` |
| Auto-numérisation (comparateur AUTO-SATIN-01) | non applicable | Le directionnel exige des barreaux posés par l'utilisateur ; une région neuve n'en a aucun, donc il n'est jamais candidat (commentaire dans `best_satin_candidate`). L'auto-numérisation crée des objets neufs : elle n'écrase jamais des barreaux existants. Une re-vectorisation les recolle (règle commune). | — |
| CLI / MCP | intégré | `auto_satin`, `set_params`, `inspect`, `set_geometry`, `merge`, `remove_holes`, `duplicate_object`. Le serveur MCP passe par `apply_batch` (`libs/mcp/src/tools.cpp`), donc par les mêmes opérations. Parité : satin créé par les opérations et satin créé comme dans Studio (un barreau par geste) donnent les mêmes barreaux et le même DST. | `test_satin_dir_integration` « operations and Studio commands… », `test_geometry_ops` |

**Bilan** : 30 lignes ; 25 intégrées (dont la simulation, intégrée par construction mais sans
QTest dédié), 5 non applicables avec motif. Restent
aussi à prouver : un test de bout en bout de la re-vectorisation depuis l'image, un QTest de
simulation, et l'exécution des QTest Studio par la CI Windows.

## Recette géométrique du satin directionnel (L5, partie sans tissu, 2026-12-09)

*Mesures sur les points émis (`scripts/satin_recette.py run --strategy directional_satin`,
espacement 0,4 mm, build Release Linux sans Qt, 3 exécutions identiques au point près). Ce n'est
**pas** une recette textile : aucun essai sur tissu n'a été fait.*

Le corpus SATIN-RECETTE-01 passe de 16 à 22 formes ; chaque forme porte ses barreaux
(`bars_mm` dans `manifest.json`, conversion dans le repère modèle comme `import_svg`). Les six
nouveaux cas sont : bascule 179° → 1°, rotation trop courte, barreau à travers un vide, barreaux
croisés, barreaux inversés, branches. Les guides parallèles sont couverts par le rectangle (deux
barreaux droits).

| Forme (cas de la fiche) | Résultat | Couverture % | Débord. % | p95 °/mm | max °/mm | paires > 15°/mm | Points | ms |
|---|---|---|---|---|---|---|---|---|
| rectangle (guides parallèles) | ok | 100,0 | 11,1 | 0,0 | 0,4 | 0 | 172 | 46 |
| barreaux_inverses | ok, mêmes points que le rectangle | 100,0 | 11,1 | 0,0 | 0,4 | 0 | 172 | 43 |
| bascule_179_1 (179° → 1°) | ok, écart réel de 2° traité comme tel | 100,0 | 11,0 | 0,1 | 0,1 | 0 | 174 | 43 |
| rotation_courte (0° → 90° trop court) | ok, conflit déclaré (13 °/mm requis) | 100,0 | 7,7 | 5,2 | 6,2 | 0 | 251 | 47 |
| biseau | ok | 100,0 | 11,8 | 2,5 | 2,5 | 0 | 184 | 45 |
| pointe | ok | 100,0 | 12,2 | 3,2 | 23,9 | 2 | 172 | 44 |
| s | ok | 100,0 | 10,9 | 9,9 | 36,1 | 7 | 285 | 50 |
| u | ok | 99,6 | 10,4 | 4,1 | 4,4 | 0 | 378 | 50 |
| courbe_large | ok | 99,8 | 10,6 | 2,7 | 17,9 | 2 | 215 | 52 |
| courbe_serree | ok | 100,0 | 11,8 | 16,1 | 21,2 | 6 | 129 | 44 |
| coude | ok | 100,0 | 11,1 | 5,6 | 5,7 | 0 | 221 | 58 |
| largeur_variable (changement de largeur) | ok | 100,0 | 8,3 | 0,6 | 1,0 | 0 | 200 | 45 |
| concavite | ok | 100,0 | 8,0 | 1,5 | 2,3 | 0 | 182 | 43 |
| dents | ok | 100,0 | 12,5 | 9,9 | 22,2 | 5 | 240 | 46 |
| rail_bruite | ok | 99,2 | 9,9 | 0,9 | 1,4 | 0 | 176 | 48 |
| rail_partiel | ok | 100,0 | 12,7 | 15,2 | 20,8 | 8 | 172 | 41 |
| micro (petite région) | ok | 100,0 | 42,9 | 0,2 | 0,2 | 0 | 19 | 40 |
| u_barreau_vide (guide traversant un vide) | refus nommé : « le barreau 2 traverse un vide » | — | — | — | — | — | — | — |
| barreaux_croises | refus nommé : « barreaux croisés ou qui ne s'enchaînent pas » | — | — | — | — | — | — | — |
| branches | refus nommé (`branched_shape`) | — | — | — | — | — | — | — |
| anneau, trou | refus nommé : forme trouée (`has_holes`) | — | — | — | — | — | — | — |

Lecture :

- **Barreaux exacts** : chaque barreau est une traversée cousue telle quelle. Les tests Catch2
  vérifient l'égalité au micromètre sur la bande, le U, l'arc, la bande qui s'affine et la colonne
  large (`test_directional_satin`).
- **Durée** : la colonne « ms » est la médiane de trois exécutions de `project apply`, processus
  CLI complet (import SVG, génération, écriture du `.osp`). Ce n'est pas le temps du moteur seul.
  Les allocations ne sont pas mesurées.
- **Débordement** : il vient de la trace de mesure de 0,5 mm au bord, comme pour les autres
  méthodes. La micro-région (1,5 × 1 mm) est dominée par cet effet.
- **Pires orientations** : les pires p95 (courbe serrée 16,1, rail partiel 15,2 °/mm) et les pires
  maxima (S, pointe) sont dans les embouts en éventail, que le solveur ne régularise pas (voir
  satin-squelette.md), ou dans les courbes étroites où la borne suit la géométrie.
- `compare` contre la baseline de main (toutes méthodes, 22 formes) : aucune régression.

**Non fait** : recette textile (tissu, fil, densité, stabilisateur), projets réels transformés,
temps p50/p95 du moteur seul, allocations, formes trouées ou ramifiées (refusées par leur nom, pas
prises en charge).
