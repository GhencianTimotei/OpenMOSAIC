#!/usr/bin/env python3
"""Renews assets/demo.txt after modules changed: descriptions from the connected
pedal, the chain that is in the file already."""
import os, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(here, "..", "..", "openmosaic", "tools"))
from pedal import Pedal, _s
raw = {}
class Recorder(Pedal):
    def _msg(self, op, b):
        if op in (0x41, 0x42, 0x43): raw[(op, *(b[:op - 0x41]))] = bytes([0xF0, 0x7D, 0x4F, 0x4D, op]) + b + b"\xf7"
        super()._msg(op, b)
p = Recorder(); path = os.path.join(here, "..", "assets", "demo.txt"); old = [bytes.fromhex(l) for l in open(path).read().split()]
was = {m[5]: _s(m, 6)[0] for m in old if m[4] == 0x42}; now = {m[0]: i for i, m in p.mods.items()}; out = [raw[(0x41,)]]
for i in sorted(p.mods): out.append(raw[0x42, i]); out += [raw[0x43, i, k] for k in range(p.mods[i][2])]
for m in old:
    if m[4] == 0x44:
        m = bytearray(m)
        for k in range(m[5]): m[8 + 6 * k] = now[was[m[8 + 6 * k]]]
    if m[4] in (0x44, 0x46): out.append(bytes(m))
open(path, "w").write("".join(m.hex() + "\n" for m in out)); print(len(p.mods), "modules")
