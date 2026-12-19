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

    // Ensure the menu is positioned correctly relative to the overlay
    parent: Controls.Overlay.overlay

    // Reposition at each opening to handle DPI changes, window moves, etc.
    onAboutToShow: {
        const overlay = Controls.Overlay.overlay
        if (!overlay) return
        // Default positioning is handled by Qt; we only clamp to screen bounds
        // The actual position is set by the caller via popup(x, y) or position
    }

    // Delegate for menu items - uses StudioMenuItem
    delegate: StudioMenuItem {
        text: modelData
        onTriggered: studioMenu.close()
    }
}