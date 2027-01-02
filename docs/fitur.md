# Peta fitur

Sebelum mengubah sesuatu, cari fiturnya di sini: di file mana ia berada, dan bagian uji mana yang menjaganya. Perilaku yang dijanjikan tiap fitur ada di [Aturan perilaku](rancangan.md#aturan-perilaku).

```sh
bash tools/periksa.sh cepat layar-tidur mati pemutar-tune     # nama bagian persis seperti di tabel
```

Halaman layarnya ada di `ui.c` untuk semua fitur, dan tulisannya di `text.c`. Kolom **File** hanya menyebut yang lain. Bagian yang **ditebalkan** paling langsung menjaga fiturnya; yang lain menjaga tetangganya.

`make test` memeriksa tabel ini (bagian `dokumen`): bagian uji atau file `src/` yang baru harus disebut di sini.

## Memutar

| Fitur | File | Bagian uji |
|---|---|---|
| Putar, jeda, geser waktu, antrean, acak, ulangi | `player.c` `queue.c` | **`layar-play`** **`pemutar-basic`** `pemutar-awal` `pemutar-storm` `pemutar-units` `layar-moment` `layar-rim` |
| Lagu rusak dan format yang ditolak | `decoder.c` `player.c` | **`pemutar-bad`** `tolak` `buta` `layar-macet` |
| Tanpa jeda antar lagu, dan jam kartu suara yang berbeda dari jam sistem | `player.c` `audio_out.c` | **`pemutar-gapless`** **`pemutar-clocks`** `layar-silang` |
| Bluetooth: lagu dengan sample rate berbeda tanpa membangunkan headphone lagi | `rate.c` `player.c` `audio_out.c` | **`pemutar-satu-laju`** **`inti`** **`layar-nirkabel2`** `pemutar-bluetooth` `layar-nirkabel` |
| Lanjut otomatis saat antrean habis | `queue.c` | **`layar-lanjut`** **`layar-tambahan`** `layar-silang` |
| Lagu panjang: tempatnya diingat, lompat 15 detik | `store.c` | **`layar-panjang`** **`layar-tempat`** |
| DSD | `dsd.c` `decoder.c` | **`layar-dsd`** **`pemutar-dsd`** |
| Atur urutan antrean dan playlist, urungkan | `queue.c` `lists.c` | **`layar-urut`** **`layar-urut2`** **`layar-urut3`** **`layar-urut4`** |
| Lanjut dari kunjungan sebelumnya | `store.c` | **`layar-resume`** `layar-careful` |

## Suara dan alat

| Fitur | File | Bagian uji |
|---|---|---|
| Colokan: DAC, volume, balans, filter, ReplayGain | `audio_out.c` | **`pemutar-tune`** **`pemutar-sigap`** **`pemutar-halus`** `pemutar-sleep` |
| Halaman volume dan tombolnya | `power.c` | **`layar-volume`** `pemutar-sigap` |
| Equalizer dan crossfeed | `eq.c` | **`layar-eq`** **`layar-crossfeed`** `inti` |
| Suara untuk tiap headphone dan DAC | `store.c` `eq.c` | **`layar-alat`** |
| Bluetooth: menyalakan, memasangkan, menyambung | `bt.c`, `src/bt.sh` | **`bluetooth`** **`layar-tunggu`** **`layar-tunggu2`** **`layar-nirkabel`** **`pemutar-bluetooth`** `pemutar-jeda` `pemutar-awal` `layar-nyaman2` |
| Berpindah ke headphone lain dan melepasnya di tengah lagu, ketukan ganda | `bt.c` `player.c` `audio_out.c` | **`layar-pindah`** **`layar-pindah2`** **`layar-pindah3`** **`layar-pindah4`** **`pemutar-pindah`** `layar-nirkabel` |
| Tombol di headphone Bluetooth: putar, jeda, ganti lagu | `remote.c` | **`tombol`** **`tombol-bus`** (dengan `dbus-daemon` yang asli) **`layar-tombol`** **`layar-tombol2`** **`layar-tombol3`** **`layar-tombol4`** |
| Bluetooth putus dan kembali, lagu lanjut sendiri | `bt.c` | **`layar-kembali`** **`layar-kembali2`** **`layar-kembali3`** **`layar-kembali4`** `layar-nirkabel` |
| USB Audio | `port.c` `audio_out.c` | **`layar-usb`** **`pemutar-usb`** `pemutar-lain` |
| Jaga telinga | `audio_out.c` | **`layar-telinga`** |
| Program lain selagi musik berjalan | `util.c` | **`pemutar-lain`** |

## Koleksi

| Fitur | File | Bagian uji |
|---|---|---|
| Membaca kartu dan tag | `library.c` `tags.c` | **`inti`** **`layar-card`**; dengan kartu sungguhan: bagian `real`, lihat [Pengujian](catatan-pengembangan.md#4-pengujian) |
| Album, artis, genre, lagu, daftar panjang | `library.c` `roll.c` | **`layar-browse`** **`layar-shots`** `layar-geser` |
| Folder | `folders.c` | **`layar-folder`** `inti` |
| Urutan album dan lagu | `library.c` | **`layar-pilah`** |
| Pencarian, juga yang salah ketik | `search.c` | **`layar-cari`** **`layar-cari2`** `layar-ketik4` `inti` |
| Papan ketik: pencarian, sandi Wi-Fi, nama playlist | | **`layar-ketik`** **`layar-ketik2`** **`layar-ketik3`** **`layar-ketik4`** `layar-cari` `layar-nama` `layar-net` |
| Disukai dan playlist: buat, isi, ganti nama, hapus | `lists.c` | **`layar-browse`** **`layar-nama`** **`layar-nyaman3`** `layar-geser` `inti` |
| Baru ditambahkan, Sering diputar | `plays.c` `library.c` | **`layar-baru`** **`layar-sering`** |
| Rangkuman bulanan: jam mendengarkan, artis dan lagu teratas | `months.c` | **`inti`** **`layar-bulan`** **`layar-bulan2`** **`layar-bulan3`** |
| Terakhir diputar | `store.c` | **`layar-riwayat`** |
| Perintah untuk seluruh isi halaman | `queue.c` `lists.c` | **`layar-sekaligus`** |
| Sampul dan warnanya | `cover.c` `jpeg.c` | **`gambar-baca`** **`gambar-rusak`** |

## Lirik dan internet

| Fitur | File | Bagian uji |
|---|---|---|
| Lirik berjalan, geser waktunya | `lrc.c` | **`layar-lyrics`** `inti` |
| Lirik tanpa waktu | `lrc.c` | **`layar-polos`** `layar-huruf2` |
| Ukuran lirik | `draw.c` | **`layar-huruf`** **`layar-huruf2`** **`layar-huruf3`** |
| Terjemahan lirik, dari file | `lrc.c` | **`layar-terjemah`** `inti` |
| Pakai atau tanpa terjemahan, mengunduhnya di latar belakang, jatah yang habis | `ui.c` `translate.c` `lyrics.c` | **`terjemahan`** **`terjemahan2`** **`terjemahan3`** **`terjemahan4`** **`terjemahan5`** **`layar-terjemah2`** **`layar-terjemah3`** **`layar-terjemah4`** **`layar-terjemah5`** **`layar-terjemah6`** **`layar-terjemah7`** **`layar-terjemah8`** **`layar-terjemah9`** **`layar-terjemah10`** **`layar-terjemah11`** **`layar-terjemah12`** **`layar-terjemah13`** **`layar-terjemah14`** **`layar-terjemah15`** `inti` `jaringan` `layar-besar3` |
| Latar lirik | `cover.c` `draw.c` | **`layar-latar`** |
| Mencari lirik: LRCLIB, sumber cadangan, HTTPS | `lyrics.c` `http.c` `roots.c` | **`jaringan`** **`layar-net`** **`layar-sumber`** |
| Unduh lirik sekaligus | `lyrics.c` | **`lirik-banyak`** **`lirik-banyak2`** **`layar-unduh`** **`layar-unduh2`** **`layar-unduh3`** **`layar-unduh4`** |
| Wi-Fi, dan mencoba dulu saluran yang terakhir berhasil | `wifi.c`, `src/wifi.sh` | **`wifi`** **`wifi2`** **`jaringan`** **`layar-net`** |
| Privasi: yang boleh keluar dari Disc | `lyrics.c` `wifi.c` | **`layar-privasi`** `layar-unduh4` |

## Layar dan kenyamanan

| Fitur | File | Bagian uji |
|---|---|---|
| Logo pembuka, layar pertama | `splash.c` `logo.c` `main.c` | **`layar-pembuka`** **`utama`** |
| Kenalan pada pembukaan pertama | | **`layar-kenalan`** |
| Susunan Pengaturan: petak dan kelompoknya | | **`layar-atur`** **`layar-atur2`** **`layar-atur3`** |
| Panel cepat yang ditarik dari tepi atas | | **`layar-panel`** **`layar-panel3`** **`layar-panel4`** **`layar-panel5`** **`layar-panel6`** **`layar-panel7`** `layar-geser` `layar-nyaman` `layar-moment` |
| Kecerahan Rimakata sendiri, dan mengembalikan kecerahan Disc | `power.c` `store.c` | **`layar-panel2`** **`layar-redup`** `layar-power` |
| Lama layar menyala, redup, kunci | `power.c` | **`layar-power`** **`layar-layar`** **`layar-kunci`** `layar-silent` |
| Wajah layar kunci: Angka, Jarum, Sampul, Piringan | `face.c` `cover.c` | **`layar-wajah`** **`layar-wajah2`** **`layar-wajah4`** **`layar-wajah5`** `layar-kunci` `layar-isi` |
| Jam meja: tetap menyala saat diisi daya | `power.c` | **`layar-wajah3`** **`layar-wajah6`** **`inti`** `layar-power` |
| Jam dan tanggal di layar kunci | `clock.c` | **`layar-jam`** **`layar-jam2`** |
| Zona waktu menurut wilayah | `zone.c` `clock.c` | **`inti`** **`layar-zona`** **`layar-zona2`** **`layar-zona3`** **`layar-zona4`** `layar-jam` |
| Mode malam | `power.c` | **`layar-redup`** |
| Huruf menu besar | `draw.c` | **`layar-besar1`** **`layar-besar2`** **`layar-besar3`** **`layar-besar4`** **`layar-besar5`** **`layar-besar6`** **`layar-besar7`** **`layar-besar8`** **`layar-besar9`** **`layar-besar10`** **`layar-besar11`** **`layar-besar12`** **`layar-besar13`** **`layar-besar14`** **`layar-besar15`** **`layar-besar16`** (empat bahasa, menu dan halaman) **`layar-menu1`** **`layar-menu2`** **`layar-menu3`** **`layar-menu4`** (halaman di balik menu lagu) |
| Warna menu | `draw.c` | **`layar-warna`** |
| Jari yang meleset, ketukan ganda, menggulir | `draw.c` `roll.c` | **`layar-nyaman`** **`layar-jari`** **`layar-dobel`** **`layar-dobel2`** `layar-rim` `layar-moment` |
| Kecepatan menggambar | `draw.c` `roll.c` `main.c` | **`laju`** |
| Info lagu, kartu Bagikan | `tags.c` | **`layar-info`** **`layar-share`** **`layar-shareweb`** `layar-nirkabel2` |
| Empat bahasa | `text.c` | **`layar-shots`** `layar-besar1` dan banyak bagian lain di akhirnya |
| Ketukan acak | | **`layar-acak-1`** **`layar-acak-2`** |

## Daya dan Disc

| Fitur | File | Bagian uji |
|---|---|---|
| Status dan kesehatan baterai | `cell.c` `port.c` | **`layar-baterai`** **`layar-sel`** |
| Pemakaian baterai tiap jam selama musik | `usage.c` | **`layar-pakai`** **`layar-pakai2`** `layar-sel` `inti` |
| Mengisi baterai | `port.c` | **`layar-isi`** **`layar-kabel`** **`pemutar-charge`** |
| Timer tidur | | **`layar-tidur`** **`layar-bantal`** **`layar-malam`** `layar-serah` `layar-serah2` `layar-mati` `layar-usai` `layar-diam` `layar-tangan` |
| Disc mati sendiri | `main.c` | **`layar-mati`** **`layar-usai`** **`layar-diam`** **`layar-tangan`** **`mati`** **`tolak`** **`bandel`** |
| Setelan dan data dari player bawaan | `stock.c` | **`layar-disc`** `inti` |
| Penyimpanan | `storage.c` | **`layar-simpan`** **`layar-simpan2`** |

## Pembaruan dan perawatan

| Fitur | File | Bagian uji |
|---|---|---|
| Cek pembaruan, memasang, membuka versi baru | `update.c` `about.c` `main.c` | **`pembaruan`** **`layar-tentang`** **`layar-tentang2`** **`lagi`** **`layar-serah`** **`layar-serah2`** `rilis` |
| Yang baru di tiap versi: di Tentang, sebelum Perbarui, dan sesudahnya | `news.c`, `assets/yang-baru.txt` | **`inti`** **`layar-tentang`** **`layar-tentang2`** `pembaruan` `rilis` |
| Kabar versi baru: sekali sehari, bila dinyalakan | `update.c` `lyrics.c` | **`pembaruan-kabar`** **`layar-kabar`** **`layar-kabar2`** |
| Simpanan pengguna | `store.c` | **`inti`** `layar-resume` |
| Jejak kunjungan ini dan sebelumnya, mode aman, laporan | `guard.c` `report.c` | **`gambar-jejak`** **`layar-careful`** `layar-macet` `layar-play` `layar-shots` |
| Alat rilis | `tools/buat_terbaru.py`, `tools/cek_rilis.py` | **`rilis`** |
| Zip di Releases GitHub, dan jumlah unduhannya | `.github/workflows/rilis.yml`, `tools/taruh_rilis.sh`, `tools/catatan_rilis.py`, `tools/unduhan.py` | **`rilis`** |
| Program yang dirilis, apa adanya | `tests/program.sh` | `periksa.sh program`: isi `dist/` dibuka, disentuh, memutar lagu, dan ditutup di Disc tiruan |
| Dokumen dan tabel ini | `tools/cek_dokumen.py` | **`dokumen`** |

## Yang menyentuh banyak fitur

| Kalau mengubah | Jalankan juga |
|---|---|
| `ui.c` di satu halaman | bagian halamannya, `layar-shots`, `layar-moment`, `'layar-besar*'`, `'layar-menu*'` |
| `draw.c`, `roll.c`, atau `text.c` | `'layar-besar*'` `'layar-menu*'` `'layar-huruf*'` `layar-shots` `layar-jari` `laju` |
| `store.c` (isi file simpanan) | `inti` `layar-resume` `layar-careful`, lalu `periksa.sh silang` |
| `power.c` (cahaya layar) | `layar-power` `layar-redup` `layar-panel2` `layar-wajah3` `layar-kunci` `layar-layar` |
| `clock.c` atau `zone.c` | `inti` `layar-jam` `layar-jam2` `'layar-zona*'` `layar-redup` `layar-bulan` |
| `library.c` (isi `koleksi`) | `inti` `layar-card` `layar-baru`, lalu `periksa.sh silang` |
| `player.c` atau `audio_out.c` | `'pemutar-*'` `layar-play` `layar-silang`, lalu `periksa.sh mips` |
| `lyrics.c` (utas yang memegang Wi-Fi) | `jaringan` `'lirik-*'` `'pembaruan*'` `layar-net` `layar-unduh` `'layar-kabar*'` |
| `main.c` | `utama` `buta` `mati` `tolak` `bandel` `lagi` `laju` |
| Utas baru, atau data yang dipakai dua utas | `periksa.sh ras <bagiannya>` |
| Apa pun, sebelum rilis | `periksa.sh rilis` |
