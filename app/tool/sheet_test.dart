// Draws the faces of all modules into one picture, to look at them:
//   flutter test tool/sheet_test.dart --dart-define=OUT=/tmp/sheet.png
// With FACES=<folder> also each one alone, for openmosaic/tools/make_assets.py.
import 'dart:io';
import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mosaic_app/demo.dart';
import 'package:mosaic_app/pedal.dart';
import 'package:mosaic_app/protocol.dart';
import 'package:mosaic_app/ui/face.dart';
import 'package:mosaic_app/ui/hardware.dart';
import 'package:mosaic_app/ui/look.dart';

void main() {
  testWidgets('sheet', (t) async {
    await t.runAsync(() async {
      for (final (name, file) in const [
        ('Plain', '/System/Library/Fonts/SFNS.ttf'),
        ('Futura', '/System/Library/Fonts/Supplemental/Futura.ttc'),
        ('Snell Roundhand', '/System/Library/Fonts/Supplemental/SnellRoundhand.ttc'),
        ('Rockwell', '/System/Library/Fonts/Supplemental/Rockwell.ttc'),
        ('American Typewriter', '/System/Library/Fonts/Supplemental/AmericanTypewriter.ttc'),
      ]) {
        await (FontLoader(name)..addFont(Future.value(ByteData.sublistView(File(file).readAsBytesSync())))).load();
      }
    });
    plainFont = 'Plain';
    final p = Pedal(DemoTransport(File('assets/demo.txt').readAsStringSync()));
    await t.pump(const Duration(seconds: 1));
    final rec = ui.PictureRecorder(), c = Canvas(rec);
    const w = 2400.0;
    const faces = String.fromEnvironment('FACES');
    for (final m in faces.isEmpty ? const <ModuleSpec>[] : p.modules) {
      // four times the size on the pedal's screen, with 3 pixels around for the shadow
      final f = Face.of(m), n = Node(1, m)..on = true, k = math.min(84 / f.size.height, 118 / f.size.width);
      final r = ui.PictureRecorder(), z = Size((f.size.width * k).ceil() + 6, (f.size.height * k).ceil() + 6);
      final d = Canvas(r)..drawRect(Offset.zero & (z * 4), Paint()..color = const Color(0xFF292624));
      d
        ..translate(12, 12)
        ..scale(k * 4);
      f.art(d, f.size);
      f.paintState(d, n, on: true);
      if (f.needle != null) paintNeedle(d, f.needle!, 4);
      await t.runAsync(() async {
        final i = await r.endRecording().toImage((z.width * 4).toInt(), (z.height * 4).toInt());
        File('$faces/${m.id}.png').writeAsBytesSync((await i.toByteData(format: ui.ImageByteFormat.png))!.buffer.asUint8List());
      });
    }
    var x = 40.0, y = 40.0, line = 0.0;
    c.drawRect(const Rect.fromLTWH(0, 0, w, 3000), Paint()..color = const Color(0xFF4A3F35));
    for (final m in p.modules) {
      final f = Face.of(m), n = Node(1, m)..on = true;
      if (x + f.size.width > w - 20) {
        x = 40;
        y += line + 60;
        line = 0;
      }
      c.save();
      c.translate(x, y);
      f.art(c, f.size);
      f.paintState(c, n, on: true);
      if (f.needle != null) paintNeedle(c, f.needle!, 5);
      for (final s in f.spots) {
        if (s.kind != Kind.stomp) printText(c, n.params[s.index].text, s.valueAt, size: 13, color: f.ink, weight: FontWeight.w600);
      }
      c.restore();
      x += f.size.width + 50;
      line = math.max(line, f.size.height);
    }
    await t.runAsync(() async {
      final i = await rec.endRecording().toImage(w.toInt(), (y + line + 50).toInt());
      File(const String.fromEnvironment('OUT')).writeAsBytesSync((await i.toByteData(format: ui.ImageByteFormat.png))!.buffer.asUint8List());
    });
    p.dispose();
    await t.pump(const Duration(seconds: 3));
  });
}
