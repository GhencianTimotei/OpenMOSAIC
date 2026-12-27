/// All presets of a pedal in one file. Each is kept byte for byte as the pedal
/// stores it, so nothing is lost, not even modules this app has never heard of.
library;

import 'dart:convert';
import 'dart:typed_data';

const presetPlaces = 24, presetMaxBytes = 1344;

/// The name inside a stored preset.
String presetName(Uint8List d) => String.fromCharCodes(d.skip(2).take(16).takeWhile((c) => c != 0));

int checksum(Uint8List d) => d.fold(0x811C9DC5, (h, b) => ((h ^ b) * 16777619) & 0xFFFFFFFF);

class Backup {
  Backup(this.presets, [this.date]);
  static const _format = 'OpenMOSAIC presets';

  /// By place, from 0.
  final Map<int, Uint8List> presets;
  final DateTime? date;

  String get day => date == null ? '' : date!.toIso8601String().substring(0, 10);

  Uint8List encode() => utf8.encode(
    const JsonEncoder.withIndent('  ').convert({
      'format': _format,
      'version': 1,
      'date': date?.toIso8601String(),
      'presets': [
        for (final e in presets.entries) {'place': e.key + 1, 'name': presetName(e.value), 'check': checksum(e.value), 'data': base64.encode(e.value)},
      ],
    }),
  );

  static Backup parse(Uint8List file) {
    const damaged = FormatException('This backup is damaged. Nothing was changed on the pedal.');
    final Object? j;
    try {
      j = jsonDecode(utf8.decode(file));
    } on FormatException {
      throw const FormatException('This is not a complete backup of presets');
    }
    if (j is! Map || j['format'] != _format) throw const FormatException('This is not a backup of presets');
    if (j['version'] != 1) throw const FormatException('This backup was made by a newer app. Update the app first.');
    final list = j['presets'], out = <int, Uint8List>{};
    if (list is! List) throw damaged;
    for (final e in list) {
      if (e is! Map || e['place'] is! int || e['data'] is! String) throw damaged;
      final place = (e['place'] as int) - 1;
      final Uint8List d;
      try {
        d = base64.decode(e['data'] as String);
      } on FormatException {
        throw damaged;
      }
      if (place < 0 || place >= presetPlaces || out.containsKey(place)) throw damaged;
      if (d.length < 22 || d.length > presetMaxBytes || checksum(d) != e['check']) throw damaged;
      out[place] = d;
    }
    if (out.isEmpty) throw const FormatException('This backup has no presets in it');
    final date = j['date'];
    return Backup(out, date is String ? DateTime.tryParse(date) : null);
  }
}
