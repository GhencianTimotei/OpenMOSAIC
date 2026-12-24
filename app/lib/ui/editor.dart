import 'dart:math' as math;

import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import 'controls.dart';
import 'eq_graph.dart';
import 'face.dart';
import 'files.dart';
import 'look.dart';

/// The selected module, large, with all controls working; beside it what is not
/// on the real thing: footswitch, copy, levels.
class Editor extends StatelessWidget {
  const Editor(this.pedal, this.node, {super.key, required this.onRemove, required this.onDuplicate, required this.onReplace});
  final Pedal pedal;
  final Node node;
  final VoidCallback onRemove, onDuplicate, onReplace;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: node,
    builder: (context, _) => LayoutBuilder(
      builder: (context, box) {
        final wide = box.maxWidth > 720, face = Face.of(node.spec);
        final side = Padding(
          padding: const EdgeInsets.fromLTRB(20, 18, 20, 18),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              ..._head(),
              const SizedBox(height: 22),
              _Levels(pedal, node, needle: face.needle == null),
              if (FileKind.of(node.spec.id) case final k?) FileList(pedal, node, k),
            ],
          ),
        );
        return CustomPaint(
          painter: Drawing(_bench, key: 0),
          child: wide
              ? Row(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: [
                    Expanded(child: _unit(face, box.maxHeight)),
                    Container(
                      width: 236,
                      color: Look.board,
                      child: SingleChildScrollView(child: side),
                    ),
                  ],
                )
              : SingleChildScrollView(
                  child: Column(
                    children: [
                      _unit(face, null),
                      Container(width: double.infinity, color: Look.board, child: side),
                    ],
                  ),
                ),
        );
      },
    ),
  );

  /// As large as fits; scrolls before it gets too small to use.
  Widget _unit(Face face, double? height) => LayoutBuilder(
    builder: (context, box) {
      const pad = 26.0;
      final w = (box.maxWidth - pad * 2) / face.size.width, h = height == null ? 9.0 : (height - pad * 2) / face.size.height;
      final k = math.min(w, math.max(0.72, h)).clamp(0.2, 1.5);
      final unit = Padding(
        padding: const EdgeInsets.fromLTRB(pad, pad - 4, pad, pad + 4),
        child: SizedBox(
          width: face.size.width * k,
          height: face.size.height * k,
          child: FittedBox(
            child: SizedBox.fromSize(size: face.size, child: _front(face)),
          ),
        ),
      );
      return height == null
          ? unit
          : SingleChildScrollView(
              child: ConstrainedBox(
                constraints: BoxConstraints(minHeight: height),
                child: Center(child: unit),
              ),
            );
    },
  );

  Widget _front(Face f) => Stack(
    clipBehavior: Clip.none,
    children: [
      Positioned.fill(
        child: RepaintBoundary(
          child: CustomPaint(painter: Drawing(f.art, key: node.spec.id)),
        ),
      ),
      Positioned.fill(
        child: RepaintBoundary(
          child: CustomPaint(
            painter: Drawing(
              (c, s) => f.paintState(c, node, on: node.on && !node.overload, controls: false),
              repaint: Listenable.merge(node.params),
              key: (node.id, node.on, node.overload),
            ),
          ),
        ),
      ),
      if (f.needle != null)
        Positioned.fill(
          child: IgnorePointer(
            child: RepaintBoundary(
              child: CustomPaint(
                painter: Drawing((c, s) => paintNeedle(c, f.needle!, node.level.reduction), repaint: pedal.meters, key: node.id),
              ),
            ),
          ),
        ),
      if (f.screen != null && EqGraph.fits(node)) Positioned.fromRect(rect: f.screen!, child: EqGraph(pedal, node)),
      for (final s in f.spots)
        Positioned.fill(
          child: SpotControl(pedal, node, s, key: ValueKey((node.id, s.index)), ink: f.ink),
        ),
      Positioned.fromRect(
        rect: Rect.fromCircle(center: f.power, radius: 32),
        child: Tooltip(
          message: node.on ? 'Switch off' : 'Switch on',
          child: InkWell(customBorder: const CircleBorder(), onTap: () => pedal.enable(node, !node.on || node.overload)),
        ),
      ),
    ],
  );

  List<Widget> _head() => [
    Text(
      node.spec.name,
      style: const TextStyle(fontSize: 24, height: 1.1, fontWeight: FontWeight.w800, letterSpacing: -0.4, color: Look.ink),
    ),
    if (node.overload)
      const Padding(
        padding: EdgeInsets.only(top: 6),
        child: Text(
          'Too much for the processor, switched off',
          style: TextStyle(fontSize: 13, color: Look.warm, fontWeight: FontWeight.w600),
        ),
      ),
    const SizedBox(height: 14),
    Wrap(
      spacing: 8,
      runSpacing: 6,
      children: [
        Btn(onPanel: true, icon: Icons.copy_rounded, tip: 'Duplicate', onTap: onDuplicate),
        Btn(onPanel: true, icon: Icons.swap_horiz_rounded, tip: 'Replace with another module', onTap: onReplace),
        Btn(onPanel: true, icon: Icons.restart_alt_rounded, tip: 'Reset all settings', onTap: () => pedal.reset(node)),
        Btn(onPanel: true, icon: Icons.delete_outline_rounded, tip: 'Remove from the chain', onTap: onRemove),
      ],
    ),
    const SizedBox(height: 14),
    const Text('Footswitch on the MOSAIC', style: TextStyle(fontSize: 13, color: Look.soft)),
    const SizedBox(height: 6),
    Choices(labels: const ['None', 'A', 'B', 'C'], value: node.foot, onChanged: (i) => pedal.foot(node, i)),
  ];

  static void _bench(Canvas c, Size s) {
    final r = Offset.zero & s;
    c.drawRect(
      r,
      Paint()
        ..shader = const RadialGradient(
          center: Alignment(-0.25, -0.5),
          radius: 1.1,
          colors: [Color(0xFF6A5A4A), Color(0xFF3A3029), Color(0xFF201B17)],
          stops: [0, 0.6, 1],
        ).createShader(r),
    );
  }
}

class _Levels extends StatelessWidget {
  const _Levels(this.pedal, this.node, {required this.needle});
  final Pedal pedal;
  final Node node;

  /// Unless there is one on the face.
  final bool needle;
  @override
  Widget build(BuildContext context) => RepaintBoundary(
    child: SizedBox(
      height: needle && node.level.hasReduction ? 300 : 146,
      width: 236,
      child: CustomPaint(
        painter: Drawing((c, s) => _draw(c, s, node.level), repaint: pedal.meters, key: (node.id, needle)),
      ),
    ),
  );

  void _draw(Canvas c, Size s, NodeLevel l) {
    var y = 0.0;
    for (final (name, v) in [('In', l.input.shown), ('Out', l.output.shown)]) {
      paintText(c, name, Offset(0, y), size: 14, w: FontWeight.w700);
      paintText(
        c,
        v < -60 ? 'silent' : '${v > 0.05 ? '+' : ''}${v.toStringAsFixed(1)} dB',
        Offset(s.width, y),
        size: 14,
        align: 1,
        color: v >= 0 ? Look.hot : Look.ink,
      );
      paintLevel(c, Rect.fromLTWH(0, y + 22, s.width, 12), v, vertical: false);
      y += 46;
    }
    for (final db in const [-48, -24, -12, -6, 0]) {
      final x = s.width * meterPosition(db.toDouble());
      paintText(c, '${db.abs()}', Offset(x, y - 8), size: 11, color: Look.soft, w: FontWeight.w500, align: 0.5);
    }
    y += 16;
    if (l.clip) {
      c.drawRRect(RRect.fromRectAndRadius(Rect.fromLTWH(0, y, s.width, 26), const Radius.circular(6)), Paint()..color = Look.hot);
      paintText(c, 'Above full scale', Offset(s.width / 2, y + 5), align: 0.5, color: Colors.white, w: FontWeight.w700);
    }
    y += 40;
    if (needle && l.hasReduction && s.height > 200) paintNeedle(c, Rect.fromLTWH(4, y, s.width - 8, 134), l.reduction);
  }
}
