/// The messages between app and pedal. The format is described in
/// openmosaic/include/om_remote.h; keep both in step.
library;

import 'dart:math' as math;
import 'dart:typed_data';

const protocolVersion = 1;

abstract final class Op {
  static const hello = 0x01, describe = 0x02, watch = 0x03;
  static const set = 0x10, enable = 0x11, insert = 0x12, remove = 0x13, move = 0x14, foot = 0x15, duplicate = 0x16;
  static const load = 0x20, save = 0x21, erase = 0x22, system = 0x28;
  static const irBegin = 0x30, irPiece = 0x31, irSave = 0x32, irErase = 0x33, isIrs = 0x51;
  static const namBegin = 0x34, namPiece = 0x35, namSave = 0x36, namErase = 0x37, isNams = 0x52;
  static const presetRead = 0x38, presetPiece = 0x39, presetStore = 0x3A, isPreset = 0x53;
  static const isHello = 0x41, isModule = 0x42, isParam = 0x43, isChain = 0x44, isValue = 0x46, isResult = 0x47;
  static const isPresets = 0x50, isSystem = 0x58, isNodeMeters = 0x5E, isMeters = 0x5F;
}

/// Pedal settings, in the order of OM_R_...
enum Sys { volume, input, usb, foot, bluetooth, bluetoothVolume, tempo, bypass, tuner, battery, power, bluetoothState }

class Writer {
  final _b = BytesBuilder();
  Writer(int op) {
    _b.add([0xF0, 0x7D, 0x4F, 0x4D, op]);
  }
  void u7(int v) => _b.addByte(v & 0x7F);
  void u14(int v) {
    u7(v);
    u7(v >> 7);
  }

  void f32(double v) {
    var bits = (ByteData(4)..setFloat32(0, v)).getUint32(0);
    for (var i = 0; i < 5; i++, bits >>= 7) {
      u7(bits);
    }
  }

  void u32(int v) {
    for (var i = 0; i < 5; i++, v >>= 7) {
      u7(v);
    }
  }

  /// Groups of 7: their top bits first, then the rest of each.
  void bytes(List<int> d) {
    for (var i = 0; i < d.length; i += 7) {
      final g = d.skip(i).take(7).toList();
      var top = 0;
      for (final (k, b) in g.indexed) {
        top |= (b >> 7) << k;
      }
      u7(top);
      g.forEach(u7);
    }
  }

  void str(String s) {
    final c = [for (final x in s.codeUnits) x < 0x20 || x > 0x7E ? 0x3F : x];
    u7(c.length);
    c.forEach(u7);
  }

  Uint8List done() {
    _b.addByte(0xF7);
    return _b.toBytes();
  }
}

class Reader {
  Reader(this._d, [this._p = 5]);
  final Uint8List _d;
  int _p;
  int get op => _d[4];
  Uint8List get message => _d;
  bool get atEnd => _p >= _d.length - 1;
  int u7() => _p < _d.length - 1 ? _d[_p++] : throw const FormatException('message too short');
  int u14() => u7() | u7() << 7;
  int u32() {
    var v = 0;
    for (var i = 0; i < 5; i++) {
      v |= u7() << (7 * i);
    }
    return v & 0xFFFFFFFF;
  }

  double f32() {
    var v = 0;
    for (var i = 0; i < 5; i++) {
      v |= u7() << (7 * i);
    }
    return (ByteData(4)..setUint32(0, v & 0xFFFFFFFF)).getFloat32(0);
  }

  /// All the bytes that are left.
  Uint8List bytes() {
    final out = BytesBuilder();
    while (_p < _d.length - 1) {
      final top = u7();
      for (var k = 0; k < 7 && _p < _d.length - 1; k++) {
        out.addByte(u7() | (top >> k & 1) << 7);
      }
    }
    return out.toBytes();
  }

  String str() => String.fromCharCodes([for (var n = u7(); n > 0; n--) u7()]);

  static bool ours(Uint8List m) => m.length >= 6 && m[0] == 0xF0 && m[1] == 0x7D && m[2] == 0x4F && m[3] == 0x4D && m.last == 0xF7;
}

/// Puts SysEx messages back together from the pieces the system delivers.
class SysexAssembler {
  final _b = <int>[];
  bool _in = false;
  Iterable<Uint8List> feed(List<int> data) sync* {
    for (final x in data) {
      if (x >= 0xF8) continue;
      if (x == 0xF0) {
        _b.clear();
        _in = true;
      }
      if (!_in) continue;
      if (x > 0x7F && x != 0xF0 && x != 0xF7) {
        _in = false;
        continue;
      }
      _b.add(x);
      if (x == 0xF7) {
        _in = false;
        yield Uint8List.fromList(_b);
      }
    }
  }

  void reset() => _in = false;
}

enum ParamType { linear, log, integer, toggle, choice }

class ParamSpec {
  ParamSpec(this.index, this.type, this.min, this.max, this.def, this.name, this.unit, this.labels);
  final int index;
  final ParamType type;
  final double min, max, def;
  final String name, unit;
  final List<String> labels;

  bool get stepped => type.index >= ParamType.integer.index;

  double toNorm(double v) {
    if (max <= min) return 0;
    v = v.clamp(min, max);
    if (type == ParamType.log && min > 0) return math.log(v / min) / math.log(max / min);
    return (v - min) / (max - min);
  }

  double fromNorm(double n) {
    n = n.clamp(0.0, 1.0);
    if (type == ParamType.log && min > 0) return min * math.pow(max / min, n);
    final v = min + n * (max - min);
    return stepped ? v.roundToDouble() : v;
  }

  /// As om_engine_text() does it; modules with their own wording are only known to the pedal.
  String format(double v) {
    if (type == ParamType.choice && labels.isNotEmpty) return labels[(v - min).round().clamp(0, labels.length - 1)];
    if (type == ParamType.toggle) return v >= 0.5 ? 'On' : 'Off';
    final u = unit.isEmpty || unit == '%' ? unit : ' $unit';
    if (type == ParamType.integer || v.abs() >= 100) return '${v.round()}$u';
    return '${v.toStringAsFixed(max - min > 20 ? 1 : 2)}$u';
  }

  /// Typed by hand: "1.2k", "-6 dB", "380". Null if it is no number.
  double? parse(String s) {
    final m = RegExp(r'^\s*([-+]?\d*[.,]?\d+)\s*(k?)', caseSensitive: false).firstMatch(s);
    final v = m == null ? null : double.tryParse(m[1]!.replaceAll(',', '.'));
    return v == null ? null : (v * (m![2]!.isEmpty ? 1 : 1000)).clamp(min, max);
  }
}

class ModuleSpec {
  ModuleSpec(this.index, this.id, this.name, this.category, this.paramCount);
  final int index, paramCount;
  final String id, name, category;
  final params = <ParamSpec>[];
  bool get complete => params.length == paramCount;
}

/// Preset numbers as printed on the pedal: 1A, 1B, 1C, 2A ...
String presetId(int i) => '${i ~/ 3 + 1}${'ABC'[i % 3]}';
