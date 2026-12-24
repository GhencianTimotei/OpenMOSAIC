import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/main.dart';
import 'package:mosaic_app/nam.dart';
import 'package:mosaic_app/pedal.dart';

const _d = [1, 3, 7, 17, 41, 101, 239];
Map<String, Object?> net(int channels, int weights, {num slope = 0.01}) => {
  'version': '0.7.0',
  'architecture': 'WaveNet',
  'config': {
    'layers': [
      {
        'channels': channels,
        'kernel_sizes': [...List.filled(14, 6), 15, 15, ...List.filled(7, 6)],
        'dilations': [..._d, ..._d, 1, 13, ..._d],
        'activation': [
          for (var i = 0; i < 23; i++) {'type': 'LeakyReLU', 'negative_slope': slope},
        ],
      },
    ],
    'head': null,
    'head_scale': 0.01,
  },
  'weights': [for (var i = 0; i < weights; i++) i / 5000 - 0.1],
};
Map<String, Object?> a2({Object? rate = 48000.0}) => {
  'version': '0.7.0',
  'architecture': 'SlimmableContainer',
  'config': {
    'submodels': [
      {'max_value': 0.5, 'model': net(3, namWeights)},
      {'max_value': 1.0, 'model': net(8, 12146)},
    ],
  },
  'weights': <num>[],
  'sample_rate': rate,
};
Uint8List file(Object? j) => utf8.encode(jsonEncode(j));

void main() {
  test('the small network is found', () {
    for (final j in [a2(), net(3, namWeights)]) {
      final w = weightsFromNam(file(j));
      expect(w.length, namWeights);
      expect(w[5000 ~/ 10], closeTo(0, 1e-6));
      expect(w.last, closeTo(1870 / 5000 - 0.1, 1e-6));
    }
  });
  test('what cannot be used is explained', () {
    void bad(Uint8List f, String part) => expect(() => weightsFromNam(f), throwsA(isA<FormatException>().having((e) => e.message, 'message', contains(part))));
    bad(Uint8List(5), 'not a NAM');
    bad(file([1, 2]), 'not a NAM');
    bad(file({'architecture': 'WaveNet'}), 'too large');
    bad(file(net(16, 13802)), 'too large');
    bad(file(net(3, 1870)), 'too large');
    bad(file(net(3, namWeights, slope: 0.2)), 'too large');
    bad(file(a2(rate: 44100)), '44100');
    final j = net(3, namWeights);
    (j['weights']! as List)[7] = 1e9;
    bad(file(j), 'damaged');
    final whole = file(a2()), r = math.Random(3);
    for (var i = 0; i < 100; i++) {
      final f = Uint8List.fromList(whole);
      for (var k = 0; k < 6; k++) {
        f[r.nextInt(900)] = r.nextInt(256);
      }
      try {
        weightsFromNam(f);
      } on FormatException catch (_) {}
    }
  });
  testWidgets('loading a capture into the pedal and deleting it', (t) async {
    t.view.physicalSize = const Size(1280, 1100);
    t.view.devicePixelRatio = 1;
    addTearDown(t.view.reset);
    t.binding.defaultBinaryMessenger.setMockMethodCallHandler(
      const MethodChannel('mosaic/files'),
      (c) async => {'name': (c.arguments as Map)['type'], 'bytes': file(a2())},
    );
    final p = Pedal(DemoTransport(File('assets/demo.txt').readAsStringSync()));
    await t.pumpWidget(App(pedal: p));
    await t.pump(const Duration(seconds: 1));
    final f = p.insert(p.modules.firstWhere((m) => m.id == 'om.nam'), 0);
    await t.pump(const Duration(milliseconds: 100));
    final n = (await f)!;
    for (var i = 0; i < 16; i++) {
      await t.sendKeyEvent(LogicalKeyboardKey.arrowLeft);
    }
    await t.pump(const Duration(milliseconds: 300));
    expect(find.text('None on the pedal yet'), findsOneWidget);
    await t.tap(find.text('Load NAM'));
    await t.pump();
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.text('Load'));
    for (var i = 0; i < 600; i++) {
      await t.pump(const Duration(milliseconds: 5));
    }
    expect(p.nams.first, 'nam');
    expect(p.progress, isNull);
    expect(n.params.first.text, 'nam');
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.byTooltip('Delete from the pedal'));
    await t.pump(const Duration(milliseconds: 400));
    await t.tap(find.text('Delete'));
    await t.pump(const Duration(milliseconds: 400));
    expect(p.nams.first, '');
    expect(t.takeException(), isNull);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 12));
  });
}
