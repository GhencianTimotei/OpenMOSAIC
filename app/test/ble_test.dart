import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:mosaic_app/ble_midi.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/protocol.dart';
import 'package:mosaic_app/transport.dart';

class _Counting extends DemoTransport {
  _Counting() : super(File('assets/demo.txt').readAsStringSync());
  int described = 0;
  @override
  void send(Uint8List message) {
    if (message[4] == Op.describe) described++;
    super.send(message);
  }
}

void main() {
  testWidgets('the descriptions of the modules are read once per firmware', (t) async {
    final dir = Directory.systemTemp.createTempSync('mosaic');
    Future<int> connect() async {
      final d = _Counting(), p = Pedal(d, memory: dir);
      await t.pump(const Duration(seconds: 2));
      expect(p.link, Link.ready);
      expect(p.modules.length, greaterThan(10));
      expect(p.modules.every((m) => m.complete), isTrue);
      p.dispose();
      await t.pump(const Duration(seconds: 12));
      return d.described;
    }

    expect(await connect(), greaterThan(10));
    expect(await connect(), 0);
    final f = dir.listSync().single as File;
    final b = f.readAsBytesSync();
    f.writeAsBytesSync(b.sublist(0, b.length - 40));
    expect(await connect(), greaterThan(10), reason: 'damaged');
    expect(await connect(), 0, reason: 'repaired');
    dir.deleteSync(recursive: true);
  });

  test('packets', () {
    final r = math.Random(1);
    for (var i = 0; i < 2000; i++) {
      final m = Uint8List.fromList([0xF0, for (var k = r.nextInt(300); k > 0; k--) r.nextInt(128), 0xF7]), max = 5 + r.nextInt(100);
      final p = blePackets(m, max), reader = BleMidiReader();
      expect(p.every((e) => e.length <= max && e[0] >= 0x80), isTrue);
      expect([for (final e in p) ...reader.feed(e)], m);
    }
    expect(blePackets(Uint8List.fromList([0xF0, 1, 2, 0xF7]), 20), [
      [0x80, 0x80, 0xF0, 1, 2, 0x80, 0xF7],
    ]);
  });

  test('as the pedal sends it: cut anywhere, a time stamp in front of every packet', () {
    final r = math.Random(4), reader = BleMidiReader(), all = <int>[], got = <int>[];
    final stream = <int>[];
    for (var i = 0; i < 3000; i++) {
      final m = [0xF0, for (var k = r.nextInt(40); k > 0; k--) r.nextInt(128), 0xF7];
      all.addAll(m);
      stream.addAll(m);
    }
    for (var at = 0; at < stream.length;) {
      final n = math.min(1 + r.nextInt(70), stream.length - at);
      final p = <int>[0x80];
      if (stream[at] < 0x80 || stream[at] == 0xF7) p.add(0x80);
      for (final v in stream.skip(at).take(n)) {
        if (v >= 0x80) p.add(0x80);
        p.add(v);
      }
      got.addAll(reader.feed(Uint8List.fromList(p)));
      at += n;
    }
    expect(got, all);
  });

  test('two messages in a packet, clock in between, rubbish', () {
    final r = BleMidiReader();
    expect(r.feed(Uint8List.fromList([0x80, 0x81, 0xF0, 1, 0x82, 0xF8, 2, 0x83, 0xF7, 0x84, 0xF0, 3, 0x85, 0xF7])), [0xF0, 1, 2, 0xF7, 0xF0, 3, 0xF7]);
    expect(r.feed(Uint8List.fromList([0x80, 0x81, 0x90, 60, 100])), isEmpty);
    expect(r.feed(Uint8List.fromList([5, 6])), isEmpty);
    expect(r.feed(Uint8List(0)), isEmpty);
    final x = math.Random(3);
    for (var i = 0; i < 5000; i++) {
      r.feed(Uint8List.fromList([for (var k = x.nextInt(30); k > 0; k--) x.nextInt(256)]));
    }
  });

  testWidgets('cable and Bluetooth: the cable wins, every change is a new connection', (t) async {
    final m = t.binding.defaultBinaryMessenger, calls = <String>[], sent = <String>[];
    m.setMockMethodCallHandler(const MethodChannel('mosaic/ble'), (c) async {
      calls.add(c.method);
      if (c.method == 'send') sent.add('ble');
      return c.method == 'remembered' ? true : null;
    });
    m.setMockMethodCallHandler(const MethodChannel('mosaic/midi'), (c) async {
      sent.add('usb');
      return null;
    });
    MockStreamHandlerEventSink? usb, ble;
    m.setMockStreamHandler(
      const EventChannel('mosaic/midi/events'),
      MockStreamHandler.inline(
        onListen: (_, s) {
          usb = s;
        },
      ),
    );
    m.setMockStreamHandler(
      const EventChannel('mosaic/ble/events'),
      MockStreamHandler.inline(
        onListen: (_, s) {
          ble = s;
        },
      ),
    );
    final d = DeviceTransport(), links = <bool>[], got = <int>[];
    d.connected.addListener(() => links.add(d.connected.value));
    d.received.listen(got.addAll);
    await t.pump();
    expect(calls, containsAllInOrder(['remembered', 'start']));
    final message = Uint8List.fromList([0xF0, 1, 0xF7]);
    ble!.success(['ready', 182]);
    await t.pump();
    expect(links, [true]);
    expect(d.isWireless, true);
    d.send(message);
    ble!.success(Uint8List.fromList([0x80, 0x80, 0xF0, 7, 0x80, 0xF7]));
    await t.pump();
    expect(got, [0xF0, 7, 0xF7]);
    usb!.success(true);
    await t.pump();
    expect(links, [true, false, true]);
    expect(d.isWireless, false);
    d.send(message);
    ble!.success(Uint8List.fromList([0x80, 0x80, 0xF0, 8, 0x80, 0xF7]));
    await t.pump();
    expect(got.length, 3);
    ble!.success(['failed', 'gone']);
    await t.pump();
    expect(links.length, 3, reason: 'nothing changes for the cable');
    usb!.success(false);
    await t.pump();
    expect(links.last, false);
    expect(sent, ['ble', 'usb']);
    d.dispose();
  });
}
