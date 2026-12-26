<div align="center">

# 🩸 blood-qt

**Qt Quick on the outside. Blood on the inside.**

Draw your interface in QML and run it from a [Blood](https://github.com/anomalyco/blood) event loop.

[![CI](https://github.com/SergioJuniorCE/blood-qt/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/SergioJuniorCE/blood-qt/actions/workflows/ci.yml)
![Qt 6](https://img.shields.io/badge/Qt-6-41cd52)
![Blood 0.0.19](https://img.shields.io/badge/Blood-0.0.19-d3213c)
![Linux and Windows](https://img.shields.io/badge/Linux%20%7C%20Windows-x64-17191d)
[![License: MIT](https://img.shields.io/badge/license-MIT-17191d)](LICENSE)

<img src="https://raw.githubusercontent.com/SergioJuniorCE/BloodSB/blood-rewrite/docs/assets/readme/bloodsb.png" width="820" alt="The BloodSB status bar and three of its popups, drawn with Qt Quick through blood-qt">

<sub><a href="https://github.com/SergioJuniorCE/BloodSB">BloodSB</a>, a Windows status bar with 36 widgets, runs on blood-qt.</sub>

</div>

## The whole idea

Blood owns the state. QML shows it and sends actions back.

```blood
qt.number("count", count)
while qt.wait(250) {
    if qt.next() is .Some(action) {
        if action == "increment" {
            count += 1.0
            qt.number("count", count)
        }
    }
}
```

```qml
Button {
    text: "Count: " + Blood.state.count
    onClicked: Blood.send("increment")
}
```

- **Live bindings.** Publish text, numbers, booleans or JSON, and QML updates itself.
- **Small on purpose.** A property map, a message queue and a C ABI bridge to Qt 6.
- **Your loop.** Blood waits, reads messages and decides when to stop.
- **Nothing extra at runtime.** Only Qt and the bridge library, no Python.

The complete program is in [`example/`](example).

## Try the counter on Linux

Use Blood 0.0.19, Clang, a C++17 compiler, CMake 3.21+ and a Qt 6 development installation with Qt Quick and Qt Quick Controls. CI uses Qt 6.10.2. Set `Qt6_ROOT` to the Qt kit directory if CMake cannot find it.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
export LIBRARY_PATH="$PWD/build:$LIBRARY_PATH"
export LD_LIBRARY_PATH="$PWD/build:$LD_LIBRARY_PATH"
blood build counter.main -o build/counter
build/counter
```

Run from the checkout root. Click the button to increment the value in Blood. For headless tests run

```sh
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
blood test
build/counter --smoke
```

## Use in a project

Add the Blood package with `blood pkg add github:SergioJuniorCE/blood-qt@REV --path qt --allow-ffi`, replacing REV with a full commit SHA. Build the native library from the same commit. On Windows, use CMake with the MSVC x64 Qt kit and `cmake --build build --config Release`. Link the emitted Blood objects with `build/Release/bloodqt.lib`. Ship the DLL, Qt runtime, platform plugin and the QML modules your files import. The Windows CI artifact contains only the bridge DLL and import library.

On the GUI thread, provide `qt.Host`, call `qt.open()` once and use `defer qt.close()`. Open creates its own QGuiApplication. Use `qt.import_path(directory)` for local modules and `qt.load(path)` for each local QML root. Check both open and load for failure. Initialize fields before loading. See [the Blood loop](example/main.blood) and [the QML window](example/Main.qml).

| Blood | QML |
| --- | --- |
| `qt.text("label", value)` | `Blood.state.label` |
| `qt.number("count", n)` | `Blood.state.count` |
| `qt.boolean("ready", flag)` | `Blood.state.ready` |
| `qt.json("rows", json)` | `Blood.state.rows` as an array or object |
| `qt.next()` returning `Option<str>` | `Blood.send("increment")` |
| A window's native handle, for your own native code | `Blood.windowId(window)`, a decimal string, `"0"` until first shown |
| Free a hidden window's graphics memory | `Blood.releaseGraphics(window)`, `false` while it shows |
| Free unused script objects once a page has settled | `qt.trim()` |
| Choose where to find characters a font lacks, without Qt loading every font | `qt.fallbacks("Segoe UI", "Segoe UI Emoji\nSegoe UI Symbol")` |
| Load QML from one file made with `rcc --binary`, which is much faster on Windows | `qt.resources("ui.rcc")`, then paths such as `":/ui/Main.qml"` |
| End `qt.wait` from another thread on Windows | Post the registered message `BloodQtWake` to the thread that called `qt.open` with `PostThreadMessage` |

Use ordinary property names that do not shadow Qt object members. Invalid JSON returns false and keeps the prior value. Use strings for integers beyond JavaScript's safe range. `qt.wait(ms)` dispatches events until a message or timeout, returning false on Qt.quit(), Qt.exit() or the last window closing. Drain messages between waits. Sending returns false for a full queue (256 messages) or a message over 65,536 UTF-16 units.

Load only trusted QML. This early API exposes a property map and a FIFO of UTF-8 strings. Application-specific QML types and services belong in the application. Native callbacks into Blood, embedding in an existing Qt process and a general Qt class binding generator are outside this version.

## License

MIT for the bridge and examples. Qt is a separate dependency with its own license terms.

---

<div align="center">

**More in Blood** 🩸

[Bloodshot](https://github.com/SergioJuniorCE/Bloodshot) screenshots · [BloodSB](https://github.com/SergioJuniorCE/BloodSB) status bar · [NanoCast](https://github.com/SergioJuniorCE/nanocast) launcher · [blood-qt](https://github.com/SergioJuniorCE/blood-qt) Qt Quick bindings

</div>
