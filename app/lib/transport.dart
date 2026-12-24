import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

/// A way to the pedal. Bytes in both directions, and whether it is there.
abstract class Transport {
  ValueListenable<bool> get connected;
  Stream<Uint8List> get received;
  void send(Uint8List message);
  void dispose();
}

/// USB-MIDI through CoreMIDI, see apple/Midi.swift.
class UsbTransport implements Transport {
  UsbTransport() {
    _sub = _events.receiveBroadcastStream().listen((e) {
      if (e is bool) _connected.value = e;
      if (e is Uint8List) _received.add(e);
    });
  }
  static const _methods = MethodChannel('mosaic/midi');
  static const _events = EventChannel('mosaic/midi/events');
  final _connected = ValueNotifier(false);
  final _received = StreamController<Uint8List>.broadcast(sync: true);
  late final StreamSubscription<dynamic> _sub;

  @override
  ValueListenable<bool> get connected => _connected;
  @override
  Stream<Uint8List> get received => _received.stream;
  @override
  void send(Uint8List message) => _methods.invokeMethod<void>('send', message);
  @override
  void dispose() {
    _sub.cancel();
    _received.close();
    _connected.dispose();
  }
}
