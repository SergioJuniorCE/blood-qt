import QtQuick

Item {
    Window { id: window }
    Component.onCompleted: {
        Blood.send("")
        Blood.send(Blood.state.rows[0].name)
        Blood.send(!Blood.send("x".repeat(65537)) ? "bounded" : "failed")
        const before = Blood.windowId(window)
        window.show()
        Blood.send(before === "0" && Number(Blood.windowId(window)) > 0 && Blood.windowId(null) === "0" ? "handle" : "failed")
        const shown = Blood.releaseGraphics(window)
        window.hide()
        Blood.send(!shown && Blood.releaseGraphics(window) && !Blood.releaseGraphics(null) ? "released" : "failed")
    }
    Timer {
        running: true
        interval: 30
        onTriggered: Qt.quit()
    }
}
