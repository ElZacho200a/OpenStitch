# Matrice de licences — code **et** poids

*Vérifié le 2026-10-26 sur les pages publiques officielles (dépôts GitHub / Hugging Face). Une ligne « non confirmé » **interdit l'intégration** tant qu'elle n'est pas levée en lisant le fichier `LICENSE` ou la carte du modèle. Rien de ceci n'est ajouté au dépôt, aux binaires ou à la CI par cette PR.*

La licence d'un **checkpoint** est distincte de celle du **code** : toujours les valider séparément.

| Composant | Code | Poids (checkpoints) | Statut | Remarque |
|---|---|---|---|---|
| SAM 2 / 2.1 (facebookresearch/sam2) | Apache-2.0 | Apache-2.0 | vérifié | Le dépôt liste aussi BSD-3-Clause (code adapté de `cc_torch`, `LICENSE_cctorch`) et SIL OFL 1.1 pour des polices du *demo* (non utilisées). |
| SAM 3 (facebookresearch/sam3) | **SAM License** (pas Apache-2.0) | SAM License ; accès Hugging Face sur demande avec authentification | conditions non lues | Lire le texte intégral et le faire valider par le mainteneur **avant PR-10**. Ne jamais embarquer les poids. |
| Florence-2 (microsoft) | MIT (carte du modèle) | MIT (carte du modèle) | vérifié | `trust_remote_code` exécute du code du dépôt du modèle : épingler une révision. |
| Unlimited-SVG (baidu) — base DeepSeek-OCR (deepseek-ai) | MIT (`LICENSE` lu le 2026-12-15, « Copyright (c) 2026 Baidu ») | MIT (carte du modèle ; DeepSeek-OCR : MIT) | vérifié | `trust_remote_code` : code du dépôt du modèle exécuté, chargé depuis le dossier local seulement (`local_files_only`) ; noter la révision dans `REVISION`. Rendu SVG du worker : `resvg-py` (MIT). |
| Grounding DINO (IDEA-Research) | Apache-2.0 | non confirmé | poids à vérifier | La page ne donne pas de licence des poids. |
| HQ-SAM / HQ-SAM 2 (SysCV) | Apache-2.0 | README `sam-hq2` : « HQ-SAM 2, the SAM 2 checkpoints … are under Apache 2.0 » (page lue le 2026-10-26) | à confirmer par le fichier `LICENSE` | Checkpoints en « beta » ; poids téléchargés mais non exécutés (voir `resultats-2026-10-26.md`). |
| MobileSAM (ChaoningZhang) | Apache-2.0 | non confirmé | poids à vérifier | Idem. |
| CropFormer (qqlu/Entity, Entityv2) | **CC BY-NC 4.0** (fichier `LICENSE` lu le 2026-11-30) | CC BY-NC 4.0 (README Entityv2) | **exclu** | Non commercial. SEG-ENTITY-01 : comparateur de recherche hors dépôt seulement, sur décision du mainteneur. |
| Semantic-SAM (UX-Decoder) | **aucune licence publiée** (pas de `LICENSE`, README muet, 2026-11-30) | non indiquée (GitHub Releases) | **bloqué** | Ne pas intégrer tant qu'une licence n'est pas publiée. |
| UnSAM (frank-xwang) | README : majorité sous CC-BY-NC ; fichier `LICENSE` introuvable (2026-11-30) | non indiquée | **exclu** | Non commercial. |

## Candidats cités par la veille, non revérifiés dans cette PR

| Composant | Licence annoncée par la veille | Statut |
|---|---|---|
| HQ-SAM 2 | Apache-2.0 « d'après son README » | à confirmer pour les **poids** |
| Qwen3-VL-4B-Instruct | Apache-2.0 (poids) | non revérifié |
| SmolVLM2 | Apache-2.0 | non revérifié |
| RF-DETR Seg | core Apache-2.0, autres variantes licence distincte | non revérifié, vérifier la variante |
| VTracer 1 | MIT (moteur v1, distinct de l'app VTracer 2) | non revérifié |
| FastSAM | mentions AGPL sur le dépôt | **exclu** sans audit |
| Potrace, Ink/Stitch, Ultralytics | GPL/AGPL | **exclus** (garde-fous) |

## Règles

1. Une dépendance de worker n'est jamais livrée avec OpenStitch : l'utilisateur l'installe (comme `torch`/`sam2` aujourd'hui, cf. `sam-worker/requirements.txt`). Le dépôt ne distribue ni code ni poids de modèle.
2. Aucune dépendance GPL/AGPL, même transitive d'un worker documenté.
3. Chaque backend ajouté consigne dans son manifeste : URL, révision (commit), SHA-256 du checkpoint, licence du code, licence des poids, date de vérification.
4. Ces constats viennent de la lecture de pages publiques ; ce n'est **pas un avis juridique**.
