// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QString>

namespace openstitch::desktop_v2::studio {

// Police de l'interface. Studio est dessiné avec Segoe UI Variable, que Microsoft réserve à
// Windows. Ailleurs, Selawik (OFL, mêmes chasses que Segoe UI) est embarquée et la remplace : les
// textes occupent la même place, donc la mise en page est la même sur les trois systèmes.
void registerStudioFonts();

// Remplaçante enregistrée d'une famille absente du système, ou chaîne vide.
QString substituteFamily(const QString& family);

} // namespace openstitch::desktop_v2::studio
