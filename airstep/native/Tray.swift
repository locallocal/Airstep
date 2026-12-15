import AppKit

final class Tray: NSObject {
    private let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    let menu = NSMenu()

    override init() {
        super.init()
        item.button?.title = "Airstep"
        item.button?.toolTip = "Airstep · 桌面助手"
        for (label, selector) in [("打开面板", #selector(openPanel)),
                                  ("停止当前任务", #selector(stopTask)),
                                  ("退出 Airstep", #selector(quit))] {
            let entry = NSMenuItem(title: label, action: selector, keyEquivalent: "")
            entry.target = self
            menu.addItem(entry)
        }
        item.menu = menu
    }

    func signal(_ message: String) {
        FileHandle.standardOutput.write(Data((message + "\n").utf8))
    }
    @objc func openPanel() { signal("open") }
    @objc func stopTask() { signal("stop") }
    @objc func quit() {
        signal("quit")
        NSApp.terminate(nil)
    }
}

let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let tray = Tray()
if CommandLine.arguments.contains("--smoke") {
    DispatchQueue.main.async {
        for i in 0..<3 { tray.menu.performActionForItem(at: i) }
    }
} else {
    FileHandle.standardInput.readabilityHandler = { handle in
        if handle.availableData.isEmpty {
            handle.readabilityHandler = nil
            DispatchQueue.main.async { NSApp.terminate(nil) }
        }
    }
}
tray.signal("ready")
app.run()
