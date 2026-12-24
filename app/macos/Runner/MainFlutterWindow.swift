import Cocoa
import FlutterMacOS
import UniformTypeIdentifiers
import UniformTypeIdentifiers

class MainFlutterWindow: NSWindow {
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
    FlutterMethodChannel(name: "mosaic/files", binaryMessenger: flutterViewController.engine.binaryMessenger).setMethodCallHandler { [weak self] call, result in
      guard call.method == "open", let self = self, let a = call.arguments as? [String: String], let t = UTType(filenameExtension: a["type"] ?? "") else { return result(FlutterMethodNotImplemented) }
      self.open(t, a["message"] ?? "", result)
    }

    super.awakeFromNib()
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
