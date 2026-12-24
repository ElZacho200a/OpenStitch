# 19 - Rendu realiste accelere par le GPU (famille K)

Vue seule : le calque realiste ne modifie jamais le document ni les points. Le moteur CPU
(`render_preview`) reste la reference (export, repli `--software`, comparaison).

## Conception
- `realistic_scene.*` (sans Qt) : segments de la scene immuable -> runs de meme couleur dans l'ordre
  de couture -> tranches de 5 000 segments -> quadrilateres texcoordes (6 sommets/segment, bouts
  etendus d'une demi-largeur). Ombre = memes quads decales vers le bas-droite, inseres AVANT le fil.
- `thread_textures.*` (sans Qt) : sprite de fil par couleur (atlas de 16 orientations, eclairage
  cylindrique, reflet pow 28, torsion, bords et bouts adoucis en alpha, memes constantes que
  `libs/stitch_render/src/raster.cpp`), sprite d'ombre, tuile de tissage ; cache par couleur.
- `canvas_renderer.cpp` : `RealisticLayer` (QSGOpacityNode) + `ThreadMaterialProvider` (couture pour
  de futurs shaders ; aujourd'hui QSGTextureMaterial / QSGOpaqueTextureMaterial, mipmaps, filtrage
  lineaire). Reconstruit seulement si scene ou style change ; la bascule masque le calque.
- Selection du chemin : backend RHI -> GPU ; backend logiciel -> raster CPU de reference.
- UI : bouton Realiste (barre), section dans le panneau Vue, Ctrl+Shift+T, indicateur d'etat.

## Shader de fil (opt-in)
Avec le module qtshadertools, `shaders/thread.{vert,frag}` (BATCHABLE) remplacent le materiau de
texture du fil quand `OPENSTITCH_THREAD_SHADER=1`. Sans le module, ou sans la variable : materiaux
Qt standard + textures generees (chemin par defaut inchange).

## Limites
Ombre entre fils d'un meme run absente ; torsion a pas constant mais quantifiee (1 a 8 periodes) ; bouts
carres adoucis (pas de demi-disque exact) ; un run par changement de couleur (alternance
pathologique = beaucoup de noeuds) ; simulation : tranche du curseur redessinee en prefixe.

## Mesures
Test WARP (D3D11 logiciel, Debug) : 1 construction par revision, 0 au pan/zoom et a la bascule,
+1 au changement de reglage de fil, +1 au changement de document. Aire d'encre GPU/CPU = 0,36
(fil fin, seuil strict), couleur moyenne a < 70 niveaux. Pas de mesure FPS Release (banc
`openstitch-studio-bench --realistic` ajoute, non execute faute de temps de build Release).
Captures : `captures/rendu-realiste-gpu.png` (fenetre WARP 720x480, tissu uni + deux fils croises
fins, couleurs framboise/menthe, scene de test minuscule) et `rendu-realiste-cpu.png` (reference
CPU 300x300 de la meme scene) ; ce sont des sorties de test, pas des captures de l'application.

## RENDER-PBR-01 - note d'architecture (19/11/2026)

### Fait (lot B, premier pas)
Torsion a pas physique constant : l'atlas de sprite empile `kTwistClasses` = 8 rangees, la rangee
c porte c + 1 periodes ; `twistClass(longueur du quad, largeur)` choisit la rangee la plus proche
de longueur / pas (pas = 2 largeurs de fil). Un point long n'etire plus sa torsion, un point court
ne la comprime plus. Cout : sprite 8x plus haut (384 x 256 px RGBA par couleur, ~390 Ko), meme
nombre de sommets, aucun shader. Demi-texel d'ecart en v pour ne pas lire la rangee voisine.
Test : `twistKeepsAConstantPhysicalPitch`. Comparatif visuel photo : non fait (lot A).

### Bloquant pour le PBR complet
Module `qtshadertools` installe (aqtinstall : `python -m aqt install-qt windows desktop 6.8.3
win64_msvc2022_64 -m qtshadertools`) et declare dans les workflows CI et release
(`modules: qtshadertools`). Etape suivante : brancher sur `ThreadMaterialProvider` un materiau de fil :
- sommets enrichis (x, y, axe du fil, abscisse en mm, largeur) au lieu de (x, y, u, v) ;
- fragment : normale de cylindre analytique, speculaire anisotrope (Kajiya-Kay, deux lobes
  decales pour la torsion des brins), torsion a pas exact en mm, bruit de brin deterministe
  (hachage de l'indice de segment), assombrissement de contact aux bouts ;
- l'ordre de couture reste l'ordre des noeuds ; repli : materiaux actuels (aucun chemin perdu).

### Lot C (ombres, tissu) - pistes
Occlusion entre fils d'un meme run : passe de hauteur (rendu des fils dans une texture R16 de
hauteur, puis ombrage par difference de hauteur) ; tissu : normal map de tissage au lieu d'une
tuile de luminance. A mesurer sur 10k / 100k segments en Release (`openstitch-studio-bench`).

### Lot D - ray tracing : decision NO-GO temps reel dans le Studio, GO hors ecran
- Temps reel RTX dans le canevas : Qt RHI n'expose ni BLAS/TLAS ni ray queries ; une integration
  native (D3D12 DXR / Vulkan RT) contournerait le RHI et perdrait le repli logiciel. Le shader de
  fil et les ombres entrelacees couvrent l'usage interactif.
- Hors ecran : prototype livre (voir ci-dessous), concluant.
### Shader de fil - MVP (19/11/2026)
`ThreadShaderMaterial` (canvas_renderer.cpp), active par `OPENSTITCH_THREAD_SHADER=1`, chemin RHI
seulement. Meme geometrie et memes (u, v) que l'atlas : le fragment retrouve la cellule
d'orientation, l'abscisse en travers, la rangee de torsion et l'abscisse le long, puis calcule
cylindre + speculaire anisotrope Kajiya-Kay a deux lobes (tangente inclinee par l'helice des
brins), torsion a pas constant, variation de brin deterministe, contact assombri aux bouts.
Ombre et tissu : materiaux standard. Uniformes std140 : matrice, couleur, (relief, brillance,
torsion), opacite.
Verification : variante CTest `test_desktop_v2_studio_realistic_gpu_shader` (WARP, poste local) ;
le test echoue desormais sur tout avertissement « shader » ou « pipeline » (sans `BATCHABLE`, le
pipeline echouait silencieusement et le test passait quand meme).
Mesure (scene de test minuscule, Debug, WARP) : aire d'encre 12,3 mm2 contre 20,0 pour les textures
et 34,7 pour la reference CPU ; couleurs plus vives. Anticrenelage (ajoute ensuite) : le vertex shader elargit le quad d'un pixel de chaque cote selon
le zoom courant (vue en pixels + largeur du fil en uniformes ; u1 rentre de 0,1 % pour reconnaitre
le cote), le fragment fond le bord sur au moins un pixel et module la couverture des fils plus fins
qu'un pixel : encre 12,3 -> 15,8 mm2. Limites : orientation quantifiee a 16
directions (heritee de l'encodage u), pas de comparaison photo, pas de mesure Release.

### Lot C - ombres entre fils (shader, 19/11/2026)
Avec le shader de fil, `writeInterleavedShadowThreadQuads` ecrit pour chaque segment son ombre
portee puis son fil dans un meme flux (12 sommets/segment, un seul noeud par tranche) : l'ombre du
segment i assombrit les segments 0..i-1 du meme run, jamais le segment i. Les quads d'ombre gardent
l'encodage (u, v) du fil decale de 2 en u ; le shader y reconnait le mode ombre (silhouette
estompee, intensite 0,65 x reglage, comme le sprite CPU). Chemin par textures inchange (ombre du
run entier avant ses fils). Test : `interleavedShadowsPrecedeEachThread`. Non fait : occlusion par
passe de hauteur, tissu en normal map, mesures Release.

### Lot D - prototype de ray tracing hors ecran (19/11/2026)
Chaine : `openstitch-cli render projet.osp ref.png --scene-json scene.json` ecrit, en plus du PNG
de reference CPU, la scene de brins (sequence effective, ordre de couture, mm, couleur, largeur ;
format neutre `openstitch-thread-scene` v1). `tools/raytrace/render_mitsuba.py scene.json out.png
[--spp N] [--tilt deg]` la rend avec Mitsuba 3 (BSD-3, `pip install --user mitsuba`, outil externe,
aucun lien de code) : chaque brin = courbe lineaire de rayon largeur/2, enfoncee aux points
d'aiguille, empilee selon l'ordre de couture ; tissu diffus ; soleil haut-gauche + ciel. Ombres,
occlusion et reflets entre fils sont calcules. Variante choisie automatiquement : cuda (OptiX, RTX
materiel) > llvm > scalar.
Mesure (motif bateau numerise depuis tests/fixtures/ai-benchmark/marine-synth-01/source.png,
6 921 brins, 8 couleurs, poste local, variante cuda_ad_rgb) : 908 x 688 px a 64 spp en 0,4 s ;
1816 x 1377 px vue inclinee 35 degres en 0,8 s. Captures : `captures/raytrace-bateau-dessus.jpg`,
`raytrace-bateau-incline.jpg`, reference CPU `raytrace-bateau-reference-cpu.jpg`.
Limites : pas de tissu tisse ni de relief de sous-couche (fils sur un plan), materiau « principled »
generique (pas de BSDF de fibre), pas d'integration Studio (export a lancer en CLI), pas de
comparaison photo reelle, variante CPU (llvm) non disponible ici (LLVM absent) donc non mesuree.
Studio (ajoute ensuite) : Fichier > Exporter > « Rendu photo, lancer de rayons (PNG)… »
(`FileController::exportPhotoRender`) : scene ecrite par `export_thread_scene` (desktop_v2/core,
format commun `stitch_render::thread_scene_json`, partage avec la CLI), puis le script lance par
QProcess dans la tache de fond (annulable), vue inclinee 35 degres, 64 spp. Pendant le calcul, le
message de tache affiche le temps ecoule (au-dela de 3 s) ; a la fin, une carte persistante
« Rendu photo termine » (nom, taille en px, duree ; « Ouvrir l'image », « Ouvrir le dossier »,
fermeture par la croix ou Echap) remplace l'ouverture automatique de la visionneuse, et la barre
des taches clignote si la fenetre est en arriere-plan. Le message de tache et la carte vivent dans
`Overlay.overlay` : declares dans `FilePanel` (avant l'espace de travail de `Main.qml`), ils etaient
auparavant dessines sous le canevas, d'ou l'absence de tout retour visible en fin de rendu.
Interpreteur : `OPENSTITCH_PYTHON` (defaut `python`) ; script : `OPENSTITCH_RAYTRACE_SCRIPT`,
sinon `tools/raytrace/` a cote de l'executable, sinon les sources. Messages clairs si Python ou
Mitsuba manquent. Test QTest `photoRenderRunsTheExternalEngineOnTheThreadScene` (moteur factice).
Non fait : copie du script au deploiement (windeployqt), reglages (inclinaison, qualite) dans l'IHM.

### Rendu photo - reglages (19/11/2026)
Fenetre Fichier > Exporter > Rendu photo : inclinaison (0-70 degres), qualite (1-4096
echantillons/pixel), resolution (2-40 px/mm), largeur du fil (0,15-1 mm), type de tissu (uni,
toile, serge, jersey, feutre, eponge : tuiles procedurales deterministes, couleur + relief par
bump map), couleur du tissu (preglages ou selecteur libre), couleur du fond (tissu presente sur
un fond, bordure 12 %). Options bornees par le controleur, liste fermee pour le type. Script :
`--fabric-type`, `--background`, `--border`, `--width-px` (3840 = 4K).
Mesure : Impossibke.osp, 131 829 brins, 3840 x 2676 px, 256 spp, vue de dessus, coton noir en
6,2 s (cuda_ad_rgb) ; en 4K UHD 3840 x 2160 (`--height-px 2160`) en 5,0 s : capture
`captures/raytrace-impossibke-4k-coton-noir.png`.

8K (7680 x 4320, 256 spp) : le script decoupe en passes de graines fixes au-dela de ~2^30
echantillons par appel (limite Mitsuba) ; Impossibke sur toile kaki en 19,2 s :
`captures/raytrace-impossibke-8k-coton-kaki.png` (52 Mo).

### Rendu photo - relief et matiere du fil (20/11/2026)
Relief : carte de hauteur cumulee dans l'ordre de couture (cellule = rayon/2). Chaque fil se pose
sur le maximum deja brode sous son axe, puis rehausse la carte de 0,75 x son diametre (fil
ecrase) sur un tampon de 0,8 rayon : deux rangees voisines d'un meme remplissage restent au meme
niveau, seul un vrai recouvrement fait monter le relief. Remplace l'empilement lineaire global.
Le 0,75 est une estimation, non comparee a une piece reelle.

Matiere du fil (`--thread-type`, Studio : « Matiere du fil ») :
| Type | BSDF | Brins |
|---|---|---|
| rayonne (defaut) | `hair` beta_m 0,12 / beta_n 0,30, 35 % diffus | 2 |
| polyester | `hair` 0,22 / 0,40, 50 % diffus | 2 |
| coton | `hair` 0,45 / 0,70, 75 % diffus | 3 |
Le BSDF `hair` de Mitsuba 3.9 donne le reflet allonge dans le sens du fil ; absorption tiree de
la couleur par l'inversion de Chiang et al. 2016, attenuee x0,35 (sans ce facteur le blanc
sortait gris : un fil seul diffuse moins qu'une chevelure). Brins torsades : helices de pas
5 rayons, rayon de brin 0,62, decalage 0,40, reunis aux points d'aiguille.
Mesure Nyphea (95 072 brins, 3840 x 2160, 128 spp, inclinaison 35) : rayonne 16,5 s,
polyester 15,9 s, coton 22,6 s (avant : 6,3 s, tube lisse principled). Capture
`captures/raytrace-nyphea-4k-fil-rayonne.png`.
Eclaircissement (20/11/2026) : ce premier reglage sortait ~15 % plus sombre que l'ancien shader
(moyenne RVB d'une zone de Nyphea : 105-111 contre 125-131). Causes mesurees : les creux entre
brins (~10 niveaux) et la perte d'energie du modele « cheveu » (~10 niveaux) ; augmenter la part
diffuse assombrissait encore. Correctifs : brins plus gros et plus serres (rayon 0,72, decalage
0,30), part mate 20 / 35 / 50 %, lumiere 2,2 -> 2,4. Resultat 113-130 selon la matiere, couleurs
saturees (absorption x0,35 gardee : x0,05 eclaircit mais delave).

Tous les reglages sont modifiables (script et fenetre Rendu photo du Studio) ; la matiere du fil
est un prereglage qui remplit brillance, largeur du reflet, part mate et brins :
| Studio | Script | Defaut | Bornes |
|---|---|---|---|
| Brillance du fil (rugosite) | `--thread-gloss` | selon matiere | 0,02-1 |
| Largeur du reflet | `--thread-spread` | selon matiere | 0,05-1 |
| Part mate | `--thread-matte` | selon matiere | 0-1 |
| Saturation des couleurs | `--thread-saturation` | 0,35 | 0-2 |
| Brins torsades | `--thread-plies` | selon matiere | 1-4 |
| Pas de torsion | `--twist-pitch-mm` | 0 = 5 rayons | 0-5 mm |
| Relief des superpositions | `--relief` | 0,40 diametre (0,75 jusqu au 20/11, juge trop fort) | 0-2 |
| Lumiere | `--light` | 2,4 | 0,1-10 |
Bornes appliquees par le controleur et par le script. Test QTest : bornage de `--thread-plies`,
`--relief`, `--light` transmis au moteur factice.
Non fait : duvet (fibres libres) et variation de teinte entre brins ; reglages a l'oeil.

### Teinte des satins denses (22/12/2026)

Defaut signale : deux moities de feuille du meme vert, l'une claire, l'autre presque noire. Chaque
fil etait ombre comme un cylindre entier, mais dans un satin dense le fil suivant en recouvre plus
de la moitie : seul un flanc restait visible, eclaire ou noir selon le SENS DE COUTURE.

`stitch_render::thread_packing` (packing.hpp) mesure la part visible d'un fil sous le suivant, et
`packed_profile` ramene le profil complet sur cette bande. La silhouette des fils ne change pas :
la couverture montree reste la meme.

- Rendu CPU : valeur exacte par fil ; l'ombre entre fils tasses est raccourcie d'autant.
- Studio (sprites et shader de fil) : 5 classes de tassement dans l'atlas (`kPackClasses` : isole,
  puis 0,5 et 0,31 visible de chaque cote). Un atlas pese environ 2 Mo par couleur au lieu de 0,4.

Teinte d'un meme satin cousu dans un sens / dans l'autre (pire des 4 angles, ecart 0,25 mm) :

| Rendu | Avant | Apres |
|---|---|---|
| CPU, luminance | 28 / 111 | 75 / 81 |
| Studio, vert, angle 0 | 67 / 145 | 95 / 111 |

Limites : seul le fil cousu juste apres compte. Les rangees voisines d'un tatami serre et les
satins fractionnes (fils de plus de 7 mm) ne sont pas traites.
Le shader de fil (opt-in) garde une partie du defaut : il applique le profil tasse, mais ses ombres
entre fils assombrissent encore un satin selon son sens de couture (constate sur capture).
