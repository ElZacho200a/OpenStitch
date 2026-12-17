# Inventaire d’intégration de la marque

Relevé de `main` au commit `b4aed6c6` pour BRAND-01.2. Les points d’intégration ci-dessous sont à confirmer sur la tête utilisée pour ce lot.

| Surface | État observé | Intégration envisagée |
| --- | --- | --- |
| En-tête et barre de titre | Dans [Main.qml](../../apps/desktop_v2/studio/qml/Main.qml), l’en-tête affiche l’icône fonctionnelle `needle` suivie du nom OpenStitch. La fenêtre affiche le document et « OpenStitch Studio » dans son titre. | Emblème compact à la place du pictogramme dans l’en-tête. Conserver le nom du document et les seuils de disposition. |
| À propos et aide | [HelpDialog.qml](../../apps/desktop_v2/studio/qml/HelpDialog.qml) présente le texte À propos depuis le menu Aide. | Signature large dans la vue À propos. |
| Accueil, écrans vides, parcours novice | Studio ouvre directement le shell et ses quatre espaces. Le parcours Simple/Expert est suivi dans la [PR #498](https://github.com/ElZacho200a/OpenStitch/pull/498). | Vérifier les deux modes sur la branche réellement intégrée et limiter la marque aux surfaces d’identité. |
| Icônes de menus et outils | L’aiguille est également un pictogramme fonctionnel. | Conserver le catalogue d’icônes fonctionnelles. |
| Thèmes | [ThemeController](../../apps/desktop_v2/studio/theme_controller.cpp) expose l’apparence résolue et l’ID actif. Les manifestes existants utilisent `neo-studio`, `abysse` et `marin`. Clair est une déclinaison de marque pour l’apparence claire. | Choisir le visuel à partir de l’apparence et de l’ID dans un composant partagé. Prévoir un repli selon l’apparence pour les autres thèmes. |
| Qt et lancement | [CMakeLists.txt](../../apps/desktop_v2/studio/CMakeLists.txt) assemble les ressources QML. [main.cpp](../../apps/desktop_v2/studio/main.cpp) ne définit pas d’icône applicative ni de splash dédié. | Réutiliser les exports dans les ressources Qt et dans la ressource PE Windows. Mesurer le démarrage avant le lot animation. |
| Distribution Windows | [installer.iss](../../packaging/windows/installer.iss) utilise l’icône Inno intégrée, l’exécutable pour les raccourcis et l’entrée d’icône de l’exécutable pour les projets OSP. L’association OSP est désactivable. Le [workflow de release](../../.github/workflows/release.yml) lance Inno Setup. | Fournir l’ICO voulu à Inno et au binaire. Préparer une icône de document distincte et vérifier installation propre, mise à niveau et ouverture d’un OSP. |
| Distribution Linux | La [PR #491](https://github.com/ElZacho200a/OpenStitch/pull/491) prépare le paquet Studio Linux. | Réévaluer les entrées de bureau selon l’état de cette PR au moment de l’intégration. |
| Documentation | Le [README](../../README.md) et les captures Studio servent de porte d’entrée. La [PR #503](https://github.com/ElZacho200a/OpenStitch/pull/503) touche aussi le README. | Jalon de documentation après approbation des sources et coordination avec la PR de démonstration. |

La recette Studio couvrira l’apparence claire et sombre, les changements de thème à chaud, les fenêtres étroites et les échelles Windows 100, 125, 150 et 200 %. La comparaison portera sur le vrai shell Qt et les fichiers installés.
