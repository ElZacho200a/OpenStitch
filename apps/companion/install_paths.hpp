// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>

namespace openstitch::desktop {

// Fichier livré avec l'application (thèmes, polices, scripts) : à côté de l'exécutable, ou dans
// Contents/Resources d'un paquet macOS, où Contents/MacOS ne doit contenir que du code signé.
inline QString installedResource(const QString& relative) {
    const QDir appDir(QCoreApplication::applicationDirPath());
#ifdef Q_OS_MACOS
    const QString bundled =
        QDir::cleanPath(appDir.filePath(QStringLiteral("../Resources/") + relative));
    if (QFileInfo::exists(bundled)) {
        return bundled;
    }
#endif
    return appDir.filePath(relative);
}

} // namespace openstitch::desktop
