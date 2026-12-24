#!/bin/zsh
# Flash OpenMOSAIC and read its log, over USB only: usb_flash.sh <image.itb>
[ -f "$1" ] || { echo "usage: usb_flash.sh <image.itb>"; exit 1; }
I=${1:A}; cd "${0:A:h}"
python3 -c "import usb.core, serial" || { echo "Python packages are missing: pip install pyusb pyserial"; exit 1; }
[ "$(stat -f %z "$I")" -le 753664 ] || { echo "image too large: it would overwrite the impulse responses at 0xE0000"; exit 1; }
U() { ioreg -p IOUSB -w 0 | grep -q "$1"; }
if U Mosaic; then python3 -I midi_send.py send Mosaic F0 7D 44 46 55 01 F7 >/dev/null; fi
for i in {1..60}; do U Lupgrader && break; sleep 0.5; done
U Lupgrader || { echo "the pedal did not enter update mode"; exit 1; }
sleep 1; python3 dfuse_write.py 0x0 "$I" --erase 2>&1 | tail -1
for i in {1..60}; do U Mosaic && break; sleep 0.5; done
U Mosaic || { echo "the pedal did not come back"; exit 1; }
sleep 10; python3 -I usb_sh.py log 2
