#!/usr/bin/env python3
"""Shell and log of the pedal over USB, no UART needed.
  usb_sh.py "cmd" ["cmd" ...]   run commands
  usb_sh.py log [seconds]       print the log (the pedal keeps the newest 8 KB)
  usb_sh.py off                 remove the serial port again
Switches the port on by itself with SysEx F0 7D 44 42 47 01 F7."""
import glob, os, subprocess, sys, time
import serial
from serial.tools import list_ports
HERE = os.path.dirname(os.path.abspath(__file__))
def port():
    for p in list_ports.comports():
        if p.vid == 0x33c3 and p.pid == 0x1302: return p.device
def sysex(op):
    subprocess.run([sys.executable, '-I', HERE + '/midi_send.py', 'send', 'Mosaic', 'F0', '7D', '44', '42', '47', op, 'F7'], stdout=subprocess.DEVNULL)
def wait(want, sec=10):
    t = time.time()
    while time.time() - t < sec:
        if bool(port()) == want: return True
        time.sleep(0.2)
    return False
def switch(op, want):                               # the MIDI port is briefly gone after a change
    for _ in range(8):
        if bool(port()) == want: return True
        sysex(op)
        if wait(want, 3): return True
    return False
a = sys.argv[1:]
if a == ['off']:
    sys.exit(0 if switch('00', False) else 'still there')
if not port():
    if not switch('01', True): sys.exit('no serial port: is the pedal connected and running OpenMOSAIC?')
    time.sleep(0.5)
try: s = serial.Serial(port(), 115200, timeout=0.1, exclusive=True)
except serial.SerialException as e: sys.exit('the port is in use by another program' if 'lock' in str(e).lower() else str(e))
if a[:1] == ['log']:
    t = time.time()
    while time.time() - t < float(a[1] if len(a) > 1 else 5): sys.stdout.write(s.read(4096).decode('latin1').replace('\r', '')); sys.stdout.flush()
else:
    t = time.time()                                 # skip what was waiting; it starts after 0.3 s
    while time.time() - t < 0.6:
        if s.read(4096) and time.time() - t > 0.4: t = time.time() - 0.4
    for c in a:
        s.write(c.encode() + b'\r\n'); b = b''; t = time.time()
        while time.time() - t < 0.4:                # until it stays quiet
            d = s.read(4096)
            if d: b += d; t = time.time()
        print(b.decode('latin1').replace('\r', ''))
