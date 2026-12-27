import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/backup.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/main.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/protocol.dart';

/// A pedal that does not know the new commands, or stops in the middle.
class _Deaf extends DemoTransport {
  _Deaf(super.recording, this.hears);
  bool Function(int op) hears;
  @override
  void send(Uint8List message) {
    if (hears(message[4])) super.send(message);
  }
}

String recording() => File('assets/demo.txt').readAsStringSync();
Uint8List fake(String name, [int extra = 0]) =>
    Uint8List.fromList([1, 0, for (var i = 0; i < 16; i++) i < name.length ? name.codeUnitAt(i) : 0, 0, 0, 0xF0, 0x42, ...List.filled(extra, 0xFF)]);

void main() {
  test('bytes survive the trip through 7 bits', () {
    final r = math.Random(1);
    for (var n = 0; n < 60; n++) {
      final d = [for (var i = 0; i < n; i++) r.nextInt(256)];
      final m =
          (Writer(Op.presetPiece)
                ..u32(0xF1234567)
                ..bytes(d))
              .done();
      expect(m.sublist(1, m.length - 1).every((b) => b < 128), isTrue);
      final back = Reader(m);
      expect(back.u32(), 0xF1234567);
      expect(back.bytes(), d);
    }
    expect(checksum(Uint8List.fromList('foobar'.codeUnits)), 0xBF9CF968);
  });
  test('the file', () {
    final b = Backup({0: fake('Clean'), 23: fake('Big Bridge', 700)}, DateTime(2026, 12, 27));
    final file = b.encode(), back = Backup.parse(file);
    expect(back.presets, b.presets);
    expect(back.day, '2026-12-27');
    expect(presetName(back.presets[23]!), 'Big Bridge');
    void bad(Object f, String part) => expect(
      () => Backup.parse(f is String ? utf8.encode(f) : f as Uint8List),
      throwsA(isA<FormatException>().having((e) => e.message, 'message', contains(part))),
    );
    String edit(void Function(Map<String, dynamic> j) f) {
      final j = jsonDecode(utf8.decode(file)) as Map<String, dynamic>;
      f(j);
      return jsonEncode(j);
    }

    bad(Uint8List.sublistView(file, 0, file.length ~/ 2), 'not a complete');
    bad(Uint8List.fromList([0xFF, 0xFE, 1]), 'not a complete');
    bad('[1]', 'not a backup');
    bad(edit((j) => j['version'] = 2), 'newer app');
    bad(edit((j) => j['presets'] = []), 'no presets');
    bad(edit((j) => j['presets'][0]['place'] = 25), 'damaged');
    bad(edit((j) => j['presets'][0]['place'] = 24), 'damaged');
    bad(edit((j) => j['presets'][0]['check'] = 1), 'damaged');
    bad(edit((j) => j['presets'][0]['data'] = '?'), 'damaged');
    bad(edit((j) => j['presets'][0] = 7), 'damaged');
  });
  testWidgets('back up, lose presets, restore', (t) async {
    t.view.physicalSize = const Size(1280, 1100);
    t.view.devicePixelRatio = 1;
    addTearDown(t.view.reset);
    Uint8List? saved;
    String? name;
    t.binding.defaultBinaryMessenger.setMockMethodCallHandler(const MethodChannel('mosaic/files'), (c) async {
      if (c.method == 'open') return {'name': 'x', 'bytes': saved};
      saved = (c.arguments as Map)['bytes'] as Uint8List;
      return name = (c.arguments as Map)['name'] as String;
    });
    final p = Pedal(DemoTransport(recording()));
    await t.pumpWidget(App(pedal: p));
    await t.pump(const Duration(seconds: 1));
    Future<void> settle() async {
      for (var i = 0; i < 60; i++) {
        await t.pump(const Duration(milliseconds: 10));
      }
    }

    final names = [...p.presets], chain = [for (final n in p.nodes) n.id];
    await t.tap(find.byTooltip('Pedal settings'));
    await settle();
    await t.tap(find.text('Back up'));
    await settle();
    expect(find.textContaining('3 presets saved to'), findsOneWidget);
    expect(name, matches(r'^MOSAIC presets \d{4}-\d\d-\d\d\.mosaicbackup$'));
    expect(Backup.parse(saved!).presets.keys, [0, 1, 3]);
    expect([for (final n in p.nodes) n.id], chain, reason: 'the chain is left alone');

    p.erase(1);
    p.save(3, 'Oops');
    p.save(7, 'Newer');
    await settle();
    await t.tap(find.text('Restore'));
    await settle();
    expect(find.textContaining('This replaces 1A Growl, 2A Oops'), findsOneWidget);
    await t.tap(find.text('Cancel'));
    await settle();
    expect(p.presets[3], 'Oops');
    await t.tap(find.text('Restore'));
    await settle();
    await t.tap(find.text('Restore').last);
    await settle();
    expect(find.text('3 presets restored'), findsOneWidget);
    expect(p.presets, [...names]..[7] = 'Newer');
    p.load(1);
    await settle();
    expect(p.nodes.length, 3);
    // and a second backup is the same as the first, but for the newer one
    await t.tap(find.text('Back up'));
    await settle();
    expect(Backup.parse(saved!).presets.keys, [0, 1, 3, 7]);
    saved = utf8.encode('hello');
    await t.tap(find.text('Restore'));
    await settle();
    expect(find.textContaining('not a complete backup'), findsOneWidget);
    expect(t.takeException(), isNull);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 12));
  });
  testWidgets('an old or silent pedal is explained', (t) async {
    final tr = _Deaf(recording(), (op) => op < 0x38);
    final p = Pedal(tr);
    await t.pump(const Duration(seconds: 1));
    Future<String> fails(Future<Object?> f) async {
      String? m;
      f.then((_) => m = '', onError: (Object e) => m = (e as FormatException).message);
      for (var i = 0; i < 100 && m == null; i++) {
        await t.pump(const Duration(milliseconds: 100));
      }
      expect(p.progress, isNull);
      return m!;
    }

    final b = Backup({5: fake('One'), 6: fake('Two')});
    expect(await fails(p.backup()), contains('too old'));
    expect(await fails(p.restoreAll(b)), contains('too old'));
    expect(p.presets[5], '');
    var stores = 0;
    tr.hears = (op) => op != Op.presetStore || ++stores == 1;
    expect(await fails(p.restoreAll(b)), contains('1 of 2 presets are restored'));
    tr.hears = (_) => true;
    final first = p.backup();
    await expectLater(p.backup(), throwsA(isA<FormatException>().having((e) => e.message, 'message', contains('busy'))));
    await t.pump(const Duration(seconds: 1));
    expect((await first).presets.keys, [0, 1, 3, 5]);
    expect(p.progress, isNull);
    p.dispose();
    await t.pump(const Duration(seconds: 3));
  });
}
