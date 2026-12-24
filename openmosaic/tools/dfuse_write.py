#!/usr/bin/env python3
# DfuSe writer for 33c3:6679 'os' alt, WITH mandatory read-back verify.
# Writes SET_ADDRESS + DNLOAD chunks, polls GETSTATUS, then reads the region
# back and compares BEFORE the zero-length DNLOAD that boots the app. Usage:
#   python3 dfuse_write.py <base_hex> <image> [--erase]
import os, sys, time, usb.core, usb.util, usb.backend.libusb1
VID,PID,INTF=0x33c3,0x6679,0
XFER=4096   # MUST equal the loader's reported wTransferSize (DFU func desc = 4096)
DNLOAD,UPLOAD,GETSTATUS,CLRSTATUS,ABORT=1,2,3,4,6
OUT,IN=0x21,0xA1
base=int(sys.argv[1],16); img=open(sys.argv[2],'rb').read()
do_erase='--erase' in sys.argv
be=usb.backend.libusb1.get_backend(find_library=lambda x:next((p for p in ("/opt/homebrew/lib/libusb-1.0.dylib","/usr/local/lib/libusb-1.0.dylib") if os.path.exists(p)),None))
dev=usb.core.find(idVendor=VID,idProduct=PID,backend=be)
if dev is None: sys.exit("device not in DFU mode (33c3:6679)")
try: usb.util.claim_interface(dev,INTF)
except Exception as e: print("claim warn:",e)
def status():
    r=dev.ctrl_transfer(IN,GETSTATUS,0,INTF,6); return r[0],r[4],(r[1]|r[2]<<8|r[3]<<16)
def clr():
    try: dev.ctrl_transfer(OUT,CLRSTATUS,0,INTF,None)
    except: pass
def to_idle():
    for _ in range(8):
        st,state,_=status()
        if state in (2,5): return
        if state in (10,9): clr()
        time.sleep(0.01)
def set_addr(a):
    cmd=bytes([0x21])+a.to_bytes(4,'little')
    dev.ctrl_transfer(OUT,DNLOAD,0,INTF,cmd); 
    for _ in range(10):
        st,state,poll=status()
        if state==5: break
        time.sleep(poll/1000 or 0.005)
def erase(a):
    cmd=bytes([0x41])+a.to_bytes(4,'little')
    try:
        dev.ctrl_transfer(OUT,DNLOAD,0,INTF,cmd)
    except Exception as e:
        raise SystemExit(f"loader rejected ERASE 0x41 @ {a:#x}: {e}\n"
                         "-> this loader does not use DfuSe page-erase; "
                         "need to capture ToneCommand's write sequence.")
    for _ in range(80):
        st,state,poll=status()
        if state==2 or state==5: break
        if state in (10,9): raise SystemExit(f"DFU error during erase @ {a:#x} (state={state})")
        time.sleep(poll/1000 or 0.01)
to_idle()
print(f"writing {len(img)} bytes @ {base:#x} (erase={do_erase}) ...")
if do_erase:
    # this loader erases the whole partition from a single erase at base
    print("single erase @ base ...")
    erase(base)
    print("erase done")
# set the address pointer before writing data blocks
to_idle(); set_addr(base)
# DfuSe: block 0,1 reserved for cmds; data blocks start at wBlockNum=2
blk=2; off=0
while off<len(img):
    chunk=img[off:off+XFER]
    dev.ctrl_transfer(OUT,DNLOAD,blk,INTF,chunk)
    for _ in range(20):
        st,state,poll=status()
        if state==5: break
        if state in (10,9): sys.exit(f"DFU error state={state} at off={off}")
        time.sleep(poll/1000 or 0.002)
    blk+=1; off+=len(chunk)
    if off % (64*1024)==0: print(f"  {off}/{len(img)}")
print("write phase done; verifying by read-back...")
# read back
to_idle(); set_addr(base)
try: dev.ctrl_transfer(OUT,ABORT,0,INTF,None)
except: pass
to_idle()
rb=bytearray()
dev.ctrl_transfer(OUT,DNLOAD,0,INTF,bytes([0x21])+base.to_bytes(4,'little')); 
for _ in range(10):
    st,state,poll=status()
    if state==5: break
    time.sleep(0.005)
try: dev.ctrl_transfer(OUT,ABORT,0,INTF,None)
except: pass
to_idle()
b=2
while len(rb)<len(img):
    r=dev.ctrl_transfer(IN,UPLOAD,b,INTF,XFER)
    if not r: break
    rb+=bytes(r); b+=1
rb=bytes(rb[:len(img)])
if rb!=img:
    n=sum(1 for i in range(min(len(rb),len(img))) if rb[i]!=img[i])
    sys.exit(f"VERIFY MISMATCH: {n} differing bytes, read {len(rb)}/{len(img)}. Not booting; still in DFU.")
print("VERIFY OK: read-back matches the image. Leaving DFU (boots the app).")
# The image is written and checked. The USB library can hang when the pedal
# disappears during the last request, so end after 5 s in any case.
import threading
sys.stdout.flush()
t=threading.Timer(5,lambda: os._exit(0)); t.daemon=True; t.start()
try: dev.ctrl_transfer(OUT,ABORT,0,INTF,None)
except Exception: pass
to_idle(); set_addr(base)
try:
    dev.ctrl_transfer(OUT,DNLOAD,0,INTF,b''); status()
except usb.core.USBError: pass   # loader resets here
sys.stdout.flush(); os._exit(0)
