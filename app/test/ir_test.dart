import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/main.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/ui/files.dart';
import 'package:mosaic_app/wav.dart';

/// A WAV file with an odd chunk in front, as many editors write them.
Uint8List wav(List<double> x, {int rate = 48000, int bits = 16, int code = 1, int channels = 1, bool extensible = false}) {
  final bytes = bits ~/ 8, data = ByteData(x.length * bytes * channels), fmt = ByteData(extensible ? 40 : 16);
  for (final (i, v) in x.indexed) {
    for (var c = 0; c < channels; c++) {
      final o = (i * channels + c) * bytes, s = c == 0 ? v : 0.3;
      switch ((code, bits)) {
        case (1, 16):
          data.setInt16(o, (s * 32767).round(), Endian.little);
        case (1, 24):
          final q = (s * 8388607).round();
          data.setUint16(o, q & 0xFFFF, Endian.little);
          data.setInt8(o + 2, q >> 16);
        case (1, 32):
          data.setInt32(o, (s * 2147483647).round(), Endian.little);
        case (3, 32):
          data.setFloat32(o, s, Endian.little);
        default:
          data.setUint8(o, 0);
      }
    }
  }
  fmt
    ..setUint16(0, extensible ? 0xFFFE : code, Endian.little)
    ..setUint16(2, channels, Endian.little)
    ..setUint32(4, rate, Endian.little)
    ..setUint32(8, rate * bytes * channels, Endian.little)
    ..setUint16(12, bytes * channels, Endian.little)
    ..setUint16(14, bits, Endian.little);
  if (extensible) fmt.setUint16(24, code, Endian.little);
  final b = BytesBuilder();
  void chunk(String n, Uint8List d) {
    b.add(n.codeUnits);
    b.add((ByteData(4)..setUint32(0, d.length, Endian.little)).buffer.asUint8List());
    b.add(d);
    if (d.length.isOdd) b.addByte(0);
  }

  chunk('junk', Uint8List(7));
  chunk('fmt ', fmt.buffer.asUint8List());
  chunk('data', data.buffer.asUint8List());
  final body = b.toBytes();
  return Uint8List.fromList([
    ...'RIFF'.codeUnits,
    ...(ByteData(4)..setUint32(0, body.length + 4, Endian.little)).buffer.asUint8List(),
    ...'WAVE'.codeUnits,
    ...body,
  ]);
}

/// A decaying tone after [lead] seconds of silence.
List<double> tone(int rate, double hz, {double lead = 0.01, double decay = 0.005}) => [
  for (var i = 0; i < rate ~/ 5; i++)
    if (i < lead * rate) 0 else math.sin(2 * math.pi * hz * (i / rate - lead)) * math.exp(-(i / rate - lead) / decay) * 0.8,
];

double strength(Int16List x, double hz) {
  var a = 0.0, b = 0.0;
  for (final (i, v) in x.indexed) {
    a += v * math.cos(2 * math.pi * hz * i / 48000);
    b += v * math.sin(2 * math.pi * hz * i / 48000);
  }
  return math.sqrt(a * a + b * b);
}

void main() {
  test('all kinds of WAV give the same', () {
    final want = impulseFromWav(wav(tone(48000, 700)));
    expect(want.length, irLength);
    expect(want.reduce(math.max), closeTo(32000, 1));
    expect(want.indexWhere((v) => v.abs() > 3000), lessThan(12), reason: 'silence in front is gone');
    expect(want.last.abs(), lessThan(2));
    for (final (bits, code, ch, ext) in const [(24, 1, 1, false), (32, 1, 2, false), (32, 3, 1, false), (24, 1, 2, true), (16, 1, 2, false)]) {
      final got = impulseFromWav(wav(tone(48000, 700), bits: bits, code: code, channels: ch, extensible: ext));
      if (ch == 1) {
        for (var i = 0; i < irLength; i++) {
          expect((got[i] - want[i]).abs(), lessThan(8), reason: '$bits/$code sample $i');
        }
      } else {
        expect(strength(got, 700), greaterThan(0));
      }
    }
  });
  test('other sample rates keep the pitch and do not fold', () {
    final want = strength(impulseFromWav(wav(tone(48000, 3000), bits: 24)), 3000);
    for (final rate in [44100, 88200, 96000, 192000]) {
      final x = impulseFromWav(wav(tone(rate, 3000), rate: rate, bits: 24));
      expect(strength(x, 3000) / want, closeTo(1, 0.05), reason: '$rate');
    }
    final high = [
      for (final (i, v) in tone(96000, 1000).indexed) v + 0.8 * math.sin(2 * math.pi * 30000 * i / 96000) * (i > 960 ? math.exp(-(i - 960) / 480) : 0),
    ];
    final x = impulseFromWav(wav(high, rate: 96000, bits: 24));
    expect(strength(x, 18000) / strength(x, 1000), lessThan(0.05));
  });
  test('what cannot be used is explained', () {
    void bad(Uint8List f, String part) => expect(() => impulseFromWav(f), throwsA(isA<FormatException>().having((e) => e.message, 'message', contains(part))));
    bad(Uint8List(3), 'not a WAV');
    bad(Uint8List.fromList(List.filled(60, 65)), 'not a WAV');
    bad(wav(List.filled(500, 0)), 'silent');
    bad(wav(List.filled(8000 * 11, 0.5), rate: 8000), 'longer');
    bad(wav([0.5, 0.2], bits: 8), 'not supported');
    final whole = wav(tone(48000, 700)), r = math.Random(3);
    for (var i = 0; i < 400; i++) {
      final f = Uint8List.fromList(whole.sublist(0, r.nextInt(whole.length)));
      for (var k = 0; k < 4 && f.length > 60; k++) {
        f[r.nextInt(60)] = r.nextInt(256);
      }
      try {
        impulseFromWav(f);
      } on FormatException catch (_) {}
    }
  });
  testWidgets('loading a file into the pedal, choosing and deleting', (t) async {
    t.view.physicalSize = const Size(1280, 1100);
    t.view.devicePixelRatio = 1;
    addTearDown(t.view.reset);
    Object? file = {'name': 'My überlong cabinet recording', 'bytes': wav(tone(44100, 400), rate: 44100)};
    t.binding.defaultBinaryMessenger.setMockMethodCallHandler(const MethodChannel('mosaic/files'), (_) async => file);
    final p = Pedal(DemoTransport(File('assets/demo.txt').readAsStringSync()));
    await t.pumpWidget(App(pedal: p));
    await t.pump(const Duration(seconds: 1));
    final f = p.insert(p.modules.firstWhere((m) => m.id == 'om.ir'), 0);
    await t.pump(const Duration(milliseconds: 100));
    final n = (await f)!;
    for (var i = 0; i < 16; i++) {
      await t.sendKeyEvent(LogicalKeyboardKey.arrowLeft);
    }
    await t.pump(const Duration(milliseconds: 300));
    expect(find.byType(FileList), findsOneWidget);
    await t.tap(find.text('1x15 Vintage'));
    await t.pump(const Duration(milliseconds: 100));
    expect(n.params.first.text, '1x15 Vintage');
    await t.ensureVisible(find.text('Load WAV'));
    await t.tap(find.text('Load WAV'));
    await t.pump();
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.text('Load'));
    for (var i = 0; i < 150; i++) {
      await t.pump(const Duration(milliseconds: 5));
    }
    expect(p.irs[8], 'My berlong cabi');
    expect(p.progress, isNull);
    expect(n.params.first.text, 'My berlong cabi');
    await t.pump(const Duration(milliseconds: 400));
    await t.ensureVisible(find.byTooltip('Delete from the pedal'));
    await t.tap(find.byTooltip('Delete from the pedal'));
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.text('Delete'));
    await t.pump(const Duration(milliseconds: 400));
    expect(p.irs[8], '');
    file = {'name': 'x', 'bytes': Uint8List(9)};
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.text('Load WAV'));
    await t.pump();
    await t.pump(const Duration(milliseconds: 400));
    expect(find.textContaining('not a WAV'), findsOneWidget);
    expect(t.takeException(), isNull);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 12));
  });
}
