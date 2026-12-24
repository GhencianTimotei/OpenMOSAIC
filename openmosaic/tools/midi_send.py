#!/usr/bin/env python3
# Minimal CoreMIDI SysEx sender/lister. Usage:
#   python3 -I midi_send.py list
#   python3 -I midi_send.py send "<dest name substring>" F0 7D 44 46 55 01 F7
import sys, ctypes, ctypes.util, time

cm = ctypes.CDLL(ctypes.util.find_library("CoreMIDI"))
cf = ctypes.CDLL(ctypes.util.find_library("CoreFoundation"))

cf.CFStringCreateWithCString.restype = ctypes.c_void_p
cf.CFStringCreateWithCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]
cf.CFStringGetCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long, ctypes.c_uint32]
kUTF8 = 0x08000100

def cfstr(s):
    return cf.CFStringCreateWithCString(None, s.encode(), kUTF8)

cm.MIDIGetNumberOfDestinations.restype = ctypes.c_ulong
cm.MIDIGetDestination.restype = ctypes.c_uint32
cm.MIDIGetDestination.argtypes = [ctypes.c_ulong]
kDisplayName = ctypes.c_void_p.in_dll(cm, "kMIDIPropertyDisplayName")
cm.MIDIObjectGetStringProperty.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]

def name_of(ep):
    s = ctypes.c_void_p()
    if cm.MIDIObjectGetStringProperty(ep, kDisplayName, ctypes.byref(s)) != 0 or not s.value:
        return "?"
    buf = ctypes.create_string_buffer(512)
    cf.CFStringGetCString(s.value, buf, 512, kUTF8)
    return buf.value.decode("utf8", "replace")

def dests():
    return [(i, cm.MIDIGetDestination(i), name_of(cm.MIDIGetDestination(i)))
            for i in range(cm.MIDIGetNumberOfDestinations())]

if len(sys.argv) < 2 or sys.argv[1] == "list":
    for i, ep, nm in dests():
        print(f"[{i}] ref={ep} {nm!r}")
    sys.exit(0)

if sys.argv[1] == "send":
    want = sys.argv[2].lower()
    data = bytes(int(x, 16) for x in sys.argv[3:])
    target = next((ep for _, ep, nm in dests() if want in nm.lower()), None)
    if target is None:
        print("No destination matching", want); sys.exit(1)
    cm.MIDIClientCreate.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
    cm.MIDIOutputPortCreate.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
    client = ctypes.c_uint32()
    rc = cm.MIDIClientCreate(cfstr("dbg"), None, None, ctypes.byref(client))
    print("MIDIClientCreate rc", rc, "client", client.value)
    port = ctypes.c_uint32()
    rc = cm.MIDIOutputPortCreate(client, cfstr("dbgout"), ctypes.byref(port))
    print("MIDIOutputPortCreate rc", rc, "port", port.value)

    class SysexReq(ctypes.Structure):
        _fields_ = [("destination", ctypes.c_uint32),
                    ("data", ctypes.c_char_p),
                    ("bytesToSend", ctypes.c_uint32),
                    ("complete", ctypes.c_ubyte),
                    ("reserved", ctypes.c_ubyte * 3),
                    ("completionProc", ctypes.c_void_p),
                    ("completionRefCon", ctypes.c_void_p)]
    buf = ctypes.create_string_buffer(data, len(data))
    req = SysexReq()
    req.destination = target
    req.data = ctypes.cast(buf, ctypes.c_char_p)
    req.bytesToSend = len(data)
    req.complete = 0
    cm.MIDISendSysex.argtypes = [ctypes.POINTER(SysexReq)]
    r = cm.MIDISendSysex(ctypes.byref(req))
    print("MIDISendSysex rc", r, "sent", data.hex(), "to ref", target)
    for _ in range(100):
        if req.complete:
            break
        time.sleep(0.02)
    print("complete" if req.complete else "timeout waiting for completion")
