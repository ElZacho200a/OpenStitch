# Backend IA `unlimited-svg` — l'image redessinée en SVG, puis découpée en régions

*Ajouté le 2026-12-15. Modèle : [baidu/Unlimited-SVG](https://huggingface.co/baidu/Unlimited-SVG)
(MIT), construit sur DeepSeek-OCR (MIT). Licences : `licences-modeles.md`.*

## Ce que ça apporte au workflow

Unlimited-SVG redessine une image comme le ferait un illustrateur : des calques, de l'arrière-plan
vers le premier plan, avec les parties cachées reconstruites. Pour la broderie, c'est exactement la
décomposition voulue avant la segmentation : des formes nettes, sans bruit de pixels ni dégradés
découpés en marches d'escalier.

Le backend s'insère dans la segmentation IA existante (`openstitch.ai.backend/1`). Il n'y a donc
**aucun nouveau chemin** dans le document :

```
image ─► worker unlimited-svg ─► SVG en calques ─► carte d'étiquettes ─► 1 masque / forme visible
      ─► Studio : Segmentation ▸ IA (« Backend IA préféré ») ─► division CIELAB optionnelle
      ─► revue ─► régions éditables (commande annulable) ─► objets ─► points ─► DST
```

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
  les réglages officiels : 2048² sans tuiles, graphes CUDA, une requête à la fois. Il reste ensuite
  actif et réserve 80 % de la mémoire GPU. Pour l'arrêter : `pkill -f "vllm serve"`.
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

## Limites connues

- GPU CUDA seulement : aucun chemin CPU, ni ONNX ni GGUF officiels.
- Une image à la fois, entrée fixe en 2048² : sur une image très allongée, la bordure grise réduit
  la résolution utile.
- Sur les photos, le modèle peut boucler jusqu'au plafond. Le SVG réparé est alors signalé par un
  avertissement, jamais importé en silence.
- La géométrie passe par des masques : les courbes du SVG sont revectorisées par le pipeline
  existant, pas importées telles quelles. Une importation vectorielle directe (formes, couleurs et
  occlusion via Clipper2 dans `formats::svg_import`) est l'étape suivante possible.
- Aucune mesure publiée : la qualité se juge sur le banc (`openstitch-evaluate`, `docs/ai/model-evaluation.md`).
