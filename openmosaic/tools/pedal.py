#!/usr/bin/env python3
"""Talks to the pedal over USB from macOS, app protocol (include/om_remote.h).
  pedal.py show            what is on the pedal now: presets, chain, settings
  pedal.py irs             impulse responses
  pedal.py ir <file.wav> <place 1-8> [name]      loads one (needs numpy)
  pedal.py nams            captures (.nam)
  pedal.py nam <file.nam> <place 1-8> [name]     loads one, "A2" files only
"""
import ctypes as C, ctypes.util as U, json, struct, sys, threading, time

def _f(v): return bytes(struct.unpack("<I", struct.pack("<f", v))[0] >> 7 * i & 127 for i in range(5))
def _uf(b): return struct.unpack("<f", struct.pack("<I", sum(x << 7 * i for i, x in enumerate(b)) & 0xFFFFFFFF))[0]
def _s(b, p): return b[p + 1:p + 1 + b[p]].decode(), p + 1 + b[p]

class Pedal:
    def __init__(self):
        cm = self.cm = C.CDLL(U.find_library("CoreMIDI")); cf = C.CDLL(U.find_library("CoreFoundation"))
        cf.CFStringCreateWithCString.restype = C.c_void_p; cf.CFStringCreateWithCString.argtypes = [C.c_void_p, C.c_char_p, C.c_uint32]
        cf.CFStringGetCString.argtypes = [C.c_void_p, C.c_char_p, C.c_long, C.c_uint32]
        S = lambda s: cf.CFStringCreateWithCString(None, s.encode(), 0x08000100)
        for f in ("MIDIGetSource", "MIDIGetDestination"): getattr(cm, f).argtypes = [C.c_ulong]; getattr(cm, f).restype = C.c_uint32
        cm.MIDIGetNumberOfSources.restype = cm.MIDIGetNumberOfDestinations.restype = C.c_ulong
        cm.MIDIObjectGetStringProperty.argtypes = [C.c_uint32, C.c_void_p, C.POINTER(C.c_void_p)]
        key = C.c_void_p.in_dll(cm, "kMIDIPropertyDisplayName")
        def name(e):
            p = C.c_void_p(); cm.MIDIObjectGetStringProperty(e, key, C.byref(p)); b = C.create_string_buffer(200)
            if p.value: cf.CFStringGetCString(p.value, b, 200, 0x08000100)
            return b.value.decode()
        src = [e for e in map(cm.MIDIGetSource, range(cm.MIDIGetNumberOfSources())) if name(e) == "Mosaic"]
        dst = [e for e in map(cm.MIDIGetDestination, range(cm.MIDIGetNumberOfDestinations())) if name(e) == "Mosaic"]
        if not src or not dst: sys.exit("The pedal is not connected by USB, or is off.")
        self.dst = dst[0]; self.buf = bytearray()
        self.mods = {}; self.params = {}; self.chain = []; self.values = {}; self.texts = {}; self.presets = None; self.sys = None; self.answers = []; self.hello = None; self.load = 0; self.irs = self.nams = None
        self.cb = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_void_p)(self._read)
        cl = C.c_uint32(); ip = C.c_uint32(); self.op = C.c_uint32()
        cm.MIDIClientCreate.argtypes = [C.c_void_p] * 4; cm.MIDIClientCreate(S("presets"), None, None, C.byref(cl))
        cm.MIDIInputPortCreate.argtypes = [C.c_uint32] + [C.c_void_p] * 4; cm.MIDIInputPortCreate(cl, S("i"), self.cb, None, C.byref(ip))
        cm.MIDIOutputPortCreate.argtypes = [C.c_uint32, C.c_void_p, C.c_void_p]; cm.MIDIOutputPortCreate(cl, S("o"), C.byref(self.op))
        cm.MIDIPortConnectSource.argtypes = [C.c_uint32, C.c_uint32, C.c_void_p]; cm.MIDIPortConnectSource(ip, src[0], None)
        cm.MIDISend.argtypes = [C.c_uint32, C.c_uint32, C.c_void_p]
        time.sleep(.3); self.tx(1); self.wait(lambda: self.hello, "no answer")
        for i in range(self.hello[0]):
            self.tx(2, i); self.wait(lambda: i in self.mods and len(self.params.get(i, {})) == self.mods[i][2], "module list")
        self.tx(3, 1); threading.Thread(target=self._keep, daemon=True).start()
        self.wait(lambda: self.presets and self.sys, "state"); time.sleep(.7)
    def _keep(self):
        while True: time.sleep(1); self.tx(3, 0)
    def _read(self, pl, _, __):
        n = C.cast(pl, C.POINTER(C.c_uint32))[0]; a = pl + 4
        for _ in range(n):
            l = struct.unpack("<H", C.string_at(a + 8, 2))[0]; d = C.string_at(a + 10, l); a = (a + 10 + l + 3) & ~3
            for x in d:
                self.buf.append(x)
                if x == 0xF7: m = bytes(self.buf); self.buf.clear(); m[:4] == b"\xf0}OM" and self._msg(m[4], m[5:-1])
    def _msg(self, op, b):
        if op == 0x41: _, p = _s(b, 1); self.hello = b[p:p + 3]
        elif op == 0x42: i, p = _s(b, 1); n, p = _s(b, p); _, p = _s(b, p); self.mods[b[0]] = (i, n, b[p])
        elif op == 0x43: n, p = _s(b, 18); u, p = _s(b, p); self.params.setdefault(b[0], {})[b[1]] = (n, u, _uf(b[3:8]), _uf(b[8:13]))
        elif op == 0x44: self.chain = [dict(uid=b[i] | b[i + 1] << 7, mod=b[i + 2], flags=b[i + 3], us=b[i + 4] | b[i + 5] << 7) for i in range(1, 1 + 6 * b[0], 6)]
        elif op == 0x46: k = (b[0] | b[1] << 7, b[2]); self.values[k] = _uf(b[3:8]); self.texts[k] = _s(b, 8)[0]
        elif op == 0x50:
            p = 3; r = []
            for _ in range(b[2]): s, p = _s(b, p); r.append(s)
            self.presets = (b[0], b[1], r)
        elif op == 0x51:
            p = 2; r = []
            for _ in range(b[1]): t, p = _s(b, p); r.append(t)
            self.irs = (b[0], r)
        elif op == 0x52:
            p = 1; r = []
            for _ in range(b[0]): t, p = _s(b, p); r.append(t)
            self.nams = r
        elif op == 0x58: self.sys = [b[i] | b[i + 1] << 7 for i in range(0, len(b) - 1, 2)]
        elif op == 0x5F: self.load = b[3]
        elif op == 0x47: self.answers.append((b[0], b[1]))
    def tx(self, *d):
        m = bytes([0xF0, 0x7D, 0x4F, 0x4D, *d, 0xF7]); p = struct.pack("<IQH", 1, 0, len(m)) + m
        self.cm.MIDISend(self.op, self.dst, C.create_string_buffer(p, len(p) + 4))
    def wait(self, f, what, s=4):
        t = time.time()
        while not f():
            if time.time() - t > s: sys.exit("The pedal did not answer: " + what)
            time.sleep(.005)
    def ask(self, *d, s=4):              # a command with an answer; 0 = ok
        self.answers.clear(); self.tx(*d); self.wait(lambda: any(a[0] == d[0] for a in self.answers), "command %02x" % d[0], s)
        return next(a[1] for a in self.answers if a[0] == d[0])
    def set(self, uid, param, v): self.tx(0x10, uid & 127, uid >> 7, param, *_f(v)); time.sleep(.004)
    def snapshot(self): return [(self.mods[n["mod"]][0], n["flags"], [self.values[n["uid"], p] for p in range(self.mods[n["mod"]][2])]) for n in self.chain]
    def send_ir(self, place, name, x):         # x: 2016 values, 16 bit
        if self.ask(0x30): sys.exit("refused")
        for k in range(112):
            d = []
            for v in x[k * 18:k * 18 + 18]: v = int(v) & 0xFFFF; d += [v & 127, v >> 7 & 127, v >> 14]
            if self.ask(0x31, k, *d): sys.exit("piece %d refused" % k)
        return self.ask(0x32, place, len(name), *name.encode())
    def send_nam(self, place, name, w):        # w: 1871 weights
        if self.ask(0x34): sys.exit("refused")
        w = [*w] + [0.0] * (-len(w) % 11)
        for k in range(len(w) // 11):
            if self.ask(0x35, k & 127, k >> 7, *b"".join(map(_f, w[k * 11:k * 11 + 11]))): sys.exit("piece %d refused" % k)
        return self.ask(0x36, place, len(name), *name.encode(), s=40)
    def show(self):
        c, ch, names = self.presets
        print("presets:", {f"{i // 3 + 1}{'ABC'[i % 3]}": n for i, n in enumerate(names) if n}, "| current", f"{(c - 1) // 3 + 1}{'ABC'[(c - 1) % 3]}" if c else "none", "changed" if ch else "")
        print("settings:", self.sys, "load %d%%" % self.load)
        for n in self.chain:
            i, nm, k = self.mods[n["mod"]]
            print(f"  {nm:12} {'on ' if n['flags'] & 1 else 'off'} foot {n['flags'] >> 1 & 3} {n['us']:3} us ", ", ".join(f"{self.params[n['mod']][p][0]}={self.texts[n['uid'], p]}" for p in range(k)))
def read_nam(path):
    """The weights of the small network in an A2 file."""
    def small(m):
        if m.get("architecture") == "SlimmableContainer": return next((w for s in m["config"]["submodels"] if (w := small(s["model"]))), None)
        if m.get("architecture") != "WaveNet" or len(m["config"]["layers"]) != 1: return None
        l = m["config"]["layers"][0]; d = [1, 3, 7, 17, 41, 101, 239]
        return m["weights"] if l.get("channels") == 3 and l.get("kernel_sizes") == [6] * 14 + [15] * 2 + [6] * 7 and l.get("dilations") == d + d + [1, 13] + d and len(m["weights"]) == 1871 else None
    return small(json.load(open(path))) or sys.exit("No A2 Lite network in this file: only those are small enough.")
def read_wav(path):
    """Mono, 48 kHz, from the first sound on, 42 ms, faded out."""
    import wave, numpy as np
    with wave.open(path) as w:
        n, z, sr = w.getnchannels(), w.getsampwidth(), w.getframerate(); b = np.frombuffer(w.readframes(w.getnframes()), np.uint8).reshape(-1, z)
    x = np.zeros((len(b), 4), np.uint8); x[:, 4 - z:] = b; x = x.view("<i4")[:, 0].reshape(-1, n)[:, 0] / 2**31
    if sr != 48000:
        m = int(np.ceil(len(x) * 48000 / sr)); L = 1 << int(np.ceil(np.log2(len(x) + 4096))); X = np.fft.rfft(x, L); f = np.fft.rfftfreq(L, 1 / sr)
        x = np.array([np.sum((X * np.exp(2j * np.pi * f * k / 48000))[f < min(sr, 48000) * .5].real) for k in range(min(m, 2400))]) * 2 / L
    x = x[max(0, int(np.argmax(abs(x) > .02 * abs(x).max())) - 4):][:2016]; x = np.pad(x, (0, 2016 - len(x)))
    x[-400:] *= .5 + .5 * np.cos(np.pi * np.arange(400) / 400)
    return np.round(x / abs(x).max() * 32000).astype(int)
if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["ir"]:
        r = Pedal().send_ir(int(a[2]) - 1, (a[3] if len(a) > 3 else a[1].split("/")[-1][:-4])[:15], read_wav(a[1])); print("saved" if not r else "failed (%d)" % r)
    elif a[:1] == ["nam"]:
        r = Pedal().send_nam(int(a[2]) - 1, (a[3] if len(a) > 3 else a[1].split("/")[-1][:-4])[:15], read_nam(a[1])); print("saved" if not r else "failed (%d)" % r)
    elif a[:1] == ["nams"]: [print("place %d" % (i + 1), t or "-") for i, t in enumerate(Pedal().nams)]
    elif a[:1] == ["irs"]:
        n, l = Pedal().irs; [print(("built in " if i < n else "place ") + str(i + 1 if i < n else i + 1 - n), t or "-") for i, t in enumerate(l)]
    else: Pedal().show()
