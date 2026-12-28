// The pedal over CoreMIDI, for macOS and iOS. Finds the USB device "Mosaic",
// follows it being plugged in and out, and passes the bytes on. Sends to Dart:
// true / false = pedal there or not, otherwise received bytes.
import CoreMIDI
import Foundation
#if os(macOS)
import FlutterMacOS
#else
import Flutter
#endif

final class Midi: NSObject, FlutterStreamHandler {
  private static var shared: Midi?
  private var client = MIDIClientRef(), input = MIDIPortRef(), output = MIDIPortRef()
  private var source = MIDIEndpointRef(), destination = MIDIEndpointRef()
  private var sink: FlutterEventSink?

  static func register(_ messenger: FlutterBinaryMessenger) {
    let m = Midi()
    shared = m
    FlutterEventChannel(name: "mosaic/midi/events", binaryMessenger: messenger).setStreamHandler(m)
    FlutterMethodChannel(name: "mosaic/midi", binaryMessenger: messenger).setMethodCallHandler { call, result in
      guard call.method == "send", let d = call.arguments as? FlutterStandardTypedData else { return result(FlutterMethodNotImplemented) }
      m.send([UInt8](d.data))
      result(nil)
    }
  }

  private override init() {
    super.init()
    MIDIClientCreateWithBlock("MOSAIC" as CFString, &client) { [weak self] n in
      if n.pointee.messageID == .msgSetupChanged { DispatchQueue.main.async { self?.find() } }
    }
    MIDIInputPortCreateWithBlock(client, "in" as CFString, &input) { [weak self] list, _ in
      var bytes = [UInt8]()
      for p in list.unsafeSequence() {
        // the packet's bytes may go on beyond the 256 its Swift type shows
        let n = Int(p.pointee.length), at = MemoryLayout<MIDIPacket>.offset(of: \MIDIPacket.data)!
        bytes += UnsafeRawBufferPointer(start: UnsafeRawPointer(p) + at, count: n)
      }
      DispatchQueue.main.async { self?.sink?(FlutterStandardTypedData(bytes: Data(bytes))) }
    }
    MIDIOutputPortCreate(client, "out" as CFString, &output)
  }

  /// To test Bluetooth with the cable in: open OpenMOSAIC.app --args -noCable YES
  private let noCable = UserDefaults.standard.bool(forKey: "noCable")

  private func isPedal(_ e: MIDIEndpointRef) -> Bool {
    if noCable { return false }
    var offline: Int32 = 0, s: Unmanaged<CFString>?
    MIDIObjectGetIntegerProperty(e, kMIDIPropertyOffline, &offline)
    guard offline == 0, MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s) == noErr,
      let name = s?.takeRetainedValue() as String? else { return false }
    return name.lowercased() == "mosaic"  // over Bluetooth it is "Mosaic Midi", which does not answer
  }

  private func find() {
    let s = (0..<MIDIGetNumberOfSources()).map(MIDIGetSource).first(where: isPedal) ?? 0
    let d = (0..<MIDIGetNumberOfDestinations()).map(MIDIGetDestination).first(where: isPedal) ?? 0
    if s != source {
      if source != 0 { MIDIPortDisconnectSource(input, source) }
      if s != 0 { MIDIPortConnectSource(input, s, nil) }
    }
    if s != source || d != destination {
      source = s
      destination = d
      sink?(false)
      if s != 0 && d != 0 { sink?(true) }
    }
  }

  private func send(_ bytes: [UInt8]) {
    guard destination != 0, bytes.count <= 200 else { return }
    var list = MIDIPacketList()
    let p = MIDIPacketListInit(&list)
    _ = MIDIPacketListAdd(&list, MemoryLayout<MIDIPacketList>.size, p, 0, bytes.count, bytes)
    MIDISend(output, destination, &list)
  }

  func onListen(withArguments _: Any?, eventSink events: @escaping FlutterEventSink) -> FlutterError? {
    sink = events
    find()
    events(source != 0 && destination != 0)
    return nil
  }
  func onCancel(withArguments _: Any?) -> FlutterError? {
    sink = nil
    return nil
  }
}
