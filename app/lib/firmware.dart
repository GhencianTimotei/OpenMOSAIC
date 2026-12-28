/// Firmware files (.itb), and writing them to the pedal.
library;

import 'dart:async';
import 'dart:convert';

import 'package:flutter/services.dart';

import 'transport.dart';

/// A firmware file that was checked. It is a "flattened image tree": a header
/// that describes one or more parts and has the checksum of each, then the parts.
class Firmware {
  Firmware._(this.bytes, this.built);
  final Uint8List bytes;
  final DateTime built;

  /// Beyond it are the player's impulse responses, captures and presets.
  static const maxBytes = 753664;
  static const _start = 0x30040000;

  String get day => built.toLocal().toIso8601String().substring(0, 16).replaceFirst('T', ' ');

  static Firmware parse(Uint8List f) {
    if (f.length < 64 || ByteData.sublistView(f).getUint32(0) != 0xD00DFEED) throw const FormatException('This is not a firmware file for the pedal');
    const damaged = FormatException('This firmware file is damaged or not complete. Download it again.');
    if (f.length > maxBytes) throw const FormatException('This firmware is too large. It would overwrite your impulse responses.');
    final Map<String, Uint8List> p;
    final int header;
    try {
      header = (ByteData.sublistView(f).getUint32(4) + 3) & ~3;
      p = _properties(f);
    } on RangeError {
      throw damaged;
    }
    int number(String key) => switch (p[key]) {
      final v? when v.length == 4 => ByteData.sublistView(v).getUint32(0),
      _ => throw damaged,
    };
    String text(String key) => latin1.decode(p[key] ?? const []).replaceAll('\x00', '');
    final parts = {
      for (final k in p.keys)
        if (RegExp(r'^/images/([^/]+)/data-size$').firstMatch(k) case final m?) m[1]!,
    };
    final first = text('/configurations/${text('/configurations/default')}/firmware');
    // the bootloader needs all of these
    if (!parts.contains(first) || text('/images/version').isEmpty) throw damaged;
    for (final part in parts) {
      final at = header + number('/images/$part/data-offset'), size = number('/images/$part/data-size');
      if (size == 0 || at + size > f.length) throw damaged;
      int? sum;
      var md5 = false;
      for (final h in ['hash-1', 'hash-2']) {
        final a = text('/images/$part/$h/algo');
        if (a == 'crc32') sum = number('/images/$part/$h/value');
        if (a == 'md5') md5 = p['/images/$part/$h/value']?.length == 16;
      }
      if (sum == null || !md5 || crc32(Uint8List.sublistView(f, at, at + size)) != sum) throw damaged;
    }
    if (number('/images/$first/load') != _start || !_contains(f, '=== OpenMOSAIC ready ===')) {
      throw const FormatException('This is not OpenMOSAIC firmware. For the original firmware use ToneCommand.');
    }
    return Firmware._(f, DateTime.fromMillisecondsSinceEpoch(number('/timestamp') * 1000, isUtc: true));
  }

  static bool _contains(Uint8List f, String s) {
    final c = s.codeUnits;
    outer:
    for (var i = f.indexOf(c.first); i >= 0 && i + c.length <= f.length; i = f.indexOf(c.first, i + 1)) {
      for (var k = 1; k < c.length; k++) {
        if (f[i + k] != c[k]) continue outer;
      }
      return true;
    }
    return false;
  }

  static Map<String, Uint8List> _properties(Uint8List f) {
    final d = ByteData.sublistView(f), out = <String, Uint8List>{}, path = <String>[];
    final strings = d.getUint32(12);
    var p = d.getUint32(8);
    String name(int at) => latin1.decode(Uint8List.sublistView(f, at, f.indexOf(0, at)));
    for (;;) {
      final t = d.getUint32(p);
      p += 4;
      switch (t) {
        case 1:
          final n = name(p);
          path.add(n);
          p = (p + n.length + 4) & ~3;
        case 2:
          if (path.isEmpty) throw RangeError('tree');
          path.removeLast();
        case 3:
          final n = d.getUint32(p), k = name(strings + d.getUint32(p + 4));
          p += 8;
          out['${path.join('/')}/$k'] = Uint8List.sublistView(f, p, p + n);
          p = (p + n + 3) & ~3;
        case 4:
          break;
        case 9:
          return out;
        default:
          throw RangeError('tree');
      }
    }
  }
}

int crc32(Uint8List d) {
  var c = 0xFFFFFFFF;
  for (final b in d) {
    c = _crc[(c ^ b) & 0xFF] ^ c >> 8;
  }
  return c ^ 0xFFFFFFFF;
}

final _crc = List.generate(256, (n) {
  for (var k = 0; k < 8; k++) {
    n = n.isOdd ? 0xEDB88320 ^ n >> 1 : n >> 1;
  }
  return n;
}, growable: false);

enum FlashStep { waiting, writing, checking, starting }

/// Puts firmware on the pedal: asks it to go to update mode, writes, checks and
/// starts it. If something goes wrong, the pedal stays in update mode.
class Flasher {
  Flasher(this.transport, {this.patience = const Duration(seconds: 40)});
  final Transport transport;
  final Duration patience;
  static const _usb = MethodChannel('mosaic/dfu');

  /// Bluetooth may stay connected while the pedal is being updated, so it says nothing.
  bool get _cable => transport.connected.value && !transport.isWireless;
  static const _enter = [0xF0, 0x7D, 0x44, 0x46, 0x55, 0x01, 0xF7];

  /// The pedal is in update mode: on purpose, or because it could not start.
  static Future<bool> waiting() async {
    try {
      return await _usb.invokeMethod<bool>('present') ?? false;
    } on MissingPluginException {
      return false;
    }
  }

  Future<void> run(Firmware f, void Function(FlashStep step, double? part) say) async {
    say(FlashStep.waiting, null);
    if (!await waiting()) {
      if (_cable) transport.send(Uint8List.fromList(_enter));
      if (!await _until(waiting)) {
        throw const FormatException('The pedal did not go to update mode. Nothing was changed. On the pedal, choose System > Firmware update, then try again.');
      }
      await Future<void>.delayed(const Duration(seconds: 1));
    }
    _usb.setMethodCallHandler((c) async {
      if (c.method != 'progress') return;
      if (c.arguments case [final String what, final double part]) say(what == 'write' ? FlashStep.writing : FlashStep.checking, part);
    });
    try {
      for (var again = false; ; again = true) {
        try {
          await _usb.invokeMethod<void>('write', f.bytes);
          break;
        } on PlatformException catch (e) {
          if (!again && await waiting()) continue;
          throw FormatException(
            '${e.message ?? 'Writing failed.'} The pedal is not damaged: it stays in update mode, or goes back to it. Check the cable and update again.',
          );
        }
      }
    } finally {
      _usb.setMethodCallHandler(null);
    }
    say(FlashStep.starting, null);
    if (!await _until(() async => _cable)) {
      throw const FormatException(
        'The firmware was written and checked, but the pedal has not come back yet. If it can\'t start, it returns to update mode by itself after three tries; then update again.',
      );
    }
  }

  Future<bool> _until(Future<bool> Function() there) async {
    for (var t = Duration.zero; t < patience; t += const Duration(milliseconds: 250)) {
      if (await there()) return true;
      await Future<void>.delayed(const Duration(milliseconds: 250));
    }
    return false;
  }
}
