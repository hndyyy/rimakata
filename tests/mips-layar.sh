#!/bin/bash
# The screens as MIPS code: what is linked is what the Disc gets, only main, the screen driver and the pretend device differ.
# mips-layar.sh <folder of the tools> [parts without "layar-"...], "remote" is tests/test_remote.c; started by tools/periksa.sh mips-layar, which builds the Disc's objects first
cd "$(dirname "$0")/.."; D=$1; shift; SDK=$D/sdk; T=$SDK/third_party; O=$D/build/make/disc; M=$D/build/mips-ui; mkdir -p "$M/log"; rm -f "$M/sim" "$M/test_remote" "$M"/log/*
# The slow ones and those that measure time don't fit into an emulator.
[ $# -gt 0 ] || set -- shots play resume browse lyrics net disc tidur mati nirkabel pindah pindah2 pindah3 pindah4 terjemah terjemah2 volume eq dsd folder panjang jam2 simpan urut urut4 unduh redup besar1 besar8 dobel dobel2 ketik2 ketik3 ketik4 remote tombol tombol2 tombol3
CC=$SDK/toolchain/bin/mips-linux-gnu-gcc; ROOT=$SDK/toolchain/usr/mipsel-linux-gnu; Q=$D/qemu/root/usr/bin/qemu-mipsel-static
(
    export LD_LIBRARY_PATH=$D/hostlibs/root/usr/lib/x86_64-linux-gnu
    I="-Isrc -Itests -Ithird_party -I$D/mbedtls/include -I$SDK/include -I$T/fiio_decoder/include -I$T/tinyalsa/include/tinyalsa -I$T/lvgl/include -I$T/lvgl/include/lvgl/src -I$T/freetype/include/freetype2"
    F="-O2 -g1 -std=gnu11 -w -pthread -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -DRK_TEST -DRK_VERSION=\"$(sed -n 's/^VERSION := //p' Makefile)\" -DRK_BUILD_TIME=$(sed -n 's/^BUILD_TIME := //p' Makefile) -DMBEDTLS_CONFIG_FILE=<mbedtls_config.h>"
    rm -f "$M"/*.o "$M"/*.so
    for f in tests/sim tests/test_remote tests/fake_hw tests/fake_bus src/util src/update src/clock; do $CC $F $I -c $f.c -o "$M/$(basename $f).o" & done # the last three know they are tested
    $CC $F $I -shared -fPIC tests/fake_decoder.c -o "$M/libfake.so" & $CC -O2 -D_GNU_SOURCE -shared -fPIC tests/fake_alsa.c -o "$M/libfakealsa.so" & wait
    for p in sim test_remote; do $CC -no-pie $(ls "$O"/*.o | grep -v '/main.o\|/fbdev.o\|/util.o\|/update.o\|/clock.o') "$M"/{$p,fake_hw,fake_bus,util,update,clock}.o "$O/libmbed.a" "$T/lvgl/lib/liblvgl.a" "$T/freetype/lib/libfreetype.a" -pthread -lm -ldl -latomic -o "$M/$p" & done; wait
) 2>&1 | tail -20
[ -f "$M/sim" ] && [ -f "$M/test_remote" ] || { echo "GAGAL: layarnya tidak terbangun sebagai MIPS"; exit 1; }
# Of the emulated CPUs P5600 has the 64-bit FPU mode the Disc has, and it wants the nan2008 mark.
python3 -I - "$M/sim" "$M/test_remote" <<'PY'
import sys
for f in sys.argv[1:]:
    d = bytearray(open(f, "rb").read()); d[37] |= 4; open(f, "r+b").write(d)
PY
printf '#!/bin/sh\nexec %s -cpu P5600 -L %s %s "$@"\n' "$Q" "$ROOT" "$M/sim" > "$M/run"; chmod +x "$M/run"
export RIMAKATA_ALSA=$M/libfakealsa.so RIMAKATA_DECODER=$M/libfake.so QEMU_LD_PREFIX= PATH="$PWD/tests/alat:$PATH"
for p; do p=${p#layar-}; while [ "$(jobs -rp | wc -l)" -ge "${MOST:-6}" ]; do sleep 0.2; done; ( { if [ $p = remote ]; then timeout 100 "$Q" -cpu P5600 -L "$ROOT" "$M/test_remote"; else bash tests/ui.sh "$M/run" "$p"; fi; } > "$M/log/$p" 2>&1; echo "keluar $?" >> "$M/log/$p" ) & done; wait
bad=0
for p; do p=${p#layar-}; f=$M/log/$p; if [ "$(tail -n 1 "$f")" = "keluar 0" ]; then echo "  MIPS layar-$p: $(grep -a lulus "$f" | tail -1)"; else bad=1; echo "GAGAL: MIPS layar-$p"; grep -av '^PCM\|^DAC\|^TLS' "$f" | tail -12 | cut -c1-300; fi; done
echo "jumlah: $(cat "$M"/log/* | grep -aoE '[0-9]+ lulus' | awk '{s += $1} END {print s}') pemeriksaan layar lulus sebagai kode MIPS"; exit $bad
