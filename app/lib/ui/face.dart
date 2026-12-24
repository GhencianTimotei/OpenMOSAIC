import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import '../protocol.dart';
import 'eq_graph.dart';
import 'hardware.dart';
import 'look.dart';

enum Kind { knob, slider, toggle, stomp }

/// One control on a face.
class Spot {
  const Spot(this.index, this.at, {this.kind = Kind.knob, this.r = 28, this.cap = Cap.black, this.long = 0});
  final int index;
  final Offset at;
  final Kind kind;
  final double r;
  final Cap cap;

  /// Length of a slider.
  final double long;

  Rect get area => switch (kind) {
    Kind.slider => Rect.fromCenter(center: at, width: 34, height: long),
    _ => Rect.fromCircle(center: at, radius: r + 5),
  };
  Offset get valueAt => Offset(at.dx, kind == Kind.slider ? at.dy + long / 2 + 12 : at.dy + r + (kind == Kind.toggle ? 13 : 14));
}

/// The front of a module as a piece of gear, in its own units. The board shows
/// it small, the editor large. Modules without a design of their own get a
/// painted pedal in the colour of their category, see [_pedal] and [_rack].
class Face {
  Face({
    required this.size,
    required this.spots,
    required this.art,
    required this.power,
    this.stomp = true,
    this.lamp,
    this.lampColor = Look.hot,
    this.ink = Look.ink,
    this.radius = 16,
    this.needle,
    this.screen,
    this.live,
  });
  final Size size;
  final List<Spot> spots;

  /// Everything that never moves: box, lettering, marks.
  final void Function(Canvas c, Size s) art;

  /// On/off: a footswitch, or the push button of a rack unit.
  final Offset power;
  final bool stomp;
  final Offset? lamp;
  final Color lampColor, ink;
  final double radius;
  final Rect? needle, screen;

  /// Things that follow the settings but are no controls.
  final void Function(Canvas c, Node n, bool on)? live;

  static final _made = <(String, int), Face>{};
  static Face of(ModuleSpec s) => _made[(s.id, s.params.length)] ??= _design(s);

  /// Size on the board.
  double get boardScale => math.min(186 / size.height, 250 / size.width);
  Size get boardSize => size * boardScale;

  /// All that moves, except the needle.
  void paintState(Canvas c, Node n, {required bool on, bool controls = true}) {
    live?.call(c, n, on);
    if (lamp != null) paintLamp(c, lamp!, 6, n.overload ? Look.warm : lampColor, n.on || n.overload);
    stomp ? paintSwitch(c, power, 27) : paintPush(c, power, n.on, n.overload ? Look.warm : lampColor);
    if (!controls) return;
    for (final s in spots) {
      paintSpot(c, s, s.at, n.params[s.index]);
    }
    if (screen != null) {
      c.save();
      c.translate(screen!.left, screen!.top);
      paintEq(c, screen!.size, n, plain: true);
      c.restore();
    }
  }
}

void paintSpot(Canvas c, Spot s, Offset at, Param p, {bool lit = false}) {
  switch (s.kind) {
    case Kind.knob:
      paintCap(c, at, s.r, p.norm, s.cap, lit: lit);
    case Kind.slider:
      paintSlider(
        c,
        Rect.fromCenter(center: at, width: 30, height: s.long),
        p.norm,
        lit: lit,
      );
    case Kind.toggle:
      paintToggle(c, at, s.r, p.on, lit: lit);
    case Kind.stomp:
      paintSwitch(c, at, s.r);
  }
}

bool _two(ParamSpec p) => p.type == ParamType.toggle || p.type == ParamType.choice && p.labels.length == 2;

/// The caption of a control, above it.
void _caption(Canvas c, Spot s, String t, Color ink, {double size = 13.5, double? width}) =>
    printText(c, t.toUpperCase(), Offset(s.at.dx, s.at.dy - s.r - 20), size: size, color: ink, spacing: 0.4, width: width ?? s.r * 2 + 46);

/// Paint, lettering and knobs of a pedal.
class _Skin {
  const _Skin(this.color, {this.ink = Look.ink, this.cap = Cap.black, this.finish = Finish.paint, this.font, this.style, this.lamp = Look.hot, this.art})
    : weight = FontWeight.w800;
  final Color color, ink, lamp;
  final Cap cap;
  final Finish finish;
  final String? font;
  final FontStyle? style;
  final FontWeight weight;

  /// Drawn on the paint, under the lettering; gets the room for the name.
  final void Function(Canvas c, Size s, Rect name, Color ink)? art;
}

const _black = Color(0xFF1B1A18);

Face _design(ModuleSpec m) {
  int? at(String n) {
    final i = m.params.indexWhere((p) => p.name == n);
    return i < 0 ? null : i;
  }

  bool has(List<String> l) => m.params.length == l.length && l.every((n) => at(n) != null);
  switch (m.id) {
    case 'om.basspre' when has(const ['Gain', 'Bass', 'Mid', 'Mid freq', 'Treble', 'Drive on', 'Drive', 'Volume']):
      return _bassPre(m, (n) => at(n)!);
    case 'om.basssynth'
        when has(const [
          'Input',
          'Trigger',
          'Bass',
          'Sub octave',
          'Octave',
          'Square',
          'Attack',
          'Resonance',
          'Start freq',
          'Stop freq',
          'Rate',
          'Level',
          'Poly',
        ]):
      return _bassSynth(m, (n) => at(n)!);
    case 'om.amp':
      return _amp(m);
    case 'om.cab' || 'om.ir':
      return _cabinet(m);
    case 'om.comp':
      return _compressor(m);
    case 'om.peq':
      return _rack(m, const Color(0xFF1D5A60), screen: true);
    case 'om.bandcomp':
      return _rack(m, const Color(0xFF2B2A2C));
  }
  if (m.params.any((p) => RegExp(r'^\d+ ').hasMatch(p.name))) return _rack(m, Look.dark(Look.category(m.category), 0.35));
  final skin = switch (m.id) {
    'om.drive' => const _Skin(Color(0xFFE07A1E), ink: _black, finish: Finish.hammered, font: 'Rockwell'),
    'om.warmth' => _Skin(
      const Color(0xFF6E2C1B),
      ink: const Color(0xFFF7E3BC),
      cap: Cap.cream,
      font: 'Snell Roundhand',
      lamp: Look.warm,
      finish: Finish.hammered,
    ),
    'om.gate' => const _Skin(Color(0xFF23663D), cap: Cap.silver, font: 'Futura', lamp: Color(0xFF6BFF8E), art: _bars),
    'om.chorus' => const _Skin(Color(0xFF7DB9DA), ink: Color(0xFF14283A), cap: Cap.black, font: 'Futura', art: _waves),
    'om.flanger' => const _Skin(Color(0xFF55308F), cap: Cap.silver, font: 'Futura', style: FontStyle.italic, art: _comb),
    'om.phaser' => const _Skin(Color(0xFFF0B41C), ink: _black, font: 'Snell Roundhand', art: _rings),
    'om.tremolo' => const _Skin(Color(0xFF8CCDB4), ink: Color(0xFF16382E), cap: Cap.cream, font: 'American Typewriter', art: _pulse),
    'om.delay' => const _Skin(Color(0xFF1F4FA3), cap: Cap.silver, font: 'Futura', art: _echoes),
    'om.reverb' => const _Skin(Color(0xFFE9DFC6), ink: Color(0xFF2A2B4A), font: 'Rockwell', art: _spring),
    'om.nam' => const _Skin(Color(0xFF3B3F45), cap: Cap.silver, finish: Finish.hammered, font: 'Futura', lamp: Look.warm),
    'om.eq' => const _Skin(Color(0xFF14858A), cap: Cap.cream, font: 'Futura'),
    'om.gain' => const _Skin(Color(0xFFB9B6B0), ink: _black, finish: Finish.brushed, font: 'Futura'),
    _ => _Skin(Look.category(m.category), cap: Cap.silver),
  };
  return _pedal(m, skin, valve: m.id == 'om.warmth', plate: m.id == 'om.nam');
}

/// A lit display with what is loaded.
void _display(Canvas c, Rect r, String text, bool on) {
  final b = RRect.fromRectAndRadius(r, const Radius.circular(6));
  c.drawRRect(b, Paint()..color = const Color(0xFF14100B));
  c.drawRRect(b, _pen(const Color(0xFF000000), 2));
  if (double.tryParse(text) == null) printText(c, text, r.center, size: 25, color: on ? const Color(0xFFFFB347) : const Color(0xFF7A5A30), width: r.width - 20);
}

String _name(ModuleSpec m) => m.name.replaceAll(' (VST)', '');

/// A stompbox: controls on top, the name, the switch.
Face _pedal(ModuleSpec m, _Skin k, {bool valve = false, bool plate = false}) {
  final n = m.params.length,
      cols = n <= 1
          ? 1
          : (valve
                ? n
                : n == 3
                ? 3
                : (n <= 4 ? 2 : (n / 2).ceil().clamp(3, 6)));
  final rows = n == 0 ? 0 : (n / cols).ceil(), r = rows == 1 ? 34.0 : 29.0, ch = rows == 1 ? 128.0 : 114.0;
  final w = math.max(296.0, cols * 108.0 + 40), extra = valve || plate ? 84.0 : 0.0, h = math.max(420.0, 52 + rows * ch + 74 + extra + 92);
  final top = 52 + (h - (52 + rows * ch + 74 + extra + 92)) * 0.3;
  final spots = [
    for (final (i, p) in m.params.indexed)
      () {
        final row = i ~/ cols, inRow = math.min(cols, n - row * cols), cw = (w - 40) / inRow;
        return Spot(i, Offset(20 + cw * (i % cols + 0.5), top + ch * (row + 0.5)), r: _two(p) ? 20 : r, cap: k.cap, kind: _two(p) ? Kind.toggle : Kind.knob);
      }(),
  ];
  final name = Rect.fromLTRB(24, top + rows * ch + extra + 4, w - 24, h - 96);
  final window = Rect.fromCenter(center: Offset(w / 2, top + rows * ch + extra / 2), width: 150, height: 66);
  return Face(
    size: Size(w, h),
    spots: spots,
    power: Offset(w / 2, h - 50),
    lamp: Offset(w / 2, 26),
    lampColor: k.lamp,
    ink: k.ink,
    live: valve
        ? (c, node, on) => paintValve(c, window, on ? 0.45 + 0.55 * (node.params.first.norm) : 0)
        : plate
        ? (c, node, on) => _display(c, Rect.fromCenter(center: window.center, width: w - 56, height: 50), node.params.first.text, on)
        : null,
    art: (c, s) {
      paintBox(c, Offset.zero & s, k.color, finish: k.finish);
      k.art?.call(c, s, name, k.ink);
      for (final o in [const Offset(16, 16), Offset(w - 16, 16), Offset(16, h - 16), Offset(w - 16, h - 16)]) {
        paintScrew(c, o);
      }
      for (final p in spots) {
        if (p.kind == Kind.knob) paintTicks(c, p.at, p.r, k.ink);
        _caption(c, p, m.params[p.index].name, k.ink);
      }
      printText(
        c,
        _name(m),
        name.center,
        size: k.font == 'Snell Roundhand' ? 62 : 48,
        color: k.ink,
        font: k.font,
        weight: k.weight,
        style: k.style,
        width: name.width,
      );
    },
  );
}

Paint _pen(Color c, double w) => Paint()
  ..color = c
  ..style = PaintingStyle.stroke
  ..strokeWidth = w
  ..strokeCap = StrokeCap.round
  ..strokeJoin = StrokeJoin.round;

void _clip(Canvas c, Size s, VoidCallback f) {
  c.save();
  c.clipRRect(RRect.fromRectAndRadius((Offset.zero & s).deflate(3), const Radius.circular(14)));
  f();
  c.restore();
}

Path _curve(double from, double to, double Function(double x) y) {
  final p = Path()..moveTo(from, y(from));
  for (var x = from; x <= to; x += 2) {
    p.lineTo(x, y(x));
  }
  return p;
}

void _waves(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  for (var i = 0; i < 5; i++) {
    c.drawPath(_curve(0, s.width, (x) => n.bottom + 14 + i * 15 + 7 * math.sin(x / 26 + i * 0.7)), _pen(Colors.white.withAlpha(150 - i * 22), 4));
  }
});
void _comb(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  for (var i = 0; i < 16; i++) {
    c.drawPath(
      _curve(0, s.width, (x) => n.top - 6 + i * 11 + 30 * math.sin(x / s.width * math.pi + 0.4)),
      _pen(Color.lerp(const Color(0xFFFF7AC8), const Color(0xFF5BC8FF), i / 15)!.withAlpha(95), 3),
    );
  }
});
void _rings(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  for (var i = 0; i < 9; i++) {
    c.drawCircle(Offset(s.width / 2, s.height + 20), 78 + i * 13, _pen(const Color(0xFFC2541A).withAlpha(190 - i * 18), 6));
  }
});
void _pulse(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  c.drawPath(
    _curve(0, s.width, (x) => n.bottom + 40 + 26 * math.sin(x / 5) * (0.5 + 0.5 * math.sin(x / s.width * math.pi * 5))),
    _pen(ink.withAlpha(110), 2.5),
  );
});
void _echoes(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  for (var i = 0; i < 9; i++) {
    final h = 78.0 * math.pow(0.8, i);
    c.drawRRect(
      RRect.fromRectAndRadius(Rect.fromLTWH(26 + i * (s.width - 60) / 8.4, s.height - 14 - h, 13, h), const Radius.circular(4)),
      Paint()..color = const Color(0xFF9CC7FF).withAlpha(170 - i * 17),
    );
  }
});
void _bars(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  c.drawRect(Rect.fromLTRB(0, n.bottom + 4, s.width, s.height), Paint()..color = const Color(0xFF12321F));
  c.drawLine(Offset(0, n.bottom + 4), Offset(s.width, n.bottom + 4), _pen(ink, 3));
});
void _spring(Canvas c, Size s, Rect n, Color ink) => _clip(c, s, () {
  final p = Path();
  for (var t = 0.0; t < s.width / 13 * 2 * math.pi; t += 0.2) {
    final o = Offset(t * 13 / (2 * math.pi) + 9 * math.sin(t) - 8, n.bottom + 44 + 22 * math.cos(t));
    t == 0 ? p.moveTo(o.dx, o.dy) : p.lineTo(o.dx, o.dy);
  }
  c.drawPath(p, _pen(const Color(0xFFB8583C), 2.6));
});

/// After the Aguilar Tone Hammer: petrol black, knobs in a ring, two switches.
Face _bassPre(ModuleSpec m, int Function(String) at) {
  const size = Size(430, 520), ink = Color(0xFFF1F3EF);
  final knobs = [
    Spot(at('Gain'), const Offset(70, 196), r: 30),
    Spot(at('Treble'), const Offset(152, 128), r: 30),
    Spot(at('Bass'), const Offset(278, 128), r: 30),
    Spot(at('Volume'), const Offset(360, 196), r: 30),
    Spot(at('Mid freq'), const Offset(152, 268), r: 30),
    Spot(at('Mid'), const Offset(278, 268), r: 30),
    Spot(at('Drive'), const Offset(215, 198), r: 23),
  ];
  final drive = at('Drive on');
  return Face(
    size: size,
    radius: 8,
    ink: ink,
    spots: [
      ...knobs,
      Spot(drive, const Offset(354, 406), kind: Kind.stomp, r: 27),
    ],
    power: const Offset(76, 406),
    lamp: const Offset(76, 84),
    lampColor: const Color(0xFF3F8CFF),
    live: (c, n, on) => paintLamp(c, const Offset(215, 330), 6, Look.hot, n.params[drive].on && on),
    art: (c, s) {
      paintBox(c, Offset.zero & s, const Color(0xFF17282B), radius: 8);
      final line = _pen(ink, 2.5),
          f = (Offset.zero & s).deflate(16),
          plate = Rect.fromCenter(center: Offset(s.width / 2, s.height - 34), width: 270, height: 42);
      c.drawPath(
        Path()
          ..moveTo(plate.left, f.bottom)
          ..lineTo(f.left, f.bottom)
          ..lineTo(f.left, f.top)
          ..lineTo(f.right, f.top)
          ..lineTo(f.right, f.bottom)
          ..lineTo(plate.right, f.bottom),
        line,
      );
      c.drawRect(plate, line);
      printText(c, 'BASS PREAMP', plate.center, size: 25, color: ink, weight: FontWeight.w800, spacing: 3.5, width: plate.width - 24);
      printText(c, 'OUT', const Offset(38, 36), size: 12, color: ink, align: 0, spacing: 1);
      printText(c, 'IN', const Offset(392, 36), size: 12, color: ink, align: 1, spacing: 1);
      for (final k in knobs) {
        printArc(c, m.params[k.index].name.toUpperCase(), k.at, k.r + 14, size: 13, color: ink);
      }
      printArc(c, 'ENGAGE', const Offset(76, 84), 21, size: 11, color: ink);
      printArc(c, 'ENGAGE', const Offset(76, 406), 43, size: 14, color: ink, below: true);
      printArc(c, 'DRIVE', const Offset(354, 406), 43, size: 14, color: ink, below: true);
      printText(c, 'Bass Pre', const Offset(215, 404), size: 58, color: ink, font: 'Snell Roundhand', weight: FontWeight.w900, turn: -0.13, width: 190);
      c.drawPath(
        Path()
          ..moveTo(138, 446)
          ..quadraticBezierTo(215, 426, 292, 420),
        _pen(ink, 4),
      );
    },
  );
}

/// After the Electro-Harmonix Bass Micro Synth: white box, black panel, a row of
/// sliders, green stripes.
Face _bassSynth(ModuleSpec m, int Function(String) at) {
  const size = Size(640, 500), green = Color(0xFF5BD586), ink = Colors.white;
  const names = ['Trigger', 'Sub octave', 'Bass', 'Octave', 'Square', 'Attack', 'Resonance', 'Start freq', 'Stop freq', 'Rate'];
  double x(int i) => 68 + i * 56.5;
  final sliders = [for (final (i, n) in names.indexed) Spot(at(n), Offset(x(i), 164), kind: Kind.slider, long: 156)];
  final small = [
    Spot(at('Input'), const Offset(448, 338), r: 20),
    Spot(at('Level'), const Offset(518, 338), r: 20),
    Spot(at('Poly'), const Offset(582, 338), r: 17, kind: Kind.toggle),
  ];
  return Face(
    size: size,
    radius: 26,
    spots: [...sliders, ...small],
    power: const Offset(320, 434),
    lamp: const Offset(320, 316),
    ink: const Color(0xFFBFF3D1),
    art: (c, s) {
      paintBox(c, Offset.zero & s, const Color(0xFFE9E7E2), radius: 26, depth: 11);
      final panel = RRect.fromRectAndRadius((Offset.zero & s).deflate(17), const Radius.circular(16));
      c.drawRRect(panel, Paint()..color = const Color(0xFF0E0E0E));
      c.save();
      c.clipRRect(panel);
      final line = _pen(ink, 2.5);
      const l = 32.0, r = 608.0, y0 = 34.0, y1 = 280.0;
      for (var i = 0; i <= 10; i++) {
        final y = 164 + 67 - i * 13.4;
        c.drawLine(Offset(l + 6, y), Offset(r - 6, y), _pen(ink, i % 5 == 0 ? 1.8 : 1));
        if (i % 5 == 0) printText(c, '$i', Offset(r - 5, y - 7), size: 10, color: ink, align: 1);
      }
      // dividers between trigger, voices, attack, filter
      for (final e in [
        (l, (x(0) + x(1)) / 2 - 5, ''),
        ((x(0) + x(1)) / 2 - 5, (x(4) + x(5)) / 2 - 5, 'VOICE MIX'),
        ((x(4) + x(5)) / 2 - 5, (x(5) + x(6)) / 2 - 5, ''),
        ((x(5) + x(6)) / 2 - 5, r, 'FILTER SWEEP'),
      ]) {
        c.drawRRect(RRect.fromRectAndRadius(Rect.fromLTRB(e.$1 + 1.5, y0, e.$2 - 1.5, y1), const Radius.circular(5)), line);
        if (e.$3.isNotEmpty) printText(c, e.$3, Offset((e.$1 + e.$2) / 2, y0 + 18), size: 16, color: ink, weight: FontWeight.w800, spacing: 0.5);
      }
      for (final (i, n) in names.indexed) {
        final o = Offset(x(i) - 22, 164);
        c.drawRect(Rect.fromCenter(center: o, width: 15, height: n.length * 8.6 + 8), Paint()..color = const Color(0xFF0E0E0E));
        printText(c, n.toUpperCase(), o, size: 12.5, color: ink, weight: FontWeight.w800, spacing: 0.4, turn: -math.pi / 2, width: 128);
      }
      void stripes(Rect b) {
        for (var i = 0; i < 10; i++) {
          final w = b.width / 10;
          for (var j = 0; j < 5; j++) {
            c.drawRect(Rect.fromLTWH(b.left + i * w, b.top + j * b.height / 5, w - 2.5, b.height / 5 - 2.5), Paint()..color = green);
          }
        }
      }

      stripes(const Rect.fromLTRB(36, 296, 300, 346));
      stripes(const Rect.fromLTRB(36, 412, 604, 460));
      printText(c, 'bass', const Offset(42, 322), size: 50, color: const Color(0xFF0E0E0E), font: 'Futura', align: 0, outline: 9);
      printText(c, 'bass', const Offset(42, 322), size: 50, color: ink, font: 'Futura', align: 0);
      printText(
        c,
        'SYNTH',
        const Offset(36, 382),
        size: 58,
        color: const Color(0xFF0E0E0E),
        font: 'Futura',
        weight: FontWeight.w900,
        align: 0,
        spacing: 4,
        width: 264,
        outline: 9,
      );
      printText(c, 'SYNTH', const Offset(35, 378), size: 80, color: ink, font: 'Futura', weight: FontWeight.w900, align: 0, spacing: 4, width: 264);
      c.restore();
      for (final k in small) {
        printText(c, m.params[k.index].name.toUpperCase(), Offset(k.at.dx, 303), size: 12.5, color: ink, weight: FontWeight.w800);
        if (k.kind == Kind.knob) paintTicks(c, k.at, k.r, ink);
      }
    },
  );
}

Spot _inRow(ParamSpec p, int i, Offset o, double r, Cap cap) => Spot(i, o, r: _two(p) ? 20 : r, cap: cap, kind: _two(p) ? Kind.toggle : Kind.knob);

/// An amplifier head: cloth, a gold panel, pointer knobs.
Face _amp(ModuleSpec m) {
  final n = m.params.length, w = 150 + n * 100.0;
  const h = 390.0, ink = _black;
  final spots = [for (final (i, p) in m.params.indexed) _inRow(p, i, Offset(84 + i * 100, 300), 29, Cap.chicken)];
  return Face(
    size: Size(w, h),
    radius: 22,
    ink: ink,
    spots: spots,
    power: Offset(w - 78, 318),
    stomp: false,
    lamp: Offset(w - 78, 266),
    art: (c, s) {
      paintBox(c, Offset.zero & s, const Color(0xFF24211F), radius: 22, finish: Finish.tolex, depth: 12);
      paintGrille(c, Rect.fromLTRB(26, 26, w - 26, 206), const Color(0xFF57483A));
      final p = Rect.fromLTRB(26, 222, w - 26, h - 24);
      c.drawRRect(
        RRect.fromRectAndRadius(p, const Radius.circular(5)),
        Paint()
          ..shader = const LinearGradient(
            begin: Alignment.topCenter,
            end: Alignment.bottomCenter,
            colors: [Color(0xFFEBD48E), Color(0xFFC49F4C), Color(0xFFE0C478)],
          ).createShader(p),
      );
      c.drawRRect(RRect.fromRectAndRadius(p, const Radius.circular(5)), _pen(const Color(0xFF6B5320), 1.5));
      printText(c, _name(m), Offset(w / 2 + 2, 120), size: 112, color: const Color(0xAA000000), font: 'Snell Roundhand', weight: FontWeight.w900, turn: -0.05);
      printText(c, _name(m), Offset(w / 2, 116), size: 112, color: const Color(0xFFF7F0DD), font: 'Snell Roundhand', weight: FontWeight.w900, turn: -0.05);
      for (final k in spots) {
        paintTicks(c, k.at, k.r, ink);
        _caption(c, k, m.params[k.index].name, ink);
      }
    },
  );
}

/// A speaker box with as many speakers as chosen.
Face _cabinet(ModuleSpec m) {
  final w = math.max(460.0, m.params.length * 98.0 + 120);
  const h = 480.0, ink = _black;
  final cloth = Rect.fromLTRB(26, 160, w - 26, h - 26);
  final spots = [for (final (i, p) in m.params.indexed) _inRow(p, i, Offset(82 + i * 98, 82), 27, Cap.chicken)];
  final kind = m.params.indexWhere((p) => p.type == ParamType.choice);
  return Face(
    size: Size(w, h),
    radius: 22,
    ink: ink,
    spots: spots,
    power: Offset(w - 78, 102),
    stomp: false,
    lamp: Offset(w - 78, 56),
    live: (c, n, on) {
      final ir = m.id == 'om.ir' ? n.params.first.text : null, rows = RegExp(r'^(\d)x\d').firstMatch(ir ?? '')?[1];
      final k = ir != null ? const {'1': 0, '2': 1, '8': 8}[rows] ?? 2 : n.params[kind].value.round(), o = cloth.center;
      c.save();
      c.clipRect(cloth.deflate(3));
      switch (k) {
        case 0:
          paintSpeaker(c, o, 128);
        case 8:
          for (var i = 0; i < 8; i++) {
            paintSpeaker(c, o + Offset((i % 4 - 1.5) * 134, i < 4 ? -70 : 70), 62);
          }
        case 1:
          paintSpeaker(c, o - const Offset(101, 0), 94);
          paintSpeaker(c, o + const Offset(101, 0), 94);
        default:
          for (final d in const [Offset(-88, -70), Offset(88, -70), Offset(-88, 70), Offset(88, 70)]) {
            paintSpeaker(c, o + d, 67);
          }
      }
      c.restore();
      final t = Rect.fromCenter(center: Offset(o.dx, cloth.bottom - 26), width: 170, height: 34);
      c.drawRRect(RRect.fromRectAndRadius(t, const Radius.circular(5)), Paint()..color = const Color(0xFF15130F));
      c.drawRRect(RRect.fromRectAndRadius(t, const Radius.circular(5)), _pen(const Color(0xFFCDB982), 2));
      printText(c, ir == null || double.tryParse(ir) != null ? _name(m) : ir, t.center, size: 23, color: const Color(0xFFF4E8C8), font: 'Rockwell', width: 150);
    },
    art: (c, s) {
      paintBox(c, Offset.zero & s, const Color(0xFF24211F), radius: 22, finish: Finish.tolex, depth: 12);
      final p = Rect.fromLTRB(26, 26, w - 26, 146);
      c.drawRRect(RRect.fromRectAndRadius(p, const Radius.circular(5)), Paint()..color = const Color(0xFFD8B866));
      paintGrille(c, cloth, const Color(0xFF6A5B48));
      for (final k in spots) {
        paintTicks(c, k.at, k.r, ink);
        _caption(c, k, m.params[k.index].name, ink);
      }
    },
  );
}

/// A studio compressor: brushed metal and a needle.
Face _compressor(ModuleSpec m) {
  final w = math.max(560.0, m.params.length * 108.0 + 40), cw = (w - 40) / m.params.length;
  const h = 350.0, ink = Color(0xFF1B2A24);
  final spots = [for (final (i, p) in m.params.indexed) _inRow(p, i, Offset(20 + cw * (i + 0.5), 262), 32, Cap.silver)];
  return Face(
    size: Size(w, h),
    radius: 8,
    ink: ink,
    spots: spots,
    power: Offset(w - 88, 100),
    stomp: false,
    lampColor: const Color(0xFF39D46E),
    needle: Rect.fromCenter(center: Offset(w / 2, 100), width: 214, height: 134),
    art: (c, s) {
      paintBox(c, Offset.zero & s, const Color(0xFFB4C2B6), radius: 8, finish: Finish.brushed);
      c.drawLine(const Offset(24, 190), Offset(w - 24, 190), _pen(ink.withAlpha(150), 1.5));
      printText(c, _name(m), const Offset(36, 86), size: 27, color: ink, font: 'Futura', align: 0, width: 128);
      printText(c, 'LEVELING', const Offset(36, 112), size: 13, color: ink, align: 0, spacing: 2);
      printText(c, 'IN', Offset(w - 88, 66), size: 13, color: ink, spacing: 1.5);
      for (final o in [const Offset(14, 14), Offset(w - 14, 14), Offset(14, h - 14), Offset(w - 14, h - 14)]) {
        paintScrew(c, o);
      }
      for (final k in spots) {
        paintTicks(c, k.at, k.r, ink);
        _caption(c, k, m.params[k.index].name, ink);
      }
    },
  );
}

/// A rack unit with a column per band; settings called "1 Freq", "1 Gain" ...
/// belong to band 1, the others go last.
Face _rack(ModuleSpec m, Color color, {bool screen = false}) {
  final cols = <String, List<int>>{}, short = <int, String>{};
  for (final (i, p) in m.params.indexed) {
    final b = RegExp(r'^(\d+) (.+)$').firstMatch(p.name);
    (cols[b == null ? '~' : b[1]!] ??= []).add(i);
    short[i] = b == null ? p.name : b[2]!;
  }
  // switches at the foot of their column
  for (final l in cols.values) {
    final two = l.where((i) => _two(m.params[i])).toList();
    l
      ..removeWhere(two.contains)
      ..addAll(two);
  }
  final keys = cols.keys.toList()..sort();
  const ink = Color(0xFFEDEBE4), r = 21.0, ch = 95.0, cw = 142.0;
  final rows = cols.values.map((l) => l.length).reduce(math.max), w = keys.length * cw + 32, top = screen ? 210.0 : 62.0, h = top + 30 + rows * ch + 24;
  const tint = [Color(0xFFE8574F), Color(0xFFF0A93A), Color(0xFF5BC27A), Color(0xFF4FA3E8), Color(0xFFB07CF0)];
  final spots = [
    for (final (k, key) in keys.indexed)
      for (final (j, i) in cols[key]!.indexed)
        Spot(
          i,
          Offset(16 + cw * (k + 0.5), top + 30 + ch * j + 49),
          r: _two(m.params[i]) ? 17 : r,
          kind: _two(m.params[i]) ? Kind.toggle : Kind.knob,
          cap: Cap.silver,
        ),
  ];
  return Face(
    size: Size(w, h),
    radius: 8,
    ink: ink,
    spots: spots,
    power: Offset(w - 52, 36),
    stomp: false,
    lampColor: const Color(0xFF39D46E),
    screen: screen ? Rect.fromLTRB(22, 66, w - 22, 198) : null,
    art: (c, s) {
      paintBox(c, Offset.zero & s, color, radius: 8, finish: Finish.brushed);
      printText(c, _name(m), const Offset(34, 36), size: 34, color: ink, font: 'Futura', align: 0);
      if (screen) {
        c.drawRRect(
          RRect.fromRectAndRadius(Rect.fromLTRB(22, 66, w - 22, 198), const Radius.circular(12)).inflate(5),
          Paint()..color = const Color(0xFF0A0A0A),
        );
      }
      for (final (k, key) in keys.indexed) {
        final r = Rect.fromLTRB(16 + k * cw + 4, top, 16 + (k + 1) * cw - 4, h - 16), rr = RRect.fromRectAndRadius(r, const Radius.circular(8));
        c.drawRRect(rr, Paint()..color = const Color(0x44000000));
        final band = key != '~';
        c.drawRRect(
          RRect.fromRectAndCorners(Rect.fromLTRB(r.left, r.top, r.right, r.top + 24), topLeft: const Radius.circular(8), topRight: const Radius.circular(8)),
          Paint()..color = band ? tint[k % tint.length] : const Color(0xFFCFCBC2),
        );
        printText(c, band ? 'BAND $key' : 'MASTER', Offset(r.center.dx, r.top + 12.5), size: 14, color: _black, weight: FontWeight.w800, spacing: 1);
      }
      for (final p in spots) {
        if (p.kind == Kind.knob) paintTicks(c, p.at, p.r, ink);
        printText(c, short[p.index]!.toUpperCase(), Offset(p.at.dx, p.at.dy - 41), size: 12, color: ink, spacing: 0.4, width: cw - 20);
      }
    },
  );
}
