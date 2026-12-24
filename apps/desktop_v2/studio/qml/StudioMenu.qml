// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled Menu for context menus and dropdowns.
// Uses StudioPopupBackground/Enter/Exit for consistent theming and animation.
Controls.Menu {
    id: studioMenu

    // Use Studio-styled popup background, enter/exit transitions
    background: StudioPopupBackground { }
    enter: StudioPopupEnter { }
    exit: StudioPopupExit { }

    // Largeur = entrée la plus large. Le style Basic ne connaît que celle du fond, et le fond Studio
    // n'en a pas : un sous-menu s'ouvrait à 0 px, et les libellés longs étaient tronqués.
    implicitWidth: {
        let widest = 160
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item)
                widest = Math.max(widest, item.implicitWidth)
        }
        return widest + leftPadding + rightPadding
    }

    // No `parent` override: `popup(x, y)` takes coordinates local to the caller's item.

    // Delegate for the entries Qt creates itself (submenus, actions): their text comes from
    // the submenu or the action, so none is set here.
    delegate: StudioMenuItem { }
}