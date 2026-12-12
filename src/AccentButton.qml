import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A Material button filled with the accent. Its caption reads on the accent
// in every theme, which Material's own choice doesn't guarantee.
Button {
    id: button
    highlighted: true
    Material.roundedScale: theme.radius

    contentItem: Label {
        text: button.text
        font: button.font
        color: theme.accentForeground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
