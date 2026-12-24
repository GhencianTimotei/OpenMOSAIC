/// Reads a Neural Amp Modeler capture (.nam), as the pedal wants it.
library;

import 'dart:convert';
import 'dart:typed_data';

/// Weights of the only network that is small enough for the pedal, "A2 Lite".
/// Every A2 file has it besides the full one. openmosaic/include/om_nam.h.
const namWeights = 1871;
const _steps = [1, 3, 7, 17, 41, 101, 239];
final _dilations = [..._steps, ..._steps, 1, 13, ..._steps];
final _taps = [for (var i = 0; i < 23; i++) i == 14 || i == 15 ? 15 : 6];

/// Throws a [FormatException] whose message is meant for the player.
Float32List weightsFromNam(Uint8List file) {
  final Object? j;
  try {
    j = jsonDecode(utf8.decode(file, allowMalformed: true));
  } on FormatException {
    throw const FormatException('This is not a NAM capture');
  }
  if (j is! Map || j['architecture'] is! String) throw const FormatException('This is not a NAM capture');
  final m = _small(j, 0);
  if (m == null) throw const FormatException('This capture is too large for the pedal. Look for an "A2" version of it: those contain a small one');
  final rate = m['sample_rate'] ?? j['sample_rate'];
  if (rate is num && rate != 48000) throw FormatException('This capture is made for ${rate.round()} Hz. The pedal needs 48000 Hz');
  final w = m['weights'] as List, out = Float32List(namWeights);
  for (final (i, v) in w.indexed) {
    if (v is! num || !(v.abs() < 1000)) throw const FormatException('This capture is damaged');
    out[i] = v.toDouble();
  }
  return out;
}

bool _same(Object? a, List<int> b) => a is List && a.length == b.length && b.indexed.every((e) => a[e.$1] == e.$2);

/// The network the pedal can play, wherever it is in the file.
Map<Object?, Object?>? _small(Object? m, int depth) {
  if (m is! Map || depth > 4) return null;
  final c = m['config'];
  if (c is! Map) return null;
  if (m['architecture'] == 'SlimmableContainer') {
    for (final s in c['submodels'] is List ? c['submodels'] as List : const []) {
      final f = _small(s is Map ? s['model'] : null, depth + 1);
      if (f != null) return f;
    }
    return null;
  }
  final layers = c['layers'], w = m['weights'];
  if (m['architecture'] != 'WaveNet' || layers is! List || layers.length != 1 || w is! List || w.length != namWeights) return null;
  final l = layers.first;
  if (l is! Map || l['channels'] != 3 || !_same(l['dilations'], _dilations) || !_same(l['kernel_sizes'], _taps)) return null;
  final a = l['activation'], list = a is List ? a : [a];
  return list.every((a) => a is Map ? a['type'] == 'LeakyReLU' && (a['negative_slope'] ?? 0.01) == 0.01 : a == 'LeakyReLU') ? m : null;
}
