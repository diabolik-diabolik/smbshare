import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Sets the Samba password of the local account, which is what other computers
// ask for when a share isn't open to guests. smbpasswd reads it on stdin.
Dialog {
    id: dialog
    objectName: "passwordDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    title: qsTr("Samba password")
    Material.roundedScale: theme.radius
    padding: 24
    standardButtons: Dialog.NoButton
    closePolicy: Popup.CloseOnEscape

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    function problem() {
        if (passwordField.text === "")
            return qsTr("Enter a password")
        if (passwordField.text !== confirmField.text)
            return qsTr("The passwords don't match")
        return ""
    }

    onOpened: {
        passwordField.text = ""
        confirmField.text = ""
        passwordField.forceActiveFocus()
    }

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.accent
        radius: theme.radius
    }

    ColumnLayout {
        implicitWidth: 360
        spacing: 12
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Set the Samba password for %1. Other computers use it to open shares that aren't open to guests.").arg(backend.userName)
            color: theme.colors.muted || theme.foreground
            font.pixelSize: 12
        }

        TextField {
            id: passwordField
            Layout.fillWidth: true
            placeholderText: qsTr("Password")
            echoMode: TextInput.Password
        }
        TextField {
            id: confirmField
            Layout.fillWidth: true
            placeholderText: qsTr("Repeat password")
            echoMode: TextInput.Password
            onAccepted: if (dialog.problem() === "")
                            setButton.clicked()
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: text !== ""
            text: dialog.problem()
            color: theme.colors.red || "#f7768e"
            font.pixelSize: 12
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                flat: true
                Material.roundedScale: theme.radius
                onClicked: dialog.close()
            }
            AccentButton {
                id: setButton
                text: qsTr("Set password")
                enabled: dialog.problem() === ""
                onClicked: {
                    backend.setSambaPassword(passwordField.text)
                    dialog.close()
                }
            }
        }
    }
}
