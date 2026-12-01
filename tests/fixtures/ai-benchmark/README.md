# Corpus du benchmark de segmentation

`marine-synth-01` : scène maritime synthétique (voilier, phare, mer, écume, cordages), 320×240 px = 160×120 mm
(2 px/mm). **CC0-1.0**, générée par `scripts/ai_bench/fixtures.py` — ne pas éditer à la main :

    python scripts/ai_bench/fixtures.py --write tests/fixtures/ai-benchmark

La CI vérifie que ces fichiers sont identiques à la régénération (`--check`) et que chaque empreinte du
manifeste (`openstitch.ai.benchmark-manifest/1`) correspond aux octets. Images privées ou sous droits :
hors dépôt, mêmes manifestes, passés par `--manifest`.

`entity-synth-01` (manifeste séparé `entity-manifest.json`) : entités et parties (SEG-ENTITY-01) — montagne
multicolore, calamar à tentacules séparés de même couleur, arbre, deux pommes de même couleur qui se touchent,
aqueduc, fond tissu en serge. Même taille, même licence, même générateur ; passer `--manifest` au runner.
Rapport : `docs/research/seg-entity-01.md`.

`galion-couchant-01` : illustration réelle (galion brodé au couchant), 1000×562 px, versée par son auteur sous
**Apache-2.0**. Pas de masque or : quelques points par entité (`points.json`, empreinte SHA-256 de l'image),
lus par `scripts/ai_bench/points_probe.py`. Ne pas régénérer ni retoucher l'image.

`train-viaduc-01` (train à vapeur sur viaduc, fond noir) et `lac-monochrome-01` (paysage brodé monochrome) :
1000×750 px, même auteur, même licence, même format de points. Rapport : `docs/research/seg-entity-01.md` §L5.
