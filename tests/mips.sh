#!/bin/bash
# Memeriksa biner untuk Disc dan menjalankan pengujian inti sebagai kode MIPS di emulator.
# mips.sh <folder SDK> <biner> <qemu-mipsel> <folder kerja>
cd "$(dirname "$0")/.."; SDK=$1; B=$2; Q=$3; W=$4; mkdir -p "$W"; rm -f "$W/core" "$W/player"
export LD_LIBRARY_PATH=$SDK/../hostlibs/root/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
CC=$SDK/toolchain/bin/mips-linux-gnu-; ROOT=$SDK/toolchain/usr/mipsel-linux-gnu; T=$SDK/third_party; bad=0
ok() { if eval "$2"; then echo "  baik: $1"; else echo "  GAGAL: $1"; bad=1; fi; }
ok "MIPS32 rel2, little endian" "file -b $B | grep -q 'LSB executable, MIPS, MIPS32 rel2'"
ok "pemuat dinamis firmware" "${CC}readelf -l $B | grep -q '/lib/ld-linux-mipsn8.so.1'"
ok "ABI hard-float" "${CC}readelf -A $B | grep -qi 'Hard float'"
v=$(${CC}readelf -V $B | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1); ok "glibc paling tinggi $v (firmware 2.29)" "[ $(printf '%s\n' ${v#GLIBC_} 2.29 | sort -V | tail -1) = 2.29 ]"
echo "  pustaka: $(${CC}readelf -d $B | grep NEEDED | grep -oE '\[.*\]' | tr '\n' ' ')"
P=$(dirname $B); ok "ikon di bawah 256 KB" "[ $(stat -c %s $P/icon.png) -lt 262144 ]"
ok "app.json sah dan menunjuk ke file yang ada" "python3 -I -c \"import json,os,sys; d=json.load(open('$P/app.json')); sys.exit(not all(os.path.exists('$P/'+d[k]) for k in ('icon','executable')))\""
# The Disc's loader wants the nan2008 mark on libraries, the emulator's refuses it: use copies without the mark here.
python3 -I - $P/libdisc_hw.so.1 $T/tinyalsa/lib/libtinyalsa.so.1.1.1 $W <<'PY'
import sys
for f, name in zip(sys.argv[1:3], ("libdisc_hw.so.1", "libtinyalsa.so.1")):
    d = bytearray(open(f, "rb").read()); d[37] &= ~4; open(f"{sys.argv[3]}/{name}", "wb").write(d)
PY
cp $B $W/rimakata
out=$($Q -L $ROOT -E LD_BIND_NOW=1 -E LD_LIBRARY_PATH=$W:$ROOT/lib $ROOT/lib/ld.so.1 --library-path "$W:$ROOT/lib" $W/rimakata 2>&1 < /dev/null); ok "semua simbol ditemukan, berhenti sopan tanpa layar" "echo \"$out\" | grep -q '360 x 360 screen'"; [ $bad = 0 ] || echo "$out" | head -5
export PATH="$PWD/tests/alat:$PATH"
I="-Isrc -Itests -Ithird_party -I$SDK/include -I$T/fiio_decoder/include -I$T/tinyalsa/include/tinyalsa"; F="-O2 -std=gnu11 -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -DRK_TEST -DRK_VERSION=\"uji\" -DRK_BUILD_TIME=$(sed -n 's/^BUILD_TIME := //p' Makefile) -w"
C="src/util.c src/guard.c src/lrc.c src/text.c src/tags.c src/dsd.c src/decoder.c src/library.c src/store.c src/plays.c src/months.c src/folders.c src/clock.c src/player.c src/audio_out.c src/eq.c src/stock.c src/port.c src/cell.c src/usage.c src/news.c src/queue.c src/search.c src/lists.c src/bt.c src/power.c src/fonts_data.S third_party/cJSON.c tests/fake_hw.c"
${CC}gcc $F $I -shared -fPIC tests/fake_decoder.c -o $W/libfake.so; ${CC}gcc $F -shared -fPIC tests/fake_alsa.c -o $W/libfakealsa.so
# Of translate.c only what needs no network: the rest falls away, and with it what it would call.
${CC}gcc $F -ffunction-sections -Wl,--gc-sections $I tests/test_core.c src/translate.c $C -o $W/core -lm -ldl -latomic -pthread & ${CC}gcc $F -DSLEEP_AFTER_MS=2000 $I tests/test_player.c $C -o $W/player -lm -ldl -latomic -pthread & ${CC}gcc $F $I tests/test_cover.c src/cover.c src/jpeg.c src/guard.c src/tags.c src/dsd.c src/util.c tests/fake_hw.c -o $W/gambar -lm -ldl -latomic -pthread & wait
export RIMAKATA_DECODER=$W/libfake.so RIMAKATA_ALSA=$W/libfakealsa.so
# The compiler uses the 64-bit FPU mode the Disc has; of the emulated CPUs P5600 has it, and it wants the nan2008 mark.
python3 -I - $W/core $W/player $W/gambar <<'PY'
import sys
for f in sys.argv[1:]:
    d = bytearray(open(f, "rb").read()); d[37] |= 4; open(f, "r+b").write(d)
PY
ALL="core 1-3 4-6 7-10 bad basic storm usb lain sigap charge gapless bluetooth pindah jeda halus baca rusak jejak dsd"
# DSD costs the emulator four times as much as anything else, nearly a whole core: it has its turn when the others are done, and there everything takes three times as long.
for t in $ALL; do [ $t = dsd ] && { wait; export RIMAKATA_PELAN=3; }; a=$t; b=player; case $t in core) a="tests/contoh rest" b=core;; *-*) a="tests/contoh $t" b=core;; baca|rusak|jejak) a="tests/gambar $t" b=gambar;; esac; ( timeout ${BATAS:-90} $Q -cpu P5600 -L $ROOT $W/$b $a > $W/$t.log 2>&1 ) & done; wait
for t in $ALL; do grep -hE 'lulus|GAGAL' $W/$t.log | sed 's/^/  MIPS /'; done; for t in $ALL; do grep -q ', 0 gagal' $W/$t.log || { bad=1; echo "  GAGAL: MIPS $t"; }; done
exit $bad
