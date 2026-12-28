import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import 'ble_midi.dart';

/// Where Bluetooth stands. [asking]: the system asks the
/// player whether the app may use it; [denied]: it may not.
enum Wireless { idle, asking, off, denied, unsupported, searching, connecting, failed, ready }

/// A way to the pedal. Bytes in both directions, and whether it is there.
abstract class Transport {
  ValueListenable<bool> get connected;
  Stream<Uint8List> get received;
  void send(Uint8List message);

  /// A real pedal, whose firmware can be updated.
  bool get real;

  /// Null where there is no Bluetooth.
  ValueListenable<Wireless>? get wireless => null;

  /// Connected, and not by cable.
  bool get isWireless => false;
  void startWireless() {}
  void stopWireless() {}

  /// Drops what is there and searches from the start.
  void retryWireless() {}

  /// Opens the system's Bluetooth settings.
  void wirelessSettings() {}
  void dispose();
}

/// USB-MIDI (apple/Midi.swift) or Bluetooth (apple/Ble.swift). The cable wins:
/// it is faster, and the pedal listens to one app at a time.
class DeviceTransport extends Transport {
  DeviceTransport() {
    _subs = [
      _usbEvents.receiveBroadcastStream().listen((e) {
        if (e is bool) _link(usb: e);
        if (e is Uint8List && _usb) _received.add(e);
      }),
      _bleEvents.receiveBroadcastStream().listen(_onBle, onError: (_) {}),
    ];
    _restore();
  }

  static const _usbMethods = MethodChannel('mosaic/midi'), _usbEvents = EventChannel('mosaic/midi/events');
  static const _bleMethods = MethodChannel('mosaic/ble'), _bleEvents = EventChannel('mosaic/ble/events');
  final _connected = ValueNotifier(false);
  final _wireless = ValueNotifier(Wireless.idle);
  final _received = StreamController<Uint8List>.broadcast(sync: true);
  final _reader = BleMidiReader();
  late final List<StreamSubscription<dynamic>> _subs;
  bool _usb = false, _ble = false, _disposed = false;
  int _packet = 20;

  /// Bluetooth was in use last time: look for the pedal again.
  Future<void> _restore() async {
    try {
      if (await _bleMethods.invokeMethod<bool>('remembered') ?? false) startWireless();
    } on MissingPluginException {
      return;
    }
  }

  void _link({bool? usb, bool? ble}) {
    if (_disposed) return;
    final was = (_usb, _ble);
    _usb = usb ?? _usb;
    _ble = ble ?? _ble;
    // another way to the pedal is a new connection: everything is read again
    if (was.$1 != _usb || (!_usb && was.$2 != _ble)) _connected.value = false;
    _connected.value = _usb || _ble;
  }

  void _onBle(dynamic e) {
    if (e is Uint8List) {
      final b = _reader.feed(e);
      if (!_usb && b.isNotEmpty) _received.add(b);
    } else if (e case [final String state, final Object? more]) {
      final s = Wireless.values.asNameMap()[state] ?? Wireless.failed;
      if (s == Wireless.ready && more is int) _packet = more.clamp(20, 180);
      _reader.reset();
      if (_disposed) return;
      _wireless.value = s;
      _link(ble: s == Wireless.ready);
    }
  }

  @override
  ValueListenable<bool> get connected => _connected;
  @override
  Stream<Uint8List> get received => _received.stream;
  @override
  bool get real => true;
  @override
  ValueListenable<Wireless> get wireless => _wireless;
  @override
  bool get isWireless => _ble && !_usb;
  @override
  void startWireless() => _bleMethods.invokeMethod<void>('start');
  @override
  void stopWireless() => _bleMethods.invokeMethod<void>('stop');
  @override
  void retryWireless() => _bleMethods.invokeMethod<void>('again');
  @override
  void wirelessSettings() => _bleMethods.invokeMethod<void>('settings');
  @override
  void send(Uint8List message) {
    if (_usb) {
      _usbMethods.invokeMethod<void>('send', message);
    } else if (_ble) {
      for (final p in blePackets(message, _packet)) {
        _bleMethods.invokeMethod<void>('send', p);
      }
    }
  }

  @override
  void dispose() {
    _disposed = true;
    for (final s in _subs) {
      s.cancel();
    }
    _received.close();
    _connected.dispose();
    _wireless.dispose();
  }
}
