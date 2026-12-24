/// Reads an impulse response from a WAV file, as the pedal wants it.
library;

import 'dart:math' as math;
import 'dart:typed_data';

/// Samples the pedal keeps: 42 ms at 48 kHz.
const irLength = 2016;
const _rate = 48000;

/// Throws a [FormatException] whose message is meant for the player.
Int16List impulseFromWav(Uint8List file) {
  final (samples, rate) = _read(file);
  if (samples.length > 10 * rate) throw const FormatException('This is a recording, not an impulse response: it is longer than 10 seconds');
  var peak = 0.0;
  for (final v in samples) {
    peak = math.max(peak, v.abs());
  }
  if (!(peak > 1e-6) || !peak.isFinite) throw const FormatException('This file is silent');
  // what comes before the sound would only delay it
  final first = math.max(0, samples.indexWhere((v) => v.abs() > peak * 0.02) - 4);
  final out = _resample(samples, first, rate);
  const fade = 400;
  peak = 0;
  for (var i = 0; i < irLength; i++) {
    final k = i - (irLength - fade);
    if (k > 0) out[i] *= 0.5 + 0.5 * math.cos(math.pi * k / fade);
    peak = math.max(peak, out[i].abs());
  }
  if (!(peak > 0)) throw const FormatException('This file is silent');
  return Int16List.fromList([for (final v in out) (v / peak * 32000).round()]);
}

/// The first channel, and the sample rate.
(Float64List, int) _read(Uint8List f) {
  final d = ByteData.sublistView(f);
  String tag(int p) => String.fromCharCodes(f, p, p + 4);
  if (f.length < 12 || tag(0) != 'RIFF' || tag(8) != 'WAVE') throw const FormatException('This is not a WAV file');
  int? code, channels, rate, bits, step;
  for (var p = 12; p + 8 <= f.length;) {
    final name = tag(p), start = p + 8, size = math.min(d.getUint32(p + 4, Endian.little), f.length - start);
    if (name == 'fmt ' && size >= 16) {
      code = d.getUint16(start, Endian.little);
      channels = d.getUint16(start + 2, Endian.little);
      rate = d.getUint32(start + 4, Endian.little);
      step = d.getUint16(start + 12, Endian.little);
      bits = d.getUint16(start + 14, Endian.little);
      if (code == 0xFFFE && size >= 26) code = d.getUint16(start + 24, Endian.little);
    } else if (name == 'data') {
      if (code == null || step == null || channels! < 1 || step != channels * (bits! ~/ 8) || rate! < 8000 || rate > 400000) break;
      final double Function(int) at = switch ((code, bits)) {
        (1, 16) => (o) => d.getInt16(o, Endian.little) / 32768,
        (1, 24) => (o) => (d.getUint16(o, Endian.little) | d.getInt8(o + 2) << 16) / 8388608,
        (1, 32) => (o) => d.getInt32(o, Endian.little) / 2147483648,
        (3, 32) => (o) => d.getFloat32(o, Endian.little),
        (3, 64) => (o) => d.getFloat64(o, Endian.little),
        _ => throw FormatException('This kind of WAV file is not supported ($bits bit, type $code)'),
      };
      final n = size ~/ step;
      if (n == 0) break;
      return (Float64List.fromList([for (var i = 0; i < n; i++) at(start + i * step)]), rate);
    }
    p = start + size + (size & 1);
  }
  throw const FormatException('This WAV file is damaged');
}

/// [irLength] samples at 48 kHz from [first] on, through a windowed sinc.
Float64List _resample(Float64List x, int first, int rate) {
  final out = Float64List(irLength);
  if (rate == _rate) {
    for (var i = 0; i < irLength && first + i < x.length; i++) {
      out[i] = x[first + i];
    }
    return out;
  }
  final cut = math.min(1.0, _rate / rate) * 0.98, half = (32 / cut).ceil();
  for (var i = 0; i < irLength; i++) {
    final t = first + i * rate / _rate, m = t.floor();
    var sum = 0.0;
    for (var k = math.max(0, m - half + 1); k <= math.min(x.length - 1, m + half); k++) {
      final u = t - k, a = math.pi * u * cut;
      final w = 0.5 + 0.5 * math.cos(math.pi * u / half);
      sum += x[k] * w * (a.abs() < 1e-9 ? cut : math.sin(a) / a * cut);
    }
    out[i] = sum;
  }
  return out;
}
