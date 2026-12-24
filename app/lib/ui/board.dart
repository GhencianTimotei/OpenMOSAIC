import 'package:flutter/gestures.dart';
import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import '../protocol.dart';
import 'controls.dart';
import 'face.dart';
import 'hardware.dart';
import 'look.dart';

const _gap = 40.0;

/// Room a module takes, with the cable before it.
double _room(Node n) => Face.of(n.spec).boardSize.width + _gap;

/// The signal chain: guitar in, the modules as pedals on a cable, out.
class Board extends StatefulWidget {
  const Board(this.pedal, {super.key, required this.selected, required this.onSelect, required this.onAdd});
  final Pedal pedal;
  final int? selected;
  final ValueChanged<int?> onSelect;
  final VoidCallback onAdd;
  @override
  State<Board> createState() => _BoardState();
}

class _BoardState extends State<Board> {
  final _scroll = ScrollController();

  /// Also after a reconnection, which builds the board afresh.
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _show());
  }

  @override
  void didUpdateWidget(Board old) {
    super.didUpdateWidget(old);
    if (old.selected != widget.selected) WidgetsBinding.instance.addPostFrameCallback((_) => _show());
  }

  /// Brings the selected module into view; for the last one also the + behind it.
  void _show() {
    final i = widget.pedal.nodes.indexWhere((n) => n.id == widget.selected);
    if (i < 0 || !_scroll.hasClients) return;
    final pos = _scroll.position, left = widget.pedal.nodes.take(i).fold(0.0, (a, n) => a + _room(n));
    final right = left + _room(widget.pedal.nodes[i]) + 50 + (i == widget.pedal.nodes.length - 1 ? 60 : 0);
    final to = left - 50 < pos.pixels
        ? left - 50
        : right - pos.viewportDimension > pos.pixels
        ? right - pos.viewportDimension
        : pos.pixels;
    if (to != pos.pixels) _scroll.animateTo(to.clamp(0.0, double.infinity), duration: const Duration(milliseconds: 220), curve: Curves.easeOut);
  }

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final p = widget.pedal, nodes = p.nodes;
    return CustomPaint(
      painter: Drawing(_rails, key: 0),
      child: SizedBox(
        height: 250,
        child: Row(
          children: [
            _End(p, input: true),
            Expanded(
              child: Listener(
                onPointerSignal: (e) {
                  // a plain mouse wheel only turns up and down
                  if (e is! PointerScrollEvent || e.scrollDelta.dx != 0) return;
                  GestureBinding.instance.pointerSignalResolver.register(e, (_) {
                    final pos = _scroll.position;
                    _scroll.jumpTo((pos.pixels + e.scrollDelta.dy).clamp(0.0, pos.maxScrollExtent));
                  });
                },
                child: Scrollbar(
                  controller: _scroll,
                  child: ReorderableListView.builder(
                    scrollController: _scroll,
                    scrollDirection: Axis.horizontal,
                    buildDefaultDragHandles: false,
                    padding: const EdgeInsets.symmetric(vertical: 32),
                    proxyDecorator: (child, _, a) => Transform.scale(
                      scale: 1.04,
                      child: Material(color: Colors.transparent, child: child),
                    ),
                    itemCount: nodes.length,
                    onReorderItem: (from, to) => p.move(nodes[from], to),
                    footer: SizedBox(
                      width: _gap + 76,
                      child: CustomPaint(
                        painter: Drawing(_cable, key: 1),
                        child: Align(
                          alignment: Alignment.centerRight,
                          child: Tooltip(
                            message: 'Add a module',
                            child: InkWell(
                              onTap: nodes.length < p.maxNodes ? widget.onAdd : null,
                              borderRadius: BorderRadius.circular(12),
                              child: Container(
                                width: 64,
                                height: 64,
                                decoration: BoxDecoration(color: Look.raised, borderRadius: BorderRadius.circular(12)),
                                child: const Icon(Icons.add, color: Look.ink, size: 28, semanticLabel: 'Add a module'),
                              ),
                            ),
                          ),
                        ),
                      ),
                    ),
                    itemBuilder: (context, i) {
                      final n = nodes[i];
                      return ReorderableDragStartListener(
                        key: ValueKey(n.id),
                        index: i,
                        child: SizedBox(
                          width: _room(n),
                          child: CustomPaint(
                            painter: Drawing(_cable, key: 1),
                            child: Padding(
                              padding: const EdgeInsets.only(left: _gap - 13, right: 13),
                              child: _Tile(p, n, selected: n.id == widget.selected, onTap: () => widget.onSelect(n.id)),
                            ),
                          ),
                        ),
                      );
                    },
                  ),
                ),
              ),
            ),
            _End(p, input: false),
          ],
        ),
      ),
    );
  }
}

void _rails(Canvas c, Size s) {
  c.drawRect(Offset.zero & s, Paint()..color = const Color(0xFF131211));
  for (var i = 0; i < 4; i++) {
    final h = s.height / 4, y = i * h, r = Rect.fromLTWH(0, y + 3, s.width, h - 6);
    c.drawRect(
      r,
      Paint()
        ..shader = const LinearGradient(
          begin: Alignment.topCenter,
          end: Alignment.bottomCenter,
          colors: [Color(0xFF383530), Color(0xFF2A2724)],
        ).createShader(r),
    );
    c.drawLine(r.topLeft, r.topRight, Paint()..color = const Color(0xFF4A4640));
  }
}

void _cable(Canvas c, Size s) {
  final y = s.height * 0.44;
  c.drawLine(
    Offset(-6, y + 4),
    Offset(s.width + 2, y + 4),
    Paint()
      ..color = const Color(0x66000000)
      ..strokeWidth = 7,
  );
  c.drawLine(
    Offset(-6, y),
    Offset(s.width + 2, y),
    Paint()
      ..color = const Color(0xFF0D0C0B)
      ..strokeWidth = 7,
  );
  c.drawLine(
    Offset(-6, y - 2),
    Offset(s.width + 2, y - 2),
    Paint()
      ..color = const Color(0xFF55504A)
      ..strokeWidth = 1.2,
  );
  // the plug that goes into the next pedal
  final plug = Rect.fromLTWH(_gap - 32, y - 7, 18, 14);
  c.drawRRect(
    RRect.fromRectAndRadius(plug, const Radius.circular(3)),
    Paint()
      ..shader = const LinearGradient(
        begin: Alignment.topCenter,
        end: Alignment.bottomCenter,
        colors: [Color(0xFFE6E1D8), Color(0xFF77726A)],
      ).createShader(plug),
  );
}

class _Tile extends StatelessWidget {
  const _Tile(this.pedal, this.node, {required this.selected, required this.onTap});
  final Pedal pedal;
  final Node node;
  final bool selected;
  final VoidCallback onTap;
  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: node,
    builder: (context, _) {
      final n = node, on = n.on && !n.overload && !pedal.bypassed, f = Face.of(n.spec), k = f.boardScale, z = f.boardSize;
      Widget layer(void Function(Canvas c, Size s) draw, {Listenable? repaint, Object? key}) => Positioned.fill(
        child: IgnorePointer(
          child: RepaintBoundary(
            child: CustomPaint(
              painter: Drawing(
                (c, s) {
                  c.scale(k);
                  draw(c, f.size);
                },
                repaint: repaint,
                key: key,
              ),
            ),
          ),
        ),
      );
      return Semantics(
        button: true,
        selected: selected,
        label: '${n.spec.name}, ${n.on ? 'on' : 'off'}',
        child: GestureDetector(
          onTap: onTap,
          behavior: HitTestBehavior.opaque,
          child: MouseRegion(
            cursor: SystemMouseCursors.click,
            child: Center(
              child: SizedBox.fromSize(
                size: z,
                child: Stack(
                  clipBehavior: Clip.none,
                  children: [
                    layer(f.art, key: n.spec.id),
                    layer(
                      (c, s) {
                        f.paintState(c, n, on: on);
                        final rr = RRect.fromRectAndRadius(Offset.zero & s, Radius.circular(f.radius));
                        if (!on) c.drawRRect(rr, Paint()..color = const Color(0x73100E0C));
                        if (selected) {
                          c.drawRRect(
                            rr.inflate(5 / k),
                            Paint()
                              ..style = PaintingStyle.stroke
                              ..strokeWidth = 2.5 / k
                              ..color = Look.ink,
                          );
                        }
                        if (n.foot != 0) _sticker(c, Offset(s.width - 30, s.height - 30), 'ABC'[n.foot - 1], 11 / k);
                      },
                      repaint: Listenable.merge(n.params),
                      key: (n.id, n.on, n.overload, on, selected, n.foot),
                    ),
                    if (f.needle != null) layer((c, s) => paintNeedle(c, f.needle!, n.level.reduction), repaint: pedal.meters, key: n.id),
                    Positioned.fill(
                      child: IgnorePointer(
                        child: RepaintBoundary(
                          child: CustomPaint(
                            painter: Drawing((c, s) => _meters(c, s, n), repaint: pedal.meters, key: n.id),
                          ),
                        ),
                      ),
                    ),
                    Positioned.fromRect(
                      rect: Rect.fromCircle(center: f.power * k, radius: 19),
                      child: Tooltip(
                        message: n.overload
                            ? 'Switched off by the pedal: too much for its processor'
                            : n.on
                            ? 'Switch off'
                            : 'Switch on',
                        child: GestureDetector(behavior: HitTestBehavior.opaque, onTap: () => pedal.enable(n, !n.on || n.overload)),
                      ),
                    ),
                  ],
                ),
              ),
            ),
          ),
        ),
      );
    },
  );

  /// Which switch of the MOSAIC it is on.
  static void _sticker(Canvas c, Offset o, String t, double r) {
    c.drawCircle(o + Offset(0, r * 0.12), r, Paint()..color = const Color(0x66000000));
    c.drawCircle(o, r, Paint()..color = Look.warm);
    printText(c, t, o, size: r * 1.35, color: Look.ground, weight: FontWeight.w900);
  }

  /// Level going in on the left, coming out on the right.
  static void _meters(Canvas c, Size s, Node n) {
    final l = n.level;
    paintLevel(c, Rect.fromLTWH(-11, 6, 5, s.height - 12), l.input.shown);
    paintLevel(c, Rect.fromLTWH(s.width + 6, 6, 5, s.height - 12), l.output.shown);
    if (l.hasReduction) {
      // turned down: grows from the right, 0 to 20 dB
      final r = Rect.fromLTWH(10, -13, s.width - 20, 5), w = r.width * (l.reduction / 20).clamp(0.0, 1.0);
      c.drawRRect(RRect.fromRectAndRadius(r, const Radius.circular(2.5)), Paint()..color = const Color(0xB0100F0D));
      if (w > 1) {
        c.drawRRect(RRect.fromRectAndRadius(Rect.fromLTRB(r.right - w, r.top, r.right, r.bottom), const Radius.circular(2.5)), Paint()..color = Look.ink);
      }
    }
    if (l.clip) {
      final t = TextPainter(
        text: const TextSpan(
          text: 'CLIP',
          style: TextStyle(fontSize: 11, fontWeight: FontWeight.w800, color: Colors.white),
        ),
        textDirection: TextDirection.ltr,
      )..layout();
      final r = Rect.fromCenter(center: Offset(s.width / 2, 2), width: t.width + 14, height: 17);
      c.drawRRect(RRect.fromRectAndRadius(r, const Radius.circular(8.5)), Paint()..color = Look.hot);
      t.paint(c, Offset(r.center.dx - t.width / 2, r.center.dy - t.height / 2));
    }
  }
}

/// The two ends of the chain: jack and level, and at the output the volume.
class _End extends StatelessWidget {
  const _End(this.pedal, {required this.input});
  final Pedal pedal;
  final bool input;
  @override
  Widget build(BuildContext context) {
    final l = input ? pedal.meters.input : pedal.meters.output;
    return Container(
      width: input ? 74 : 128,
      padding: const EdgeInsets.fromLTRB(14, 16, 14, 16),
      decoration: const BoxDecoration(
        color: Look.board,
        boxShadow: [BoxShadow(color: Color(0x88000000), blurRadius: 10)],
      ),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: [
          Column(
            children: [
              Text(
                input ? 'In' : 'Out',
                style: const TextStyle(fontSize: 14, fontWeight: FontWeight.w700, color: Look.ink),
              ),
              const SizedBox(height: 8),
              Expanded(
                child: RepaintBoundary(
                  child: CustomPaint(
                    size: const Size(44, double.infinity),
                    painter: Drawing(
                      (c, s) {
                        paintLevel(c, Rect.fromLTWH(0, 0, 12, s.height), l.shown);
                        for (final db in const [0, -6, -12, -24, -48]) {
                          final y = s.height * (1 - meterPosition(db.toDouble()));
                          c.drawLine(Offset(14, y), Offset(18, y), Paint()..color = Look.faint);
                          final t = TextPainter(
                            text: TextSpan(
                              text: '${db.abs()}',
                              style: const TextStyle(fontSize: 11, color: Look.soft),
                            ),
                            textDirection: TextDirection.ltr,
                          )..layout();
                          t.paint(c, Offset(21, y - t.height / 2));
                        }
                      },
                      repaint: pedal.meters,
                      key: input,
                    ),
                  ),
                ),
              ),
            ],
          ),
          if (!input)
            SizedBox(
              width: 54,
              child: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  const Text(
                    'Volume',
                    style: TextStyle(fontSize: 13, fontWeight: FontWeight.w600, color: Look.ink),
                  ),
                  const SizedBox(height: 5),
                  SizedBox(
                    width: 54,
                    height: 54,
                    child: Dial(
                      label: 'Volume',
                      text: '${pedal.sys(Sys.volume)}%',
                      norm: pedal.sys(Sys.volume) / 100,
                      steps: 100,
                      onNorm: (n) => pedal.setSys(Sys.volume, (n * 100).round()),
                      draw: (c, s, {required lit}) {
                        paintTicks(c, s.center(Offset.zero), 18, Look.soft);
                        paintCap(c, s.center(Offset.zero), 18, pedal.sys(Sys.volume) / 100, Cap.silver, lit: lit);
                      },
                    ),
                  ),
                  const SizedBox(height: 4),
                  Text(
                    '${pedal.sys(Sys.volume)}%',
                    style: const TextStyle(fontSize: 13.5, color: Look.ink, fontFeatures: Look.figures),
                  ),
                ],
              ),
            ),
        ],
      ),
    );
  }
}
