import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Adds a folder as a share, or edits one. The folder comes from the desktop's
// own picker; the name and the two access switches are checked here and again
// in the backend.
Dialog {
    id: dialog
    objectName: "shareDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    title: dialog.editing ? qsTr("Edit share") : qsTr("Share a folder")
    Material.roundedScale: theme.radius
    padding: 24
    standardButtons: Dialog.NoButton
    closePolicy: Popup.CloseOnEscape

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool canAccept: folderPath !== "" && nameProblem(nameField.text) === ""

    property bool editing: false
    property string originalName: ""
    property string folderPath: ""
    property string suggestedName: ""

    signal passwordRequested()

    function openForNew() {
        editing = false
        originalName = ""
        folderPath = ""
        suggestedName = ""
        nameField.text = ""
        guestSwitch.checked = true
        readOnlySwitch.checked = false
        open()
    }

    function openForFolder(folder) {
        openForNew()
        folderPath = folder
        suggestedName = backend.defaultNameFor(folder)
        nameField.text = suggestedName
    }

    function openForEdit(index) {
        const share = backend.shares[index]
        if (!share)
            return
        editing = true
        originalName = share.name
        folderPath = share.path
        suggestedName = share.name
        nameField.text = share.name
        guestSwitch.checked = share.guest
        readOnlySwitch.checked = share.readOnly
        open()
    }

    function nameProblem(name) {
        if (name.trim() === "")
            return qsTr("Enter a share name")
        if (name !== name.trim())
            return qsTr("No leading or trailing spaces")
        if (name.length > 80)
            return qsTr("Too long")
        // A plain string, not a regular expression: the catalog test reads
        // source a token at a time and a regex literal would hide the rest.
        const forbidden = '[]/\\:*?"<>|'
        for (let i = 0; i < name.length; ++i)
            if (forbidden.indexOf(name[i]) >= 0)
                return qsTr("Can't contain [ ] / \\ : * ? \" < > |")
        if (name.toLowerCase() === "global")
            return qsTr("“global” is reserved")
        for (let i = 0; i < backend.shares.length; ++i) {
            const share = backend.shares[i]
            if (share.name.toLowerCase() === name.toLowerCase() && share.name !== dialog.originalName)
                return qsTr("A share with this name already exists")
        }
        return ""
    }

    onOpened: nameField.forceActiveFocus()
    onAccepted: {
        if (editing)
            backend.updateShare(originalName, folderPath, nameField.text, guestSwitch.checked,
                                readOnlySwitch.checked)
        else
            backend.addShare(folderPath, nameField.text, guestSwitch.checked, readOnlySwitch.checked)
    }

    Connections {
        target: backend
        function onFolderPicked(path) {
            if (!dialog.opened)
                return
            dialog.folderPath = path
            const suggestion = backend.defaultNameFor(path)
            if (!dialog.editing && (nameField.text === "" || nameField.text === dialog.suggestedName)) {
                nameField.text = suggestion
                dialog.suggestedName = suggestion
            }
        }
    }

    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || theme.accent
        radius: theme.radius
    }

    ColumnLayout {
        implicitWidth: 460
        spacing: 12
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            TextField {
                Layout.fillWidth: true
                readOnly: true
                placeholderText: qsTr("Folder to share")
                text: dialog.folderPath
            }
            Button {
                text: qsTr("Choose…")
                Material.roundedScale: theme.radius
                onClicked: backend.chooseFolder()
            }
        }

        TextField {
            id: nameField
            Layout.fillWidth: true
            placeholderText: qsTr("Share name")
            onAccepted: if (dialog.canAccept)
                            dialog.accept()
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: text !== ""
            text: dialog.nameProblem(nameField.text)
            color: theme.colors.red || "#f7768e"
            font.pixelSize: 12
        }

        Switch {
            id: guestSwitch
            text: qsTr("Guest access")
            Material.accent: theme.accent
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: guestSwitch.checked
            text: qsTr("Anyone on your network can open this share without a password.")
            color: theme.colors.muted || theme.foreground
            font.pixelSize: 12
        }

        Switch {
            id: readOnlySwitch
            text: qsTr("Read-only")
            Material.accent: theme.accent
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !guestSwitch.checked
            spacing: 8

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("People sign in with the Samba account of %1.").arg(backend.userName)
                color: theme.colors.muted || theme.foreground
                font.pixelSize: 12
            }
            Button {
                text: qsTr("Set password…")
                Material.roundedScale: theme.radius
                onClicked: dialog.passwordRequested()
            }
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
                text: dialog.editing ? qsTr("Save") : qsTr("Share")
                enabled: dialog.canAccept
                onClicked: dialog.accept()
            }
        }
    }
}
