import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

/// Typeface of plain lettering; null = that of the system. For tool/.
String? plainFont;

/// Colours and shared drawing.
abstract final class Look {
  static const ground = Color(0xFF1B1A18), board = Color(0xFF262421), panel = Color(0xFF2E2B28), raised = Color(0xFF3A3733);
  static const ink = Color(0xFFF4EFE6), soft = Color(0xFFB5AEA3), faint = Color(0xFF7D776E), line = Color(0xFF45413C);
  static const good = Color(0xFF5BD67A), warm = Color(0xFFFFB52E), hot = Color(0xFFFF4B3E);

  /// The same colours as on the pedal's screen.
  static Color category(String c) => switch (c) {
    'Drive' => const Color(0xFFDD6F1C),
    'Amp' => const Color(0xFFC63A3A),
    'Dynamics' => const Color(0xFF2F9350),
    'Modulation' => const Color(0xFF8A56D0),
    'Time' => const Color(0xFF2F74D0),
    'Tone' => const Color(0xFF14858A),
    'Synth' => const Color(0xFFCB3A94),
    _ => const Color(0xFF6B6B78),
  };
  static Color mix(Color a, Color b, double t) => Color.lerp(a, b, t)!;
  static Color dark(Color c, double t) => mix(c, const Color(0xFF0E0D0C), t);
  static Color light(Color c, double t) => mix(c, Colors.white, t);
  static Color level(double db) => db >= 0
      ? hot
      : db > -6
      ? warm
      : good;

  static const figures = [FontFeature.tabularFigures()];
  static const title = TextStyle(fontSize: 34, height: 1.05, fontWeight: FontWeight.w800, letterSpacing: -0.6, color: ink);

  static ThemeData theme() {
    final s = ColorScheme.fromSeed(
      seedColor: warm,
      brightness: Brightness.dark,
    ).copyWith(surface: panel, onSurface: ink, primary: ink, onPrimary: ground, surfaceContainerHigh: panel, surfaceContainer: panel, outline: line);
    return ThemeData(
      colorScheme: s,
      scaffoldBackgroundColor: ground,
      splashFactory: NoSplash.splashFactory,
      dividerColor: line,
      tooltipTheme: const TooltipThemeData(
        waitDuration: Duration(milliseconds: 500),
        decoration: BoxDecoration(color: raised, borderRadius: BorderRadius.all(Radius.circular(6))),
        textStyle: TextStyle(color: ink, fontSize: 13),
      ),
      snackBarTheme: const SnackBarThemeData(
        behavior: SnackBarBehavior.floating,
        width: 440,
        backgroundColor: raised,
        actionTextColor: warm,
        contentTextStyle: TextStyle(color: ink, fontSize: 14),
      ),
    );
  }
}

/// -60 to +6 dB on a scale that gives the loud end more room.
double meterPosition(double db) => math.pow(((db + 60) / 66).clamp(0.0, 1.0), 1.4).toDouble();

/// The metal footswitch: nut, collar and a polished plunger.
void paintSwitch(Canvas canvas, Offset c, double r) {
  Paint metal(List<Color> colors, double r, [List<double>? stops]) => Paint()
    ..shader = LinearGradient(
      begin: Alignment.topLeft,
      end: Alignment.bottomRight,
      colors: colors,
      stops: stops,
    ).createShader(Rect.fromCircle(center: c, radius: r));
  canvas.drawCircle(
    c + Offset(r * 0.2, r * 0.36),
    r,
    Paint()
      ..color = const Color(0x88000000)
      ..maskFilter = MaskFilter.blur(BlurStyle.normal, r * 0.22),
  );
  Path nut(double k) => Path()..addPolygon([for (var i = 0; i < 6; i++) c + Offset(math.cos(i * math.pi / 3), math.sin(i * math.pi / 3)) * k], true);
  canvas.drawPath(nut(r), metal(const [Color(0xFFF7F5F1), Color(0xFF9A968E), Color(0xFF55514B)], r, const [0, 0.5, 1]));
  canvas.drawPath(nut(r * 0.93), metal(const [Color(0xFFC9C5BD), Color(0xFFE4E1DB), Color(0xFF7C7870)], r, const [0, 0.35, 1]));
  canvas.drawCircle(c, r * 0.76, Paint()..color = const Color(0xFF3A3733));
  canvas.drawCircle(c, r * 0.73, metal(const [Color(0xFF7A766E), Color(0xFFF4F1EC)], r * 0.73));
  canvas.drawCircle(c + Offset(r * 0.05, r * 0.09), r * 0.6, Paint()..color = const Color(0x77000000));
  canvas.drawCircle(
    c,
    r * 0.58,
    Paint()
      ..shader = const RadialGradient(
        center: Alignment(-0.35, -0.45),
        radius: 1.05,
        colors: [Colors.white, Color(0xFFDAD6CF), Color(0xFF8A867E), Color(0xFFB9B5AD)],
        stops: [0, 0.35, 0.85, 1],
      ).createShader(Rect.fromCircle(center: c, radius: r * 0.58)),
  );
}

/// Vertical level bar with its peak colour.
void paintLevel(Canvas canvas, Rect r, double db, {bool vertical = true, double step = 0}) {
  final rr = RRect.fromRectAndRadius(r, Radius.circular(math.min(r.width, r.height) / 2));
  canvas.drawRRect(rr, Paint()..color = const Color(0xB0100F0D));
  final p = meterPosition(db);
  if (p <= 0) return;
  canvas.save();
  canvas.clipRRect(rr);
  final colors = const [Look.good, Look.good, Look.warm, Look.hot], stops = [0.0, meterPosition(-10), meterPosition(-3), meterPosition(1)];
  final s = vertical
      ? LinearGradient(begin: Alignment.bottomCenter, end: Alignment.topCenter, colors: colors, stops: stops)
      : LinearGradient(colors: colors, stops: stops);
  canvas.drawRect(
    vertical ? Rect.fromLTRB(r.left, r.bottom - r.height * p, r.right, r.bottom) : Rect.fromLTWH(r.left, r.top, r.width * p, r.height),
    Paint()..shader = s.createShader(r),
  );
  canvas.restore();
}

class Drawing extends CustomPainter {
  Drawing(this.draw, {super.repaint, this.key});
  final void Function(Canvas canvas, Size size) draw;
  final Object? key;
  @override
  void paint(Canvas canvas, Size size) => draw(canvas, size);
  @override
  bool shouldRepaint(Drawing old) => key == null || old.key != key;
}

/// A flat button for the app's own controls.
class Btn extends StatelessWidget {
  const Btn({super.key, this.icon, this.label, this.onTap, this.active = false, this.tip, this.onPanel = false});
  final IconData? icon;
  final String? label, tip;
  final VoidCallback? onTap;
  final bool active, onPanel;
  @override
  Widget build(BuildContext context) {
    final fg = onTap == null
        ? Look.faint
        : active
        ? Look.ground
        : Look.ink;
    final b = TextButton(
      onPressed: onTap,
      style: ButtonStyle(
        minimumSize: const WidgetStatePropertyAll(Size(36, 36)),
        padding: WidgetStatePropertyAll(EdgeInsets.symmetric(horizontal: label == null ? 8 : 12)),
        shape: const WidgetStatePropertyAll(RoundedRectangleBorder(borderRadius: BorderRadius.all(Radius.circular(8)))),
        foregroundColor: WidgetStatePropertyAll(fg),
        backgroundColor: WidgetStateProperty.resolveWith(
          (s) => active
              ? Look.ink
              : onPanel
              ? Colors.black.withAlpha(s.contains(WidgetState.hovered) ? 90 : 55)
              : s.contains(WidgetState.hovered)
              ? Look.raised
              : Look.panel,
        ),
        overlayColor: const WidgetStatePropertyAll(Colors.transparent),
        side: WidgetStateProperty.resolveWith((s) => s.contains(WidgetState.focused) ? const BorderSide(color: Look.warm, width: 2) : null),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          if (icon != null) Icon(icon, size: 19, color: fg),
          if (icon != null && label != null) const SizedBox(width: 7),
          if (label != null)
            Text(
              label!,
              style: TextStyle(fontSize: 14, fontWeight: FontWeight.w600, color: fg),
            ),
        ],
      ),
    );
    return tip == null ? b : Tooltip(message: tip, child: b);
  }
}

/// A few choices side by side.
class Choices extends StatelessWidget {
  const Choices({super.key, required this.labels, required this.value, required this.onChanged});
  final List<String> labels;
  final int value;
  final ValueChanged<int> onChanged;
  @override
  Widget build(BuildContext context) => DecoratedBox(
    decoration: BoxDecoration(color: Colors.black.withAlpha(80), borderRadius: BorderRadius.circular(8)),
    child: Padding(
      padding: const EdgeInsets.all(3),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          for (final (i, l) in labels.indexed)
            Semantics(
              button: true,
              selected: i == value,
              child: InkWell(
                onTap: () => onChanged(i),
                borderRadius: BorderRadius.circular(6),
                child: Container(
                  height: 28,
                  alignment: Alignment.center,
                  padding: const EdgeInsets.symmetric(horizontal: 10),
                  decoration: BoxDecoration(color: i == value ? Look.ink : null, borderRadius: BorderRadius.circular(6)),
                  child: Text(
                    l,
                    style: TextStyle(fontSize: 13, fontWeight: FontWeight.w600, color: i == value ? Look.ground : Look.ink),
                  ),
                ),
              ),
            ),
        ],
      ),
    ),
  );
}

void paintText(Canvas c, String t, Offset at, {double size = 13, Color color = Look.ink, FontWeight w = FontWeight.w600, double align = 0}) {
  final p = TextPainter(
    text: TextSpan(
      text: t,
      style: TextStyle(fontFamily: plainFont, fontSize: size, color: color, fontWeight: w, fontFeatures: Look.figures),
    ),
    textDirection: TextDirection.ltr,
  )..layout();
  p.paint(c, at - Offset(p.width * align, 0));
}

/// Gain reduction, as on an old studio compressor.
void paintNeedle(Canvas c, Rect r, double red) {
  final rr = RRect.fromRectAndRadius(r, const Radius.circular(8));
  c.drawRRect(rr.inflate(4), Paint()..color = const Color(0xFF12110F));
  c.drawRRect(
    rr,
    Paint()..shader = const RadialGradient(center: Alignment(0, 1.1), radius: 1.3, colors: [Color(0xFFFFF0C4), Color(0xFFE9CE8C)]).createShader(r),
  );
  c.save();
  c.clipRRect(rr);
  final o = Offset(r.center.dx, r.bottom + r.height * 0.28), len = r.height * 1.02;
  double angle(double db) => -math.pi / 2 + 0.62 - 1.24 * math.pow((db / 20).clamp(0.0, 1.05), 0.72);
  Offset at(double db, double k) => o + Offset(math.cos(angle(db)), math.sin(angle(db))) * len * k;
  const ink = Color(0xFF2A2118);
  c.drawArc(
    Rect.fromCircle(center: o, radius: len * 0.9),
    angle(20),
    angle(0) - angle(20),
    false,
    Paint()
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.5
      ..color = ink,
  );
  for (final db in const [0, 1, 2, 3, 5, 7, 10, 15, 20]) {
    final d = db.toDouble(), big = const [0, 3, 5, 10, 20].contains(db);
    c.drawLine(
      at(d, 0.9),
      at(d, big ? 0.97 : 0.94),
      Paint()
        ..color = ink
        ..strokeWidth = big ? 2 : 1.2,
    );
    if (big) paintText(c, '$db', at(d, 1.09) - const Offset(0, 5), size: 12, color: ink, w: FontWeight.w700, align: 0.5);
  }
  paintText(c, 'Gain reduction', Offset(r.center.dx, r.top + r.height * 0.56), size: 12, color: ink, align: 0.5);
  c.drawLine(
    o + const Offset(2, 2),
    at(red, 0.95) + const Offset(2, 2),
    Paint()
      ..color = const Color(0x33000000)
      ..strokeWidth = 2,
  );
  c.drawLine(
    o,
    at(red, 0.95),
    Paint()
      ..color = const Color(0xFFB3261E)
      ..strokeWidth = 2,
  );
  c.restore();
  paintText(
    c,
    '${red < 0.05 ? '' : '-'}${red.toStringAsFixed(1)} dB',
    Offset(r.center.dx, r.bottom - 22),
    size: 14,
    color: ink,
    w: FontWeight.w800,
    align: 0.5,
  );
}
