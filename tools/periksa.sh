#!/bin/bash
# Semua pemeriksaan Rimakata lewat satu pintu. Di Linux atau WSL2, dari folder proyek:
#   bash tools/periksa.sh <perintah>            (dari Windows: wsl -d Ubuntu -- bash tools/periksa.sh <perintah>)
#
# Selagi mengerjakan (di bawah dua menit)
#   daftar                 nama semua bagian uji; artinya ada di docs/fitur.md
#   cepat <bagian>...      bangun yang perlu, lalu jalankan bagian itu saja. Pola boleh: 'layar-besar*'
#   berulang <kali> <bagian>...   sama, berulang sampai gagal; untuk memancing kegagalan yang jarang
#   bangun                 program untuk Disc saja, tanpa menyentuh dist/
#   gambar <keluar.png> <nama>...   layar dari uji terakhir berdampingan, dipotong bundar
#   dokumen                tautan di dokumen, dan peta fitur masih lengkap
# Sebelum rilis
#   semua                  seluruh uji PC (sekitar 3 menit)
#   paket                  program untuk Disc, dist/, dan tanda tangannya
#   program                program di dist/ itu sendiri, dijalankan di Disc tiruan: dibuka, disentuh, diputar, ditutup
#   mips                   inti, pemutar, dan sampul sebagai kode MIPS
#   mips-layar [bagian]... layar sebagai kode MIPS
#   ulang                  paket yang dibangun dari salinan bersih harus identik
#   silang [versi]...      program versi lama mengambil versi ini dan membukanya
#   ras <bagian>...        perebutan data antar-utas (ThreadSanitizer)
#   rilis                  semua, paket, program, mips, mips-layar, ulang, silang, berurutan (sekitar 10 menit; tanpa ras)
# Sesudah diunggah, tunggu 5 menit
#   github                 yang dilayani GitHub, juga di Releases, dan pembaruan sungguhan dari 1.6.0
#   unduhan                berapa kali tiap versi diunduh dari Releases
# Kesalahan dari Disc
#   alamat <versi> <alamat>...   baris kode untuk "crash: signal … at …"
#
# Hasilnya di build/periksa (tidak ikut Git): gambar/, dan gagal/ dengan catatan lengkap bagian yang gagal. Uji menolak berjalan dengan baterai, karena ukuran waktunya akan salah. PAKSA=1 tetap menjalankannya: separuh bagian sekaligus, dan tiap bagian boleh tiga kali lebih lama.
cd "$(dirname "$0")/.." || exit 2
DEPS=${DEPS:-$HOME/rimakata-dev}; B=$DEPS/build/make/pc; OUT=$PWD/build/periksa; LAMA=$DEPS/lama; mkdir -p "$OUT/gambar"
export RIMAKATA_DECODER=$B/libfake.so RIMAKATA_ALSA=$B/libfakealsa.so
CORES=$(nproc); START=$SECONDS
version() { sed -n 's/^VERSION := //p' "${1:-.}/Makefile"; }
fail() { echo "BERHENTI: $*"; exit 1; }

quiet() { # what measures time needs mains power and a computer that isn't busy with something else
    [ -n "$PAKSA" ] && { export BATAS=${BATAS:-300}; return; }
    local mains; mains=$(grep -l Mains /sys/class/power_supply/*/type 2>/dev/null | head -1)
    [ -n "$mains" ] && [ "$(cat "${mains%type}online")" = 0 ] && fail "laptop memakai baterai. Colokkan dayanya, atau PAKSA=1."
    local i; for i in $(seq 60); do pgrep -x 'cc1|cc1plus|ld|as|ffmpeg' > /dev/null || break; [ "$i" = 1 ] && echo "menunggu program lain selesai membangun (paling lama 5 menit)"; sleep 5; done
    [ "$i" = 60 ] && fail "komputer masih sibuk: $(ps -eo comm,pcpu --sort=-pcpu | sed -n 2,4p | paste -sd ,). Tunggu, atau PAKSA=1."
}
build() { # <build folder> <targets...>: says only what went wrong
    local where=$1 log; shift; log=$OUT/bangun.txt
    make -s -j"$CORES" BUILD="$where" "$@" > "$log" 2>&1 || { grep -E 'error|undefined|Error' -A4 "$log" | head -40; fail "tidak terbangun, lihat build/periksa/bangun.txt"; }
}
programs_for() { # <parts...>: which programs they need
    local p n; for p in "$@"; do for n in $(bash tests/run.sh --daftar); do [[ $n == $p ]] && case $n in
        layar-*) echo sim;; pemutar-*) echo test_player;; gambar-*) echo test_cover;; inti) echo test_core;; tombol|tombol-bus) echo test_remote;; jaringan|lirik-*|terjemahan*) echo test_net;; pembaruan|pembaruan-kabar) echo test_update;;
        laju|utama|buta|mati|tolak|bandel|lagi) echo test_main;; esac; done; done | sort -u
}
some() { # <build folder> <options of make> -- <parts...>
    local where=$1 opts=(); shift; while [ "$1" != -- ]; do opts+=("$1"); shift; done; shift
    [ $# -gt 0 ] || fail "sebutkan bagiannya; lihat: periksa.sh daftar"
    local t="$where/pc/libfake.so $where/pc/libfakealsa.so" p; for p in $(programs_for "$@"); do t="$t $where/pc/$p"; done
    # shellcheck disable=SC2086
    build "$where" "${opts[@]}" $t
}
old_tree() { # <version>: that release as it was committed
    local v=$1 X=$LAMA/$1 c
    [ -f "$X/Makefile" ] && return
    c=$(git log --format='%H %s' | grep " Rimakata ${v//./\\.}:" | cut -d' ' -f1 | tail -1); [ -n "$c" ] || fail "tidak ada commit \"Rimakata $v: ...\""
    mkdir -p "$X"; git archive "$c" | tar xf - -C "$X"; [ "$(version "$X")" = "$v" ] || fail "commit itu bukan $v"
}
old_release() { # <version>: with its own program and tests, built once and kept
    local v=$1 X=$LAMA/$1; old_tree "$v"; [ -x "$X/b/pc/test_main" ] && return
    echo "membangun $v (sekali saja)"
    make -s -j"$CORES" -C "$X" BUILD="$X/b" "$X/b/pc/test_main" "$X/b/pc/libfake.so" "$X/b/pc/libfakealsa.so" > "$X/bangun.txt" 2>&1 || { tail -5 "$X/bangun.txt"; fail "$v tidak terbangun"; }
}

parts() { # <parts...>, none for all: runs them, and keeps what a failed one has written, since the next run begins anew
    local L=$B/log f code; [ $# = 0 ] || L=$B/log-sebagian
    MOST=${MOST:-${PAKSA:+$CORES}} SHOTS=$OUT/gambar bash tests/run.sh "$B" "$@"; code=$?
    for f in "$L"/*; do [ "$(tail -n 1 "$f")" = "keluar 0" ] || { mkdir -p "$OUT/gagal"; cp "$f" "$OUT/gagal/$(date +%m%d-%H%M%S)-$(basename "$f").txt"; }; done; return $code
}
do_cepat() { quiet; some "$DEPS/build/make" -- "$@"; parts "$@"; }
do_berulang() { local n=$1 i; shift; quiet; some "$DEPS/build/make" -- "$@"; for i in $(seq "$n"); do parts "$@" > "$OUT/putaran.txt" || { tail -n 40 "$OUT/putaran.txt"; echo "putaran $i dari $n gagal"; return 1; }; echo "putaran $i dari $n lulus: $(tail -n 1 "$OUT/putaran.txt")"; done; }
do_bangun() { build "$DEPS/build/make" "$DEPS/build/make/disc/rimakata"; }
do_alamat() {
    local v=$1 X=$LAMA/$1; shift; [ $# -gt 0 ] || fail "alamat <versi> <alamat>..."; old_tree "$v"
    [ -x "$X/b/disc/rimakata" ] || make -s -j"$CORES" -C "$X" BUILD="$X/b" "$X/b/disc/rimakata" > "$X/bangun.txt" 2>&1 || fail "$v tidak terbangun, lihat $X/bangun.txt"
    LD_LIBRARY_PATH=$DEPS/hostlibs/root/usr/lib/x86_64-linux-gnu "$DEPS/sdk/toolchain/bin/mips-linux-gnu-addr2line" -fpe "$X/b/disc/rimakata" "$@" | sed "s#$X/##"
}
do_semua() { quiet; build "$DEPS/build/make" programs; rm -f "$OUT"/gambar/*.png; parts; }
do_paket() {
    build "$DEPS/build/make" package
    grep -q "Rimakata $(version)" dist/apps/rimakata/rimakata || fail "program di dist bukan $(version)"
    [ "$(head -1 dist/terbaru)" = "Rimakata $(version)" ] || fail "dist/terbaru tidak ditandatangani untuk $(version) (kuncinya ada?)"
    grep -q "^#+$(version)$" dist/terbaru || fail "assets/yang-baru.txt belum menyebut apa yang baru di $(version)"
    python3 -I tools/cek_dokumen.py || return 1
    echo "Rimakata $(version) ada di dist, dan daftarnya bertanda tangan"
}
do_program() { quiet; bash tests/program.sh "$DEPS" "$OUT/gambar"; }
do_mips() { quiet; bash tests/mips.sh "$DEPS/sdk" dist/apps/rimakata/rimakata "$DEPS/qemu/root/usr/bin/qemu-mipsel-static" "$DEPS/build/mips"; }
do_mips_layar() { quiet; do_bangun; bash tests/mips-layar.sh "$DEPS" "$@"; }
do_ulang() {
    local X; X=$(mktemp -d "$DEPS/ulang-XXXXXX"); git ls-files -co --exclude-standard | grep -v '^docs/\|^dist/' | while read -r f; do [ -e "$f" ] && echo "$f"; done | tar cf - -T - | tar xf - -C "$X"
    mkdir -p "$X/dist"; make -s -j"$CORES" -C "$X" package BUILD="$X/b" > "$OUT/bangun.txt" 2>&1; local code=1
    cmp "$X/dist/rimakata.zip" dist/rimakata.zip && cmp "$X/dist/apps/rimakata/rimakata" dist/apps/rimakata/rimakata && code=0
    rm -rf "$X"; [ $code = 0 ] && echo "bangun ulang dari salinan bersih: zip dan program identik" || echo "GAGAL: bangun ulang berbeda dari dist"; return $code
}
do_silang() {
    # Not from the version this one has itself: nothing was installed then, and it says so.
    quiet; local v bad=0; [ $# -gt 0 ] || set -- 1.6.0 $(git log --format=%s | sed -n 's/^Rimakata \([0-9.]*\):.*/\1/p' | grep -v "^1\.[0-6]\.\|^$(version)$" | head -3)
    build "$DEPS/build/make" "$B/test_main" "$B/libfake.so" "$B/libfakealsa.so"; for v; do old_release "$v"; done
    for v; do bash tests/silang.sh "$LAMA/$v" "$B/test_main" > "$OUT/silang-$v.txt" 2>&1 & done; wait
    for v; do grep -h 'SILANG' "$OUT/silang-$v.txt" || echo "GAGAL: dari $v, lihat build/periksa/silang-$v.txt"; grep -q 'SILANG LULUS' "$OUT/silang-$v.txt" || bad=1; done; return $bad
}
do_ras() {
    quiet; local T=$DEPS/build/tsan; some "$T" SAN=thread -- "$@"; export RIMAKATA_DECODER=$T/pc/libfake.so RIMAKATA_ALSA=$T/pc/libfakealsa.so
    BATAS=400 TSAN_OPTIONS=exitcode=0 setarch -R bash tests/run.sh "$T/pc" "$@"; python3 -I tools/ras.py "$T/pc/log-sebagian"
}
do_github() {
    python3 -I tools/cek_rilis.py github || return 1
    old_release 1.6.0; local X=$LAMA/1.6.0; cp tests/asli.c "$X/tests/test_asli.c"; make -s -j"$CORES" -C "$X" BUILD="$X/b" "$X/b/pc/test_asli" > "$X/bangun.txt" 2>&1 || fail "asli.c tidak terbangun"
    rm -rf "$X/baru"; mkdir -p "$X/baru"; git archive HEAD dist/apps/rimakata Makefile | tar xf - -C "$X/baru"
    echo "pembaruan sungguhan dari 1.6.0 ke $(version "$X/baru")"
    (cd "$X" && GH_LAMA=$X/dist/apps/rimakata GH_BARU=$X/baru/dist/apps/rimakata GH_VERSI=$(version "$X/baru") timeout 110 bash tests/net.sh "$X/b/pc/test_asli")
}
do_rilis() {
    local s bad=0; : > "$OUT/rilis.txt"
    for s in semua paket program mips mips-layar ulang silang; do
        echo "== $s"; local t=$SECONDS; if ( "do_${s//-/_}" ) > "$OUT/$s.txt" 2>&1; then echo "lulus  $s ($((SECONDS - t)) s) $(grep -h '^jumlah\|^dilewati' "$OUT/$s.txt" | tail -1)" | tee -a "$OUT/rilis.txt"
        else bad=1; tail -15 "$OUT/$s.txt" | cut -c1-300; echo "GAGAL  $s, lihat build/periksa/$s.txt" | tee -a "$OUT/rilis.txt"; [ $s = paket ] && break; fi
    done
    echo "==== ringkasan untuk $(version)"; cat "$OUT/rilis.txt"; return $bad
}

what=$1; [ $# -gt 0 ] && shift
case $what in
    daftar) bash tests/run.sh --daftar; exit;;
    dokumen) python3 -I tools/cek_dokumen.py; exit;;
    unduhan) python3 -I tools/unduhan.py; exit;;
    gambar) for py in python3 python.exe; do $py -c "import PIL" 2> /dev/null && exec $py -I tools/jajar.py build/periksa/gambar "$@"; done; fail "Python tanpa Pillow: pip install pillow";;
    cepat|berulang|bangun|alamat|semua|paket|program|mips|mips-layar|ulang|silang|ras|github|rilis) "do_${what//-/_}" "$@"; code=$?;;
    *) sed -n '2,/^cd /{/^#/s/^# \{0,1\}//p}' "$0"; exit 2;;
esac
echo "$([ $code = 0 ] && echo LULUS || echo GAGAL): $what, $((SECONDS - START)) s"; exit $code
