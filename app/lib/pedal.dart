import 'dart:async';
import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/foundation.dart';

import 'backup.dart';
import 'protocol.dart';
import 'transport.dart';
import 'wav.dart';

enum Link { none, asking, unsupported, loading, ready }

/// One setting of one module in the chain.
class Param extends ChangeNotifier {
  Param(this.spec) : _v = spec.def;
  final ParamSpec spec;
  double _v;
  double? _remote;
  String _text = '';
  Timer? _hold;
  bool known = false;

  double get value => _v;
  double get norm => spec.toNorm(_v);
  String get text => _text.isEmpty ? spec.format(_v) : _text;
  bool get on => _v >= 0.5;

  /// Turned here. What the pedal reports meanwhile is a little old, so it waits
  /// until the hand rests; then the pedal's word counts.
  void _local(double v) {
    _v = v;
    _hold?.cancel();
    _hold = Timer(const Duration(milliseconds: 250), () {
      _hold = null;
      if (_remote != null && _remote != _v) {
        _v = _remote!;
        notifyListeners();
      }
    });
    notifyListeners();
  }

  void _fromPedal(double v, String text) {
    known = true;
    _remote = v;
    _text = text;
    if (_hold == null) _v = v;
    notifyListeners();
  }

  @override
  void dispose() {
    _hold?.cancel();
    super.dispose();
  }
}

/// One module in the chain.
class Node extends ChangeNotifier {
  Node(this.id, this.spec) : params = [for (final p in spec.params) Param(p)];
  final int id;
  final ModuleSpec spec;
  final List<Param> params;
  bool on = false, overload = false;
  int foot = 0, micros = 0;
  final level = NodeLevel();

  bool get complete => params.every((p) => p.known);
  Param? param(String name) => params.where((p) => p.spec.name == name).firstOrNull;

  void _flags(int f, int us) {
    final o = f & 1 != 0, ft = f >> 1 & 3, ov = f & 8 != 0;
    if (o == on && ft == foot && ov == overload && us == micros) return;
    on = o;
    foot = ft;
    overload = ov;
    micros = us;
    notifyListeners();
  }

  @override
  void dispose() {
    for (final p in params) {
      p.dispose();
    }
    super.dispose();
  }
}

/// What a meter shows: jumps up at once, falls slowly. In dB full scale.
class Level {
  double target = -100, shown = -100;
  bool step(double dt, double fall) {
    final to = target > shown ? target : (shown - fall * dt).clamp(target, 200.0);
    final moved = to != shown;
    shown = to;
    return moved;
  }
}

class NodeLevel {
  final input = Level(), output = Level();
  double _reduction = 0;
  double reduction = 0;
  bool clip = false, hasReduction = false;
}

class Meters extends ChangeNotifier {
  final input = Level(), output = Level();
  int load = 0;
  double pitch = 0;
  List<Node> _nodes = const [];
  bool _changed = false;

  /// Called for every picture; only then redraws what moved.
  void step(double dt) {
    var moved = _changed;
    _changed = false;
    for (final l in [input, output]) {
      if (l.step(dt, 45)) moved = true;
    }
    for (final n in _nodes) {
      final l = n.level;
      if (l.input.step(dt, 45)) moved = true;
      if (l.output.step(dt, 45)) moved = true;
      final d = l._reduction - l.reduction;
      if (d.abs() > 0.02) {
        l.reduction += d * (1 - 1 / (1 + dt * 25));
        moved = true;
      }
    }
    if (moved) notifyListeners();
  }
}

/// A module as it was, to put it back.
class Snapshot {
  Snapshot(Node n, this.place) : spec = n.spec, on = n.on, foot = n.foot, values = [for (final p in n.params) p.value];
  final ModuleSpec spec;
  final int place, foot;
  final bool on;
  final List<double> values;
}

/// The pedal as the app sees it. Everything shown comes from the pedal; what
/// changes there, by a knob or a footswitch, changes here too.
class Pedal extends ChangeNotifier {
  Pedal(this.transport, {this.memory}) {
    transport.connected.addListener(_plug);
    _sub = transport.received.listen(_bytes);
    _timer = Timer.periodic(const Duration(milliseconds: 500), (_) => _tick());
    _plug();
  }

  final Transport transport;

  /// Where to keep the descriptions of the modules. They come with the firmware
  /// and take most of the time to read, over Bluetooth several seconds.
  final Directory? memory;
  final _about = <int, List<Uint8List>>{};
  int? _check;
  bool _recalling = false;
  late final StreamSubscription<Uint8List> _sub;
  late final Timer _timer;
  Timer? _flush;
  final _assembler = SysexAssembler();
  final _pending = <(int, int), double>{};
  final _clock = Stopwatch()..start();
  int _heard = 0, _asked = 0;

  /// When the last piece arrived that was still missing.
  int _news = 0;

  Link link = Link.none;
  final modules = <ModuleSpec>[];
  int _moduleCount = 0, maxNodes = 16;
  List<Node> nodes = [];
  List<String> presets = List.filled(24, '');
  int current = -1;
  bool changed = false;

  /// Impulse responses: first those that are built in, then the places for own
  /// ones ('' = free). Empty if the firmware is too old for them.
  List<String> irs = const [];
  int irsBuiltIn = 0;

  /// Places for captures of amps and pedals ('' = free). Empty if the firmware
  /// is too old for them.
  List<String> nams = const [];

  /// 0 to 1 while a file is being sent.
  double? progress;
  final _sys = List.filled(Sys.values.length, 0);
  final meters = Meters();

  /// Something went wrong that the player should know.
  final problems = StreamController<String>.broadcast();

  int sys(Sys s) => _sys[s.index];
  bool get bypassed => sys(Sys.bypass) != 0;
  bool get tuning => sys(Sys.tuner) != 0;
  double get tempo => sys(Sys.tempo) / 10;
  Node? node(int? id) => nodes.where((n) => n.id == id).firstOrNull;

  /// Loading another preset would lose what is playing now.
  bool get unsaved => nodes.isNotEmpty && (current < 0 || changed);

  // ---- to the pedal ---------------------------------------------------------
  void _send(int op, [void Function(Writer w)? fill]) {
    final w = Writer(op);
    fill?.call(w);
    transport.send(w.done());
  }

  void set(Node n, Param p, double v) {
    v = v.clamp(p.spec.min, p.spec.max);
    if (p.spec.stepped) v = v.roundToDouble();
    if (v == p.value) return;
    p._local(v);
    _pending[(n.id, p.spec.index)] = v;
    _flush ??= Timer(const Duration(milliseconds: 16), _flushNow);
  }

  void _flushNow() {
    _flush?.cancel();
    _flush = null;
    _pending.forEach(
      (k, v) => _send(
        Op.set,
        (w) => w
          ..u14(k.$1)
          ..u7(k.$2)
          ..f32(v),
      ),
    );
    _pending.clear();
  }

  void enable(Node n, bool on) => _send(
    Op.enable,
    (w) => w
      ..u14(n.id)
      ..u7(on ? 1 : 0),
  );
  void foot(Node n, int f) => _send(
    Op.foot,
    (w) => w
      ..u14(n.id)
      ..u7(f),
  );
  void move(Node n, int place) => _send(
    Op.move,
    (w) => w
      ..u14(n.id)
      ..u7(place),
  );
  void reset(Node n) {
    for (final p in n.params) {
      set(n, p, p.spec.def);
    }
  }

  Future<Node?> insert(ModuleSpec m, [int place = 127]) => _created(
    () => _send(
      Op.insert,
      (w) => w
        ..u7(m.index)
        ..u7(place),
    ),
  );
  Future<Node?> duplicate(Node n) => _created(() => _send(Op.duplicate, (w) => w.u14(n.id)));
  Snapshot remove(Node n) {
    final s = Snapshot(n, nodes.indexOf(n));
    _send(Op.remove, (w) => w.u14(n.id));
    return s;
  }

  Future<Node?> restore(Snapshot s) async {
    final n = await insert(s.spec, s.place.clamp(0, nodes.length));
    if (n == null) return null;
    for (var i = 0; i < s.values.length; i++) {
      _send(
        Op.set,
        (w) => w
          ..u14(n.id)
          ..u7(i)
          ..f32(s.values[i]),
      );
    }
    enable(n, s.on);
    if (s.foot != 0) foot(n, s.foot);
    return n;
  }

  /// Runs [ask] and waits for the module that appears because of it.
  Future<Node?> _created(void Function() ask) async {
    final before = {for (final n in nodes) n.id};
    final done = Completer<Node?>();
    void look() {
      final n = nodes.where((n) => !before.contains(n.id)).firstOrNull;
      if (n != null && !done.isCompleted) done.complete(n);
    }

    addListener(look);
    ask();
    final n = await done.future.timeout(const Duration(seconds: 2), onTimeout: () => null);
    removeListener(look);
    return n;
  }

  void load(int preset) => _send(Op.load, (w) => w.u7(preset));
  void save(int preset, String name) {
    _flushNow();
    _send(
      Op.save,
      (w) => w
        ..u7(preset)
        ..str(name.length > 16 ? name.substring(0, 16) : name),
    );
  }

  /// Stores an impulse response in a place of its own (counted without the
  /// built-in ones). Null when it is there, otherwise what went wrong.
  Future<String?> sendIr(int place, String name, Int16List samples) async {
    const n = 18;
    return _sendFile(Op.irBegin, 'impulse response', place, name, irLength ~/ n, (w, k) {
      w.u7(k);
      for (final s in samples.skip(k * n).take(n)) {
        final v = s & 0xFFFF;
        w
          ..u7(v)
          ..u7(v >> 7)
          ..u7(v >> 14);
      }
    });
  }

  /// The same for a capture.
  Future<String?> sendNam(int place, String name, Float32List weights) async {
    const n = 11;
    return _sendFile(Op.namBegin, 'capture', place, name, (weights.length / n).ceil(), (w, k) {
      w.u14(k);
      for (var i = k * n; i < (k + 1) * n; i++) {
        w.f32(i < weights.length ? weights[i] : 0);
      }
    });
  }

  /// [begin], and the two commands after it: piece and save.
  Future<String?> _sendFile(int begin, String what, int place, String name, int pieces, void Function(Writer w, int k) piece) async {
    if (progress != null) return 'Another file is being sent';
    final failed = 'The pedal did not take the $what. Check the connection and try again.';
    try {
      _step(0);
      if (await _ask(begin) != 0) return failed;
      for (var k = 0; k < pieces; k++) {
        if (await _ask(begin + 1, (w) => piece(w, k)) != 0) return failed;
        _step((k + 1) / pieces);
      }
      final e = await _ask(
        begin + 2,
        (w) => w
          ..u7(place)
          ..str(name.length > 15 ? name.substring(0, 15) : name),
      );
      return e == 0 ? null : (e == 66 ? 'The pedal can\'t play this $what' : 'The pedal could not save the $what');
    } finally {
      _step(null);
    }
  }

  Future<String?> eraseIr(int place) async => await _ask(Op.irErase, (w) => w.u7(place)) == 0 ? null : 'The pedal could not delete the impulse response';

  Future<String?> eraseNam(int place) async => await _ask(Op.namErase, (w) => w.u7(place)) == 0 ? null : 'The pedal could not delete the capture';

  /// Reads every preset as it is stored; the chain keeps playing. Throws a
  /// [FormatException] that says what went wrong.
  Future<Backup> backup() => _alone(() async {
    final out = <int, Uint8List>{};
    for (var i = 0; i < presets.length; i++) {
      if (presets[i].isNotEmpty) {
        final d = await _readPreset(i, first: out.isEmpty);
        if (d.isNotEmpty) out[i] = d;
      }
      _step((i + 1) / presets.length);
    }
    if (out.isEmpty) throw const FormatException('There are no presets on the pedal yet');
    return Backup(out, DateTime.now());
  });

  Future<Uint8List> _readPreset(int i, {required bool first}) async {
    const lost = FormatException('The pedal stopped answering. Check the connection and try again.');
    final out = BytesBuilder();
    for (;;) {
      final at = out.length;
      _wanted = (i, at);
      if (await _ask(
            Op.presetRead,
            (w) => w
              ..u7(i)
              ..u14(at),
          ) !=
          0) {
        throw first && at == 0 && link == Link.ready ? const FormatException('The firmware on the pedal is too old for backups. Update it first.') : lost;
      }
      final (size, piece) = _piece!;
      out.add(piece);
      if (out.length == size) return out.takeBytes();
      if (piece.isEmpty || out.length > size) throw lost;
    }
  }

  /// Puts the presets of a backup back into their places. Others stay.
  Future<void> restoreAll(Backup b) => _alone(() async {
    var done = 0;
    if (b.presets.isEmpty) return;
    String where() => done == 0 ? 'Nothing was changed.' : '$done of ${b.presets.length} presets are restored. Try again to get the rest.';
    // also finds out whether the pedal knows these commands, before anything changes
    await _readPreset(b.presets.keys.first, first: true);
    for (final e in b.presets.entries) {
      final d = e.value;
      for (var at = 0; at < d.length; at += 42) {
        final r = await _ask(
          Op.presetPiece,
          (w) => w
            ..u14(at)
            ..bytes(d.skip(at).take(42).toList()),
        );
        if (r != 0) throw FormatException('The pedal stopped answering. ${where()}');
      }
      final r = await _ask(
        Op.presetStore,
        (w) => w
          ..u7(e.key)
          ..u14(d.length)
          ..u32(checksum(d)),
      );
      if (r != 0) throw FormatException('The pedal could not save ${presetId(e.key)} ${presetName(d)}. ${where()}');
      _step(++done / b.presets.length);
    }
  });

  Future<T> _alone<T>(Future<T> Function() work) async {
    if (progress != null) throw const FormatException('The pedal is still busy with another file');
    _step(0);
    try {
      return await work();
    } finally {
      _step(null);
    }
  }

  void _step(double? v) {
    progress = v;
    if (!_disposed) notifyListeners();
  }

  /// Sends a command until it is answered; null if it never is.
  Future<int?> _ask(int op, [void Function(Writer w)? fill]) async {
    for (var i = 0; i < 3 && !_disposed && link == Link.ready; i++) {
      final c = _answer = (op, Completer<int>());
      _send(op, fill);
      final e = await c.$2.future
          .then<int?>((e) => e)
          .timeout(Duration(milliseconds: (_patience[op] ?? 500) + (transport.isWireless ? 3000 : 0)), onTimeout: () => null);
      if (e != null) return e;
    }
    return null;
  }

  static const _patience = {Op.irSave: 2500, Op.irErase: 2500, Op.namSave: 30000, Op.namErase: 2500, Op.presetStore: 2500};
  (int, int)? _wanted;
  (int, Uint8List)? _piece;
  (int, Completer<int>)? _answer;
  bool _disposed = false;

  void erase(int preset) => _send(Op.erase, (w) => w.u7(preset));
  void setSys(Sys s, int v) {
    _sys[s.index] = v;
    _send(
      Op.system,
      (w) => w
        ..u7(s.index)
        ..u14(v),
    );
    notifyListeners();
  }

  // ---- the connection -------------------------------------------------------
  void _plug() {
    _assembler.reset();
    _asked = 0;
    link = transport.connected.value ? Link.asking : Link.none;
    if (link == Link.asking) _tick();
    notifyListeners();
  }

  void _tick() {
    final now = _clock.elapsedMilliseconds;
    switch (link) {
      case Link.none:
        return;
      case Link.asking || Link.unsupported:
        // Bluetooth may keep an answer for a second or two; asking more often makes it later
        if (transport.isWireless && _asked++ % 3 != 0 && _asked != 18) return;
        if (!transport.isWireless) _asked++;
        _send(Op.hello);
        if (_asked == (transport.isWireless ? 18 : 6)) {
          link = Link.unsupported;
          notifyListeners();
        }
      case Link.loading:
        if (now - _heard > (transport.isWireless ? 3000 : 700) || now - _news > (transport.isWireless ? 2000 : 4000)) {
          _news = now;
          final missing = [
            for (var i = 0; i < _moduleCount; i++)
              if (i >= modules.length || !modules[i].complete) i,
          ];
          if (missing.isEmpty) {
            _send(Op.watch, (w) => w.u7(1));
          } else {
            _describe(missing.first);
          }
          if (now - _heard > (transport.isWireless ? 10000 : 3000)) _restart();
        } else if (_moduleCount > 0 && modules.length == _moduleCount) {
          _send(Op.watch, (w) => w.u7(0));
        }
      case Link.ready:
        _send(Op.watch, (w) => w.u7(0));
        if (now - _heard > (transport.isWireless ? 8000 : 2500)) _restart();
    }
  }

  /// It went quiet: perhaps it was restarted, then all numbers are new.
  void _restart() {
    _asked = 0;
    link = Link.asking;
    notifyListeners();
  }

  void _describe(int from) {
    if (modules.length > from) modules.removeRange(from, modules.length);
    _nextModule = from;
    _describeMore();
  }

  /// Few at a time, so that nothing piles up on a slow link.
  int _nextModule = 0;
  void _describeMore() {
    final done = modules.where((m) => m.complete).length;
    for (; _nextModule < _moduleCount && _nextModule < done + 4; _nextModule++) {
      final i = _nextModule;
      _send(Op.describe, (w) => w.u7(i));
    }
  }

  void _bytes(Uint8List b) {
    for (final m in _assembler.feed(b)) {
      if (!Reader.ours(m)) continue;
      try {
        _message(Reader(m));
      } on FormatException catch (e) {
        debugPrint('pedal: $e');
      }
    }
  }

  void _message(Reader r) {
    _heard = _clock.elapsedMilliseconds;
    switch (r.op) {
      case Op.isHello:
        if (link != Link.asking && link != Link.unsupported) return;
        if (r.u7() != protocolVersion) {
          link = Link.unsupported;
          notifyListeners();
          return;
        }
        r.str();
        _moduleCount = r.u7();
        maxNodes = r.u7();
        r.u7();
        _check = r.atEnd ? null : r.u32();
        link = Link.loading;
        _news = _heard;
        _clear();
        if (!_recall()) _describe(0);
        notifyListeners();
      case Op.isModule:
        final i = r.u7();
        if (i == modules.length) {
          modules.add(ModuleSpec(i, r.str(), r.str(), r.str(), r.u7()));
          _about[i] = [r.message];
        }
        _news = _heard;
        _described();
      case Op.isParam:
        final m = r.u7(), i = r.u7();
        if (m >= modules.length || i != modules[m].params.length) return;
        final type = ParamType.values[r.u7().clamp(0, ParamType.values.length - 1)];
        _about[m]!.add(r.message);
        modules[m].params.add(ParamSpec(i, type, r.f32(), r.f32(), r.f32(), r.str(), r.str(), [for (var n = r.u7(); n > 0; n--) r.str()]));
        _news = _heard;
        _described();
      case Op.isChain:
        _chain(r);
      case Op.isValue:
        final n = node(r.u14()), i = r.u7();
        if (n == null || i >= n.params.length) return;
        if (!n.params[i].known) _news = _heard;
        n.params[i]._fromPedal(r.f32(), r.str());
        _maybeReady();
      case Op.isResult:
        final op = r.u7(), e = r.u7();
        if (op >= Op.irBegin && op <= Op.presetStore) {
          if (_answer?.$1 == op && !_answer!.$2.isCompleted) _answer!.$2.complete(e);
          return;
        }
        final t = _problem(op, e);
        if (t != null) problems.add(t);
      case Op.isPresets:
        current = r.u7() - 1;
        changed = r.u7() != 0;
        presets = [for (var n = r.u7(); n > 0; n--) r.str()];
        notifyListeners();
      case Op.isIrs:
        irsBuiltIn = r.u7();
        irs = [for (var n = r.u7(); n > 0; n--) r.str()];
        notifyListeners();
      case Op.isNams:
        nams = [for (var n = r.u7(); n > 0; n--) r.str()];
        notifyListeners();
      case Op.isPreset:
        final i = r.u7(), size = r.u14(), at = r.u14();
        if (_answer?.$1 != Op.presetRead || _answer!.$2.isCompleted || _wanted != (i, at)) return;
        _piece = (size, r.bytes());
        _answer!.$2.complete(0);
      case Op.isSystem:
        for (var i = 0; i < _sys.length; i++) {
          _sys[i] = r.u14();
        }
        notifyListeners();
      case Op.isNodeMeters:
        if (r.u7() != nodes.length) return;
        for (final n in nodes) {
          n.level.input.target = r.u7() - 100;
          n.level.output.target = r.u7() - 100;
          n.level._reduction = r.u7() / 2;
          final f = r.u7();
          n.level.clip = f & 1 != 0;
          n.level.hasReduction = f & 2 != 0;
        }
        meters._changed = true;
      case Op.isMeters:
        final l = r.u7() - 100.0, rr = r.u7() - 100.0;
        final o = r.u7() - 100.0;
        meters.input.target = switch (sys(Sys.input)) {
          0 => l,
          1 => rr,
          4 => -100,
          _ => l > rr ? l : rr,
        };
        meters.output.target = o;
        meters.load = r.u7();
        meters.pitch = r.f32();
        meters._changed = true;
    }
  }

  String? _problem(int op, int e) => switch (e) {
    0 => null,
    < 64 => e == 1 ? 'One module of this preset is missing in the pedal\'s firmware' : '$e modules of this preset are missing in the pedal\'s firmware',
    65 when op == Op.insert || op == Op.duplicate => 'The chain is full: $maxNodes modules',
    66 when op == Op.insert || op == Op.duplicate => 'Not enough memory in the pedal for this module',
    _ => switch (op) {
      Op.save => 'The pedal could not save the preset',
      Op.load => 'The pedal could not load the preset',
      Op.erase => 'The pedal could not delete the preset',
      _ => 'The pedal could not do that',
    },
  };

  void _described() {
    if (link == Link.loading) _describeMore();
    if (link == Link.loading && modules.length == _moduleCount && modules.every((m) => m.complete)) {
      _keep();
      _send(Op.watch, (w) => w.u7(1));
    }
  }

  File? get _file => memory == null || _check == null ? null : File('${memory!.path}/modules-${_check!.toRadixString(16)}.bin');

  /// Takes the descriptions from the memory. The pedal's checksum tells whether they are the right ones.
  bool _recall() {
    _recalling = true;
    try {
      final d = _file?.readAsBytesSync();
      if (d == null || checksum(d) != _check) return false;
      _nextModule = _moduleCount; // nothing to ask for
      SysexAssembler().feed(d).forEach((m) => _message(Reader(m)));
      return modules.length == _moduleCount && modules.every((m) => m.complete);
    } on Exception {
      return false; // not there yet
    } finally {
      _recalling = false;
    }
  }

  void _keep() {
    final f = _file;
    if (f == null || _recalling) return;
    final d = Uint8List.fromList([for (var i = 0; i < _moduleCount; i++) ...?_about[i]?.expand((m) => m)]);
    if (checksum(d) != _check) return;
    try {
      f.writeAsBytesSync(d);
    } on FileSystemException {
      // then they are read again next time
    }
  }

  void _chain(Reader r) {
    final old = {for (final n in nodes) n.id: n};
    final list = <Node>[];
    for (var k = r.u7(); k > 0; k--) {
      final id = r.u14(), m = r.u7(), f = r.u7(), us = r.u14();
      if (m >= modules.length) return;
      var n = old[id];
      if (n == null || n.spec != modules[m]) n = Node(id, modules[m]);
      n._flags(f, us);
      list.add(n);
    }
    final same = listEquals(list, nodes);
    if (!same) {
      final gone = nodes.where((n) => !list.contains(n)).toList();
      nodes = list;
      meters._nodes = list;
      notifyListeners();
      // whoever shows them has let go by then
      if (gone.isNotEmpty) Timer(const Duration(seconds: 1), () => gone.forEach(_free));
    }
    _maybeReady();
  }

  void _free(Node n) => n.dispose();

  void _maybeReady() {
    if (link == Link.loading && nodes.every((n) => n.complete)) {
      link = Link.ready;
      notifyListeners();
    }
  }

  void _clear() {
    modules.clear();
    _about.clear();
    nodes = [];
    meters._nodes = const [];
    presets = List.filled(24, '');
    current = -1;
    changed = false;
    irs = const [];
    nams = const [];
  }

  @override
  void dispose() {
    _disposed = true;
    _timer.cancel();
    _flush?.cancel();
    _sub.cancel();
    transport.connected.removeListener(_plug);
    transport.dispose();
    problems.close();
    super.dispose();
  }
}
