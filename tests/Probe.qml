import QtQuick

Item {
    Component.onCompleted: {
        Blood.send("")
        Blood.send(Blood.state.rows[0].name)
        Blood.send(!Blood.send("x".repeat(65537)) ? "bounded" : "failed")
    }
    Timer {
        running: true
        interval: 30
        onTriggered: Qt.quit()
    }
}
