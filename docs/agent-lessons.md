# Leçons de vérification OpenStitch

| Observation | Cause / confiance | Correction et preuve | Règle réutilisable |
|---|---|---|---|
| Sous Linux Mint, des opérations Studio échouent en `LC_NUMERIC=fr_FR.UTF-8`. | Dépendance à la locale confirmée par comparaison ; la validation d'arguments dans `apps/desktop_v2/core/action_catalog.cpp` utilise `std::strtod`. Tous les échecs de la suite ne sont pas encore expliqués. | Dans `test_desktop_v2_studio_digitize`, `statusSignalsDoNotRecalculateDigitizeGeometry` et `textLetteringJourney` passent en `LC_ALL=C.UTF-8` et échouent en `LC_ALL=fr_FR.UTF-8`, avec `QT_QPA_PLATFORM=offscreen`. | Lors d'une recette Linux, garder un essai avec une virgule décimale. Un passage en locale C ne valide pas la locale utilisateur. |
