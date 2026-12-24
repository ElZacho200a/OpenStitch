# Backend IA `unlimited-svg` — l'image redessinée en SVG, puis découpée en régions

*Ajouté le 2026-12-15. Modèle : [baidu/Unlimited-SVG](https://huggingface.co/baidu/Unlimited-SVG)
(MIT), construit sur DeepSeek-OCR (MIT). Licences : `licences-modeles.md`.*

## Ce que ça apporte au workflow

Unlimited-SVG redessine une image comme un illustrateur : des calques, de l'arrière-plan vers le
premier plan, avec les parties cachées reconstruites. **Studio ▸ Segmentation ▸ IA**, « Résultat :
Vecteurs colorés » (le défaut) importe ce dessin **directement en objets vectoriels** :

```
image ─► worker unlimited-svg (vLLM) ─► SVG en calques ─► fidélité mesurée
      ─► import_svg : couleurs du SVG, fond ignoré, formes découpées dans l'ordre du dessin
         (0,3 mm de recouvrement), teintes voisines fusionnées, au plus N fils, cadré sur l'image
      ─► objets vectoriels + broderie (types automatiques), une seule étape d'annulation
```

- **Courbes exactes** : les formes du modèle ne repassent pas par des pixels.
- **Fil de la couleur de chaque forme** : un dégradé donne sa moyenne ; les nuances d'un même
  aplat (écart CIEDE2000 inférieur à 3) deviennent un fil ; « Fils au plus » vaut 12 par défaut.
- **Noms** : « Dessin IA 12 (ears) », le groupe du modèle (`<g id="ears">`) entre parenthèses.
- **Remplacement** : le dessin prend la place des objets déjà tirés de cette image et du dessin IA
  précédent, sinon le motif serait cousu deux fois. Les objets dessinés à la main, verrouillés ou
  renommés restent. « Voir la broderie » mène ensuite au résultat.
- **Formes posées par erreur** : voir « Correction des formes qui cachent » plus bas.
- **Attente** : au premier lancement, le bouton annonce « démarrage du moteur » et le temps écoulé.
- **Fond** : la forme du fond, sous tout le reste, est le tissu ; elle n'est pas brodée.
- **Aperçu progressif** : le dessin se construit sous le bouton pendant la génération ; une
  dérive se voit tôt et s'annule.
- **Garde-fou** : un dessin peu fidèle (plus de 12 % de l'image mal redessinée) est importé avec
  son écart annoncé (« Dessin approximatif : 26 % de l'image diffère »). Il ne devient jamais des
  régions : avec « Résultat : Régions », le Studio retombe sur la segmentation couleur.
- « Résultat : Régions » garde l'ancien chemin (un masque par forme visible, puis segmentation).

## Comment les masques sont obtenus

1. L'image est préparée comme dans le script officiel : orientation EXIF, transparence posée sur
   du blanc, puis mise au carré 2048 × 2048 avec une bordure grise (`ImageOps.pad`).
2. Le modèle génère le SVG par génération gloutonne, plafonnée à **12 000 jetons** par défaut
   (environ 6 min à 32 jetons/s ; réglable par `--max-new-tokens` dans les `args` du backend).
   Le plafond officiel de 30 000 jetons peut dépasser 15 min. Le Studio affiche la progression
   sur le bouton (« Segmentation par IA — 37 % ») et **Annuler** interrompt la génération.
3. Chaque forme dessinable du SVG (`path`, `rect`, `circle`, `ellipse`, `polygon`, `polyline`,
   `line`, et les `<use>` dépliés) reçoit une couleur d'identifiant unique, sans anticrénelage.
   resvg (MIT) dessine ce SVG en appliquant l'ordre du peintre, les transformations et les
   `clip-path` : chaque pixel porte **la forme visible au-dessus**.
4. On garde un masque par forme visible d'au moins `min_region_px` pixels (sinon 1/20 000 de
   l'image, au minimum 16 pixels), dans la limite de `max_masks` (256, les plus grandes en
   priorité). Les masques sont rendus à la résolution de l'image source. Le champ `label` de chaque
   masque porte la couleur de la forme : la couleur pleine, ou la moyenne des arrêts de son dégradé.
5. Les voiles (opacité cumulée < 0,35 : ombres, reflets) ne deviennent pas des régions et ne
   cachent pas ce qui est dessous. Un trait sans remplissage devient une région fine : c'est un
   candidat satin ou contour.

Dans le dossier de tâche, on trouve aussi `unlimited_svg.svg` (le SVG brut du modèle) et
`unlimited_svg_preview.png` (son rendu à la taille de la source). Si le plafond coupe le SVG, la sortie
brute est écrite dans `unlimited_svg_raw.txt` et le SVG est **réparé** : on garde les éléments
complets et on ferme les balises ouvertes. Comme le modèle dessine de l'arrière-plan vers le premier
plan, seuls les derniers détails du dessus peuvent manquer, et un avertissement le signale. Un SVG
irréparable lève `INFERENCE_FAILED` : le Studio retombe alors sur la segmentation CIELAB.

## Installation (une fois, hors du dépôt)

Il faut un GPU NVIDIA capable de BF16 et environ 7 Go de poids. Une RTX 5060 Ti 16 Go convient. Les
cartes Blackwell (RTX 50xx) demandent torch avec CUDA 12.8 au minimum.

```powershell
$dir = "C:/Users/<vous>/openstitch-ai/unlimited-svg"
uv venv --python 3.12 "$dir/.venv"
uv pip install --python "$dir/.venv/Scripts/python.exe" torch==2.7.1 torchvision==0.22.1 --index-url https://download.pytorch.org/whl/cu128
uv pip install --python "$dir/.venv/Scripts/python.exe" -r ai-worker/requirements-unlimited-svg.txt
& "$dir/.venv/Scripts/python.exe" -c "from huggingface_hub import snapshot_download as s; s('baidu/Unlimited-SVG', local_dir='$dir/model')"
# Noter la révision téléchargée (le code du modèle est exécuté : trust_remote_code)
& "$dir/.venv/Scripts/python.exe" -c "from huggingface_hub import HfApi; print(HfApi().model_info('baidu/Unlimited-SVG').sha)" > "$dir/model/REVISION"
```

Ensuite, déclarer le backend en copiant `ai-worker/backends.unlimited-svg.example.json` et en
adaptant les chemins (`"preferred": "unlimited-svg"` en fait le moteur par défaut). Le fichier se
règle dans **Studio ▸ Segmentation ▸ IA ▸ Fichier de backends**, ou dans la variable
`OPENSTITCH_AI_BACKENDS`, ce qui le rend visible du CLI et du MCP. Pour vérifier :

```powershell
openstitch-cli ai backends --json   # unlimited-svg : state = available, health = ready
```

OpenStitch ne télécharge ni n'installe rien lui-même (règle de `licences-modeles.md`).

## Mesures (2026-12-15, RTX 5060 Ti 16 Go, 15 Go de RAM)

Image `11_EMMA_LAMPELAVECHAMPI.png` (548 × 825), de bout en bout par le protocole : 168 s en tout,
soit 35 s de chargement des poids et environ 110 s de génération (environ 32 jetons/s). Le SVG
compte 59 formes et donne 59 masques, qui couvrent 100 % de l'image. Sondage `ai backends` : 15 s
au premier lancement (empreinte SHA-256 des poids), puis 2,5 s, car l'empreinte est mise en cache
dans `model-…safetensors.sha256`, avec la taille et la date du fichier comme clé.

Les poids sont publiés sans métadonnées safetensors. Le script officiel les charge alors entièrement
en RAM, ce qui fait un pic d'environ 2 × 6,7 Go et a fait arrêter le processus sur une machine de
15 Go. Le backend déclare plutôt le format manquant et garde le chargement paresseux (memmap).

## Mode serveur vLLM (WSL)

Le chemin `transformers` plafonne à environ 32 jetons/s : le GPU n'est occupé qu'à 55 % environ, car
le routage MoE et l'attention passent par Python. Le chemin vLLM officiel devrait être nettement plus
rapide (non mesuré ici). Le worker sait l'utiliser :

```
"args": ["ai-worker/openstitch_ai_worker.py", "--backend", "unlimited-svg",
         "--model-dir", "D:/openstitch-ai/unlimited-svg/model",
         "--vllm-url", "http://127.0.0.1:10000/v1",
         "--vllm-start", "wsl.exe", "-d", "Ubuntu", "-e", "bash", "-lc", "<chemin WSL>/unlimited_svg_vllm.sh"]
```

- Le serveur se lance au premier usage avec `ai-worker/scripts/unlimited_svg_vllm.sh`, qui reprend
  les réglages officiels : 2048² sans tuiles, graphes CUDA, une requête à la fois. Il réserve 60 %
  de la mémoire GPU (`GPU_UTIL`) : les poids de 6,3 Go et le cache de 32k jetons y tiennent, le reste
  va au Studio. Il **s'arrête seul après 20 min sans requête** (`IDLE_MINUTES`, compteurs de
  `/metrics`), ce qui rend la mémoire GPU et celle de WSL. Pour l'arrêter tout de suite :
  `pkill -f "vllm serve"`.
- Installation dans WSL : `vllm==0.33.0` (qui installe torch 2.14 cu130), `nvidia-cudnn-cu13==9.24.0.43`,
  puis le correctif officiel de `vllm/transformers_utils/processors/deepseek_ocr.py`
  (`BASE_SIZE`, `IMAGE_SIZE` = 2048, `CROP_MODE` = False).
- Le modèle doit être copié sur le disque Linux de WSL. Lu depuis `/mnt/d` (9P), le chargement dépasse
  la mémoire de WSL (7,5 Go par défaut) et le serveur est tué.
- Les RTX 50xx (sm_120) demandent `--moe-backend triton`. Le choix automatique de vLLM 0.33,
  FlashInfer CUTLASS, n'a pas de noyau pour ces cartes et échoue au démarrage.
- **Mesuré le 2026-12-15 (RTX 5060 Ti) :**
  - environ 66 jetons/s, contre 32 avec `transformers` ;
  - lampe (548 × 825) : 22 s contre 168 s, même résultat (59 formes, 59 masques) ;
  - le serveur démarre en 2 min 40.
- Le modèle écrit parfois du XML invalide : attribut en double, `<g …/>` suivi d'un `</g>` orphelin.
  `svg_layers` répare cela au minimum : il garde le premier attribut, retire la fermeture orpheline
  et ferme les balises oubliées.

## Constat sur une image détaillée (lapin au pelage réaliste, 1198 × 1313)

- Avec le plafond de 12 000 jetons, le SVG est coupé à 37 formes : le visage manque et les grands
  fonds du modèle apparaissent à nu sous forme de diagonales en dents de scie.
- Avec 30 000 jetons, le SVG est complet (218 formes, 13 min), mais le modèle ne dessine toujours
  pas de visage et garde ces diagonales. Par le chemin vLLM officiel, c'est pire encore : de grands
  triangles et bandes géométriques, un œil isolé. **Le modèle échoue sur ce type d'image** (pelage
  réaliste, dégradés fins). Il convient aux illustrations à aplats et contours nets.
- Le plafond de 12 000 jetons dégrade donc les images détaillées. Il est à revoir une fois vLLM
  opérationnel.

## Banc (2026-12-15, vLLM, RTX 5060 Ti)

`scripts/bench/unlimited_svg_bench.py` (reproductible) : 11 images de `Broderies50` couvrant toute
la plage de l'indicateur de texture, plus le lapin de référence. « Mal redessinée » = part de
l'image dont l'écart CIELAB au rendu dépasse 25 (seuil de refus : 12 %).

| Image | Aplats | Contours | Durée | Masques | Mal redessinée | Verdict |
|---|---|---|---|---|---|---|
| 18 chat | 0,97 | 0,05 | 25 s | 22 | 0,0 % | accepté |
| 20 houx | 0,91 | 0,07 | 51 s | 59 | 0,2 % | accepté |
| 23 crevette | 0,77 | 0,07 | 24 s | 39 | 0,7 % | accepté |
| 08 bout du roul | 0,72 | 0,25 | 26 s | 5 | 1,5 % | accepté (très simplifié) |
| 24 paysage | 0,90 | 0,39 | 176 s | 256 | 3,7 % | accepté |
| 14 coupes | 0,89 | 0,10 | 34 s | 24 | 5,9 % | accepté |
| 01 grenouilles | 0,81 | 0,18 | 93 s | 130 | 8,1 % | accepté |
| 09 coffee break | 0,73 | 0,34 | 30 s | 4 | 8,1 % | accepté (très simplifié) |
| 06 diable | 0,93 | 0,15 | 72 s | 125 | 10,9 % | accepté (limite) |
| 04 lune | 0,86 | 0,14 | 40 s | 55 | 15,2 % | refusé |
| lapin (pelage) | 0,85 | 0,17 | 283 s | 29 | 22,3 % | refusé |
| 05 saphic | 0,66 | 0,23 | 106 s | 46 | 38,1 % | refusé |

**Conclusions.**
- 9 images sur 12 sont acceptées, la plupart en moins d'une minute.
- **Aucun indicateur a priori ne prédit l'échec.** Ni la part des 16 couleurs dominantes, ni la
  densité de contours ne le font : la lune est refusée à 0,86 / 0,14, le paysage accepté avec le
  plus de contours.
- Le routage par type d'image n'est donc pas automatisé. **Le garde-fou est la fidélité mesurée
  après coup**, qui sépare nettement les dessins réussis (0 à 11 %) des ratés (15 à 38 %).
- Limite de la mesure : un dessin très simplifié (08 et 09, 4 à 5 formes) passe s'il reste
  proche en couleur. La fidélité détecte un dessin faux, pas un dessin pauvre.

## Correction des formes qui cachent (2026-12-24)

Le modèle dessine parfois la bonne forme, puis la recouvre d'une autre : une lune jaune juste, sous
un croissant sombre de même taille. `hiding_shapes.py` essaie de retirer chaque forme, du dessus vers
le dessous, et ne la retire que si au moins 0,5 % de l'image devient juste et que l'écart moyen baisse.
Rien n'est redessiné ni déplacé. `unlimited_svg.svg` reste la sortie brute du modèle.

14 premières images de `Broderies50`, mêmes SVG avant et après :

| Image | Mal redessinée avant | après | Formes retirées |
|---|---|---|---|
| 04 lune | 15,2 % | 2,8 % | 1 |
| 06 diable | 10,9 % | 3,6 % | 1 |
| 05 saphic | 38,2 % | 28,6 % | 1 |
| 07 bouc | 33,3 % | 31,7 % | 1 |
| 01 grenouilles | 8,1 % | 7,2 % | 1 |
| les 9 autres | 0,1 à 13,9 % | inchangé | 0 |

Coût : 1 à 5 s par image. Une forme que le modèle n'a pas dessinée (le soleil orange de 05) manque
toujours. Le tableau du banc ci-dessus date d'avant cette correction.

## Limites connues

- GPU CUDA seulement : aucun chemin CPU, ni ONNX ni GGUF officiels.
- Une image à la fois, entrée fixe en 2048² : sur une image très allongée, la bordure grise réduit
  la résolution utile.
- Sur les photos, le modèle peut boucler jusqu'au plafond. Le SVG réparé est alors signalé par un
  avertissement, jamais importé en silence.
- Les surfaces découpées par l'aplatissement passent par Clipper2 et deviennent des polygones
  fins (0,02 mm). Les formes que rien ne recouvre gardent leurs courbes exactes.
- Un trait fin (moins de 1 mm) reste entier : il n'est ni découpé par les formes du dessus, ni
  rogné à la vue s'il en sort partiellement.
- Aucune mesure publiée : la qualité se juge sur le banc (`openstitch-evaluate`, `docs/ai/model-evaluation.md`).
