# Polices intégrées

`Vera.ttf` et `VeraBd.ttf` : Bitstream Vera Sans (Roman, Gras), licence permissive dans
`bitstream-vera-license.txt` (redistribution libre ; les polices ne doivent pas être vendues
seules et un dérivé ne peut porter « Bitstream » ni « Vera » dans son nom). Utilisées par le
lettrage (`apps/desktop/lettering_fonts.qrc`) et par les tests (`tests/unit/lettering`).

`OpenStitchSatin.osfont` et `OpenStitchFil.osfont` : polices de **broderie** (lettres déjà
numérisées, voir `docs/source/lettering.md`). Dessin original du projet, licence Apache-2.0. Ne pas
les modifier à la main : changer `scripts/fonts/build_osfont.py`, puis le relancer
(`python scripts/fonts/build_osfont.py`, sans dépendance).
