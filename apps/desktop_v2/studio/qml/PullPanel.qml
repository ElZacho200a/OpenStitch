// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "."

// Compensation de tirage : mode de l'objet, comparaison nominal/prédit, décalage entre couleurs,
// étalonnage sur pièce-test. Adaptateur sur PullController.
Rectangle {
    id: panel
    // Hauteur souhaitée par le tiroir de DigitizeHub : le contenu et ses marges (le tiroir
    // se plafonne à l'espace disponible ; au-delà, le contenu défile).
    readonly property real preferredHeight: column.implicitHeight + 20
    objectName: "pullPanel"
    property var controller
    readonly property bool ready: controller !== undefined && controller !== null
    color: Theme.panel
    border.color: Theme.divider
    radius: Theme.radius

    Flickable {
        anchors.fill: parent
        anchors.margins: 10
        contentHeight: column.implicitHeight
        clip: true
        Controls.ScrollIndicator.vertical: Controls.ScrollIndicator {}
        ColumnLayout {
            id: column
            width: parent.width - 12
            spacing: 8
            SectionLabel { text: qsTr("COMPENSATION DE TIRAGE") }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.faint
                font.family: Theme.fontFamily
                text: panel.ready ? panel.controller.limits : ""
            }
            StudioComboBox {
                objectName: "pullMode"
                Layout.fillWidth: true
                model: panel.ready ? panel.controller.modes : []
                currentIndex: panel.ready ? Math.max(0, panel.controller.mode) : 0
                enabled: panel.ready && panel.controller.mode >= 0
                onActivated: function(i) { panel.controller.setMode(i) }
            }
            StudioComboBox {
                objectName: "pullFabric"
                Layout.fillWidth: true
                // Libellés lisibles ; l'identifiant (« default », « linen »…) reste celui du moteur.
                readonly property var ids: panel.ready ? panel.controller.fabrics : []
                readonly property var labels: ({ "default": qsTr("Tissu standard"), "linen": qsTr("Lin"),
                                                 "stable": qsTr("Tissu stable (toile, jean)") })
                model: ids.map(function(id) { return labels[id] || id })
                onActivated: function(i) { panel.controller.setFabric(ids[i]) }
            }
            StudioButton { objectName: "pullCompare"; text: qsTr("Comparer nominal et prédit"); onClicked: panel.controller.compare() }
            Text {
                objectName: "pullSummary"
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                color: Theme.foreground
                font.family: Theme.fontFamily
                text: panel.ready && panel.controller.comparison.summary ? panel.controller.comparison.summary : ""
            }
            StudioButton { objectName: "pullRegistration"; text: qsTr("Prédire le décalage entre couleurs"); enabled: panel.ready && !panel.controller.busy; disabledReason: panel.ready ? qsTr("Calcul en cours : patientez.") : qsTr("Ouvrez un projet pour utiliser cette fonction."); onClicked: panel.controller.predictRegistration(0) }
            RowLayout {
                Layout.fillWidth: true
                Text { text: qsTr("Contre-compensation (%)"); color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                StudioSpinBox { id: compensationStrength; objectName: "pullCompensationStrength"; from: 0; to: 100; value: 100 }
            }
            StudioButton { objectName: "pullRegistrationCompensate"; text: qsTr("Prédire et compenser"); enabled: panel.ready && !panel.controller.busy && compensationStrength.value > 0; disabledReason: !panel.ready ? qsTr("Ouvrez un projet pour utiliser cette fonction.") : panel.controller.busy ? qsTr("Calcul en cours : patientez.") : qsTr("Mettez la contre-compensation au-dessus de 0 %, ou utilisez « Prédire le décalage » pour une simple estimation."); onClicked: panel.controller.predictRegistration(compensationStrength.value / 100) }
            Text {
                objectName: "pullExportReason"
                Layout.fillWidth: true
                visible: !exportCompensatedButton.enabled
                wrapMode: Text.Wrap
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
                text: exportCompensatedButton.disabledReason
            }
            Text {
                objectName: "pullRegistrationStale"
                Layout.fillWidth: true
                visible: panel.ready && panel.controller.registrationStale
                wrapMode: Text.Wrap
                color: Theme.warning
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
                text: qsTr("Le motif a changé depuis la prédiction : relancez-la avant d'exporter.")
            }
            StudioTextField { id: compensatedPath; objectName: "pullCompensatedPath"; Layout.fillWidth: true; placeholderText: qsTr("motif-compensé.dst") }
            StudioButton { id: exportCompensatedButton; objectName: "pullExportCompensated"; text: qsTr("Exporter le DST compensé"); enabled: panel.ready && panel.controller.canExportCompensated && compensatedPath.text.length > 0
                disabledReason: !panel.ready ? qsTr("Ouvrez un projet pour utiliser cette fonction.")
                              : panel.controller.registrationStale ? qsTr("Le motif a changé depuis la prédiction : relancez « Prédire et compenser ».")
                              : !panel.controller.canExportCompensated ? qsTr("Lancez d'abord « Prédire et compenser » : aucune séquence compensée n'est disponible.")
                              : qsTr("Saisissez le nom du fichier DST à écrire.")
                onClicked: panel.controller.exportCompensatedDst(compensatedPath.text) }
            Text {
                objectName: "pullRegistrationText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.faint
                font.family: Theme.fontFamily
                text: panel.ready && panel.controller.registration.text ? panel.controller.registration.text : ""
            }
            SectionLabel { text: qsTr("PIÈCE-TEST") }
            Text {
                objectName: "pullFit"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.foreground
                font.family: Theme.fontFamily
                text: !panel.ready ? ""
                      : panel.controller.measuredCount === 0 ? qsTr("Aucune mesure saisie : brodez la pièce-test, puis notez les cotes relevées.")
                      : (panel.controller.measuredCount === 1 ? qsTr("%1 mesure, écart quadratique moyen %2 mm")
                                                              : qsTr("%1 mesures, écart quadratique moyen %2 mm"))
                            .arg(panel.controller.measuredCount).arg(Number(panel.controller.rmsMm).toLocaleString(Qt.locale(), "f", 3))
            }
            Text {
                objectName: "pullMessage"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: panel.ready && !panel.controller.lastOk ? Theme.error : Theme.faint
                font.family: Theme.fontFamily
                text: panel.ready ? panel.controller.message : ""
            }
        }
    }
}
