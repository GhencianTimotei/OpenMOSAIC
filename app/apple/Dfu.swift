// Writes firmware to the pedal's bootloader ("Lupgrader") over USB. macOS only.
// The same steps as openmosaic/tools/dfuse_write.py: one erase, blocks of 4096
// bytes, everything read back and compared, and only then the pedal is started.
// The bootloader itself can't be reached this way.
#if os(macOS)
import Foundation
import IOKit
import IOKit.usb.IOUSBLib

struct DfuError: LocalizedError {
  let errorDescription: String?
  init(_ s: String) { errorDescription = s }
}

final class Dfu {
  private static let vendor = 0x33C3, product = 0x6679, block = 4096
  private enum Request { static let download: UInt8 = 1, upload: UInt8 = 2, status: UInt8 = 3, clear: UInt8 = 4, abort: UInt8 = 6 }
  private enum State { static let idle: UInt8 = 2, downloaded: UInt8 = 5, uploading: UInt8 = 9, failed: UInt8 = 10 }

  private static func service() -> io_service_t {
    let m = IOServiceMatching("IOUSBHostDevice") as NSMutableDictionary
    m["idVendor"] = vendor
    m["idProduct"] = product
    return IOServiceGetMatchingService(kIOMainPortDefault, m)
  }

  /// The pedal is in update mode.
  static var present: Bool {
    let s = service()
    if s != 0 { IOObjectRelease(s) }
    return s != 0
  }

  // IOUSBLib, not the newer IOUSBHost: the sandbox lets an app open only this one.
  private typealias Device = UnsafeMutablePointer<UnsafeMutablePointer<IOUSBDeviceStruct182>?>
  private let device: Device

  private static func id(_ s: String) -> CFUUID { CFUUIDCreateFromString(nil, s as CFString) }

  init() throws {
    let s = Dfu.service()
    guard s != 0 else { throw DfuError("The pedal is not in update mode.") }
    defer { IOObjectRelease(s) }
    var plugin: UnsafeMutablePointer<UnsafeMutablePointer<IOCFPlugInInterface>?>?, score: Int32 = 0
    let made = IOCreatePlugInInterfaceForService(s, Dfu.id("9DC7B780-9EC0-11D4-A54F-000A27052861"), Dfu.id("C244E858-109C-11D4-91D4-0050E4C6426F"), &plugin, &score)
    guard made == kIOReturnSuccess, let plugin else { throw Dfu.broken(made) }
    defer { _ = plugin.pointee?.pointee.Release(plugin) }
    var d: UnsafeMutableRawPointer?
    let found = plugin.pointee?.pointee.QueryInterface(plugin, CFUUIDGetUUIDBytes(Dfu.id("152FC496-4891-11D5-9D52-000A27801E86")), &d)
    guard found == 0, let d else { throw Dfu.broken(kIOReturnUnsupported) }
    device = d.assumingMemoryBound(to: UnsafeMutablePointer<IOUSBDeviceStruct182>?.self)
    let opened = device.pointee!.pointee.USBDeviceOpen(device)
    if opened != kIOReturnSuccess {
      _ = device.pointee!.pointee.Release(device)
      throw opened == kIOReturnExclusiveAccess ? DfuError("Another program is using the pedal. Quit ToneCommand and try again.") : Dfu.broken(opened)
    }
  }

  func close() {
    _ = device.pointee!.pointee.USBDeviceClose(device)
    _ = device.pointee!.pointee.Release(device)
  }

  private static func broken(_ code: IOReturn) -> DfuError {
    DfuError("The connection to the pedal broke off (USB error \(String(UInt32(bitPattern: code), radix: 16))).")
  }

  @discardableResult
  private func transfer(_ request: UInt8, _ value: Int = 0, _ data: NSMutableData? = nil, read: Bool = false) throws -> Int {
    var r = IOUSBDevRequestTO(
      bmRequestType: read ? 0xA1 : 0x21, bRequest: request, wValue: UInt16(value), wIndex: 0, wLength: UInt16(data?.length ?? 0),
      pData: data?.mutableBytes, wLenDone: 0, noDataTimeout: 10000, completionTimeout: 10000)
    let e = device.pointee!.pointee.DeviceRequestTO(device, &r)
    guard e == kIOReturnSuccess else { throw Dfu.broken(e) }
    return Int(r.wLenDone)
  }

  private func status() throws -> (state: UInt8, wait: Double) {
    let d = NSMutableData(length: 6)!
    guard try transfer(Request.status, 0, d, read: true) == 6 else { throw DfuError("The pedal gave no proper answer.") }
    let b = [UInt8](d as Data)
    return (b[4], Double(Int(b[1]) | Int(b[2]) << 8 | Int(b[3]) << 16) / 1000)
  }

  /// Waits until the bootloader has done what it was told.
  private func settle(_ what: String, atMost seconds: Double = 5) throws {
    let end = Date() + seconds
    while true {
      let (state, wait) = try status()
      if state == State.downloaded || state == State.idle { return }
      if state == State.failed || state == State.uploading { throw DfuError("The pedal refused \(what).") }
      if Date() > end { throw DfuError("The pedal took too long: \(what).") }
      Thread.sleep(forTimeInterval: min(max(wait, 0.002), 1))
    }
  }

  private func ready() throws {
    for _ in 0..<8 {
      let s = try status().state
      if s == State.idle { return }
      if s == State.failed { _ = try? transfer(Request.clear) } else { _ = try? transfer(Request.abort) }
      Thread.sleep(forTimeInterval: 0.01)
    }
    throw DfuError("The pedal is not ready for an update.")
  }

  private func command(_ code: UInt8, _ address: UInt32, _ what: String, atMost seconds: Double = 5) throws {
    var b = [code]
    b += (0..<4).map { UInt8(truncatingIfNeeded: address >> (8 * $0)) }
    try transfer(Request.download, 0, NSMutableData(data: Data(b)))
    try settle(what, atMost: seconds)
  }

  func read(_ length: Int, _ progress: (Double) -> Void) throws -> Data {
    try ready()
    try command(0x21, 0, "the address")
    try ready()
    var out = Data(), n = 2
    while out.count < length {
      let d = NSMutableData(length: Dfu.block)!
      let got = try transfer(Request.upload, n, d, read: true)
      if got == 0 { break }
      out += (d as Data).prefix(got)
      n += 1
      progress(min(1, Double(out.count) / Double(length)))
    }
    try ready()
    return out.prefix(length)
  }

  /// Leaves the pedal in update mode if anything goes wrong.
  func write(_ image: Data, _ progress: (String, Double) -> Void) throws {
    progress("write", 0)
    try ready()
    try command(0x41, 0, "to erase", atMost: 60)
    try command(0x21, 0, "the address")
    var at = 0, n = 2
    while at < image.count {
      let part = image.subdata(in: at..<min(at + Dfu.block, image.count))
      try transfer(Request.download, n, NSMutableData(data: part))
      try settle("a piece of the firmware", atMost: 10)
      at += part.count
      n += 1
      progress("write", Double(at) / Double(image.count))
    }
    let back = try read(image.count) { progress("check", $0) }
    guard back == image else { throw DfuError("The firmware on the pedal is not what was sent.") }
  }

  /// Starts what is on the pedal. It disappears from USB while answering.
  func start() {
    try? ready()
    try? command(0x21, 0, "the address")
    _ = try? transfer(Request.download)
    _ = try? status()
  }
}
#endif
