import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

import 'look.dart';

/// Parts that pedals and studio gear are made of. Light comes from the top left.

enum Finish { paint, hammered, brushed, tolex }

enum Cap { black, silver, cream, chicken }

Paint _fill(Color c) => Paint()..color = c;
Paint _stroke(Color c, double w) => Paint()
  ..color = c
  ..style = PaintingStyle.stroke
  ..strokeCap = StrokeCap.round
  ..strokeWidth = w;

void paintBox(Canvas c, Rect r, Color color, {double radius = 16, Finish finish = Finish.paint, double depth = 9}) {
  final rr = RRect.fromRectAndRadius(r, Radius.circular(radius));
  c.drawRRect(
    rr.shift(Offset(depth * 0.7, depth * 1.9)),
    Paint()
      ..color = const Color(0x99000000)
      ..maskFilter = MaskFilter.blur(BlurStyle.normal, depth * 1.1),
  );
  // the side facing us, then the top
  c.drawRRect(rr.shift(Offset(0, depth)), _fill(Look.dark(color, 0.62)));
  c.drawRRect(
    rr,
    Paint()
      ..shader = LinearGradient(
        begin: Alignment.topLeft,
        end: Alignment.bottomRight,
        colors: [Look.light(color, 0.2), color, Look.dark(color, 0.22)],
        stops: const [0, 0.45, 1],
      ).createShader(r),
  );
  c.save();
  c.clipRRect(rr);
  _grain(c, r, color, finish);
  c.restore();
  c.drawRRect(
    rr.deflate(1.5),
    _stroke(Colors.white, 2)
      ..shader = LinearGradient(
        begin: Alignment.topLeft,
        end: Alignment.bottomRight,
        colors: [Colors.white.withAlpha(120), Colors.white.withAlpha(18), Colors.black.withAlpha(90)],
        stops: const [0, 0.4, 1],
      ).createShader(r),
  );
}

void _grain(Canvas c, Rect r, Color color, Finish f) {
  final rnd = math.Random(7);
  Offset any() => Offset(r.left + rnd.nextDouble() * r.width, r.top + rnd.nextDouble() * r.height);
  switch (f) {
    case Finish.paint:
      break;
    case Finish.hammered:
      for (var i = 0; i < r.width * r.height / 60; i++) {
        final o = any(), k = 1.5 + rnd.nextDouble() * 2.6;
        c.drawCircle(o, k, _fill(Colors.white.withAlpha(16)));
        c.drawCircle(o + Offset(k * 0.3, k * 0.3), k * 0.8, _fill(Look.dark(color, 0.2).withAlpha(52)));
      }
    case Finish.brushed:
      for (var y = r.top; y < r.bottom; y += 1.1) {
        final light = rnd.nextBool();
        c.drawLine(Offset(r.left, y), Offset(r.right, y), Paint()..color = (light ? Colors.white : Colors.black).withAlpha(6 + rnd.nextInt(light ? 34 : 18)));
      }
    case Finish.tolex:
      for (var i = 0; i < r.width * r.height / 55; i++) {
        final o = any(), a = rnd.nextDouble() * math.pi, d = Offset(math.cos(a), math.sin(a)) * (2 + rnd.nextDouble() * 3);
        c.drawLine(o - d, o + d, _stroke(rnd.nextBool() ? Colors.white.withAlpha(16) : Colors.black.withAlpha(60), 1.6));
      }
  }
}

void paintScrew(Canvas c, Offset o, [double r = 6.5]) {
  c.drawCircle(o + const Offset(0.8, 1.6), r, _fill(const Color(0x77000000)));
  c.drawCircle(o, r, Paint()..shader = _metal(o, r, const [Color(0xFFEDEAE4), Color(0xFF77736C)]));
  final a = o.dx * 0.7 + o.dy, d = Offset(math.cos(a), math.sin(a)) * r * 0.65, e = Offset(-d.dy, d.dx);
  c.drawLine(o - d, o + d, _stroke(const Color(0xFF34312D), 1.6));
  c.drawLine(o - e, o + e, _stroke(const Color(0xFF34312D), 1.6));
}

Shader _metal(Offset o, double r, List<Color> colors) =>
    LinearGradient(begin: Alignment.topLeft, end: Alignment.bottomRight, colors: colors).createShader(Rect.fromCircle(center: o, radius: r));

const _start = math.pi * 0.75, _sweep = math.pi * 1.5;

/// Printed marks around a knob, 0 to 10.
void paintTicks(Canvas c, Offset o, double r, Color ink) {
  for (var i = 0; i <= 10; i++) {
    final a = _start + _sweep * i / 10, d = Offset(math.cos(a), math.sin(a));
    c.drawLine(o + d * (r + 4), o + d * (r + (i % 5 == 0 ? 9 : 7)), _stroke(ink.withAlpha(i % 5 == 0 ? 255 : 160), i % 5 == 0 ? 2 : 1.3));
  }
}

void paintCap(Canvas c, Offset o, double r, double norm, Cap cap, {bool lit = false}) {
  final a = _start + _sweep * norm, d = Offset(math.cos(a), math.sin(a)), n = Offset(-d.dy, d.dx);
  c.drawCircle(
    o + Offset(r * 0.16, r * 0.34),
    r,
    Paint()
      ..color = const Color(0x88000000)
      ..maskFilter = MaskFilter.blur(BlurStyle.normal, r * 0.2),
  );
  final cream = cap == Cap.cream;
  final hi = cream ? const Color(0xFFFFF8E2) : const Color(0xFF6A6661), lo = cream ? const Color(0xFFB9A67C) : const Color(0xFF0D0C0B);
  if (cap == Cap.chicken) {
    c.drawCircle(o, r * 0.86, Paint()..shader = _metal(o, r, [hi, lo]));
    Path beak(double k) => Path()
      ..moveTo((o + d * r * 1.12 * k).dx, (o + d * r * 1.12 * k).dy)
      ..lineTo((o + n * r * 0.36 * k).dx, (o + n * r * 0.36 * k).dy)
      ..lineTo((o - d * r * 0.86 * k + n * r * 0.26 * k).dx, (o - d * r * 0.86 * k + n * r * 0.26 * k).dy)
      ..lineTo((o - d * r * 0.86 * k - n * r * 0.26 * k).dx, (o - d * r * 0.86 * k - n * r * 0.26 * k).dy)
      ..lineTo((o - n * r * 0.36 * k).dx, (o - n * r * 0.36 * k).dy)
      ..close();
    c.drawPath(beak(1), Paint()..shader = _metal(o, r, const [Color(0xFF8A857E), Color(0xFF1C1A18)]));
    c.drawPath(beak(0.86), _fill(const Color(0xFF23211E)));
    c.drawLine(o, o + d * r * 0.95, _stroke(Colors.white, r * 0.09));
    if (lit) c.drawCircle(o, r + 3, _stroke(Look.warm, 1.5));
    return;
  }
  // ribbed skirt
  final skirt = Path();
  const ribs = 22;
  for (var i = 0; i < ribs * 2; i++) {
    final b = a + math.pi * i / ribs, k = i.isEven ? r : r * 0.945, p = o + Offset(math.cos(b), math.sin(b)) * k;
    i == 0 ? skirt.moveTo(p.dx, p.dy) : skirt.lineTo(p.dx, p.dy);
  }
  c.drawPath(skirt..close(), Paint()..shader = _metal(o, r, [hi, lo]));
  c.drawCircle(
    o,
    r * 0.83,
    Paint()..shader = _metal(o, r, cream ? const [Color(0xFFD9C9A0), Color(0xFFFFF7DF)] : const [Color(0xFF151412), Color(0xFF4A4742)]),
  );
  if (cap == Cap.silver) {
    c.drawCircle(
      o,
      r * 0.7,
      Paint()
        ..shader = const SweepGradient(
          colors: [
            Color(0xFFF6F4F0),
            Color(0xFF8F8B84),
            Color(0xFFE9E6E0),
            Color(0xFF9B978F),
            Color(0xFFF6F4F0),
            Color(0xFF8F8B84),
            Color(0xFFE9E6E0),
            Color(0xFF9B978F),
            Color(0xFFF6F4F0),
          ],
        ).createShader(Rect.fromCircle(center: o, radius: r * 0.7)),
    );
    c.drawCircle(o, r * 0.7, _stroke(const Color(0x66000000), 1));
    c.drawLine(o + d * r * 0.22, o + d * r * 0.68, _stroke(const Color(0xFF1A1816), r * 0.1));
    c.drawLine(o + d * r * 0.76, o + d * r * 0.95, _stroke(Colors.white, r * 0.1));
  } else {
    c.drawCircle(
      o,
      r * 0.74,
      Paint()..shader = _metal(o, r, cream ? const [Color(0xFFFFFAEA), Color(0xFFDCCBA0)] : const [Color(0xFF4B4843), Color(0xFF1B1917)]),
    );
    c.drawLine(o + d * r * 0.25, o + d * r * 0.95, _stroke(cream ? const Color(0xFF3A2A18) : Colors.white, r * 0.11));
  }
  if (lit) c.drawCircle(o, r + 3, _stroke(Look.warm, 1.5));
}

/// A slot with a white cap. [r] is the whole slot.
void paintSlider(Canvas c, Rect r, double norm, {bool lit = false}) {
  final x = r.center.dx, slot = RRect.fromRectAndRadius(Rect.fromLTRB(x - 4.5, r.top, x + 4.5, r.bottom), const Radius.circular(4.5));
  c.drawRRect(slot, _fill(const Color(0xFF000000)));
  c.drawRRect(slot, _stroke(const Color(0xFF8E8B86), 1.4));
  c.drawLine(Offset(x + 1.5, r.top + 6), Offset(x + 1.5, r.bottom - 6), _stroke(const Color(0xFF4A4743), 1.5));
  final o = Offset(x, r.bottom - 11 - (r.height - 22) * norm);
  c.drawCircle(
    o + const Offset(3, 6),
    12,
    Paint()
      ..color = const Color(0xAA000000)
      ..maskFilter = const MaskFilter.blur(BlurStyle.normal, 3),
  );
  c.drawCircle(
    o,
    12,
    Paint()
      ..shader = const RadialGradient(
        center: Alignment(-0.4, -0.5),
        radius: 1.1,
        colors: [Colors.white, Color(0xFFE2DFD9), Color(0xFF8D8982)],
        stops: [0, 0.55, 1],
      ).createShader(Rect.fromCircle(center: o, radius: 12)),
  );
  if (lit) c.drawCircle(o, 15, _stroke(Look.warm, 1.5));
}

/// A small bat switch, up = on.
void paintToggle(Canvas c, Offset o, double r, bool on, {bool lit = false}) {
  c.drawPath(
    Path()..addPolygon([for (var i = 0; i < 6; i++) o + Offset(math.cos(i * math.pi / 3), math.sin(i * math.pi / 3)) * r * 0.72], true),
    Paint()..shader = _metal(o, r, const [Color(0xFFF1EEE8), Color(0xFF6F6B64)]),
  );
  c.drawCircle(o, r * 0.46, _fill(const Color(0xFF1B1917)));
  final e = o + Offset(0, on ? -r * 0.85 : r * 0.85), s = on ? -1.0 : 1.0;
  c.drawLine(o + Offset(3, 4), e + const Offset(4, 5), _stroke(const Color(0x66000000), r * 0.42));
  final bat = Path()
    ..moveTo(o.dx - r * 0.17, o.dy)
    ..lineTo(e.dx - r * 0.3, e.dy)
    ..arcToPoint(Offset(e.dx + r * 0.3, e.dy), radius: Radius.circular(r * 0.3), clockwise: s < 0)
    ..lineTo(o.dx + r * 0.17, o.dy)
    ..close();
  c.drawPath(
    bat,
    Paint()
      ..shader = const LinearGradient(
        colors: [Color(0xFF8B877F), Color(0xFFFFFFFF), Color(0xFF6F6B64)],
        stops: [0, 0.35, 1],
      ).createShader(Rect.fromCenter(center: o, width: r * 0.6, height: r * 2)),
  );
  if (lit) c.drawCircle(o, r * 1.3, _stroke(Look.warm, 1.5));
}

/// The square on/off button of a rack unit, lit when on.
void paintPush(Canvas c, Offset o, bool on, Color color) {
  final r = Rect.fromCenter(center: o, width: 40, height: 30), rr = RRect.fromRectAndRadius(r, const Radius.circular(5));
  if (on) {
    c.drawRRect(
      rr.inflate(5),
      Paint()
        ..color = color.withAlpha(120)
        ..maskFilter = const MaskFilter.blur(BlurStyle.normal, 8),
    );
  }
  c.drawRRect(rr.inflate(3), _fill(const Color(0xFF12110F)));
  c.drawRRect(
    rr,
    Paint()
      ..shader = LinearGradient(
        begin: Alignment.topCenter,
        end: Alignment.bottomCenter,
        colors: on ? [Look.light(color, 0.55), color] : [const Color(0xFF55514B), const Color(0xFF2B2926)],
      ).createShader(r),
  );
}

/// A jewel or LED in a metal ring.
void paintLamp(Canvas c, Offset o, double r, Color color, bool on) {
  if (on) {
    c.drawCircle(
      o,
      r * 3.4,
      Paint()..shader = RadialGradient(colors: [color.withAlpha(170), color.withAlpha(0)]).createShader(Rect.fromCircle(center: o, radius: r * 3.4)),
    );
  }
  c.drawCircle(o, r * 1.5, Paint()..shader = _metal(o, r * 1.5, const [Color(0xFFE5E2DC), Color(0xFF5B5751)]));
  c.drawCircle(o, r * 1.1, _fill(const Color(0xFF15130F)));
  c.drawCircle(
    o,
    r,
    Paint()
      ..shader = RadialGradient(
        center: const Alignment(-0.3, -0.4),
        colors: on ? [Colors.white, Look.light(color, 0.35), color] : [Look.dark(color, 0.45), Look.dark(color, 0.78)],
      ).createShader(Rect.fromCircle(center: o, radius: r)),
  );
}

/// Woven cloth in front of speakers.
void paintGrille(Canvas c, Rect r, Color color) {
  final rr = RRect.fromRectAndRadius(r, const Radius.circular(6));
  c.save();
  c.clipRRect(rr);
  c.drawRect(r, _fill(color));
  final a = _stroke(Look.light(color, 0.22).withAlpha(150), 1.2), b = _stroke(Look.dark(color, 0.6).withAlpha(170), 1.2);
  for (var x = r.left - r.height; x < r.right; x += 5) {
    c.drawLine(Offset(x, r.bottom), Offset(x + r.height, r.top), a);
    c.drawLine(Offset(x, r.top), Offset(x + r.height, r.bottom), b);
  }
  c.drawRect(
    r,
    Paint()
      ..shader = const LinearGradient(
        begin: Alignment.topCenter,
        end: Alignment.bottomCenter,
        colors: [Color(0x99000000), Color(0x00000000), Color(0x55000000)],
        stops: [0, 0.22, 1],
      ).createShader(r),
  );
  c.restore();
  c.drawRRect(rr, _stroke(const Color(0xFFCDB982), 3));
}

/// A valve behind its little window.
void paintValve(Canvas c, Rect r, double glow) {
  final rr = RRect.fromRectAndRadius(r, const Radius.circular(10));
  c.drawRRect(rr.inflate(4), Paint()..shader = _metal(r.center, r.width / 2, const [Color(0xFFD9D5CC), Color(0xFF5D5952)]));
  c.drawRRect(rr, _fill(const Color(0xFF120A06)));
  c.save();
  c.clipRRect(rr);
  c.drawRect(
    r,
    Paint()
      ..shader = RadialGradient(
        colors: [Color.lerp(const Color(0xFF331408), const Color(0xFFFF9A3C), glow)!, const Color(0x00FF6A00)],
        radius: 0.7,
      ).createShader(r),
  );
  for (final x in [r.left + r.width * 0.3, r.left + r.width * 0.7]) {
    final g = Rect.fromCenter(center: Offset(x, r.center.dy + 6), width: r.width * 0.2, height: r.height * 0.95);
    c.drawRRect(RRect.fromRectAndRadius(g, Radius.circular(g.width / 2)), _fill(const Color(0x33FFFFFF)));
    c.drawRect(Rect.fromCenter(center: g.center + const Offset(0, 4), width: g.width * 0.5, height: g.height * 0.5), _fill(const Color(0xFF3B3733)));
    c.drawLine(Offset(x, g.top + 12), Offset(x, g.bottom), _stroke(Color.lerp(const Color(0xFF6A2A10), const Color(0xFFFFE0A0), glow)!, 3));
    c.drawLine(Offset(g.left + 4, g.top + 12), Offset(g.left + 4, g.bottom), _stroke(const Color(0x88FFFFFF), 1.5));
  }
  c.restore();
}

void paintSpeaker(Canvas c, Offset o, double r) {
  Paint ring(List<Color> l, double k) => Paint()..shader = RadialGradient(colors: l).createShader(Rect.fromCircle(center: o, radius: k));
  c.drawCircle(o, r, _fill(const Color(0x77000000)));
  c.drawCircle(o, r * 0.94, ring(const [Color(0x99000000), Color(0x99403A33)], r));
  c.drawCircle(o, r * 0.8, _stroke(const Color(0x55000000), r * 0.07));
  c.drawCircle(o, r * 0.3, ring(const [Color(0xAA8A8278), Color(0xAA28241F)], r * 0.3));
}

/// Lettering. [align] 0 = starts at [at], 0.5 = centred, 1 = ends there; [at] is
/// the middle of the line. Shrinks to [width].
void printText(
  Canvas c,
  String t,
  Offset at, {
  required double size,
  required Color color,
  String? font,
  FontWeight weight = FontWeight.w700,
  FontStyle? style,
  double align = 0.5,
  double spacing = 0,
  double turn = 0,
  double? width,
  double outline = 0,
}) {
  final p = TextPainter(
    text: TextSpan(
      text: t,
      style: TextStyle(
        fontFamily: font ?? plainFont,
        fontSize: size,
        height: 1,
        fontWeight: weight,
        fontStyle: style,
        letterSpacing: spacing,
        foreground: outline > 0 ? _stroke(color, outline) : _fill(color),
      ),
    ),
    textDirection: TextDirection.ltr,
  )..layout();
  final k = width == null ? 1.0 : math.min(1.0, width / p.width);
  c.save();
  c.translate(at.dx, at.dy);
  if (turn != 0) c.rotate(turn);
  c.scale(k);
  p.paint(c, Offset(-p.width * align, -p.height / 2));
  c.restore();
}

/// Lettering around a knob or switch: over it, or [below] it.
void printArc(Canvas c, String t, Offset o, double r, {required double size, required Color color, bool below = false}) {
  final ps = [
    for (final ch in t.split(''))
      TextPainter(
        text: TextSpan(
          text: ch,
          style: TextStyle(fontFamily: plainFont, fontSize: size, height: 1, fontWeight: FontWeight.w700, color: color),
        ),
        textDirection: TextDirection.ltr,
      )..layout(),
  ];
  const gap = 2.2;
  final total = ps.fold(0.0, (a, p) => a + p.width + gap) - gap, dir = below ? -1 : 1;
  var a = (below ? math.pi / 2 : -math.pi / 2) - dir * total / 2 / r;
  for (final p in ps) {
    a += dir * p.width / 2 / r;
    c.save();
    c.translate(o.dx + math.cos(a) * r, o.dy + math.sin(a) * r);
    c.rotate(a + dir * math.pi / 2);
    p.paint(c, Offset(-p.width / 2, -p.height / 2));
    c.restore();
    a += dir * (p.width / 2 + gap) / r;
  }
}
