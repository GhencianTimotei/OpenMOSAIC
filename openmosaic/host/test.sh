#!/bin/sh
# Builds the engine and all modules for this computer and tests them.
# SAN can be overridden, e.g. SAN=address,undefined CC=... CXX=... (Apple's own
# address sanitizer hangs at startup on macOS 26).
cd "$(dirname "$0")/.." || exit 1
CC=${CC:-/usr/bin/cc}; CXX=${CXX:-/usr/bin/c++}; SAN=${SAN:-undefined}
O=${TMPDIR:-/tmp}/om_host_$$; mkdir -p "$O"; trap 'rm -rf "$O"' EXIT
F="-O2 -g -DOM_HOST_TEST -Iinclude -Iinclude/vst2 -I. -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-missing-braces -Wno-multichar -Wno-four-char-constants -fsanitize=$SAN"
for f in modules/*.c src/engine/*.c src/control/om_midi.c src/control/om_remote.c src/ui/om_app.c src/ui/om_gfx.c src/ui/om_faces.c src/ui/om_fonts.c host/*.c; do $CC -std=gnu11 -Isrc/ui $F -c "$f" -o "$O/$(basename "$f").o" & done
for f in modules/*.cpp; do $CXX -std=gnu++14 -fno-exceptions -fno-rtti $F -c "$f" -o "$O/$(basename "$f").o" & done
wait
mv "$O/test_engine.c.o" "$O/t1"; mv "$O/ui_shots.c.o" "$O/t2"; mv "$O/test_store.c.o" "$O/t3"; mv "$O/om_app.c.o" "$O/app"; mv "$O/test_tuner.c.o" "$O/t4"; mv "$O/test_bass.c.o" "$O/t5"; mv "$O/test_bt.c.o" "$O/t6"; mv "$O/test_peq.c.o" "$O/t7"; mv "$O/test_bandcomp.c.o" "$O/t8"; mv "$O/test_usb.c.o" "$O/t9"; mv "$O/test_remote.c.o" "$O/t10"; mv "$O/om_remote.c.o" "$O/remote"; mv "$O/test_ir.c.o" "$O/t11"; mv "$O/test_nam.c.o" "$O/t12"
$CXX -fsanitize=$SAN "$O"/*.o "$O/t1" -o "$O/test" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t2" "$O/app" -o "$O/ui" &&
$CXX -fsanitize=$SAN "$O"/*.o "$O/t3" -o "$O/store" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t4" -o "$O/tuner" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t5" -o "$O/bass" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t6" -o "$O/bt" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t7" -o "$O/peq" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t8" -o "$O/bandcomp" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t9" -o "$O/usb" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t10" "$O/remote" "$O/app" -o "$O/remote_test" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t11" -o "$O/ir" && $CXX -fsanitize=$SAN "$O"/*.o "$O/t12" -o "$O/nam" || exit 1
"$O/store" || exit 1
"$O/tuner" || exit 1
"$O/bass" || exit 1
"$O/bt" || exit 1
"$O/peq" || exit 1
"$O/bandcomp" || exit 1
"$O/usb" || exit 1
"$O/remote_test" || exit 1
"$O/ir" || exit 1
"$O/nam" || exit 1
"$O/test" & A=$!; "$O/ui" "${SHOTS:-$O}"; B=$?; wait $A && exit $B
