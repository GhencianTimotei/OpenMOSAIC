#!/usr/bin/env python3
"""Makes the built-in cabinets, src/engine/om_irs.c.
Not recordings: each is calculated from what shapes the sound of a cabinet. The
box and the speakers' resonance set the low end, the cone its peaks and where it
stops, a horn adds the top, and the speakers further from the microphone arrive
later and weaker, which gives the typical notches."""
import os, numpy as np
SR, N, LEN = 48000, 16384, 1008
f = np.fft.rfftfreq(N, 1 / SR); s = 2j * np.pi * np.maximum(f, 1e-3)
def w(hz): return 2 * np.pi * hz
def hp(hz, q): return s ** 2 / (s ** 2 + s * w(hz) / q + w(hz) ** 2)
def lp(hz, q): return w(hz) ** 2 / (s ** 2 + s * w(hz) / q + w(hz) ** 2)
def pk(hz, q, db): a = 10 ** (db / 40); return (s ** 2 + s * w(hz) * a / q + w(hz) ** 2) / (s ** 2 + s * w(hz) / (a * q) + w(hz) ** 2)
def cabinet(box, body, cone, top, speakers, mic, horn=None, room=0.0):
    """box = (Hz, Q); body, cone = peaks (Hz, Q, dB); top = (Hz, steepness 1-2)
    speakers = (columns, rows, inches between centres); mic = (inches off centre, inches away)"""
    h = hp(*box)
    for p in body + cone: h = h * pk(*p)
    h = h * lp(top[0], .75) * (lp(top[0] * 1.25, .6) if top[1] > 1 else 1)
    cols, rows, d = speakers; out = 0; r0 = np.hypot(*mic)
    for c in range(cols):
        for r in range(rows):
            x, y = c * d - mic[0], r * d; dist = np.sqrt(x * x + y * y + mic[1] ** 2); off = np.hypot(x, y) / dist
            hf = 1 / (1 + 1j * f / (9000 * (1.02 - off) ** 1.5))         # the cone beams: less treble to the side
            out = out + h * hf * (r0 / dist) ** 1.3 * np.exp(-s * (dist - r0) * .0254 / 343)
    if horn: out = out + horn[1] * hp(horn[0], .7) * lp(9500, .7) * np.exp(-s * 3e-4)
    if room: out = out * (1 + room * np.exp(-s * 4.6e-3) / (1 + 1j * f / 1500))         # floor
    y = np.fft.irfft(out, N)[:LEN]; k = LEN // 4; y[-k:] *= .5 + .5 * np.cos(np.pi * np.arange(k) / k)
    return np.round(y / abs(y).max() * 32000).astype(int)
CABS = [       # saved in presets by number: only ever add at the end
    ("8x10 Classic", cabinet((52, .75), [(110, .9, 2.5), (420, .8, -3)], [(1500, 1.4, 3), (2800, 2, 5)], (4600, 2), (2, 4, 10.5), (1.5, 5), room=.12)),
    ("8x10 Dark",    cabinet((50, .8), [(95, .9, 3), (500, .8, -2)], [(1100, 1.2, 2), (2300, 2, 2)], (2900, 2), (2, 4, 10.5), (4, 9), room=.18)),
    ("4x10 + Horn",  cabinet((46, .85), [(85, 1, 2), (380, .8, -3)], [(1800, 1.5, 2), (3200, 2, 3)], (5200, 1), (2, 2, 11), (2, 8), horn=(3800, .35), room=.08)),
    ("2x12 Modern",  cabinet((42, .8), [(75, 1, 2), (300, .8, -2)], [(1200, 1.3, 1.5), (2600, 1.8, 3)], (4300, 1), (1, 2, 13), (2, 8), horn=(4200, .3))),
    ("1x15 Vintage", cabinet((44, .95), [(80, 1, 3.5), (260, .9, 1.5)], [(900, 1.2, 2), (1700, 1.8, 3)], (2300, 2), (1, 1, 0), (3, 6), room=.1)),
    ("1x12 Studio",  cabinet((40, .7), [(400, .7, -2)], [(2200, 1.5, 2.5)], (5000, 1), (1, 1, 0), (1.5, 4))),
    ("4x12 Guitar",  cabinet((85, 1.0), [(120, 1.1, 4), (430, .8, -3)], [(1400, 1.6, 2), (2700, 1.8, 6), (3900, 3, 3)], (4700, 2), (2, 2, 12.5), (2, 2.5))),
    ("1x12 Open",    cabinet((95, .8), [(170, 1, 2), (380, .9, -2)], [(2400, 1.8, 5), (3600, 2.5, 3)], (5100, 2), (1, 1, 0), (1.5, 3), room=.1)),
]
if __name__ == "__main__":
    out = os.path.join(os.path.dirname(__file__), "..", "src", "engine", "om_irs.c")
    with open(out, "w") as o:
        o.write('/* Made by tools/make_irs.py, do not edit. */\n#include "om_ir.h"\n')
        for i, (n, y) in enumerate(CABS):
            o.write(f"static const int16_t ir{i}[{LEN}] = {{       /* {n} */\n")
            for k in range(0, LEN, 24): o.write(",".join(map(str, y[k:k + 24])) + ",\n")
            o.write("};\n")
        o.write("const om_ir_builtin_t om_irs[OM_IR_BUILTIN] = {\n" + "".join(f'    {{ "{n}", ir{i}, {LEN} }},\n' for i, (n, _) in enumerate(CABS)) + "};\n")
    for n, y in CABS:
        H = 20 * np.log10(abs(np.fft.rfft(y, 48000)) + 1e-9); H -= H[60:1000].mean()
        print(f"{n:13}", " ".join(f"{int(np.round(H[int(z * .94):int(z * 1.06) + 1].mean())):+4d}" for z in (31, 41, 55, 82, 110, 165, 250, 400, 600, 900, 1300, 1800, 2500, 3500, 5000, 7000, 10000)), " end", abs(y[-260:]).max())
