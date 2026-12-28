import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/scheduler.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../firmware.dart';
import '../pedal.dart';
import '../transport.dart';
import '../protocol.dart';
import 'board.dart';
import 'dialogs.dart';
import 'editor.dart';
import 'hardware.dart';
import 'look.dart';
import 'presets.dart';
import 'update.dart';

class Home extends StatefulWidget {
  const Home(this.pedal, {super.key, this.onDemo, this.onLeaveDemo});
  final Pedal pedal;
  final VoidCallback? onDemo;

  /// Set while this is the demo.
  final VoidCallback? onLeaveDemo;
  @override
  State<Home> createState() => _HomeState();
}

class _HomeState extends State<Home> with SingleTickerProviderStateMixin {
  late final Ticker _ticker;
  Duration _last = Duration.zero;
  late final StreamSubscription<String> _problems;
  int? _selected;
  int _place = 0;
  Pedal get p => widget.pedal;

  @override
  void initState() {
    super.initState();
    _ticker = createTicker((t) {
      p.meters.step(((t - _last).inMicroseconds / 1e6).clamp(0.0, 0.1));
      _last = t;
    })..start();
    _problems = p.problems.stream.listen(_say);
    p.addListener(_follow);
  }

  @override
  void dispose() {
    p.removeListener(_follow);
    _problems.cancel();
    _ticker.dispose();
    super.dispose();
  }

  /// Something is always selected, and it stays the same module when it moves.
  void _follow() {
    final i = p.nodes.indexWhere((n) => n.id == _selected);
    if (i >= 0) {
      _place = i;
    } else {
      final n = p.nodes.isEmpty ? null : p.nodes[_place.clamp(0, p.nodes.length - 1)];
      if (n?.id != _selected) setState(() => _selected = n?.id);
    }
  }

  void _select(int? id) => setState(() {
    _selected = id;
    _place = p.nodes.indexWhere((n) => n.id == id);
  });

  void _say(String t, {SnackBarAction? action}) {
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..clearSnackBars()
      ..showSnackBar(
        SnackBar(
          content: Text(t),
          action: action,
          duration: Duration(seconds: action == null ? 4 : 8),
          persist: false,
        ),
      );
  }

  Future<void> _add({int place = 127}) async {
    final m = await pickModule(context, p, 'Add a module');
    if (m == null) return;
    final n = await p.insert(m, place);
    if (n != null) _select(n.id);
  }

  Future<void> _replace(Node n) async {
    final m = await pickModule(context, p, 'Replace ${n.spec.name} with');
    if (m == null || !p.nodes.contains(n)) return;
    final place = p.nodes.indexOf(n), foot = n.foot;
    // the new one takes the old one's place; a full chain has no room for both
    if (p.nodes.length >= p.maxNodes) p.remove(n);
    final nu = await p.insert(m, place);
    if (nu == null) return;
    if (p.nodes.contains(n)) p.remove(n);
    if (foot != 0) p.foot(nu, foot);
    _select(nu.id);
  }

  void _remove(Node n) {
    final s = p.remove(n);
    _say(
      '${n.spec.name} removed',
      action: SnackBarAction(
        label: 'Undo',
        onPressed: () async {
          final back = await p.restore(s);
          if (back != null) _select(back.id);
        },
      ),
    );
  }

  Future<void> _duplicate(Node n) async {
    final c = await p.duplicate(n);
    if (c != null) _select(c.id);
  }

  Future<void> _load(int i) async {
    if (p.unsaved && !await askDiscard(context, p, i)) return;
    p.load(i);
  }

  Future<void> _save(int i) async {
    final name = await askName(context, p, i);
    if (name != null) p.save(i, name);
  }

  void _saveCurrent() {
    if (p.current >= 0 && p.presets[p.current].isNotEmpty) {
      p.save(p.current, p.presets[p.current]);
      _say('Saved as ${presetId(p.current)} ${p.presets[p.current]}');
    } else {
      final free = p.presets.indexWhere((n) => n.isEmpty);
      if (free < 0) {
        _say('All presets are in use. Pick the one to replace in the list.');
      } else {
        _save(free);
      }
    }
  }

  void _step(int d) {
    if (p.nodes.isEmpty) return;
    _select(p.nodes[(_place + d).clamp(0, p.nodes.length - 1)].id);
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: p,
    builder: (context, _) {
      if (p.link != Link.ready) return Scaffold(body: _NoPedal(p, onDemo: widget.onDemo));
      final n = p.node(_selected) ?? p.nodes.firstOrNull;
      return CallbackShortcuts(
        bindings: {
          const SingleActivator(LogicalKeyboardKey.arrowLeft): () => _step(-1),
          const SingleActivator(LogicalKeyboardKey.arrowRight): () => _step(1),
          const SingleActivator(LogicalKeyboardKey.keyS, meta: true): _saveCurrent,
          if (p.tuning)
            const SingleActivator(LogicalKeyboardKey.escape): () => p.setSys(Sys.tuner, 0)
          else if (n != null) ...{
            const SingleActivator(LogicalKeyboardKey.space): () => p.enable(n, !n.on),
            const SingleActivator(LogicalKeyboardKey.keyD, meta: true): () => _duplicate(n),
            const SingleActivator(LogicalKeyboardKey.backspace): () => _remove(n),
          },
        },
        child: Focus(
          autofocus: true,
          child: Scaffold(
            body: LayoutBuilder(
              builder: (context, box) {
                final wide = box.maxWidth > 900;
                final presets = PresetList(
                  p,
                  onLoad: _load,
                  onSave: _save,
                  onErase: (i) async {
                    if (await askErase(context, p, i)) p.erase(i);
                  },
                );
                return SafeArea(
                  child: Column(
                    children: [
                      _Header(
                        p,
                        onLeaveDemo: widget.onLeaveDemo,
                        wide: wide,
                        onSave: _saveCurrent,
                        onLoad: _load,
                        onPresets: () => showModalBottomSheet<void>(context: context, backgroundColor: Look.ground, builder: (_) => presets),
                      ),
                      Expanded(
                        child: Row(
                          crossAxisAlignment: CrossAxisAlignment.stretch,
                          children: [
                            if (wide) SizedBox(width: 226, child: presets),
                            Expanded(
                              child: p.tuning
                                  ? Tuner(p)
                                  : Column(
                                      crossAxisAlignment: CrossAxisAlignment.stretch,
                                      children: [
                                        Board(p, selected: n?.id, onSelect: _select, onAdd: _add),
                                        Expanded(
                                          child: n == null
                                              ? _Empty(onAdd: _add)
                                              : Editor(
                                                  key: ValueKey(n.id),
                                                  p,
                                                  n,
                                                  onRemove: () => _remove(n),
                                                  onDuplicate: () => _duplicate(n),
                                                  onReplace: () => _replace(n),
                                                ),
                                        ),
                                      ],
                                    ),
                            ),
                          ],
                        ),
                      ),
                    ],
                  ),
                );
              },
            ),
          ),
        ),
      );
    },
  );
}

class _Header extends StatelessWidget {
  const _Header(this.p, {required this.onLeaveDemo, required this.wide, required this.onSave, required this.onLoad, required this.onPresets});
  final Pedal p;
  final bool wide;
  final VoidCallback? onLeaveDemo;
  final VoidCallback onSave, onPresets;
  final ValueChanged<int> onLoad;

  void _neighbour(int d) {
    for (var k = 1; k <= p.presets.length; k++) {
      final i = ((p.current < 0 && d < 0 ? 0 : p.current) + d * k) % p.presets.length;
      if (p.presets[i].isNotEmpty) return onLoad(i);
    }
  }

  @override
  Widget build(BuildContext context) {
    final named = p.current >= 0 && p.presets[p.current].isNotEmpty, any = p.presets.any((n) => n.isNotEmpty);
    final bat = p.sys(Sys.battery), power = p.sys(Sys.power) != 0;
    return Container(
      height: 68,
      padding: const EdgeInsets.symmetric(horizontal: 18),
      child: Row(
        children: [
          CustomPaint(size: const Size(34, 34), painter: Drawing(_logo, key: 0)),
          const SizedBox(width: 16),
          Expanded(
            child: Row(
              children: [
                if (!wide) ...[Btn(icon: Icons.menu_rounded, tip: 'Presets', onTap: onPresets), const SizedBox(width: 10)],
                Btn(icon: Icons.chevron_left_rounded, tip: 'Previous preset', onTap: any ? () => _neighbour(-1) : null),
                const SizedBox(width: 12),
                if (named)
                  Container(
                    padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 3),
                    decoration: BoxDecoration(color: Look.warm, borderRadius: BorderRadius.circular(6)),
                    child: Text(
                      presetId(p.current),
                      style: const TextStyle(fontSize: 16, fontWeight: FontWeight.w800, color: Look.ground),
                    ),
                  ),
                if (named) const SizedBox(width: 10),
                Flexible(
                  child: Text(
                    named ? p.presets[p.current] : 'Not saved as a preset',
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(fontSize: 22, fontWeight: FontWeight.w800, letterSpacing: -0.3, color: named ? Look.ink : Look.soft),
                  ),
                ),
                const SizedBox(width: 12),
                Btn(icon: Icons.chevron_right_rounded, tip: 'Next preset', onTap: any ? () => _neighbour(1) : null),
                const SizedBox(width: 8),
                if (p.unsaved) Btn(label: named && wide ? 'Save changes' : 'Save', onTap: onSave, active: true),
              ],
            ),
          ),
          const SizedBox(width: 12),
          if (onLeaveDemo != null)
            Padding(
              padding: const EdgeInsets.only(right: 14),
              child: Btn(label: wide ? 'Leave demo' : null, icon: Icons.logout_rounded, tip: 'Back to the real pedal', onTap: onLeaveDemo),
            ),
          if (wide)
            ListenableBuilder(
              listenable: p.meters,
              builder: (_, _) => Tooltip(
                message: 'Load of the pedal\'s processor',
                child: Text(
                  'CPU ${p.meters.load}%',
                  style: TextStyle(fontSize: 14, fontFeatures: Look.figures, color: p.meters.load > 75 ? Look.hot : Look.soft),
                ),
              ),
            ),
          const SizedBox(width: 14),
          if (bat != 127) ...[
            Icon(
              power
                  ? Icons.battery_charging_full_rounded
                  : bat < 15
                  ? Icons.battery_alert_rounded
                  : Icons.battery_full_rounded,
              size: 18,
              color: bat < 15 && !power ? Look.hot : Look.soft,
            ),
            Text(
              '$bat%',
              style: const TextStyle(fontSize: 14, color: Look.soft, fontFeatures: Look.figures),
            ),
            const SizedBox(width: 14),
          ],
          Btn(
            label: wide ? (p.bypassed ? 'Effects off' : 'Effects on') : null,
            icon: Icons.power_settings_new_rounded,
            tip: 'All effects on or off',
            active: !p.bypassed,
            onTap: () => p.setSys(Sys.bypass, p.bypassed ? 0 : 1),
          ),
          const SizedBox(width: 8),
          Btn(
            label: wide ? 'Tuner' : null,
            icon: Icons.graphic_eq_rounded,
            tip: 'Tuner, mutes the output',
            active: p.tuning,
            onTap: () => p.setSys(Sys.tuner, p.tuning ? 0 : 1),
          ),
          const SizedBox(width: 8),
          Btn(icon: Icons.tune_rounded, tip: 'Pedal settings', onTap: () => showSettings(context, p)),
        ],
      ),
    );
  }

  static void _logo(Canvas c, Size s) {
    const colors = ['Drive', 'Amp', 'Synth', 'Time', 'Tone', 'Modulation', 'Dynamics', 'Time', 'Drive'];
    final t = s.width / 3;
    for (var i = 0; i < 9; i++) {
      if (i == 4) continue;
      c.drawRRect(
        RRect.fromRectAndRadius(Rect.fromLTWH(i % 3 * t + 1, i ~/ 3 * t + 1, t - 2, t - 2), const Radius.circular(2.5)),
        Paint()..color = Look.light(Look.category(colors[i]), 0.1),
      );
    }
    c.drawCircle(s.center(Offset.zero), t / 2 - 1, Paint()..color = Look.ink);
  }
}

class _Empty extends StatelessWidget {
  const _Empty({required this.onAdd});
  final VoidCallback onAdd;
  @override
  Widget build(BuildContext context) => Center(
    child: Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        const Text('An empty board', style: Look.title),
        const SizedBox(height: 8),
        const Text('Your bass goes straight through.', style: TextStyle(fontSize: 16, color: Look.soft)),
        const SizedBox(height: 20),
        Btn(label: 'Add a module', icon: Icons.add, active: true, onTap: onAdd),
      ],
    ),
  );
}

/// Shown until the pedal answers.
class _NoPedal extends StatefulWidget {
  const _NoPedal(this.p, {this.onDemo});
  final Pedal p;
  final VoidCallback? onDemo;
  @override
  State<_NoPedal> createState() => _NoPedalState();
}

class _NoPedalState extends State<_NoPedal> {
  static final _mac = defaultTargetPlatform == TargetPlatform.macOS;
  Timer? _look;
  bool _updateMode = false;
  late final _wireless = widget.p.transport.wireless;

  /// Bluetooth has failed, or searched for too long: say what helps.
  bool _stuck = false;
  Timer? _patience;
  void _changed() => setState(_judge);
  void _judge() {
    switch (_wireless?.value) {
      case Wireless.failed:
        _stuck = true;
      case Wireless.searching:
        _patience ??= Timer(const Duration(seconds: 12), () {
          if (_wireless?.value == Wireless.searching) setState(() => _stuck = true);
        });
        return;
      case Wireless.connecting:
        break; // stays stuck if it was: the app tries again and again
      default:
        _stuck = false;
    }
    _patience?.cancel();
    _patience = null;
  }

  @override
  void initState() {
    super.initState();
    _wireless?.addListener(_changed);
    _judge();
    if (widget.p.transport.real) {
      _look = Timer.periodic(const Duration(seconds: 1), (_) async {
        final w = widget.p.link != Link.ready && await Flasher.waiting();
        if (mounted && w != _updateMode) setState(() => _updateMode = w);
      });
    }
  }

  @override
  void dispose() {
    _look?.cancel();
    _patience?.cancel();
    _wireless?.removeListener(_changed);
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final link = widget.p.link, onDemo = widget.onDemo, real = widget.p.transport.real;
    final air = _wireless?.value ?? Wireless.unsupported, byAir = widget.p.transport.isWireless;
    const allow = 'Bluetooth must be on under System on the pedal.';
    final (title, text) = switch (link) {
      _ when _updateMode => (
        'Your MOSAIC is in update mode',
        'It waits for firmware, because you chose so or because it could not start. Choose a firmware file to bring it back. To leave without one, switch it off and on.',
      ),
      Link.none when air == Wireless.off => ('Bluetooth is off', 'Switch it on for this ${_mac ? 'Mac' : 'device'}, or connect the pedal with a USB cable.'),
      Link.none when air == Wireless.denied => (
        'Bluetooth is not allowed',
        '${_mac ? 'Allow it for OpenMOSAIC under System Settings > Privacy & Security > Bluetooth' : 'Allow it for OpenMOSAIC in the Settings app'}, or connect the pedal with a USB cable.',
      ),
      Link.none when air == Wireless.asking => (
        'May the app use Bluetooth?',
        'Your ${_mac ? 'Mac' : 'device'} asks you once. Allow it to connect without a cable.',
      ),
      Link.none when _stuck => (
        'The pedal doesn\'t connect',
        'Is it on, with Bluetooth on under System? If a phone uses the pedal\'s MIDI, disconnect it there. '
            'If that is not it, unplug the USB cable and switch the pedal off and on: only that restarts its Bluetooth.',
      ),
      Link.none when air == Wireless.searching => (
        'Looking for your MOSAIC',
        '$allow If a phone uses the pedal\'s MIDI, disconnect it there. A USB cable works too.',
      ),
      Link.none when air == Wireless.connecting => ('Connecting over Bluetooth', 'If you are asked to pair with "Mosaic Midi", accept it.'),
      Link.none when real => ('Connect your MOSAIC', 'Switch it on. Plug in a USB cable, or connect over Bluetooth.'),
      Link.none => ('Plug in your MOSAIC', 'Connect it with a USB cable and switch it on. The app finds it by itself.'),
      Link.unsupported when byAir => (
        'The pedal doesn\'t answer over Bluetooth',
        'It needs OpenMOSAIC from 27 December 2026 or newer. Connect the USB cable to update it. If another app uses the pedal over USB, quit that one.',
      ),
      Link.unsupported => (
        'This firmware can\'t talk to the app',
        'The pedal is connected but doesn\'t answer. It needs OpenMOSAIC with app support, which you can install here; the original firmware works with ToneCommand only.',
      ),
      _ => ('Connecting', 'Reading modules and settings from the pedal.'),
    };
    return Column(
      children: [
        Expanded(
          child: SizedBox.expand(
            child: CustomPaint(painter: Drawing((c, s) => _scene(c, s, _updateMode ? Link.asking : link), key: (link, _updateMode))),
          ),
        ),
        Container(
          width: double.infinity,
          color: Look.ground,
          padding: const EdgeInsets.fromLTRB(32, 34, 32, 44),
          child: Column(
            children: [
              Text(title, textAlign: TextAlign.center, style: Look.title),
              const SizedBox(height: 10),
              ConstrainedBox(
                constraints: const BoxConstraints(maxWidth: 520),
                child: Text(
                  text,
                  textAlign: TextAlign.center,
                  style: const TextStyle(fontSize: 16, height: 1.45, color: Look.soft),
                ),
              ),
              if (onDemo != null && (link == Link.none || link == Link.unsupported)) ...[
                const SizedBox(height: 22),
                Wrap(
                  spacing: 10,
                  runSpacing: 10,
                  alignment: WrapAlignment.center,
                  children: [
                    if (real && (_updateMode || (link == Link.unsupported && !byAir)))
                      Btn(label: 'Install firmware', icon: Icons.system_update_alt_rounded, active: true, onTap: () => updateFirmware(context, widget.p)),
                    if (!_updateMode && link == Link.none && (air == Wireless.idle))
                      Btn(label: 'Connect over Bluetooth', icon: Icons.bluetooth_rounded, active: true, onTap: widget.p.transport.startWireless),
                    if (!_updateMode && link == Link.none && _stuck) ...[
                      Btn(label: 'Connect', icon: Icons.bluetooth_rounded, active: true, onTap: widget.p.transport.retryWireless),
                      Btn(label: 'Bluetooth settings', onTap: widget.p.transport.wirelessSettings),
                    ],
                    if (!_updateMode && (byAir || (link == Link.none && air != Wireless.idle && air != Wireless.unsupported)))
                      Btn(label: 'Stop Bluetooth', onTap: widget.p.transport.stopWireless),
                    Btn(label: 'Try it without the pedal', onTap: onDemo),
                  ],
                ),
              ],
            ],
          ),
        ),
      ],
    );
  }

  /// The pedal from above on a board, its USB plug not quite in.
  static void _scene(Canvas c, Size s, Link link) {
    c.drawRect(Offset.zero & s, Paint()..color = const Color(0xFFDD6F1C));
    c.drawRect(Rect.fromLTWH(0, s.height * 0.72, s.width, s.height), Paint()..color = const Color(0xFFB4540F));
    final h = math.min(s.height * 0.66, s.width * 0.4), w = h * 1.5, o = Offset((s.width - w) / 2, s.height * 0.86 - h);
    final body = RRect.fromRectAndRadius(o & Size(w, h), Radius.circular(h * 0.09));
    c.drawRRect(body.shift(Offset(h * 0.05, h * 0.07)), Paint()..color = const Color(0x55000000));
    c.drawRRect(
      body,
      Paint()
        ..shader = const LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: [Color(0xFF45413C), Color(0xFF211F1C)],
        ).createShader(body.outerRect),
    );
    c.drawRRect(
      body.deflate(h * 0.012),
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = h * 0.008
        ..color = const Color(0xFF6A655E),
    );
    // screen with a mosaic of modules
    final scr = Rect.fromLTWH(o.dx + w * 0.3, o.dy + h * 0.13, w * 0.4, h * 0.36);
    c.drawRRect(RRect.fromRectAndRadius(scr.inflate(h * 0.02), Radius.circular(h * 0.03)), Paint()..color = const Color(0xFF0B0A09));
    const cats = ['Dynamics', 'Drive', 'Amp', 'Synth', 'Tone', 'Time', 'Modulation', 'Dynamics', 'Amp', 'Tone', 'Drive', 'Time'];
    for (var i = 0; i < 12; i++) {
      final cw = scr.width / 4, ch = scr.height / 3;
      c.drawRRect(
        RRect.fromRectAndRadius(
          Rect.fromLTWH(scr.left + i % 4 * cw + cw * 0.05, scr.top + i ~/ 4 * ch + ch * 0.08, cw * 0.9, ch * 0.84),
          Radius.circular(h * 0.01),
        ),
        Paint()..color = link == Link.none ? Look.dark(Look.category(cats[i]), 0.55) : Look.category(cats[i]),
      );
    }
    paintCap(c, o + Offset(w * 0.15, h * 0.31), h * 0.13, 0.6, Cap.black);
    paintCap(c, o + Offset(w * 0.85, h * 0.31), h * 0.13, 0.35, Cap.black);
    for (var i = 0; i < 3; i++) {
      paintLamp(c, o + Offset(w * (0.18 + 0.32 * i), h * 0.61), h * 0.014, Look.hot, link != Link.none && i == 0);
      paintSwitch(c, o + Offset(w * (0.18 + 0.32 * i), h * 0.78), h * 0.105);
    }
    // the USB cable from above
    final x = o.dx + w * 0.62, gap = link == Link.none ? h * 0.2 : 0.0, y = o.dy - gap;
    final cable = Path()
      ..moveTo(x, y - h * 0.16)
      ..cubicTo(x, y - h * 0.4, x + w * 0.5, y - h * 0.1, x + w * 0.8, -20);
    c.drawPath(
      cable,
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = h * 0.035
        ..color = const Color(0xFF171513),
    );
    c.drawRRect(
      RRect.fromRectAndRadius(Rect.fromCenter(center: Offset(x, y - h * 0.04), width: h * 0.075, height: h * 0.09), Radius.circular(h * 0.012)),
      Paint()..color = const Color(0xFFDAD5CB),
    );
    c.drawRRect(
      RRect.fromRectAndRadius(Rect.fromCenter(center: Offset(x, y - h * 0.12), width: h * 0.11, height: h * 0.12), Radius.circular(h * 0.02)),
      Paint()..color = const Color(0xFF171513),
    );
  }
}

/// Large enough to read from where one stands with the instrument.
class Tuner extends StatelessWidget {
  const Tuner(this.p, {super.key});
  final Pedal p;
  static const _names = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B'];
  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: p.meters,
    builder: (context, _) {
      final hz = p.meters.pitch, m = hz > 0 ? 69 + 12 * math.log(hz / 440) / math.ln2 : 0.0, note = m.round(), cents = (m - note) * 100;
      final hear = hz > 0, good = hear && cents.abs() <= 3;
      final color = !hear
          ? Look.panel
          : good
          ? const Color(0xFF2F9350)
          : const Color(0xFFDD6F1C);
      return AnimatedContainer(
        duration: const Duration(milliseconds: 200),
        color: color,
        child: Column(
          children: [
            Expanded(
              child: FittedBox(
                fit: hear ? BoxFit.contain : BoxFit.scaleDown,
                child: Padding(
                  padding: const EdgeInsets.all(20),
                  child: hear
                      ? Row(
                          crossAxisAlignment: CrossAxisAlignment.end,
                          children: [
                            Text(
                              _names[note % 12],
                              style: const TextStyle(fontSize: 230, height: 1, fontWeight: FontWeight.w800, letterSpacing: -8, color: Look.ink),
                            ),
                            Text(
                              '${note ~/ 12 - 1}',
                              style: const TextStyle(fontSize: 60, fontWeight: FontWeight.w700, color: Look.ink),
                            ),
                          ],
                        )
                      : const Text(
                          'Play a string',
                          style: TextStyle(fontSize: 40, fontWeight: FontWeight.w800, color: Look.soft),
                        ),
                ),
              ),
            ),
            SizedBox(
              height: 120,
              width: double.infinity,
              child: CustomPaint(
                painter: Drawing((c, s) {
                  final w = math.min(s.width - 60, 760.0), x0 = s.width / 2;
                  for (var i = -50; i <= 50; i += 5) {
                    final x = x0 + i / 100 * w, big = i % 25 == 0;
                    c.drawLine(
                      Offset(x, big ? 14 : 28),
                      Offset(x, 60),
                      Paint()
                        ..color = Look.ink.withAlpha(big ? 255 : 120)
                        ..strokeWidth = i == 0 ? 5 : 2,
                    );
                  }
                  if (hear) {
                    final x = x0 + cents / 100 * w;
                    c.drawRRect(
                      RRect.fromRectAndRadius(Rect.fromCenter(center: Offset(x, 40), width: 12, height: 70), const Radius.circular(6)),
                      Paint()..color = Colors.white,
                    );
                  }
                }),
              ),
            ),
            Text(
              hear
                  ? '${hz.toStringAsFixed(1)} Hz, ${good ? 'in tune' : '${cents.abs().round()} cents too ${cents < 0 ? 'low' : 'high'}'}'
                  : 'The output is muted while you tune',
              style: const TextStyle(fontSize: 18, fontWeight: FontWeight.w600, color: Look.ink, fontFeatures: Look.figures),
            ),
            const SizedBox(height: 18),
            Btn(label: 'Done', onTap: () => p.setSys(Sys.tuner, 0), active: true),
            const SizedBox(height: 28),
          ],
        ),
      );
    },
  );
}
