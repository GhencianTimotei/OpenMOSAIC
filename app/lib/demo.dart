import 'dart:async';
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:flutter/foundation.dart';

import 'backup.dart';
import 'protocol.dart';
import 'transport.dart';
import 'nam.dart';
import 'wav.dart';

class _N {
  _N(this.id, this.mod, this.values, {this.on = true, this.foot = 0});
  final int id, mod;
  final List<double> values;
  bool on;
  int foot;
  _N copy(int id) => _N(id, mod, [...values], on: on, foot: foot);
}

/// A pretend pedal: tries the app without one, and tests it. It answers with
/// module descriptions recorded from a real pedal (assets/demo.txt).
class DemoTransport extends Transport {
  DemoTransport(String recording) {
    for (final line in recording.split('\n').where((l) => l.isNotEmpty)) {
      final m = Uint8List.fromList([for (var i = 0; i < line.length; i += 2) int.parse(line.substring(i, i + 2), radix: 16)]);
      final r = Reader(m);
      switch (r.op) {
        case Op.isHello:
          _hello = m;
        case Op.isModule:
          final i = r.u7();
          _about[i] = [m];
          _specs.add(ModuleSpec(i, r.str(), r.str(), r.str(), r.u7()));
        case Op.isParam:
          final i = r.u7();
          _about[i]!.add(m);
          final k = r.u7(), t = ParamType.values[r.u7()];
          _specs[i].params.add(ParamSpec(k, t, r.f32(), r.f32(), r.f32(), r.str(), r.str(), [for (var n = r.u7(); n > 0; n--) r.str()]));
        case Op.isChain:
          _nodes = [
            for (var n = r.u7(); n > 0; n--)
              () {
                final id = r.u14(), mod = r.u7(), f = r.u7();
                r.u14();
                return _N(id, mod, [for (final p in _specs[mod].params) p.def], on: f & 1 != 0, foot: f >> 1 & 3);
              }(),
          ];
        case Op.isValue:
          final id = r.u14(), p = r.u7();
          _nodes.firstWhere((n) => n.id == id).values[p] = r.f32();
      }
    }
    final about = Uint8List.fromList([for (var i = 0; i < _specs.length; i++) ..._about[i]!.expand((m) => m)]);
    final hello = Reader(_hello);
    _hello =
        (Writer(Op.isHello)
              ..u7(hello.u7())
              ..str(hello.str())
              ..u7(hello.u7())
              ..u7(hello.u7())
              ..u7(hello.u7())
              ..u32(checksum(about)))
            .done();
    _next = 100;
    _store[0] = [for (final n in _nodes) n.copy(n.id)];
    _names[0] = 'Growl';
    _store[1] = [for (final n in _nodes.take(3)) n.copy(n.id)];
    _names[1] = 'Clean fingers';
    _store[3] = _store[0]!;
    _names[3] = 'Synth lead';
    _timer = Timer.periodic(const Duration(milliseconds: 40), (_) => _meters());
  }
  late Uint8List _hello;
  final _about = <int, List<Uint8List>>{}, _specs = <ModuleSpec>[];
  var _nodes = <_N>[];
  final _store = <int, List<_N>>{}, _names = List.filled(24, '');
  final sys = [80, 0, 0, 0, 1, 60, 1200, 0, 0, 78, 1, 2];
  final _irs = [
    ...['8x10 Classic', '8x10 Dark', '4x10 + Horn', '2x12 Modern', '1x15 Vintage', '1x12 Studio', '4x12 Guitar', '1x12 Open'],
    ...List.filled(8, ''),
  ];
  final _nams = List.filled(8, '');
  final _pieces = <int>{};
  int _current = 0, _next = 100, _k = 0;
  bool _changed = false, _watched = false;
  late final Timer _timer;
  @override
  final ValueNotifier<bool> connected = ValueNotifier(true);
  final _out = StreamController<Uint8List>.broadcast();
  @override
  bool get real => false;
  @override
  Stream<Uint8List> get received => _out.stream;

  void _say(int op, void Function(Writer) f) {
    final w = Writer(op);
    f(w);
    if (!_out.isClosed) _out.add(w.done());
  }

  void _chain() => _say(Op.isChain, (w) {
    w.u7(_nodes.length);
    for (final n in _nodes) {
      w
        ..u14(n.id)
        ..u7(n.mod)
        ..u7((n.on ? 1 : 0) | n.foot << 1)
        ..u14(20);
    }
  });
  void _value(_N n, int p) => _say(
    Op.isValue,
    (w) => w
      ..u14(n.id)
      ..u7(p)
      ..f32(n.values[p])
      ..str(_text(n, p)),
  );
  String _text(_N n, int p) {
    final i = n.values[p].round() - 1, s = _specs[n.mod];
    if (s.id == 'om.ir' && p == 0) return _irs[i].isEmpty ? 'Empty ${i - 7}' : _irs[i];
    if (s.id == 'om.nam' && p == 0) return _nams[i].isEmpty ? 'Empty ${i + 1}' : _nams[i];
    return s.params[p].format(n.values[p]);
  }

  void _namList() {
    _say(Op.isNams, (w) {
      w.u7(_nams.length);
      _nams.forEach(w.str);
    });
    _nodes.where((n) => _specs[n.mod].id == 'om.nam').forEach(_values);
  }

  void _irList() {
    _say(Op.isIrs, (w) {
      w
        ..u7(8)
        ..u7(_irs.length);
      _irs.forEach(w.str);
    });
    _nodes.where((n) => _specs[n.mod].id == 'om.ir').forEach(_values);
  }

  void _values(_N n) {
    for (var p = 0; p < n.values.length; p++) {
      _value(n, p);
    }
  }

  /// As om_preset.c packs them.
  Uint8List _pack(int i) {
    final b = BytesBuilder(), l = _store[i]!;
    Uint8List f(double v) => (ByteData(4)..setFloat32(0, v, Endian.little)).buffer.asUint8List();
    b
      ..add([1, l.length])
      ..add([for (var k = 0; k < 16; k++) k < _names[i].length ? _names[i].codeUnitAt(k) : 0])
      ..add(f(sys[6] / 10));
    for (final n in l) {
      final id = _specs[n.mod].id;
      b
        ..add([id.length, ...id.codeUnits, (n.on ? 1 : 0) | n.foot << 1, n.values.length])
        ..add([for (final v in n.values) ...f(v)]);
    }
    return b.toBytes();
  }

  void _unpack(int i, Uint8List d) {
    final v = ByteData.sublistView(d), l = <_N>[];
    var p = 22;
    for (var k = 0; k < d[1]; k++) {
      final id = String.fromCharCodes(d, p + 1, p + 1 + d[p]);
      p += 1 + d[p];
      final flags = d[p++], n = d[p++];
      final values = [for (var j = 0; j < n; j++) v.getFloat32(p + 4 * j, Endian.little)];
      p += 4 * n;
      l.add(_N(_next++, _specs.indexWhere((s) => s.id == id), values, on: flags & 1 != 0, foot: flags >> 1 & 3));
    }
    _store[i] = l;
    _names[i] = presetName(d);
    if (_current == i) _changed = true;
  }

  final _incoming = Uint8List(presetMaxBytes);

  void _presets() => _say(Op.isPresets, (w) {
    w
      ..u7(_current + 1)
      ..u7(_changed ? 1 : 0)
      ..u7(24);
    _names.forEach(w.str);
  });
  void _system() => _say(Op.isSystem, (w) => sys.forEach(w.u14));
  void _result(int op, [int e = 0]) => _say(
    Op.isResult,
    (w) => w
      ..u7(op)
      ..u7(e),
  );

  void _meters() {
    if (!_watched) return;
    _k++;
    // a plucked note every 1.2 seconds
    var l = -8 - 34 * ((_k % 30) / 30) + 2 * math.sin(_k * 1.7);
    int db(double v) => (v + 100).clamp(0, 127).round();
    final input = l;
    _say(Op.isNodeMeters, (w) {
      w.u7(_nodes.length);
      for (final n in _nodes) {
        final a = l, gr = _specs[n.mod].category == 'Dynamics';
        var red = 0.0;
        if (n.on && gr) red = math.max(0, (l + 26) * 0.6);
        if (n.on) l += gr ? 5 - red : math.sin(n.id * 2.1) * 3.5;
        w
          ..u7(db(n.on ? a : -100))
          ..u7(db(n.on ? l : -100))
          ..u7((red * 2).round())
          ..u7((n.on && (l > 0 || a > 0) ? 1 : 0) | (gr ? 2 : 0));
      }
    });
    _say(
      Op.isMeters,
      (w) => w
        ..u7(db(input))
        ..u7(0)
        ..u7(db(l - 3))
        ..u7(42)
        ..f32(sys[8] != 0 ? 55 * (1 + 0.006 * math.sin(_k / 25)) : 0),
    );
  }

  void _edited() {
    if (!_changed) {
      _changed = true;
      _presets();
    }
  }

  @override
  void send(Uint8List message) => scheduleMicrotask(() => _command(Reader(message)));

  void _command(Reader r) {
    _N? find() {
      final id = r.u14();
      return _nodes.where((n) => n.id == id).firstOrNull;
    }

    final op = r.op;
    switch (op) {
      case Op.hello:
        _out.add(_hello);
      case Op.describe:
        _about[r.u7()]?.forEach(_out.add);
      case Op.watch:
        if (r.u7() == 0 && _watched) return;
        _watched = true;
        _chain();
        _nodes.forEach(_values);
        _presets();
        _irList();
        _namList();
        _system();
      case Op.set:
        final n = find(), p = r.u7();
        if (n == null) return;
        n.values[p] = r.f32();
        _value(n, p);
        _edited();
      case Op.enable:
        find()?.on = r.u7() != 0;
        _chain();
        _edited();
      case Op.foot:
        find()?.foot = r.u7();
        _chain();
        _edited();
      case Op.insert || Op.duplicate:
        if (_nodes.length >= 16) return _result(op, 65);
        final _N n;
        if (op == Op.insert) {
          final m = r.u7(), at = r.u7();
          n = _N(_next++, m, [for (final p in _specs[m].params) p.def]);
          _nodes.insert(math.min(at, _nodes.length), n);
        } else {
          final o = find()!;
          n = o.copy(_next++);
          _nodes.insert(_nodes.indexOf(o) + 1, n);
        }
        _result(op);
        _chain();
        _values(n);
        _edited();
      case Op.remove:
        _nodes.remove(find());
        _result(op);
        _chain();
        _edited();
      case Op.move:
        final n = find()!;
        _nodes.remove(n);
        _nodes.insert(r.u7(), n);
        _result(op);
        _chain();
        _edited();
      case Op.load:
        final i = r.u7();
        if (!_store.containsKey(i)) return _result(op, 73);
        _nodes = [for (final n in _store[i]!) n.copy(_next++)];
        _current = i;
        _changed = false;
        _result(op);
        _chain();
        _nodes.forEach(_values);
        _presets();
      case Op.save:
        final i = r.u7();
        _names[i] = r.str();
        _store[i] = [for (final n in _nodes) n.copy(n.id)];
        _current = i;
        _changed = false;
        _result(op);
        _presets();
      case Op.erase:
        final i = r.u7();
        _names[i] = '';
        _store.remove(i);
        if (_current == i) _current = -1;
        _result(op);
        _presets();
      case Op.irBegin || Op.namBegin:
        _pieces.clear();
        _result(op);
      case Op.irPiece:
        _pieces.add(r.u7());
        _result(op);
      case Op.namPiece:
        _pieces.add(r.u14());
        _result(op);
      case Op.namSave:
        final i = r.u7();
        if (_pieces.length != (namWeights / 11).ceil()) return _result(op, 66);
        _nams[i] = r.str();
        _result(op);
        _namList();
      case Op.namErase:
        _nams[r.u7()] = '';
        _result(op);
        _namList();
      case Op.irSave:
        final i = r.u7();
        if (_pieces.length * 18 != irLength) return _result(op, 66);
        _irs[8 + i] = r.str();
        _result(op);
        _irList();
      case Op.irErase:
        _irs[8 + r.u7()] = '';
        _result(op);
        _irList();
      case Op.presetRead:
        final i = r.u7(), at = r.u14(), d = _store.containsKey(i) ? _pack(i) : Uint8List(0);
        _say(
          Op.isPreset,
          (w) => w
            ..u7(i)
            ..u14(d.length)
            ..u14(at)
            ..bytes(d.skip(at).take(420).toList()),
        );
      case Op.presetPiece:
        _incoming.setAll(r.u14(), r.bytes());
        _result(op);
      case Op.presetStore:
        final i = r.u7(), d = Uint8List.sublistView(_incoming, 0, r.u14());
        if (r.u32() != checksum(d)) return _result(op, 66);
        _unpack(i, d);
        _result(op);
        _presets();
      case Op.system:
        final k = r.u7();
        sys[k] = r.u14();
        _system();
    }
  }

  @override
  void dispose() {
    _timer.cancel();
    _out.close();
    connected.dispose();
  }
}
