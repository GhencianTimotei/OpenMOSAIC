import 'dart:math' as math;

import 'package:flutter/gestures.dart';
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import 'face.dart';
import 'look.dart';

/// A control that turns or slides: drag up and down or use the wheel (Shift =
/// fine), double-click for the default. [draw] shows it.
class Dial extends StatefulWidget {
  const Dial({
    super.key,
    required this.label,
    required this.norm,
    required this.onNorm,
    required this.text,
    required this.draw,
    this.onReset,
    this.steps,
    this.travel = 180,
  });
  final String label, text;
  final double norm;
  final ValueChanged<double> onNorm;
  final VoidCallback? onReset;
  final void Function(Canvas c, Size s, {required bool lit}) draw;

  /// Number of steps from end to end, for whole-number settings.
  final int? steps;

  /// How far to drag from end to end.
  final double travel;
  @override
  State<Dial> createState() => _DialState();
}

class _DialState extends State<Dial> {
  double _at = 0;
  final _focus = FocusNode();

  void _turn(double d) {
    if (HardwareKeyboard.instance.isShiftPressed) d *= 0.15;
    _at = (_at + d).clamp(0.0, 1.0);
    widget.onNorm(_at);
  }

  void _step(int d) {
    _at = widget.norm;
    _turn(d * (widget.steps == null ? 0.02 : 1 / widget.steps!));
  }

  @override
  void dispose() {
    _focus.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final knob = FocusableActionDetector(
      focusNode: _focus,
      mouseCursor: SystemMouseCursors.resizeUpDown,
      onShowFocusHighlight: (_) => setState(() {}),
      shortcuts: const {
        SingleActivator(LogicalKeyboardKey.arrowUp): _Turn(1),
        SingleActivator(LogicalKeyboardKey.arrowDown): _Turn(-1),
        SingleActivator(LogicalKeyboardKey.pageUp): _Turn(5),
        SingleActivator(LogicalKeyboardKey.pageDown): _Turn(-5),
      },
      actions: {_Turn: CallbackAction<_Turn>(onInvoke: (t) => _step(t.n))},
      child: Listener(
        onPointerSignal: (e) {
          if (e is PointerScrollEvent) {
            GestureBinding.instance.pointerSignalResolver.register(e, (_) {
              final d = e.scrollDelta.dy == 0 ? -e.scrollDelta.dx : e.scrollDelta.dy;
              if (widget.steps != null) {
                _step(d < 0 ? 1 : -1);
              } else {
                _at = widget.norm;
                _turn(-d / 900);
              }
            });
          }
        },
        child: GestureDetector(
          dragStartBehavior: DragStartBehavior.down,
          onVerticalDragStart: (_) => _at = widget.norm,
          onVerticalDragUpdate: (d) => _turn(-d.delta.dy / widget.travel),
          onDoubleTap: widget.onReset,
          child: CustomPaint(
            size: Size.infinite,
            painter: Drawing((c, s) => widget.draw(c, s, lit: _focus.hasFocus), key: (widget.norm, _focus.hasFocus)),
          ),
        ),
      ),
    );
    final said = widget.text.isEmpty ? '${(widget.norm * 100).round()}%' : widget.text;
    return Semantics(
      slider: true,
      label: widget.label,
      value: said,
      increasedValue: said,
      decreasedValue: said,
      onIncrease: () => _step(1),
      onDecrease: () => _step(-1),
      child: knob,
    );
  }
}

class _Turn extends Intent {
  const _Turn(this.n);
  final int n;
}

/// The value printed under a control. Click it to type one, or to pick one from
/// the list.
class ValueField extends StatefulWidget {
  const ValueField({super.key, required this.text, required this.color, this.onTyped, this.choices, this.onChoice});
  final String text;
  final Color color;
  final ValueChanged<String>? onTyped;
  final List<String>? choices;
  final ValueChanged<int>? onChoice;
  @override
  State<ValueField> createState() => _ValueFieldState();
}

class _ValueFieldState extends State<ValueField> {
  final _edit = TextEditingController();
  bool _typing = false;

  @override
  void dispose() {
    _edit.dispose();
    super.dispose();
  }

  Future<void> _open() async {
    if (widget.choices == null) {
      _edit.value = TextEditingValue(
        text: widget.text,
        selection: TextSelection(baseOffset: 0, extentOffset: widget.text.length),
      );
      return setState(() => _typing = true);
    }
    final box = context.findRenderObject()! as RenderBox, o = box.localToGlobal(Offset.zero);
    final i = await showMenu<int>(
      context: context,
      color: Look.raised,
      position: RelativeRect.fromLTRB(o.dx, o.dy, o.dx + 1, o.dy + 1),
      items: [
        for (final (i, l) in widget.choices!.indexed)
          PopupMenuItem(
            value: i,
            height: 38,
            child: Text(l, style: const TextStyle(fontSize: 14, color: Look.ink)),
          ),
      ],
    );
    if (i != null) widget.onChoice!(i);
  }

  @override
  Widget build(BuildContext context) {
    if (_typing) {
      return TextField(
        autofocus: true,
        textAlign: TextAlign.center,
        controller: _edit,
        style: const TextStyle(fontSize: 13, color: Look.ink),
        decoration: const InputDecoration(
          isDense: true,
          filled: true,
          fillColor: Color(0xEE15130F),
          contentPadding: EdgeInsets.symmetric(vertical: 4),
          border: OutlineInputBorder(borderSide: BorderSide.none),
        ),
        onSubmitted: (t) {
          widget.onTyped!(t);
          setState(() => _typing = false);
        },
        onTapOutside: (_) => setState(() => _typing = false),
      );
    }
    final can = widget.onTyped != null || widget.choices != null;
    return MouseRegion(
      cursor: !can
          ? MouseCursor.defer
          : widget.choices == null
          ? SystemMouseCursors.text
          : SystemMouseCursors.click,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: can ? _open : null,
        child: Center(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            child: Text(
              widget.text,
              maxLines: 1,
              style: TextStyle(fontSize: 13, height: 1.1, fontWeight: FontWeight.w600, color: widget.color, fontFeatures: Look.figures),
            ),
          ),
        ),
      ),
    );
  }
}

/// One control of a face, alive, with its value. Fills the room of the face.
class SpotControl extends StatelessWidget {
  const SpotControl(this.pedal, this.node, this.spot, {super.key, required this.ink});
  final Pedal pedal;
  final Node node;
  final Spot spot;
  final Color ink;
  @override
  Widget build(BuildContext context) {
    final p = node.params[spot.index], s = p.spec, area = spot.area;
    void set(double v) => pedal.set(node, p, v);
    return ListenableBuilder(
      listenable: p,
      builder: (context, _) {
        void draw(Canvas c, Size z, {required bool lit}) => paintSpot(c, spot, spot.at - area.topLeft, p, lit: lit);
        final flip = spot.kind == Kind.toggle || spot.kind == Kind.stomp;
        return Stack(
          children: [
            Positioned.fromRect(
              rect: area,
              child: flip
                  ? Semantics(
                      button: true,
                      toggled: p.on,
                      label: s.name,
                      child: InkWell(
                        customBorder: const CircleBorder(),
                        onTap: () => set(p.value > s.min ? s.min : s.max),
                        child: CustomPaint(painter: Drawing((c, z) => draw(c, z, lit: false), key: p.value)),
                      ),
                    )
                  : Dial(
                      label: s.name,
                      text: p.text,
                      norm: p.norm,
                      draw: draw,
                      travel: spot.kind == Kind.slider ? spot.long - 22 : 180,
                      steps: s.stepped ? (s.max - s.min).round() : null,
                      onNorm: (n) => set(s.fromNorm(n)),
                      onReset: () => set(s.def),
                    ),
            ),
            if (spot.kind != Kind.stomp)
              Positioned.fromRect(
                rect: Rect.fromCenter(center: spot.valueAt, width: spot.kind == Kind.slider ? 45 : math.max(62, spot.r * 2 + 28), height: 20),
                child: ValueField(
                  text: p.text,
                  color: ink,
                  choices: s.labels.length > 2 ? s.labels : null,
                  onChoice: (i) => set(s.min + i),
                  onTyped: flip || s.labels.isNotEmpty
                      ? null
                      : (t) {
                          final v = s.parse(t);
                          if (v != null) set(v);
                        },
                ),
              ),
          ],
        );
      },
    );
  }
}
