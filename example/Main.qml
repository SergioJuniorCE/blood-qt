import QtQuick
import QtQuick.Controls

ApplicationWindow {
    width: 320
    height: 180
    visible: true
    title: Blood.state.caption

    Button {
        id: button
        anchors.centerIn: parent
        text: Blood.state.caption + ": " + Blood.state.count
        onClicked: Blood.send("increment")
        onTextChanged: if (Blood.state.smoke && Blood.state.count === 1) Blood.send(text)
    }

    Component.onCompleted: if (Blood.state.smoke) button.click()
}
