// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QCoreApplication>
#include <QString>

namespace openstitch::desktop_v2::studio {

// Message montré quand une conversion a utilisé le repli micro-satin.
[[nodiscard]] inline QString microSatinNotice(int count) {
    const QString what =
        count > 1
            ? QCoreApplication::translate("MicroSatin", "%1 petites formes converties").arg(count)
            : QCoreApplication::translate("MicroSatin", "Petite forme convertie");
    return QCoreApplication::translate("MicroSatin",
                                       "%1 en micro-satin (satin court). Zoomez pour vérifier et "
                                       "faites un essai brodé ; Ctrl+Z pour annuler.")
        .arg(what);
}

} // namespace openstitch::desktop_v2::studio
