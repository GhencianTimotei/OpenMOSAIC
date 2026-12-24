import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/main.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/protocol.dart';
import 'package:mosaic_app/ui/controls.dart';
import 'package:mosaic_app/ui/editor.dart';
import 'package:mosaic_app/ui/eq_graph.dart';

String get recording => File('assets/demo.txt').readAsStringSync();

void main() {
  test('numbers survive the 7-bit trip', () {
    for (final v in [0.0, -60.0, 0.1, 19999.5, -1e-7]) {
      final m =
          (Writer(Op.set)
                ..u14(16383)
                ..f32(v))
              .done();
      expect(m.sublist(1, m.length - 1).every((b) => b < 128), isTrue);
      final r = Reader(m);
      expect(r.u14(), 16383);
      expect(r.f32(), Float32List.fromList([v])[0]);
    }
  });

  test('messages in pieces, clock and rubbish between', () {
    final a = SysexAssembler(), got = <List<int>>[];
    for (final p in [
      [1, 0xF0, 1],
      [0xF8, 2],
      [0xF7, 0xF0, 3, 0x90, 4, 0xF7],
      [0xF0, 5, 0xF7],
    ]) {
      got.addAll(a.feed(p));
    }
    expect(got, [
      [0xF0, 1, 2, 0xF7],
      [0xF0, 5, 0xF7],
    ]);
  });

  test('typed values', () {
    final hz = ParamSpec(0, ParamType.log, 20, 20000, 80, 'Freq', 'Hz', const []);
    expect(hz.parse('1.2k'), 1200);
    expect(hz.parse('380 Hz'), 380);
    expect(hz.parse('99999'), 20000);
    expect(hz.parse('loud'), isNull);
    expect(hz.fromNorm(hz.toNorm(440)), closeTo(440, 1e-6));
  });

  testWidgets('follows the pedal and edits it', (t) async {
    final demo = DemoTransport(recording), p = Pedal(demo);
    await t.pump(const Duration(seconds: 1));
    expect(p.link, Link.ready);
    expect(p.modules.length, 20);
    final n = p.nodes.length, first = p.nodes.first;
    p.move(first, 2);
    await t.pump();
    expect(p.nodes[2], same(first));
    final eq = p.modules.firstWhere((m) => m.id == 'om.peq');
    final f = p.insert(eq, 1);
    await t.pump(const Duration(milliseconds: 100));
    final node = (await f)!;
    expect(p.nodes[1], same(node));
    p.set(node, node.param('2 Gain')!, 99);
    expect(node.param('2 Gain')!.value, 18);
    await t.pump(const Duration(milliseconds: 100));
    expect(node.param('2 Gain')!.text, '18.0 dB');
    expect(eqResponse(node, 250), closeTo(18, 0.1));
    expect(p.changed, isTrue);
    final s = p.remove(node);
    await t.pump();
    expect(p.nodes.length, n);
    final b = p.restore(s);
    await t.pump(const Duration(milliseconds: 100));
    final back = (await b)!;
    await t.pump(const Duration(milliseconds: 100));
    expect(p.nodes[1], same(back));
    expect(back.param('2 Gain')!.value, 18);
    p.save(7, 'A name that is far too long');
    await t.pump();
    expect(p.presets[7], 'A name that is f');
    demo.connected.value = false;
    expect(p.link, Link.none);
    demo.connected.value = true;
    await t.pump(const Duration(seconds: 2));
    expect(p.link, Link.ready);
    p.dispose();
    await t.pump(const Duration(seconds: 3));
  });

  testWidgets('the demo can be left, and a real pedal ends it', (t) async {
    t.view.physicalSize = const Size(1280, 790);
    t.view.devicePixelRatio = 1;
    addTearDown(t.view.reset);
    final usb = DemoTransport(recording)..connected.value = false, p = Pedal(usb);
    await t.pumpWidget(App(pedal: p));
    await t.pump();
    Future<void> demo() async {
      await t.runAsync(() async {
        await t.tap(find.text('Try it without the pedal'));
        await Future<void>.delayed(const Duration(milliseconds: 200));
      });
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(milliseconds: 100));
      expect(find.text('Leave demo'), findsOneWidget);
    }

    await demo();
    await t.tap(find.text('Leave demo'));
    await t.pump();
    expect(find.text('Plug in your MOSAIC'), findsOneWidget);
    await demo();
    usb.connected.value = true;
    await t.pump(const Duration(seconds: 2));
    await t.pump(const Duration(milliseconds: 100));
    expect(p.link, Link.ready);
    expect(find.text('Leave demo'), findsNothing);
    expect(find.byType(Editor), findsOneWidget);
    await t.pumpWidget(const SizedBox());
    p.dispose();
    await t.pump(const Duration(seconds: 12));
  });

  for (final size in const [Size(1280, 790), Size(760, 610), Size(1700, 1000)]) {
    testWidgets('every module, dialog and page fits $size', (t) async {
      t.view.physicalSize = size;
      t.view.devicePixelRatio = 1;
      addTearDown(t.view.reset);
      final p = Pedal(DemoTransport(recording));
      await t.pumpWidget(App(pedal: p));
      await t.pump(const Duration(seconds: 1));
      await t.pump(const Duration(milliseconds: 100));
      expect(find.byType(Dial), findsWidgets);
      while (p.nodes.isNotEmpty) {
        p.remove(p.nodes.first);
        await t.pump();
      }
      await t.pump(const Duration(milliseconds: 100));
      expect(find.text('An empty board'), findsOneWidget);
      for (final m in p.modules.toList()) {
        if (p.nodes.length == 16) p.remove(p.nodes.first);
        await t.pump();
        await t.tap(find.byTooltip('Add a module').first);
        await t.pump(const Duration(milliseconds: 400));
        await t.ensureVisible(find.widgetWithText(InkWell, m.name));
        await t.tap(find.widgetWithText(InkWell, m.name));
        for (var i = 0; i < 8; i++) {
          await t.pump(const Duration(milliseconds: 100));
        }
        expect(p.nodes.last.spec.id, m.id);
        expect(t.takeException(), isNull, reason: m.name);
      }
      // flipping the switch on the face, and a turn of a dial, reach the pedal
      final was0 = p.nodes.last.on;
      await t.ensureVisible(find.byTooltip('Switch off').last);
      await t.tap(find.byTooltip('Switch off').last);
      await t.pump(const Duration(milliseconds: 100));
      expect(p.nodes.last.on, !was0);
      final n = p.nodes.last;
      final d = find.byType(Dial).at(1);
      await t.ensureVisible(d);
      final before = [for (final x in n.params) x.value];
      await t.drag(d, const Offset(0, -40));
      await t.pump(const Duration(milliseconds: 400));
      expect([for (final x in n.params) x.value], isNot(before));
      await t.tap(find.byTooltip('Pedal settings'));
      await t.pump(const Duration(milliseconds: 400));
      expect(find.text('Input jack'), findsOneWidget);
      await t.ensureVisible(find.text('Done'));
      await t.tap(find.text('Done'));
      await t.pump(const Duration(milliseconds: 400));
      await t.tap(find.byTooltip('Tuner, mutes the output'));
      await t.pump(const Duration(milliseconds: 500));
      expect(p.tuning, isTrue);
      expect(find.textContaining('Hz'), findsOneWidget);
      await t.sendKeyEvent(LogicalKeyboardKey.escape);
      await t.pump(const Duration(milliseconds: 500));
      expect(p.tuning, isFalse);
      // loading over unsaved changes asks first
      if (size.width > 900) {
        await t.tap(find.text('Clean fingers'));
        await t.pump(const Duration(milliseconds: 400));
        await t.tap(find.text('Load'));
        await t.pump(const Duration(milliseconds: 400));
        expect(p.current, 1);
        for (var i = 0; i < 16; i++) {
          await t.sendKeyEvent(LogicalKeyboardKey.arrowLeft);
        }
        await t.pump(const Duration(milliseconds: 400));
        expect(find.widgetWithText(Editor, p.nodes[0].spec.name), findsOneWidget);
        await t.sendKeyEvent(LogicalKeyboardKey.arrowRight);
        await t.pump(const Duration(milliseconds: 400));
        expect(find.widgetWithText(Editor, p.nodes[1].spec.name), findsOneWidget);
        final was = p.nodes[1].on;
        await t.sendKeyEvent(LogicalKeyboardKey.space);
        await t.pump(const Duration(milliseconds: 100));
        expect(p.nodes[1].on, !was);
      }
      expect(t.takeException(), isNull);
      await t.pumpWidget(const SizedBox());
      p.dispose();
      await t.pump(const Duration(seconds: 12));
    });
  }
}
