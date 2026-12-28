import Cocoa
import FlutterMacOS
import UniformTypeIdentifiers

class MainFlutterWindow: NSWindow, NSWindowDelegate {
  private var dfu: FlutterMethodChannel?
  /// Firmware is being written: the app must not quit.
  static var updating = false

  override func awakeFromNib() {
    let flutterViewController = FlutterViewController()
    let windowFrame = self.frame
    self.contentViewController = flutterViewController
    self.setFrame(windowFrame, display: true)

    self.setContentSize(NSSize(width: 1280, height: 820))
    self.contentMinSize = NSSize(width: 760, height: 640)
    self.center()
    self.setFrameAutosaveName("main")
    self.appearance = NSAppearance(named: .darkAqua)
    self.titlebarAppearsTransparent = true
    self.titleVisibility = .hidden
    self.backgroundColor = NSColor(red: 0x1B / 255, green: 0x1A / 255, blue: 0x18 / 255, alpha: 1)

    RegisterGeneratedPlugins(registry: flutterViewController)
    Midi.register(flutterViewController.engine.binaryMessenger)
    Ble.register(flutterViewController.engine.binaryMessenger)
    FlutterMethodChannel(name: "mosaic/files", binaryMessenger: flutterViewController.engine.binaryMessenger).setMethodCallHandler { [weak self] call, result in
      guard let self = self, let a = call.arguments as? [String: Any], let t = UTType(filenameExtension: a["type"] as? String ?? "") else { return result(FlutterMethodNotImplemented) }
      switch call.method {
      case "open": self.open(t, a["message"] as? String ?? "", result)
      case "save": self.save(t, a["name"] as? String ?? "", (a["bytes"] as? FlutterStandardTypedData)?.data ?? Data(), result)
      default: result(FlutterMethodNotImplemented)
      }
    }

    let c = FlutterMethodChannel(name: "mosaic/dfu", binaryMessenger: flutterViewController.engine.binaryMessenger)
    dfu = c
    c.setMethodCallHandler { [weak self] call, result in
      switch call.method {
      case "present": result(Dfu.present)
      case "write":
        guard let d = (call.arguments as? FlutterStandardTypedData)?.data, !MainFlutterWindow.updating else { return result(FlutterError(code: "busy", message: "An update is running already.", details: nil)) }
        self?.write(d, result)
      default: result(FlutterMethodNotImplemented)
      }
    }
    self.delegate = self

    super.awakeFromNib()
  }

  private func write(_ image: Data, _ result: @escaping FlutterResult) {
    MainFlutterWindow.updating = true
    let awake = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled], reason: "Updating the pedal")
    DispatchQueue.global(qos: .userInitiated).async {
      var failed: FlutterError?
      do {
        let d = try Dfu()
        defer { d.close() }
        try d.write(image) { step, part in DispatchQueue.main.async { self.dfu?.invokeMethod("progress", arguments: [step, part]) } }
        d.start()
      } catch {
        let text = (error as? DfuError)?.errorDescription ?? "The connection to the pedal broke off."
        failed = FlutterError(code: "dfu", message: text, details: "\(error)")
      }
      DispatchQueue.main.async {
        ProcessInfo.processInfo.endActivity(awake)
        MainFlutterWindow.updating = false
        result(failed)
      }
    }
  }

  func windowShouldClose(_ sender: NSWindow) -> Bool {
    if MainFlutterWindow.updating { NSSound.beep() }
    return !MainFlutterWindow.updating
  }

  /// The player picks where to save: the name of the file, or nil.
  private func save(_ type: UTType, _ name: String, _ data: Data, _ result: @escaping FlutterResult) {
    let p = NSSavePanel()
    p.allowedContentTypes = [type]
    p.nameFieldStringValue = name
    p.beginSheetModal(for: self) { r in
      guard r == .OK, let u = p.url else { return result(nil) }
      do {
        try data.write(to: u, options: .atomic)
        result(u.lastPathComponent)
      } catch {
        result(FlutterError(code: "write", message: "The file can't be saved there", details: nil))
      }
    }
  }

  /// The player picks a file of this type: its name and content, or nil.
  private func open(_ type: UTType, _ message: String, _ result: @escaping FlutterResult) {
    let p = NSOpenPanel()
    p.allowedContentTypes = [type]
    p.message = message
    p.beginSheetModal(for: self) { r in
      guard r == .OK, let u = p.url else { return result(nil) }
      do {
        if let n = try u.resourceValues(forKeys: [.fileSizeKey]).fileSize, n > 40_000_000 {
          return result(FlutterError(code: "size", message: "This file is too large", details: nil))
        }
        let d = try Data(contentsOf: u)
        result(["name": u.deletingPathExtension().lastPathComponent, "bytes": FlutterStandardTypedData(bytes: d)])
      } catch {
        result(FlutterError(code: "read", message: "This file can't be read", details: nil))
      }
    }
  }
}
