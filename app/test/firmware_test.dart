import 'dart:async';
import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data' show BytesBuilder;

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/firmware.dart';
import 'package:mosaic_app/main.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/transport.dart';

Uint8List u32(int v) => (ByteData(4)..setUint32(0, v)).buffer.asUint8List();

/// An image as the SDK builds it.
Uint8List image({String mark = '=== OpenMOSAIC ready ===', int load = 0x30040000, bool sum = true, String version = '1.2A', int size = 9000}) {
  final part = Uint8List(size)..setAll(100, mark.codeUnits);
  final names = <String>[], tree = BytesBuilder(), strings = BytesBuilder(), at = <String, int>{};
  void pad() {
    while (tree.length % 4 != 0) {
      tree.addByte(0);
    }
  }

  void open(String n) {
    tree
      ..add(u32(1))
      ..add([...n.codeUnits, 0]);
    pad();
  }

  void close() => tree.add(u32(2));
  void prop(String n, List<int> v) {
    if (!names.contains(n)) {
      names.add(n);
      at[n] = strings.length;
      strings.add([...n.codeUnits, 0]);
    }
    tree
      ..add(u32(3))
      ..add(u32(v.length))
      ..add(u32(at[n]!))
      ..add(v);
    pad();
  }

  List<int> t(String s) => [...s.codeUnits, 0];
  open('');
  prop('timestamp', u32(1798384264));
  open('images');
  prop('version', t(version));
  open('seg0');
  prop('data-size', u32(size));
  prop('data-offset', u32(0));
  prop('load', u32(load));
  open('hash-1');
  prop('value', u32(crc32(part)));
  prop('algo', t(sum ? 'crc32' : 'none'));
  close();
  open('hash-2');
  prop('value', List.filled(16, 1));
  prop('algo', t('md5'));
  close();
  close();
  close();
  open('configurations');
  prop('default', t('conf-1'));
  open('conf-1');
  prop('firmware', t('seg0'));
  close();
  close();
  close();
  tree.add(u32(9));
  final a = tree.toBytes(), b = strings.toBytes(), head = Uint8List(2048);
  head
    ..setAll(0, [...u32(0xD00DFEED), ...u32(2048), ...u32(56), ...u32(56 + a.length)])
    ..setAll(56, a)
    ..setAll(56 + a.length, b);
  return Uint8List.fromList([...head, ...part, ...List.filled(40, 0)]);
}

class _Usb extends Transport {
  @override
  final ValueNotifier<bool> connected = ValueNotifier(false);
  final sent = <Uint8List>[];
  void Function()? onEnter;
  @override
  bool get real => true;
  @override
  Stream<Uint8List> get received => const Stream.empty();
  @override
  void send(Uint8List m) {
    sent.add(m);
    if (listEquals(m, [0xF0, 0x7D, 0x44, 0x46, 0x55, 0x01, 0xF7])) onEnter?.call();
  }

  @override
  void dispose() {}
}

void main() {
  test('good files, and why others are refused', () {
    expect(crc32(Uint8List.fromList('123456789'.codeUnits)), 0xCBF43926);
    final good = image();
    expect(Firmware.parse(good).built, DateTime.utc(2026, 12, 27, 15, 11, 4));
    void bad(Uint8List f, String part) => expect(() => Firmware.parse(f), throwsA(isA<FormatException>().having((e) => e.message, 'message', contains(part))));
    bad(Uint8List(3), 'not a firmware file');
    bad(Uint8List.fromList(List.filled(5000, 65)), 'not a firmware file');
    bad(Uint8List.sublistView(good, 0, 5000), 'damaged');
    bad(Uint8List.sublistView(good, 0, 300), 'damaged');
    bad(Uint8List.fromList(good)..[2048 + 7000] = 1, 'damaged');
    bad(image(sum: false), 'damaged');
    bad(image(version: ''), 'damaged');
    bad(image(mark: 'something else'), 'not OpenMOSAIC');
    bad(image(load: 0x40000000), 'not OpenMOSAIC');
    bad(image(size: Firmware.maxBytes), 'too large');
    final r = math.Random(2);
    for (var i = 0; i < 3000; i++) {
      final f = Uint8List.fromList(good);
      for (var k = 0; k < 3; k++) {
        f[4 + r.nextInt(600)] = r.nextInt(256);
      }
      try {
        Firmware.parse(f);
      } on FormatException catch (_) {}
    }
    final real = File('../dist/OpenMOSAIC-firmware.itb');
    if (real.existsSync()) expect(Firmware.parse(real.readAsBytesSync()).built.year, greaterThan(2025));
  });

  late _Usb usb;
  late bool updating;
  late int writes;
  Object? fail;
  var comesBack = true;
  void mock(WidgetTester t) {
    usb = _Usb();
    updating = false;
    writes = 0;
    fail = null;
    comesBack = true;
    usb.onEnter = () {
      usb.connected.value = false;
      updating = true;
    };
    final m = t.binding.defaultBinaryMessenger;
    m.setMockMethodCallHandler(const MethodChannel('mosaic/files'), (_) async => {'name': 'x', 'bytes': image()});
    m.setMockMethodCallHandler(const MethodChannel('mosaic/dfu'), (c) async {
      if (c.method == 'present') return updating;
      writes++;
      expect(c.arguments, image());
      for (final s in ['write', 'check']) {
        await m.handlePlatformMessage('mosaic/dfu', const StandardMethodCodec().encodeMethodCall(MethodCall('progress', [s, 0.5])), (_) {});
        await Future<void>.delayed(const Duration(milliseconds: 300));
        if (fail != null) throw PlatformException(code: 'dfu', message: 'The connection to the pedal broke off.');
      }
      updating = false;
      if (comesBack) Timer(const Duration(seconds: 2), () => usb.connected.value = true);
      return null;
    });
  }

  Future<void> wait(WidgetTester t, int ms) async {
    for (var i = 0; i < ms ~/ 50; i++) {
      await t.pump(const Duration(milliseconds: 50));
    }
  }

  testWidgets('install over a firmware that does not answer', (t) async {
    mock(t);
    usb.connected.value = true;
    final p = Pedal(usb);
    await t.pumpWidget(App(pedal: p));
    await wait(t, 4000);
    await t.tap(find.text('Install firmware'));
    await wait(t, 500);
    expect(find.textContaining('at your own risk'), findsOneWidget);
    await t.tap(find.text('Cancel'));
    await wait(t, 500);
    expect(usb.connected.value && writes == 0, isTrue);
    await t.tap(find.text('Install firmware'));
    await wait(t, 500);
    await t.tap(find.text('Update'));
    await wait(t, 100);
    expect(find.text('Updating the pedal'), findsOneWidget);
    await t.sendKeyEvent(LogicalKeyboardKey.escape);
    await wait(t, 1150);
    expect(find.text('Writing the firmware'), findsOneWidget, reason: 'can\'t be closed');
    await wait(t, 300);
    expect(find.text('Reading it back to compare'), findsOneWidget);
    await wait(t, 500);
    expect(find.text('Starting the pedal'), findsOneWidget);
    await wait(t, 3000);
    expect(find.text('The pedal is up to date'), findsOneWidget);
    expect(writes, 1);
    await t.tap(find.text('Done'));
    await wait(t, 400);
    expect(t.takeException(), isNull);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 5));
  });

  testWidgets('a pedal in update mode is found; a broken connection can be tried again', (t) async {
    mock(t);
    updating = true;
    fail = true;
    final p = Pedal(usb);
    await t.pumpWidget(App(pedal: p));
    await wait(t, 1500);
    expect(find.text('Your MOSAIC is in update mode'), findsOneWidget);
    await t.tap(find.text('Install firmware'));
    await wait(t, 500);
    await t.tap(find.text('Update'));
    await wait(t, 1500);
    expect(find.text('The update did not finish'), findsOneWidget);
    expect(find.textContaining('not damaged'), findsOneWidget);
    expect(writes, 2, reason: 'tries once more by itself');
    fail = null;
    comesBack = false;
    await t.tap(find.text('Try again'));
    await wait(t, 43000);
    expect(find.textContaining('three tries'), findsOneWidget);
    await t.tap(find.text('Close'));
    await wait(t, 500);
    expect(t.takeException(), isNull);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 5));
  });
}
