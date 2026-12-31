// SPDX-License-Identifier: Apache-2.0
#include "studio_fonts.hpp"

#include <QDir>
#include <QFont>
#include <QFontDatabase>

namespace openstitch::desktop_v2::studio {

void registerStudioFonts() {
#ifndef Q_OS_WIN
    const QDir fonts(QStringLiteral(":/studio/fonts"));
    for (const auto& file : fonts.entryList({QStringLiteral("*.ttf")}, QDir::Files)) {
        if (QFontDatabase::addApplicationFont(fonts.filePath(file)) < 0) {
            qWarning("Police de l'interface illisible : %s", qPrintable(file));
        }
    }
    const auto selawik = QStringLiteral("Selawik");
    if (QFontDatabase::families().contains(selawik)) {
        QFont::insertSubstitution(QStringLiteral("Segoe UI Variable"), selawik);
        QFont::insertSubstitution(QStringLiteral("Segoe UI"), selawik);
    } else {
        qWarning("Police Selawik absente : la mise en page suivra la police du systeme");
    }
    // Texte à chasse fixe (panneaux Script et compagnon).
    QFont::insertSubstitution(QStringLiteral("Consolas"),
                              QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
#endif
}

QString substituteFamily(const QString& family) {
    const auto substitutes = QFont::substitutes(family);
    const auto known = QFontDatabase::families();
    for (const auto& candidate : substitutes) {
        for (const auto& name : known) {
            if (name.compare(candidate, Qt::CaseInsensitive) == 0) {
                return name;
            }
        }
    }
    return {};
}

} // namespace openstitch::desktop_v2::studio
