#!/bin/bash
# Semua pengujian, berjalan bersamaan. run.sh <folder program> [nama bagian...]
# Dengan nama, hanya bagian itu; pola juga boleh: 'layar-besar*'. run.sh --daftar menyebut semua namanya.
# Dengan SHOTS=<folder> gambar tiap layar disimpan di sana, bahan untuk tools/buat_gambar.py.
cd "$(dirname "$0")/.."; B=$1; shift; only=("$@"); L=$B/log; [ $# = 0 ] || L=$B/log-sebagian
wanted() { [ ${#only[@]} = 0 ] && return 0; local w; for w in "${only[@]}"; do [[ $1 == $w ]] && return 0; done; return 1; }
if [ "$B" != --daftar ]; then
    all=$(bash tests/run.sh --daftar)
    for w in "${only[@]}"; do for n in $all; do [[ $n == $w ]] && continue 2; done; echo "tidak ada bagian bernama $w; lihat run.sh --daftar"; exit 2; done
    mkdir -p "$L"; rm -f "$L"/* "$L.lama" "$B/waktu-diukur"
fi
# Paling banyak tiga bagian untuk dua inti prosesor. Kalau lebih, laptopnya kepanasan dan melambat, dan pemeriksaan yang mengukur waktu hanya
# mengukur antreannya.
most=${MOST:-$(($(nproc) * 3 / 2))}
job() {
    n=$1; shift
    [ "$B" = --daftar ] && { echo "$n"; return; }
    wanted "$n" || return 0
    while [ "$(jobs -rp | wc -l)" -ge "$most" ]; do sleep 0.1; done
    ( t=$SECONDS; "$@" > "$L/$n" 2>&1; echo "keluar $?" >> "$L/$n"; echo "$((SECONDS - t)) s $n" >> "$L.lama" ) &
}
export PATH="$PWD/tests/alat:$PATH"
# Yang ini mengukur waktu di awal, jadi yang lain menunggu sampai itu selesai.
job bluetooth bash tests/bt.sh "$B/waktu-diukur"
job laju bash tests/ui.sh "$B/test_main" laju
[ "$B" = --daftar ] || for i in $(seq 200); do { ! wanted bluetooth || [ -f "$B/waktu-diukur" ] || grep -qs ^keluar "$L/bluetooth"; } && { ! wanted laju || grep -qs ^keluar "$L/laju"; } && break; sleep 0.1; done
# Yang terlama lebih dulu, dan pemutar di akhir, saat komputernya sudah lebih lega.
job jaringan bash tests/net.sh "$B/test_net"
job lirik-banyak bash tests/net.sh "$B/test_net" banyak
job lirik-banyak2 bash tests/net.sh "$B/test_net" banyak2
job terjemahan bash tests/net.sh "$B/test_net" terjemah
job terjemahan2 bash tests/net.sh "$B/test_net" terjemah2
job terjemahan3 bash tests/net.sh "$B/test_net" terjemah3
job terjemahan4 bash tests/net.sh "$B/test_net" terjemah4
job pembaruan bash tests/net.sh "$B/test_update"
job pembaruan-kabar bash tests/net.sh "$B/test_update" kabar
job rilis bash tests/rilis.sh
job dokumen python3 -I tools/cek_dokumen.py
job inti "$B/test_core" tests/contoh
job tombol "$B/test_remote"
job tombol-bus python3 tests/bus.py "$B/test_remote"
for s in 1 2; do job "layar-acak-$s" bash tests/ui.sh "$B/sim" wild $s; done
for p in panjang tempat sel pakai pakai2 bulan bulan2 bulan3 kabar kabar2 privasi sumber resume silent shots power nirkabel pindah pindah2 pindah3 pindah4 terjemah terjemah2 terjemah3 terjemah4 terjemah5 terjemah6 terjemah7 terjemah8 terjemah9 tombol tombol2 tombol3 tombol4 atur atur2 atur3 disc share usb info layar net polos latar tidur play silang warna cari cari2 ketik ketik2 ketik3 ketik4 volume telinga lanjut tambahan kunci lyrics eq crossfeed browse pembuka tunggu tunggu2 baterai rim shareweb isi mati usai diam malam tangan kabel bantal tentang tentang2 serah serah2 jam jam2 baru sering folder urut urut2 urut3 urut4 nama pilah redup besar{1..16} menu1 menu2 menu3 menu4 jari dobel dobel2 nyaman nyaman2 nyaman3 geser macet unduh unduh2 unduh3 unduh4 kembali kembali2 kembali3 kembali4 alat sekaligus riwayat kenalan simpan simpan2 dsd huruf huruf2 huruf3 card careful moment; do job "layar-$p" bash tests/ui.sh "$B/sim" $p 0 "$SHOTS"; done
for p in utama buta mati tolak bandel lagi; do job "$p" bash tests/ui.sh "$B/test_main" $p; done
for p in rusak baca jejak; do job "gambar-$p" "$B/test_cover" tests/gambar $p; done
for p in jeda gapless dsd clocks bluetooth pindah sigap halus usb lain sleep charge basic storm units tune bad; do job "pemutar-$p" "$B/test_player" $p; done
[ "$B" = --daftar ] && exit
wait
bad=0
for f in "$L"/*; do
    if [ "$(tail -n 1 "$f")" = "keluar 0" ]; then grep -h lulus "$f"; else bad=1; echo "--- $(basename "$f")"; grep -v '^PCM\|^TLS\|^DAC' "$f" | tail -n 25; fi
done
echo "jumlah: $(cat "$L"/* | grep -oE '[0-9]+ lulus' | awk '{s += $1} END {print s}') pemeriksaan lulus; paling lama: $(sort -rn "$L.lama" | head -n 5 | paste -sd ,)"
exit $bad
