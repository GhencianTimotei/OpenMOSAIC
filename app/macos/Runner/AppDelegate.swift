import Cocoa
import FlutterMacOS

@main
class AppDelegate: FlutterAppDelegate {
  override func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
    return true
  }

  /// Not while firmware is being written.
  override func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
    if !MainFlutterWindow.updating { return super.applicationShouldTerminate(sender) }
    NSSound.beep()
    return .terminateCancel
  }

  override func applicationWillTerminate(_ notification: Notification) {
    Ble.quit()
    super.applicationWillTerminate(notification)
  }

  override func applicationSupportsSecureRestorableState(_ app: NSApplication) -> Bool {
    return true
  }
}
