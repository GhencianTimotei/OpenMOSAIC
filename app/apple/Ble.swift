// The pedal over Bluetooth LE MIDI ("Mosaic Midi"), for macOS and iOS. Finds it,
// connects, and stays connected until told otherwise. The system asks the player
// to pair the first time. Sends to Dart: ["state", more], or received packets.
// What is inside the packets is Dart's business, see lib/ble_midi.dart.
import CoreBluetooth
import Foundation
#if os(macOS)
import AppKit
import FlutterMacOS
#else
import Flutter
import UIKit
#endif

final class Ble: NSObject, FlutterStreamHandler, CBCentralManagerDelegate, CBPeripheralDelegate {
  private static var shared: Ble?
  private static let service = CBUUID(string: "03B80E5A-EDE8-4B33-A751-6CE34EC4C700")
  private static let midi = CBUUID(string: "7772E5DB-3868-4112-A1A9-F2669D106BF3")
  private var central: CBCentralManager?
  private var pedal: CBPeripheral?, port: CBCharacteristic?
  private var wanted = false, ready = false
  private var queue = [Data]()
  private var sink: FlutterEventSink?
  private var watchdog: Timer?, again: Timer?
  private var known: CBPeripheral?  // the pedal of last time; connects as soon as it is near
  private var awake: NSObjectProtocol?

  static func register(_ messenger: FlutterBinaryMessenger) {
    let b = Ble()
    shared = b
    FlutterEventChannel(name: "mosaic/ble/events", binaryMessenger: messenger).setStreamHandler(b)
    FlutterMethodChannel(name: "mosaic/ble", binaryMessenger: messenger).setMethodCallHandler { call, result in
      switch call.method {
      case "remembered": return result(UserDefaults.standard.bool(forKey: "bluetooth"))
      case "start":
        UserDefaults.standard.set(true, forKey: "bluetooth")
        b.start()
      case "stop":
        UserDefaults.standard.set(false, forKey: "bluetooth")
        b.stop()
      case "again":
        UserDefaults.standard.set(true, forKey: "bluetooth")
        b.stop()
        b.start()
      case "settings": b.settings()
      case "send":
        guard let d = call.arguments as? FlutterStandardTypedData else { return result(nil) }
        if b.ready { b.queue.append(d.data) }
        b.flush()
      default: return result(FlutterMethodNotImplemented)
      }
      result(nil)
    }
  }

  private func say(_ state: String, _ more: Any = "") {
    note("state \(state) \(more)")
    sink?([state, more])
  }

  /// The first call makes the system ask whether the app may use Bluetooth.
  private func start() {
    wanted = true
    // otherwise macOS slows the app down while its window is covered, and packets come seconds late
    if awake == nil { awake = ProcessInfo.processInfo.beginActivity(options: .userInitiatedAllowingIdleSystemSleep, reason: "Connected to the pedal") }
    if CBCentralManager.authorization == .notDetermined { say("asking") }
    if central == nil { central = CBCentralManager(delegate: self, queue: .main) } else { look() }
  }

  /// Where the player can remove an old pairing; apps may not do that.
  private func settings() {
    #if os(macOS)
    if let u = URL(string: "x-apple.systempreferences:com.apple.BluetoothSettings") { NSWorkspace.shared.open(u) }
    #else
    if let u = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(u) }
    #endif
  }

  /// So that the pedal stops sending at once. Otherwise its Bluetooth chip keeps
  /// what nobody takes, and hands it out first next time.
  private func goodbye() {
    guard ready, let p = pedal, let c = port else { return }
    queue = []
    p.writeValue(Data([0x80, 0x80, 0xF0, 0x7D, 0x4F, 0x4D, 0x03, 0x02, 0x80, 0xF7]), for: c, type: .withoutResponse)
    Thread.sleep(forTimeInterval: 0.15)  // it must be out before the connection or the app ends
  }
  static func quit() { shared?.goodbye() }

  private func stop() {
    goodbye()
    wanted = false
    if let a = awake { ProcessInfo.processInfo.endActivity(a) }
    awake = nil
    watchdog?.invalidate()
    again?.invalidate()
    if central?.state == .poweredOn { central?.stopScan() }
    if let k = known { central?.cancelPeripheralConnection(k) }
    known = nil
    if let p = pedal { central?.cancelPeripheralConnection(p) }
    gone()
    say("idle")
  }

  private func gone() {
    watchdog?.invalidate()
    pedal?.delegate = nil
    pedal = nil
    port = nil
    ready = false
    queue = []
  }

  private func look() {
    guard wanted, let c = central, pedal == nil else { return }
    if c.state == .unknown || c.state == .resetting { return }  // it will say more soon
    guard c.state == .poweredOn else { return say(c.state == .unauthorized ? "denied" : c.state == .unsupported ? "unsupported" : "off") }
    say("searching")
    if taken() { return }
    c.scanForPeripherals(withServices: nil)
    if let s = UserDefaults.standard.string(forKey: "pedal"), let id = UUID(uuidString: s), let p = c.retrievePeripherals(withIdentifiers: [id]).first {
      known = p
      c.connect(p)  // waits without a limit, see didConnect
    }
    again?.invalidate()
    again = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] t in
      guard let self, self.wanted, self.pedal == nil, self.central?.state == .poweredOn else { return t.invalidate() }
      _ = self.taken()
    }
  }

  /// The system, or another app, may have the pedal already, also in the middle of
  /// the search. Then it is not announced any more. The system lists it only under
  /// services it has looked up itself, so not always under MIDI.
  private func taken() -> Bool {
    let all = central?.retrieveConnectedPeripherals(withServices: [Ble.service] + ["1800", "1801", "180A", "180F"].map { CBUUID(string: $0) }) ?? []
    note("connected to this device: \(all.map { "\($0.name ?? "?") \($0.identifier)" })")
    guard let p = all.first(where: { mosaic($0.name) }) else { return false }
    connect(p)
    return true
  }

  private func mosaic(_ name: String?) -> Bool { name?.lowercased().hasPrefix("mosaic") ?? false }

  private func connect(_ p: CBPeripheral) {
    central?.stopScan()
    again?.invalidate()
    if let k = known, k != p { central?.cancelPeripheralConnection(k) }
    known = nil
    pedal = p
    p.delegate = self
    say("connecting")
    central?.connect(p)
    // long, because the player may have to answer the question about pairing
    watchdog?.invalidate()
    watchdog = Timer.scheduledTimer(withTimeInterval: 45, repeats: false) { [weak self] _ in
      guard let self, !self.ready else { return }
      self.fail("The pedal did not answer")
    }
  }

  private func fail(_ why: String) {
    NSLog("Bluetooth: %@", why)
    note(why)
    if let p = pedal { central?.cancelPeripheralConnection(p) }
    gone()
    say("failed", why)
    DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in self?.look() }
  }

  func centralManagerDidUpdateState(_ c: CBCentralManager) {
    if c.state != .poweredOn { gone() }
    look()
  }
  func centralManager(_: CBCentralManager, didDiscover p: CBPeripheral, advertisementData a: [String: Any], rssi _: NSNumber) {
    let offers = a[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID] ?? []
    let name = a[CBAdvertisementDataLocalNameKey] as? String ?? p.name
    if mosaic(name) { note("heard \(name ?? "") \(p.identifier) \(offers)") }
    if pedal == nil, mosaic(name), offers.isEmpty || offers.contains(Ble.service) { connect(p) }
  }
  func centralManager(_: CBCentralManager, didConnect p: CBPeripheral) {
    if pedal == nil, p == known { connect(p) }
    if p == pedal { p.discoverServices([Ble.service]) }
  }
  func centralManager(_: CBCentralManager, didFailToConnect p: CBPeripheral, error e: Error?) { if p == pedal { fail(e?.localizedDescription ?? "no connection") } }
  func centralManager(_: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error e: Error?) { if p == pedal { fail(e?.localizedDescription ?? "disconnected") } }

  func peripheral(_ p: CBPeripheral, didDiscoverServices e: Error?) {
    guard let s = p.services?.first(where: { $0.uuid == Ble.service }) else { return fail(e?.localizedDescription ?? "It has no MIDI") }
    p.discoverCharacteristics([Ble.midi], for: s)
  }
  func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error e: Error?) {
    guard let c = s.characteristics?.first(where: { $0.uuid == Ble.midi }) else { return fail(e?.localizedDescription ?? "It has no MIDI") }
    port = c
    p.setNotifyValue(true, for: c)  // this is where pairing happens
  }
  func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error e: Error?) {
    guard e == nil, c.isNotifying else { return fail(e?.localizedDescription ?? "not paired") }
    watchdog?.invalidate()
    ready = true
    UserDefaults.standard.set(p.identifier.uuidString, forKey: "pedal")
    say("ready", p.maximumWriteValueLength(for: .withoutResponse))
  }
  func peripheral(_: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error _: Error?) {
    guard let v = c.value, !v.isEmpty else { return }
    record(v)
    sink?(FlutterStandardTypedData(bytes: v))
  }
  func peripheralIsReady(toSendWriteWithoutResponse _: CBPeripheral) { flush() }

  /// To measure the link: open OpenMOSAIC.app --args -bluetoothLog YES
  /// writes the time and bytes of each packet, and each step of connecting, to bluetooth.log in the temporary folder.
  private lazy var log: FileHandle? = {
    guard UserDefaults.standard.bool(forKey: "bluetoothLog") else { return nil }
    let u = FileManager.default.temporaryDirectory.appendingPathComponent("bluetooth.log")
    FileManager.default.createFile(atPath: u.path, contents: nil)
    return try? FileHandle(forWritingTo: u)
  }()
  private func note(_ t: @autoclosure () -> String) {
    guard let l = log else { return }
    l.write(Data((String(format: "%.3f ", Date().timeIntervalSince1970) + t() + "\n").utf8))
  }
  private func record(_ v: Data) { note(v.map { String(format: "%02x", $0) }.joined()) }

  private func flush() {
    guard ready, let p = pedal, let c = port else { return }
    while !queue.isEmpty, p.canSendWriteWithoutResponse { p.writeValue(queue.removeFirst(), for: c, type: .withoutResponse) }
  }

  func onListen(withArguments _: Any?, eventSink events: @escaping FlutterEventSink) -> FlutterError? {
    sink = events
    return nil
  }
  func onCancel(withArguments _: Any?) -> FlutterError? {
    sink = nil
    return nil
  }
}
