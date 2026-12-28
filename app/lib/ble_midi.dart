/// MIDI as Bluetooth LE carries it: every packet begins with the upper bits of a
/// time stamp, and the lower ones stand before each status byte. A long SysEx
/// goes on in the next packet, there without a second time stamp.
library;

import 'dart:typed_data';

/// Packs one whole SysEx into packets of at most [max] bytes.
List<Uint8List> blePackets(Uint8List sysex, int max) {
  assert(sysex.first == 0xF0 && sysex.last == 0xF7 && max >= 5);
  final out = <Uint8List>[];
  var b = <int>[0x80, 0x80, 0xF0];
  for (final v in sysex.skip(1)) {
    final need = v == 0xF7 ? 2 : 1;
    if (b.length + need > max) {
      out.add(Uint8List.fromList(b));
      b = [0x80];
    }
    if (v == 0xF7) b.add(0x80);
    b.add(v);
  }
  out.add(Uint8List.fromList(b));
  return out;
}

/// Takes the time stamps out again. Good for SysEx, the only thing the app reads.
/// The pedal's chip begins every packet with a second time stamp, also where a
/// SysEx only goes on; so 80 80 80 F7 may be: header, stamp, stamp, end.
class BleMidiReader {
  bool _in = false;

  void reset() => _in = false;

  Uint8List feed(Uint8List p) {
    final out = BytesBuilder(copy: false);
    if (p.isEmpty || p[0] < 0x80) return Uint8List(0);
    for (var i = 1; i < p.length; i++) {
      final v = p[i], last = i + 1 == p.length, next = last ? 0 : p[i + 1];
      if (v < 0x80) {
        if (_in) out.addByte(v);
      } else if (next == 0xF0 || (_in && next == 0xF7)) {
        out.addByte(next);
        _in = next == 0xF0;
        i++;
      } else if (next >= 0xF8) {
        i++; // clock and such may come anywhere
      } else if (_in && v == 0xF7 && last) {
        out.addByte(v); // some senders leave the time stamp out
        _in = false;
      }
      // anything else is a stamp of its own, or a message that is no SysEx
    }
    return out.takeBytes();
  }
}
