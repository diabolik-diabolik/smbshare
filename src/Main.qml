import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 980
    height: 680
    minimumWidth: 760
    minimumHeight: 520
    visible: true
    title: qsTr("Samba Shares")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Single-key shortcuts are off while a dialog is open, or typing a name
    // would open another one.
    readonly property bool typing: shareDialog.opened || passwordDialog.opened || removeDialog.opened
    readonly property var selectedShare: shareList.currentIndex >= 0
                                         && shareList.currentIndex < backend.shares.length
                                         ? backend.shares[shareList.currentIndex] : null

    // `smbshare <folder>`, or a file manager's custom action, starts ready to
    // share that folder.
    Component.onCompleted: if (backend.startupFolder !== "")
                                shareDialog.openForFolder(backend.startupFolder)

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: shareDialog.openForNew() }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: shareDialog.openForNew() }
    Shortcut {
        sequence: "Up"
        enabled: !win.typing && shareList.currentIndex > 0
        onActivated: shareList.decrementCurrentIndex()
    }
    Shortcut {
        sequence: "Down"
        enabled: !win.typing && shareList.currentIndex < shareList.count - 1
        onActivated: shareList.incrementCurrentIndex()
    }
    Shortcut {
        sequence: "Return"
        enabled: !win.typing && win.selectedShare !== null && win.selectedShare.path !== ""
        onActivated: backend.openFolder(win.selectedShare.path)
    }
    Shortcut {
        sequence: "E"
        enabled: !win.typing && win.selectedShare !== null
        onActivated: shareDialog.openForEdit(shareList.currentIndex)
    }
    Shortcut {
        sequence: "X"
        enabled: !win.typing && win.selectedShare !== null
        onActivated: removeDialog.ask(win.selectedShare)
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true
        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // What just happened, or why it didn't.
            Rectangle {
                Layout.fillWidth: true
                visible: backend.error !== "" || backend.notice !== ""
                Layout.preferredHeight: visible ? banner.implicitHeight + 24 : 0
                color: theme.background
                border.width: 1
                border.color: backend.error !== "" ? (theme.colors.red || "#f7768e") : (theme.colors.green || "#9ece6a")

                RowLayout {
                    id: banner
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: backend.error !== "" ? backend.error : backend.notice
                        color: backend.error !== "" ? (theme.colors.red || "#f7768e") : (theme.colors.green || "#9ece6a")
                    }
                    Button {
                        text: qsTr("Dismiss")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.clearMessage()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // The shares on this computer.
                Rectangle {
                    Layout.preferredWidth: 320
                    Layout.fillHeight: true
                    color: theme.colors.lighter_background || theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Shares")
                                font.pixelSize: 22
                                font.bold: true
                            }
                            AccentButton {
                                text: qsTr("Add")
                                onClicked: shareDialog.openForNew()
                            }
                        }

                        ListView {
                            id: shareList
                            objectName: "shareList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 2
                            model: backend.shares
                            onCountChanged: if (currentIndex >= count) currentIndex = count - 1

                            delegate: Rectangle {
                                id: shareItem
                                required property int index
                                required property var modelData
                                width: ListView.view.width
                                height: 56
                                radius: Math.min(4, theme.radius)
                                color: ListView.isCurrentItem ? (theme.colors.selection || theme.accent) : "transparent"

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    anchors.topMargin: 8
                                    anchors.bottomMargin: 8
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: shareItem.modelData.name
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: shareItem.modelData.path !== "" ? shareItem.modelData.path : qsTr("No folder")
                                        font.pixelSize: 12
                                        color: theme.colors.muted || theme.foreground
                                        elide: Text.ElideRight
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    preventStealing: true
                                    onClicked: shareList.currentIndex = shareItem.index
                                    onDoubleClicked: if (shareItem.modelData.path !== "")
                                                         backend.openFolder(shareItem.modelData.path)
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                width: parent.width - 32
                                visible: shareList.count === 0
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: qsTr("No shares yet.\nPress N to share a folder.")
                                color: theme.colors.muted || theme.foreground
                            }
                        }
                    }
                }

                // The selected share.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: theme.background

                    ColumnLayout {
                        id: emptyState
                        objectName: "emptyState"
                        anchors.centerIn: parent
                        width: Math.min(420, parent.width - 64)
                        visible: win.selectedShare === null
                        spacing: 16

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("Share a folder on this network")
                            font.pixelSize: 26
                            font.bold: true
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("Pick a folder and it becomes a Samba share other computers can open.")
                            color: theme.colors.muted || theme.foreground
                        }
                        AccentButton {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Share a folder")
                            onClicked: shareDialog.openForNew()
                        }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 32
                        spacing: 16
                        visible: win.selectedShare !== null

                        Label {
                            objectName: "shareTitle"
                            Layout.fillWidth: true
                            text: win.selectedShare !== null ? win.selectedShare.name : ""
                            font.pixelSize: 30
                            font.bold: true
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                text: win.selectedShare !== null && win.selectedShare.path !== "" ? win.selectedShare.path : qsTr("No folder")
                                color: theme.colors.muted || theme.foreground
                                elide: Text.ElideMiddle
                            }
                            Button {
                                text: qsTr("Open")
                                Material.roundedScale: theme.radius
                                enabled: win.selectedShare !== null && win.selectedShare.exists
                                onClicked: backend.openFolder(win.selectedShare.path)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                objectName: "shareAddress"
                                Layout.fillWidth: true
                                text: win.selectedShare !== null ? backend.shareAddress(win.selectedShare.name) : ""
                                color: theme.accent
                                elide: Text.ElideMiddle
                            }
                            Button {
                                text: qsTr("Copy")
                                Material.roundedScale: theme.radius
                                onClicked: backend.copyToClipboard(backend.shareAddress(win.selectedShare.name))
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Label {
                                text: win.selectedShare !== null && win.selectedShare.guest
                                      ? qsTr("Guest access, no password") : qsTr("Samba account")
                                color: theme.colors.muted || theme.foreground
                            }
                            Label {
                                text: "·"
                                color: theme.colors.muted || theme.foreground
                            }
                            Label {
                                text: win.selectedShare !== null && win.selectedShare.readOnly
                                      ? qsTr("Read-only") : qsTr("Read and write")
                                color: theme.colors.muted || theme.foreground
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: win.selectedShare !== null && win.selectedShare.guest && !win.selectedShare.readOnly
                            text: qsTr("Anyone on your network can change files in this folder.")
                            color: theme.colors.red || "#f7768e"
                            font.pixelSize: 12
                        }

                        Item { Layout.fillHeight: true }

                        RowLayout {
                            spacing: 12
                            Button {
                                text: qsTr("Edit")
                                Material.roundedScale: theme.radius
                                onClicked: shareDialog.openForEdit(shareList.currentIndex)
                            }
                            Button {
                                text: qsTr("Remove")
                                Material.roundedScale: theme.radius
                                onClicked: removeDialog.ask(win.selectedShare)
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }

            // The Samba service.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 36
                color: theme.colors.lighter_background || theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: backend.serviceState === "active" ? (theme.colors.green || "#9ece6a")
                               : backend.serviceState === "unknown" ? (theme.colors.muted || theme.foreground)
                               : (theme.colors.red || "#f7768e")
                    }
                    Label {
                        Layout.fillWidth: true
                        text: backend.serviceState === "active" ? qsTr("Samba is running")
                              : backend.serviceState === "unknown" ? qsTr("Samba status unknown")
                              : qsTr("Samba is stopped")
                        color: theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                    }
                    Label {
                        text: backend.userName
                        color: theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                    }
                }
            }
        }
    }

    ShareDialog {
        id: shareDialog
        onPasswordRequested: passwordDialog.open()
    }

    PasswordDialog {
        id: passwordDialog
    }

    Dialog {
        id: removeDialog
        objectName: "removeDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Remove share?")
        Material.roundedScale: theme.radius
        padding: 24
        standardButtons: Dialog.NoButton

        property string shareName: ""

        function ask(share) {
            if (share === null)
                return
            shareName = share.name
            open()
        }

        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.accent
            radius: theme.radius
        }

        ColumnLayout {
            implicitWidth: 360
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("“%1” stops being shared. The folder and its files stay where they are.").arg(removeDialog.shareName)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: removeDialog.close()
                }
                Button {
                    text: qsTr("Remove")
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.removeShare(removeDialog.shareName)
                        removeDialog.close()
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.accent
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "N / Space", action: qsTr("Share a folder") },
                    { keys: "Up / Down", action: qsTr("Choose a share") },
                    { keys: "Return", action: qsTr("Open its folder") },
                    { keys: "E", action: qsTr("Edit the share") },
                    { keys: "X", action: qsTr("Remove the share") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 96
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
