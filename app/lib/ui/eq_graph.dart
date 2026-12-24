import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import 'look.dart';

/// The curve of the pedal's parametric EQ, with a handle per band: drag for
/// frequency and gain. Same filters as modules/param_eq.c.
class EqGraph extends StatefulWidget {
  const EqGraph(this.pedal, this.node, {super.key});
  final Pedal pedal;
  final Node node;
  static bool fits(Node n) => n.spec.id == 'om.peq' && n.param('4 Q') != null && n.param('Low cut') != null && n.param('High cut') != null;
  @override
  State<EqGraph> createState() => _EqGraphState();
}

enum _F { peak, low, high, highpass, lowpass }

/// Loudness of one filter at [f], in dB.
double _response(_F t, double hz, double q, double db, double f) {
  const sr = 48000.0;
  final w = 2 * math.pi * hz.clamp(10, sr * 0.45) / sr, cw = math.cos(w), al = math.sin(w) / (2 * q);
  final a = math.pow(10, db / 40).toDouble(), s = 2 * math.sqrt(a) * al;
  double b0, b1, b2, a0 = 1 + al, a1 = -2 * cw, a2 = 1 - al;
  switch (t) {
    case _F.lowpass:
      b1 = 1 - cw;
      b0 = b2 = b1 / 2;
    case _F.highpass:
      b1 = -(1 + cw);
      b0 = b2 = -b1 / 2;
    case _F.peak:
      b0 = 1 + al * a;
      b1 = a1;
      b2 = 1 - al * a;
      a0 = 1 + al / a;
      a2 = 1 - al / a;
    case _F.low:
      b0 = a * ((a + 1) - (a - 1) * cw + s);
      b1 = 2 * a * ((a - 1) - (a + 1) * cw);
      b2 = a * ((a + 1) - (a - 1) * cw - s);
      a0 = (a + 1) + (a - 1) * cw + s;
      a1 = -2 * ((a - 1) + (a + 1) * cw);
      a2 = (a + 1) + (a - 1) * cw - s;
    case _F.high:
      b0 = a * ((a + 1) + (a - 1) * cw + s);
      b1 = -2 * a * ((a - 1) + (a + 1) * cw);
      b2 = a * ((a + 1) + (a - 1) * cw - s);
      a0 = (a + 1) - (a - 1) * cw + s;
      a1 = 2 * ((a - 1) - (a + 1) * cw);
      a2 = (a + 1) - (a - 1) * cw - s;
  }
  final v = 2 * math.pi * f / sr, c1 = math.cos(v), s1 = math.sin(v), c2 = math.cos(2 * v), s2 = math.sin(2 * v);
  double sq(double x, double y, double z) => math.pow(x + y * c1 + z * c2, 2).toDouble() + math.pow(y * s1 + z * s2, 2).toDouble();
  return 10 * math.log((sq(b0, b1, b2) / sq(a0, a1, a2)).clamp(1e-12, 1e12)) / math.ln10;
}

/// The whole curve at [f].
double eqResponse(Node n, double f) {
  double v(String s) => n.param(s)!.value;
  var db = n.param('Level')?.value ?? 0;
  if (v('Low cut') > 20.01) db += _response(_F.highpass, v('Low cut'), 0.7071, 0, f);
  if (v('High cut') < 19990) db += _response(_F.lowpass, v('High cut'), 0.7071, 0, f);
  for (var i = 1; i <= 4; i++) {
    final g = v('$i Gain'), q = v('$i Q');
    if (g.abs() < 0.02) continue;
    final shelf = (n.param('$i Shape')?.value ?? 0) > 0.5;
    db += _response(shelf ? (i == 1 ? _F.low : _F.high) : _F.peak, v('$i Freq'), shelf ? 0.707 * math.pow(q, 0.6) : q, g, f);
  }
  return db;
}

class _EqGraphState extends State<EqGraph> {
  int? _band;

  @override
  Widget build(BuildContext context) => LayoutBuilder(
    builder: (context, box) {
      final s = box.biggest, n = widget.node;
      int nearest(Offset o) => [1, 2, 3, 4].reduce((a, b) => (_handle(n, a, s) - o).distance <= (_handle(n, b, s) - o).distance ? a : b);
      void drag(Offset o) {
        widget.pedal.set(n, n.param('$_band Freq')!, _f(o.dx, s.width));
        final g = (0.5 - o.dy / s.height) * 2 * _span;
        widget.pedal.set(n, n.param('$_band Gain')!, g.abs() < 0.3 ? 0 : g);
      }

      return MouseRegion(
        cursor: SystemMouseCursors.grab,
        child: GestureDetector(
          onPanDown: (d) => setState(() => _band = nearest(d.localPosition)),
          onPanUpdate: (d) => drag(d.localPosition),
          onDoubleTap: () {
            if (_band != null) widget.pedal.set(n, n.param('$_band Gain')!, 0);
          },
          child: Semantics(
            label: 'Curve of the equaliser',
            child: RepaintBoundary(
              child: CustomPaint(
                size: s,
                painter: Drawing(
                  (c, s) => paintEq(c, s, n, band: _band),
                  repaint: Listenable.merge(n.params),
                  key: (n.id, _band),
                ),
              ),
            ),
          ),
        ),
      );
    },
  );
}

const _span = 20.0, _lo = 20.0, _hi = 20000.0;
double _x(double f, double w) => w * math.log(f / _lo) / math.log(_hi / _lo);
double _f(double x, double w) => _lo * math.pow(_hi / _lo, (x / w).clamp(0.0, 1.0));
double _y(double db, double h) => h * (0.5 - db / (2 * _span));
Offset _handle(Node n, int i, Size s) => Offset(_x(n.param('$i Freq')!.value, s.width), _y(n.param('$i Gain')!.value, s.height));

/// The curve on its screen; [plain] without handles and numbers.
void paintEq(Canvas c, Size s, Node node, {int? band, bool plain = false}) {
  if (!EqGraph.fits(node)) return;
  final r = Offset.zero & s, rr = RRect.fromRectAndRadius(r, const Radius.circular(12));
  c.save();
  c.clipRRect(rr);
  c.drawRect(r, Paint()..color = const Color(0xFF0F1A1A));
  final grid = Paint()..color = const Color(0x22FFFFFF);
  void label(String t, Offset o) => plain
      ? null
      : (TextPainter(
          text: TextSpan(
            text: t,
            style: const TextStyle(fontSize: 11, color: Color(0xAAFFFFFF)),
          ),
          textDirection: TextDirection.ltr,
        )..layout()).paint(c, o);
  for (final (f, t) in const [(50.0, '50'), (100.0, '100'), (200.0, '200'), (500.0, '500'), (1000.0, '1k'), (2000.0, '2k'), (5000.0, '5k'), (10000.0, '10k')]) {
    final x = _x(f, s.width);
    c.drawLine(Offset(x, 0), Offset(x, s.height), grid);
    label(t, Offset(x + 4, s.height - 17));
  }
  for (final db in const [-12, 0, 12]) {
    final y = _y(db.toDouble(), s.height);
    c.drawLine(Offset(0, y), Offset(s.width, y), db == 0 ? (Paint()..color = const Color(0x55FFFFFF)) : grid);
    label(db > 0 ? '+$db' : '$db', Offset(5, y + 2));
  }
  final path = Path();
  for (var x = 0.0; x <= s.width + 2; x += 2) {
    final y = _y(eqResponse(node, _f(x, s.width)), s.height).clamp(-10.0, s.height + 10);
    x == 0 ? path.moveTo(x, y) : path.lineTo(x, y);
  }
  final mid = _y(0, s.height),
      area = Path.from(path)
        ..lineTo(s.width + 2, mid)
        ..lineTo(0, mid)
        ..close();
  c.drawPath(area, Paint()..color = const Color(0x553FD0C9));
  c.drawPath(
    path,
    Paint()
      ..style = PaintingStyle.stroke
      ..strokeWidth = plain ? 5 : 2.5
      ..color = const Color(0xFF8FF3EC),
  );
  for (var i = 1; i <= 4 && !plain; i++) {
    final o = _handle(node, i, s);
    c.drawCircle(o, 12, Paint()..color = i == band ? Look.ink : const Color(0xFF1F6D70));
    c.drawCircle(
      o,
      12,
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.5
        ..color = Look.ink,
    );
    final t = TextPainter(
      text: TextSpan(
        text: '$i',
        style: TextStyle(fontSize: 13, fontWeight: FontWeight.w800, color: i == band ? Look.ground : Look.ink),
      ),
      textDirection: TextDirection.ltr,
    )..layout();
    t.paint(c, o - Offset(t.width / 2, t.height / 2));
  }
  c.restore();
}
