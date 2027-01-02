# Catatan pengembangan Rimakata

Untuk siapa pun yang melanjutkan Rimakata. Isinya: alasan di balik keputusan, apa yang terjadi saat dicoba di Disc sungguhan, perilaku perangkat yang tidak tertulis di dokumentasi, dan cara menguji serta mencari kesalahan.

**Dokumen lain:** [peta fitur](fitur.md) (file dan uji tiap fitur), [rancangan](rancangan.md) (aturan perilaku dan susunan kode), [panduan pasang](panduan-pasang.md) (untuk pengguna), [privasi](privasi.md) (yang dibaca, disimpan, dan dikirim), [README](../README.md) (cara membangun).

**Keadaan saat ditulis (1 Januari 2027):**
- **1.1.0** membuat Disc memulai ulang pada pembukaan pertama. Versi ini tidak boleh dipakai.
- **Sudah terbukti di Disc:** memasang dan membuka, memutar lagu, Wi-Fi dan lirik (1.0.1), headphone Bluetooth (1.1.3), USB Audio ke AkLIAM PD6 (sejak 1.1.4), halaman volume (1.1.7), pengisian baterai, **Isi baterai**, dan pencarian (1.2.0), lagu tanpa jeda (1.2.1), Bluetooth yang cepat, kunci layar, pengisian di Pure Music (1.3.0), pindah lagu lewat Bluetooth tanpa senyap (1.4.0), pembukaan dan penyalaan Bluetooth yang lebih cepat, 192 kHz dan volume yang seketika lewat USB, dan kapasitas baterai (1.5.0), serta pembaruan langsung dari Disc, unduhan lirik untuk 653 lagu, dan headphone yang menyambung ulang sendiri (1.8.0). Sejak 1.12.0 juga tombol di headphone, jeda pendek lewat Bluetooth tanpa senyap, dan sisa ruang kartu.
- **1.4.0** mengubah volume menjadi per satu angka, menambah pilihan layar, latar lirik, kesehatan baterai, lirik tanpa waktu, dan sumber lirik cadangan, serta mengganti layar kunci. **1.4.1** memperbaiki pencarian lirik. **1.5.0** menambah logo saat dibuka, mempercepat pembukaan dan penyalaan Bluetooth, dan membuat tombol daya hanya menampilkan layar kunci. **1.5.1** mematikan Disc setelah timer tidur dan setelah lama tidak dipakai, dan menghapus tunggu belasan detik saat pindah lagu selagi lirik dicari. **1.6.0** menambah halaman Tentang dan pembaruan langsung dari Disc. **1.6.1** menambah jam di layar kunci, dua playlist yang terisi sendiri, dan ukuran huruf lirik, serta mengamankan penyimpanan playlist. **1.7.0** menambah lompatan 15 detik dan ingatan tempat untuk lagu panjang, folder, urutan acak yang diingat, crossfeed, dan DSD. **1.8.0** menambah unduhan lirik untuk banyak lagu dan pengaturan urutan antrean serta playlist. **1.9.0** membuat jam di layar kunci besar dan bertanggal, mengingat suara untuk tiap headphone, meneruskan musik setelah Bluetooth sempat putus, dan menambah Terakhir diputar, Penyimpanan, Cara pakai, serta perintah untuk seluruh isi album. **1.10.0** menambah mode malam, urutan lagu dan album, huruf menu yang besar, dan ganti nama playlist, serta membuat guliran lebih halus. **1.11.0** mengganti papan ketik menjadi QWERTY, dan teks yang diketik bisa digeser dan diperbaiki di tengahnya; pengguna sudah memakainya di Disc. **1.12.0** menambah tombol di headphone Bluetooth, rangkuman bulanan, pencarian yang memaafkan salah ketik, pemakaian baterai, Kabar versi baru, dan halaman Yang baru, serta mengelompokkan Pengaturan. **1.12.1** sampai **1.12.4** menambah terjemahan lirik, dan membuat berpindah headphone serta album dengan sample rate bercampur tidak lagi terputus-putus. Selain yang disebut di atas, yang baru sejak 1.5.1 **belum dipastikan** di Disc. Yang baru diuji dengan tiruan tercantum di [bagian 6](#6-yang-belum-diketahui-dan-langkah-berikutnya).

## 1. Tujuan, batas, dan keputusan

Tujuannya pemutar musik dengan lirik berjalan untuk Snowsky Disc (layar bulat 360×360, prosesor MIPS), dipasang dari kartu TF. Firmware tidak diubah dan tidak dibongkar. Zip pembaruan firmware terenkripsi dan sengaja tidak disentuh.

| Keputusan | Alasan |
|---|---|
| C + LVGL 8.4 dari SDK | Ringan untuk perangkat dengan RAM 120 MB, sama dengan contoh resmi, dan simulatornya bisa memakai kode layar yang sama. |
| Decoder firmware (`libfiio_decoder.so`) | Semua format sudah ada di perangkat. Decoder sendiri hanya menggandakannya. |
| Tag dibaca sendiri (`src/tags.c`) | Fungsi info ringkas milik firmware tidak memberi data yang bisa dipakai (lihat 1.0.0). Decoder juga jadi khusus untuk pemutar. |
| Rimakata tidak berjalan bersama player bawaan | Firmware menghentikan `mq_player` saat aplikasi pihak ketiga dibuka dan memulihkannya saat ditutup. SDK baru mengusulkan mode layanan untuk player bawaan; mode itu belum ada. Karena itu Rimakata harus menjadi player lengkap. |
| Lirik dari LRCLIB | Permintaan awal pengguna adalah sumber seperti Musixmatch. Pengguna lalu menyetujui LRCLIB. |
| Empat wajah layar kunci, panel cepat dari tepi atas, kecerahan milik Rimakata sendiri, dan zona waktu menurut wilayah (1.12.5) | Pilihan dan permintaan pengguna; lihat [1.12.5](#1125) |
| Terjemahan diunduh di latar belakang, dengan satu tombol yang menunjukkan keadaannya (1.12.4) | Permintaan pengguna: menunggunya terlalu lama, dan sesudah jatahnya habis Disc masih mencari; lihat [1.12.4](#1124) |
| Lewat Bluetooth, laju lagu disesuaikan oleh Rimakata; lewat colokan dan USB tidak pernah (1.12.4) | Headphone Bluetooth hanya menerima satu laju, dan aliran baru untuk tiap laju berarti hampir dua detik senyap |
| Pakai atau tanpa terjemahan dipilih di layar lirik, dan yang belum ada diunduh per lagu (1.12.3) | Permintaan pengguna. Menampilkan yang sudah tersimpan dan mengirim ke internet adalah dua hal yang berbeda; lihat [1.12.3](#1123) |
| Terjemahan lirik oleh MyMemory, mati sejak awal, dengan jatah yang disebut di layar (1.12.2) | Pilihan pengguna, setelah melihat bahwa hampir semua file liriknya hanya satu bahasa; yang lain dibandingkan di [1.12.2](#1122) |
| LRCMux sebagai sumber cadangan yang mati sejak awal (1.4.0) | Pengguna meminta Genius dan YouTube. API resmi keduanya tidak memberi lirik; alasannya ada di [riwayat 1.4.0](#sumber-lirik-lain) |
| Pencocokan ketat: judul, artis, dan durasi (selisih kurang dari 3 detik) | Lirik yang salah lebih mengganggu daripada tidak ada lirik. Kalau ragu, tidak ditampilkan. |
| Wi-Fi jalur utama, `.lrc` jalur cadangan | Permintaan pengguna. Hasil unduhan disimpan sebagai `.lrc` di samping lagu, jadi Wi-Fi hanya perlu sekali. File yang sudah ada tidak pernah ditimpa. |
| Wi-Fi dikelola sendiri (`src/wifi.sh`) | Firmware mematikan `wpa_supplicant` dan `udhcpc` saat aplikasi dibuka. Skrip ini hanya mengurus proses miliknya sendiri. |
| Fungsi tombol volume mengikuti Settings di Disc | Pengguna tidak perlu mengatur dua kali. Bila tombol dipakai mengganti lagu, Vol+ = sebelumnya dan Vol− = berikutnya, seperti di manual Disc. Di kode Disc Albums arahnya terbalik, jadi **arah ini belum dipastikan di alat.** |
| Setelan Disc hanya dibaca, tidak pernah ditulis | Setelan diubah di satu tempat, yaitu Disc. Menulis ke basis data player bawaan bisa merusaknya. |
| Equalizer dihitung sendiri (`src/eq.c`) | Equalizer Disc adalah bagian dari program `mq_player`, bukan chip suara, jadi tidak menjangkau aplikasi lain. |

[Disc Albums](https://github.com/pipe-code/disc-albums) (MIT) menjadi acuan karena terbukti jalan di Disc. Yang diambil hanya pengetahuannya, bukan kodenya.

## 2. Riwayat versi

### 1.0.0
Lulus semua pengujian di PC dan emulator, lalu gagal di Disc:

| Gejala | Sebab |
|---|---|
| "Install failed, check app.json and the executable" | Kemungkinan besar yang diketuk `app.json` dari ZIP kode sumber, tanpa file `rimakata` di sebelahnya. `app.json` lalu dipindah ke `assets/`, dan `dist/rimakata.zip` hanya berisi folder `apps`. |
| Lagu ditolak: "This song can't be played" | Rimakata mengandalkan `GetAudioMediaInfoSimple`. Laporan dari Disc menunjukkan jumlah album sama persis dengan jumlah folder, artinya tidak satu pun tag terbaca. File lagunya sehat. |
| Ikon terpotong di layar utama | Gambarnya terlalu besar. |
| Tekanan kedua tombol daya diabaikan | Driver bergantian mengirim kode 259 dan 265; hanya 259 yang dikenali. Ditemukan dari kode Disc Albums. |

### 1.0.1
**Yang diubah:** pembaca tag sendiri, decoder ditulis ulang mengikuti aturan di bagian 3, ikon 144×144, kode tombol 265, bentuk PCM baru (20 ms × 25), prioritas utas suara, dan laporan yang tersimpan sendiri saat lagu atau suara gagal.

**Hasil di Disc:** koleksi terbaca lengkap dengan album yang benar, lagu diputar, Wi-Fi tersambung, dan lirik terunduh. Masalah yang tersisa:

- **Suara hilang setelah menyentuh "Adjust timing".** Bagian bawah tombol itu berada di zona cincin tepi, jadi ketukan di sana bisa terbaca sebagai pindah posisi lagu. Saat pindah posisi, `ao_stop()` hanya memanggil `pcm_stop` lalu memakai PCM yang sama lagi. Laporan tidak memuat satu pun error. Contoh SDK dan Disc Albums menutup lalu membuka ulang PCM. Ini dugaan yang kuat, dan baru terbukti setelah perbaikannya dicoba di Disc.
- **Geser kiri/kanan di layar lirik terasa tidak berfungsi.** Di simulator berfungsi. Kemungkinan lagunya berganti tetapi suaranya hilang karena sebab yang sama, dan layar lirik tidak menampilkan judul. Layar "Geser waktu" memang mengabaikan geseran ke samping.
- Pengguna mengharapkan player lengkap (album, artis, genre, favorit, playlist), bukan hanya album dan lirik.

### 1.1.0
Diminta pengguna setelah mencoba 1.0.1: perbaikan suara dan geseran di layar lirik, tampilan player yang lengkap, dan setelan yang tidak perlu diatur dua kali.

**Kesalahan yang diperbaiki**

| Gejala | Sebab | Sekarang |
|---|---|---|
| Suara hilang setelah menyentuh pengatur waktu lirik | Kesalahan di kode Rimakata: `ao_stop()` menghentikan PCM lalu memakainya lagi. Disc menerima data itu tanpa error, tetapi tidak membunyikannya. | PCM selalu dibisukan dan ditutup, lalu DAC dan PCM disiapkan dari awal. Perangkat tiruan kini menghitung suara yang dikirim ke PCM mati, dan semua pengujian menuntut jumlahnya 0. |
| Pengatur waktu mengganggu lagu | Tombolnya berimpit dengan cincin pindah posisi. | Cincin dihapus. Pengatur waktu menjadi satu baris di layar lirik dan hanya menggeser kata-katanya. |
| Geser kiri/kanan di layar lirik terasa mati | Kemungkinan lagunya berganti tanpa suara, dan judulnya tidak terlihat. | Geseran mengganti lagu di layar putar dan lirik, juga saat pengatur waktu terbuka. Judul tampil di atas lirik. |
| Geseran waktu hilang saat pindah lagu selagi pengaturnya terbuka | Ditemukan pengujian: nilainya hanya disimpan saat layar ditutup. | Disimpan untuk lagu lama sebelum lagu baru dimulai. |
| Bilah kecil di bawah daftar tanpa sampul | Ditemukan dari tangkapan layar: gambar lama masih dianggap terpasang. | Catatan gambar dikosongkan setiap layar dibangun ulang. |

**Yang baru**
- **Tampilan.** Beranda, album, artis, genre, playlist, disukai, semua lagu, antrean, acak, ulangi, dan menu lagu. Susunannya ada di [rancangan](rancangan.md).
- **Setelan dari Disc** (`src/stock.c`): balans, filter DAC, DRE, batas volume, fungsi tombol volume, equalizer, dan bahasa.
- **Wi-Fi bersama** (`src/wifi.c`): jaringan yang tersimpan di Disc langsung dipakai. File gabungannya dihapus setelah setiap pemakaian karena memuat sandi.
- **Favorit dan playlist** (`src/lists.c`): favorit dari Disc diambil sekali ke "Disukai"; playlist Disc tampil tetapi tidak bisa diubah. Milik Rimakata disimpan sebagai `.m3u8` di `apps/rimakata/playlist`.
- **Bluetooth** (`src/bt.c`, `src/bt.sh`): memakai BlueZ dan BlueALSA milik firmware, jadi perangkat yang sudah dipasangkan di Disc langsung dikenal. Kalau sambungan putus, lagu dijeda dan tidak berpindah ke colokan.

**Yang sengaja tidak ada**
- Belum diterapkan: gain (`VOL_MODE`), gapless, dan lama layar menyala dari Disc.
- Tidak bisa dari dalam aplikasi: menerima Bluetooth, AirPlay, dan USB DAC. Ketiganya membutuhkan player bawaan, yang dihentikan firmware saat aplikasi dibuka.

**Hasil di Disc:** perangkat memulai ulang pada pembukaan pertama.

### 1.1.1
**Yang terlihat di kartu setelah kejadian itu:** `sampul/` disentuh pukul 17:19:16 dan `playlist/Disukai.m3u8` ditulis pukul 17:19:22, jadi aplikasi berjalan sedikitnya 8 detik dan sudah membaca favorit Disc. Tidak ada satu pun sampul yang selesai, dan tidak ada laporan baru.

**Penyebab yang paling mungkin: memori habis.** Bila memori habis, sistem tersendat, skrip firmware terlambat memberi makan watchdog, dan seluruh perangkat dimulai ulang.
- *Terukur:* dengan tiruan koleksi besar (ratusan FLAC, sampul sampai 3600 × 3600) dan memori sebesar Disc, membuka daftar Album di 1.1.0 memuncak di 102 MB. Pagar memorinya menaksir 8 byte per piksel dan menyisakan 8 MB, padahal JPEG progresif butuh sekitar 12 byte per piksel.
- *Belum terbukti:* bahwa itulah yang terjadi pada pembukaan tersebut. Tidak ada log dari saat kejadian. Penyebab lain yang belum bisa dicoret: perintah filter atau DRE ke DAC, dan utas suara real-time.

| Yang diubah | Hasil |
|---|---|
| JPEG dibaca bertahap dan langsung diperkecil (`src/jpeg.c`) | Puncak untuk satu sampul paling banyak 5 MB; seluruh aplikasi 28 MB di tiruan kartu yang sama |
| Gambar di dalam lagu dibaca dari tempatnya, tidak disalin ke memori dulu | Hemat sampai 16 MB |
| Jejak di kartu dan mode aman (`src/guard.c`) | Kejadian berikutnya meninggalkan bukti dan tidak berulang terus |
| Utas suara tidak lagi real-time; filter dan DRE dikirim sekali saja | Dua tersangka lain ikut dikurangi |
| Tata letak dihitung segera setelah halaman dibangun ulang | Ketukan pada saat itu tidak hilang lagi (di pengujian: gagal 3 dari 12 kali, lalu 0 dari 22) |

**Yang baru, atas permintaan pengguna:** Info lagu, dan Bagikan dengan kartu kualitas dan kartu lirik.

**Hasil di Disc** (dari `jejak.txt`, 27 Desember 2026): dibuka satu kali, berjalan 300 detik, ditutup dengan normal, dan tidak ada `jejak-restart.txt`. Memori yang tersedia 77–84 MB sepanjang waktu, termasuk saat membaca sampul 17,6 MB. Layar putar, lirik, antrean, Info lagu, dan Bagikan sempat dibuka. Setelan Disc terbaca: mode 0, filter 5, DRE 1. Baru satu kali percobaan, dan penyebab restart di 1.1.0 tetap belum terbukti.

### 1.1.2
Geser ke kanan dari tepi kiri untuk kembali. Pengguna terbiasa dengan gerakan itu di player bawaan, sedangkan di layar putar dan lirik geser ke kanan berarti lagu sebelumnya. Lebar tepinya 56 piksel dan **belum dicoba di Disc**; layar sentuhnya mungkin kurang peka di tepi.

**Hasil di Disc** (`jejak.txt`, 27 Desember 2026): berjalan 569 detik, ditutup normal, memori 74–84 MB. Pengguna melaporkan Bluetooth tersambung tetapi tidak bersuara, dan kartu lirik tidak muncul.

### 1.1.3
| Masalah | Sebab | Perbaikan |
|---|---|---|
| Bluetooth tersambung, tidak bersuara | *Terhitung:* volume memakai langkah redaman DAC, jadi 40–60% berarti −40 sampai −36 dB, dan BlueALSA meredam sekitar 10 dB lagi (`--initial-volume=48`). *Belum terbukti* bahwa itu satu-satunya sebab. | Volume Bluetooth sendiri (awal 50%, sekitar −10 dB); volume BlueALSA dinaikkan ke 96/127 selama dipakai lalu dikembalikan |
| "Tersambung" padahal jalur suaranya belum tentu ada | `bt.sh` hanya memeriksa `Connected: yes`, dan radio dinyalakan sebelum BlueALSA siap | BlueALSA dulu, baru radio; jalur A2DP diperiksa dengan `bluealsa-cli`, dan disambung ulang sekali bila tidak ada |
| Kartu lirik tidak muncul | Lirik baru dicari lewat Wi-Fi saat halaman lirik dibuka, dan kartu tidak diperbarui | Menu "Bagikan lirik" sendiri, yang mencari dan mengisi kartunya |

Yang baru: menu Equalizer (perubahan terdengar tanpa menghentikan lagu, dengan peralihan halus), langkah Bluetooth di `jejak.txt`, dan bagian `[USB]` serta `[Bluetooth sound]` di laporan.

**Rencana keluaran USB.** Disc juga dipakai sebagai pengirim digital ke DAC atau DAP lain. Mode USB AUDIO di Disc [mengirim suara digital lewat Type-C](https://www.fiio.com/newsinfo/1111815.html). Menurut [catatan diskOS](https://github.com/b0hemia/diskOS/blob/main/docs/HARDWARE.md), pengendali USB-nya bisa menjadi host. Yang belum diketahui: apakah peran `host` bisa diatur dari aplikasi, dan bagaimana dengan arah daya Type-C, karena `power_manage: "y"` membuat firmware memilih menerima daya. Bagian `[USB]` di laporan hanya membaca keadaannya.

**Hasil di Disc** (`jejak.txt`, 27 Desember 2026): berjalan sekitar 3,5 menit, ditutup normal. Pengguna memastikan musik terdengar di headphone Bluetooth. Volume BlueALSA sebelumnya memang 31 dari 127, jadi dugaan volume terbukti. Sinyal terkeras −9 sampai −10 dB.

### 1.1.4
**DAC USB tidak terbaca.** Laporan 1.1.3 diambil di mode USB Audio dengan DAP terpasang: peran port `host`, driver `snd-usb-audio` ada, tetapi tidak ada perangkat USB dan hanya kartu suara 0. Menurut [catatan snowsky-disc-qemu](https://github.com/eudj1n/snowsky-disc-qemu/blob/2.x/research/docs/reports/third-party-apps.md), dengan `power_manage: "y"` pengawas firmware menjalankan "switch USB-C to sink and disable OTG" sebelum aplikasi terbuka, sehingga DAC kehilangan sambungan. SDK menyediakan `"n"` untuk aplikasi yang mengatur pengisian dan peran daya sendiri.

| Keputusan | Alasan |
|---|---|
| `power_manage: "n"`, dan port dibiarkan di mode USB Audio | Tidak perlu perintah daya apa pun; keadaan dari player bawaan diharapkan tetap |
| Di mode lain, `port` menirukan pengawas firmware | Tanpa itu, baterai tidak terisi atau batas 80% diabaikan |
| Tidak menyalakan 5 V sendiri | Nomor perintah untuk peran sumber daya tidak diketahui, dan menebak perintah ke chip daya berbahaya |
| Argumen pengawas dibaca dari `/proc/<induk>/cmdline` | Pendaftaran lama tetap `"y"` sampai `app.json` diketuk lagi; dua pengatur pengisian tidak boleh berjalan bersama |

**Belum terbukti:** apakah player bawaan sendiri mematikan 5 V saat menyerahkan layar ke aplikasi. Kalau ya, DAC tetap hilang, dan `jejak.txt` akan berisi `usb: still no DAC after 10 s`. Langkah berikutnya saat itu adalah `SGM41513_OTG_ON` (`0x2000492c`), yang memang dikirim player bawaan, dengan persetujuan pengguna.

**Yang baru, atas permintaan pengguna:** satu menu Bagikan dengan tiga kartu, kontrol player yang lebih lapang, warna menu, timer tidur, dan status baterai. Alamat Bluetooth disamarkan di `laporan.txt`.

**Pengujian:** 3.798 pemeriksaan di PC lulus pada jalan penuh terakhir dengan satu kegagalan, yaitu batas waktu tes penyambungan ulang Bluetooth saat komputer sibuk; tes itu lulus 12 dari 12 kali saat diulang, lalu dibuat menunggu keadaan. Sebagai kode MIPS, satu dari 18 jalan tes jeda melaporkan satu sampel hilang saat emulator penuh; 16 ulangan berikutnya lulus, sama dengan kode 1.1.3. Penyebabnya baru ditemukan di 1.2.0: hitungan ujinya yang salah.

### 1.1.5
**Hasil 1.1.4 di Disc:** USB Audio bersuara di AkLIAM PD6. Menurut `jejak.txt`, 1.1.4 dibuka 20 menit (1.228 detik) lalu ditutup dengan normal. PD6 menerima 32-bit pada 48 dan 96 kHz, dan memori tersedia 75 sampai 84 MB. Saat PD6 dilepas, pesan "terputus" langsung tertimpa "belum terbaca"; diperbaiki di 1.1.5. Dengan PD6 di volume 100%, volume Rimakata 5 sudah kencang.

**Sebab:** dua volume berurutan, dan kurva lama (pangkat 1,661) melompat di bawah: 1 ke 2 naik 10 dB, 5 ke 10 juga 10 dB.

| Keputusan | Alasan |
|---|---|
| Volume USB lurus dalam desibel, 0,6 dB per angka | Tiap tekan tombol terasa sama, 3 dB. Di setiap angka lebih pelan daripada kurva lama, jadi pembaruan tidak pernah mengagetkan |
| Di atas 40 harus disetujui, sekali tiap sambungan | Volume DAC tidak bisa dibaca, dan bisa berubah selama kabel dilepas |
| Kenaikan paling cepat 15 dB per detik, mulai dari senyap saat tersambung | Memberi waktu melepas headphone |
| Tidak menampilkan perkiraan desibel di telinga | Tanpa volume DAC dan kepekaan headphone, angkanya akan menyesatkan |

**Kartu Bagikan** kini mengikuti lagu yang diputar. Sebelumnya sengaja dikunci ke lagu saat dibuka, dan pengguna melaporkannya sebagai kesalahan.

**Pengujian:** 3.904 pemeriksaan di PC lulus pada jalan penuh terakhir; satu yang gagal karena langkah tesnya sendiri sudah dibetulkan dan lulus saat bagian itu diulang, dan inti serta layar yang berubah juga diuji sebagai kode MIPS. Belum dicoba di Disc.

### 1.1.6 dan 1.1.7
**Laporan 1.1.5 di Disc:** lewat PD6, musik berhenti-berhenti setelah volume dinaikkan melewati 40. Menurut `jejak.txt`, suara dimulai ulang empat kali pada detik 73 sampai 89 dengan volume 75, tanpa tombol, galat, atau sambungan yang putus. Dengan 1.1.6, yang hanya menambah catatan, pengguna melaporkan masalahnya tidak muncul lagi.

**Sebabnya belum terbukti.** Dugaan: ampli atau pasokan daya PD6 kewalahan saat volumenya tinggi. Catatan 1.1.6 (7 menit, normal) menunjukkan volume 85 lewat PD6 tanpa macet atau kehabisan data, jadi sinyal kuat dari Rimakata saja bukan penyebabnya. Bluetooth selalu diam sekitar 1,9 detik di awal, lalu lancar. Sejak 1.1.6, `jejak.txt` mencatat:

| Baris | Arti |
|---|---|
| `player: a song from`, `paused at`, `goes on at`, `jumps from`, `over at` | Kenapa suara mulai atau berhenti |
| `player: waited … ms for the song` | Data dari kartu terlambat |
| `sound: the DAC was stuck`, `sound: ran dry` | Aliran suara macet, atau cadangannya habis |
| `sound: USB took 4 s, loudest … dB` | Seberapa kuat sinyal yang dikirim |

**1.1.7** menambah halaman volume dengan penggeser, atas permintaan pengguna. Penggesernya sengaja tidak ada di papan kecil, supaya tidak terpencet. Setelah pertanyaan volume disetujui, volume hanya naik ke 45, sejauh apa pun jari sudah bergeser.

### 1.2.0
**Laporan 1.1.7 di Disc:** baterai tidak terisi selama Rimakata terbuka. `jejak.txt` di mode Pure Music berisi `port: device, looked after by Rimakata`, lalu `the charger didn't answer, trying again`.

**Sebabnya:** pembacaan satu byte dari `/dev/aw35615` mengisi byte-nya tetapi mengembalikan 0, bukan 1. Rimakata menganggap 0 sebagai kegagalan, jadi pengisian tidak pernah dinyalakan sejak 1.1.4. Layar pengisian firmware malah mensyaratkan nilai 0 itu. Tiruannya mengembalikan 1, sehingga semua pengujian lulus. Sekarang yang diperiksa hanya apakah ada galat dan apakah byte-nya terisi, dan tiruannya meniru driver yang asli.

**Sebab kedua:** di mode USB Audio port memberi daya ke DAC, jadi memang tidak ada yang diisi. Menu **Isi baterai** membaliknya atas permintaan pengguna.

| Keputusan | Alasan |
|---|---|
| Port tidak dibalik otomatis saat DAC dicabut | Perintah untuk mengembalikannya tidak diketahui, dan DAC bisa saja disambungkan lagi |
| Tanpa jeda dengan satu decoder, memakai sisa isi penyangga | Decoder firmware hanya menerima satu lagu. Membuka lagu di Disc perlu 17 sampai 91 ms, sedangkan penyangganya 500 ms |
| Lanjut otomatis aktif sejak awal | Musik yang berhenti sendiri lebih sering mengganggu, dan bisa dimatikan dengan satu ketukan |

**Tinjauan ulang sebelum dirilis** (pemutar, pengisian, kenyamanan, dokumentasi) menemukan hal-hal berikut, dan semuanya sudah diperbaiki:

| Temuan | Perbaikan |
|---|---|
| Satu lagu yang diulang hanya tersambung tanpa jeda setiap kali kedua | Pemutar diberi tahu lagu berikutnya setiap kali lagu berganti |
| Melompat ke ujung lagu yang lebih panjang dari tag-nya memutarnya dari awal | Lompatan dibatasi sampai akhir lagu |
| Musik berjam-jam tanpa jeda: jam sistem dan jam chip suara pelan-pelan menjauh, lirik ikut bergeser | Dicocokkan tiap 10 detik dengan `pcm_get_delay` |
| Petir hanya berarti perintah diterima, tetapi mematikan peringatan baterai | Peringatan tetap muncul kalau persennya turun selagi petir tampil |
| Pengisian tidak melihat suhu, padahal layar pengisian firmware membatasinya 0 sampai 55 °C | Batas yang sama; setelah terlalu panas, menunggu sampai 52 °C |
| Batas 80% dari Disc terlihat seperti pengisian yang gagal | Muncul "Pengisian dibatasi 80%" |
| Sentuhan pertama pada layar redup bisa melompatkan lagu | Garis waktu dan baris lirik mengabaikan sentuhan itu |
| Geser kembali dari tepi kiri di halaman volume mengeraskan suara | Sentuhan dari tepi kiri tidak pernah mengubah volume |
| Usapan ke samping yang melewati garis waktu memindahkan posisi lagu | Usapan cepat mengganti lagu; hanya geseran pelan yang mencari posisi |
| Mengetuk lagu yang sedang berjalan di daftar lain mengulangnya dari awal | Lagu diteruskan, dan daftar itu menjadi antrean |
| "Sebelumnya" di lagu pertama melompat ke lagu terakhir | Lagu pertama kembali ke awalnya |
| **Isi baterai** langsung memutus jalur DAC | Bertanya dulu |
| Layar redup 8 detik setelah jeda, juga saat mengetik sandi | 30 detik di halaman yang perlu dibaca atau diisi |
| Pemberitahuan DAC atau Bluetooth terputus hilang kalau layar mati | Ditampilkan begitu layar menyala |

**Tes jeda** di emulator yang sibuk kembali melaporkan "satu sampel hilang", seperti pada 1.1.4. Ternyata tes itu juga menghitung pengulangan lebih dari 10 sampel sebagai kehilangan. Setelah keduanya dipisahkan, 14 jalan serentak dengan 140 jeda tidak kehilangan satu sampel pun, dan mengulang paling banyak 40 sampel (0,8 ms).

| Baris baru di `jejak.txt` | Arti |
|---|---|
| `port: charging; plug 1 (0), meter 900 (4), battery 50 %, limit 80 %` | Keadaan pengisian, tiap kali berubah: `nothing on the plug`, `the plug brings no power`, `held at 80 %`, `too cold or hot to charge`, atau `charging`. Angka dalam kurung adalah nilai yang dikembalikan driver |
| `port: before charging: current …, … uV, temp …, … %` | Isi pengukur baterai sebelum pengisian dinyalakan. Baris `while charging` muncul setelah sekitar 3 detik (sejak 1.2.1), 15 detik, dan 10 menit. Kalau arusnya tidak berubah, perintahnya diterima tetapi baterai tidak terisi |
| `port: no charging, … (…, error …); … trying again` | Langkah pengisian yang gagal, nilai yang dikembalikan driver, dan nomor galatnya |
| `port: takes power instead of feeding a DAC` | **Isi baterai** dipilih |
| `player: on to the next song without a break, opened in … ms` | Lagu tersambung tanpa jeda. Lebih lama dari penyangganya berarti ada jeda: 500 ms, Bluetooth 200 ms, USB pada sample rate tinggi bisa 80 ms |
| `queue: … songs like the last one follow` | Lanjut otomatis menambah lagu |

### 1.2.1
**Laporan 1.2.0 di Disc:** baterai terisi, tetapi ikon baterai di Rimakata tidak berubah. Dari `jejak.txt`, di mode USB Audio lewat **Isi baterai**:

```
61.6 port: before charging: current -136000, 4059000 uV, temp 365, 79 %
61.6 port: charging; plug 1 (0), meter 1771 (4), battery 79 %, limit 80 %
62.6 port: the plug brings no power; plug 1 (0), meter 47 (4), battery 79 %, limit 80 %
65.6 port: before charging: current 800, 4081000 uV, temp 365, 79 %
65.6 port: charging; plug 1 (0), meter 1662 (4), battery 79 %, limit 80 %
72.7 port: held at 80 %; plug 1 (0), meter 1553 (4), battery 80 %, limit 80 %
80.7 port: the plug brings no power; plug 1 (0), meter 49 (4), battery 80 %, limit 80 %
```

| Sebab | Perbaikan |
|---|---|
| Batas 80% aktif dan sudah tercapai, jadi pengisian ditahan. Ikonnya lalu sama persis dengan ikon tanpa pengisi daya | Petir tampil selama pengisi daya terpasang; isinya hijau bila mengisi, putih bila ditahan |
| Keadaan pengisi daya baru dibaca bersama persennya, jadi terlambat sampai 10 detik. Pengisian di atas hanya berlangsung 7 detik, dan sebagian besar terjadi saat halaman lain terbuka | Utas pengisian membangunkan layar begitu keadaannya berubah |
| Tepat setelah port dibalik masih ada sisa 5 V dari Disc sendiri, dan selama sedetik itu dikira pengisi daya | Colokan baru diperiksa sedetik setelah dibuka |

| Keputusan | Alasan |
|---|---|
| Petir putih kecil di atas gambar baterai | Dipilih pengguna dari enam bentuk; persennya tetap terlihat dari gambar yang sama |
| Celah di sekeliling petir memakai warna rata-rata sampul di belakangnya | Celah hitam terlihat seperti garis tebal di atas sampul |
| "Pengisian ditunda: suhu" muncul seperti "Pengisian dibatasi 80%" | Tanpa itu, baterai yang terlalu panas atau dingin terlihat seperti pengisian yang gagal |

### 1.3.0
Tiga pemicu: Bluetooth terasa lambat, ada komentar di forum yang curiga kodenya mengambil data keamanan, dan layar mudah terpencet di saku.

**Bluetooth.** Dari `jejak.txt` 1.1.3 sampai 1.2.0, menyambung selalu butuh sekitar 27 detik, berhasil atau gagal. Dua kali terakhir gagal dan tidak pernah diulang. Setiap mulai memutar ada senyap sekitar 1,9 detik.

| Sebab | Perbaikan |
|---|---|
| `bluetoothctl --timeout N` di BlueZ 5.54 selalu menunggu N detik penuh, walau jawabannya sudah ada. Satu kali menyambung memakai lima perintah seperti itu | Tanpa `--timeout`, program itu keluar begitu selesai. Skrip menjaga batas waktunya sendiri (`ask` di `bt.sh`) dan memeriksa tiap 0,2 detik |
| "Tersambung" baru tampil setelah daftar perangkat dibaca ulang | Ditampilkan dulu, daftarnya menyusul |
| Hanya sekali mencoba, dan tidak pernah memeriksa apakah headphone masih ada | Daftar sambungan ditanyakan ke kernel tiap 3 detik; yang hilang dicoba lagi |
| Gangguan suara beberapa detik membuat Rimakata sendiri yang memutus headphone | Aliran disiapkan ulang (`snd_pcm_prepare`), atau jalurnya diminta lagi tanpa memutus sambungan |
| Headphone butuh sekitar 2 detik untuk memulai aliran lagi setelah jeda atau pindah posisi | BlueALSA diminta menahan alirannya 20 detik, bila versinya punya pilihan itu |

Pengujian sebagai kode MIPS menemukan akibat sampingan dari sambungan otomatis itu: headphone yang diketuk tepat saat sedang tersambung sendiri malah diputus dan dilupakan, karena ketukan pada headphone yang tersambung berarti "putuskan". Sekarang ketukan dalam 1,5 detik pertama sambungan otomatis diabaikan. Headphone yang sengaja diputus juga tidak dipanggil lagi selama sistem masih menampilkan sambungan lamanya.

Dengan program tiruan yang meniru waktu tunggu BlueZ, skrip lama butuh 26,5 detik untuk menyambung, sama dengan di Disc. Skrip baru harus selesai di bawah 9 detik pada pengujian yang sama, dengan headphone yang menjawab dalam 2 detik.

**Privasi.** Tidak ditemukan pengiriman data selain pencarian lirik, tetapi beberapa kebiasaan pantas dicurigai:

| Sebelumnya | Sekarang |
|---|---|
| Gabungan jaringan Wi-Fi, termasuk sandi milik Disc, sempat ditulis ke memori tetap | Hanya di `/tmp` (RAM), dihapus setelah tiap perintah; sisa versi lama dibersihkan |
| `wifi.txt` yang salah isi tetap tertinggal di kartu | Selalu dihapus, dengan pemberitahuan |
| Lirik online dan Wi-Fi milik Disc tidak bisa ditolak | Dua sakelar di **Pengaturan → Privasi** (sejak 1.4.0 bernama **Lirik & internet**) |
| Jam pembuatan ikut tertanam, jadi paket tidak bisa dicocokkan dengan kodenya | Waktunya tetap (`BUILD_TIME` di `Makefile`), tanpa build ID, dan `dist/SHA256SUMS` disertakan. Sudah dicoba: bangun dari awal di folder lain menghasilkan zip yang sama persis |

**Kunci layar.** Pengguna bertanya apakah screensaver bawaan bisa dipakai. Programnya tidak bisa: layar itu digambar player bawaan, yang dihentikan firmware selama aplikasi pihak ketiga terbuka. Setelannya bisa dibaca dari `/usr/data/fiio/db/theme.db` dan `sysconfig.db`, tetapi bentuknya belum pernah dilihat di Disc. Jadi 1.3.0 memakai layar kunci sendiri dengan sampul lagu, dan `laporan.txt` mencatat susunan layar kunci bawaan, jam, dan zona waktunya untuk langkah berikutnya.

| Keputusan | Alasan |
|---|---|
| Hanya sentuhan yang mengunci, tombol daya tidak | Yang ingin memakai Disc cukup menekan satu tombol; kain di saku tidak bisa menekannya semudah menyentuh layar. **Dibalik di 1.5.0** atas permintaan pengguna |
| Layar kunci tidak menampilkan jam | Zona waktu Disc belum diketahui; jam yang salah lebih buruk daripada tidak ada. **Ada sejak 1.6.1**, setelah ditemukan cara mengetahui jam yang benar |
| Lama layar menyala dari Disc belum diikuti | Dari angka `LIGTH_ON_TIME` baru dua yang diketahui artinya: 3 = 2 menit, 7 = tidak pernah |
| Mati otomatis (`POWER_SAVE`) belum ditiru | Player bawaan yang menjalankannya ikut berhenti. Mematikan Disc dari aplikasi belum pernah dicoba, dan kartu bisa rusak bila daya putus sebelum datanya selesai ditulis. **Diikuti sejak 1.5.1**, dengan cara dari contoh resmi FiiO |

### 1.4.0
Pemicunya permintaan pengguna: lama layar menyala dan layar kunci bisa dipilih, latar lirik bisa diganti, layar kunci yang lebih elegan dengan sampul album, kata-kata privasi yang dimengerti orang awam, kesehatan baterai, volume yang naik satu per satu dan terasa responsif, dan sumber lirik lain seperti Genius dan YouTube yang bisa diatur di Pengaturan.

**Yang terlihat dari `jejak.txt` dan `laporan.txt` 1.3.0:**

| Terlihat | Artinya |
|---|---|
| `bluetooth: connect 0 in 1733 ms`, dan dua lainnya 1,7 dan 2,7 detik | Menyambung tidak lagi 27 detik. Menyalakan radionya sendiri masih 11,8 sampai 15,9 detik; sejak 1.4.0 `bt.sh` mencatat lama tiap langkahnya |
| `sound: ran dry for 1867 ms` pada setiap mulai dan setiap pindah lagu | Headphone butuh waktu itu untuk memulai aliran, walau BlueALSA menahan sambungannya |
| `locked: a touch woke the screen`, tiga kali | Kunci layar bekerja |
| Baterai 6% menjadi 18% dengan 1,36 A, 33 sampai 39,5 °C | Pengisian di Pure Music bekerja. Arus dan persennya cocok dengan baterai sekitar 1.450 mAh, sama dengan baterai baru |
| Satu kode 266 atau 267 tiap setengah detik saat tombol volume ditekan cepat | Driver menggabungkan dua tekanan menjadi satu kejadian, jadi separuhnya hilang |
| Jam Disc menunjukkan 1 Maret 2020 | Layar kunci tetap tanpa jam (sampai 1.6.1) |

| Sebab | Perbaikan |
|---|---|
| Aliran Bluetooth ditutup pada setiap pindah lagu dan jeda | Alirannya dibiarkan terbuka, dan diisi senyap sampai 20 detik setelah jeda. Senyap 2 detik itu tinggal pada mulai yang pertama |
| Volume berubah lima angka tiap tekan, dan tekanan cepat hilang separuh | Satu angka tiap tekan; satu kejadian "dua kali" dihitung dua |
| Lewat USB, volume baru terdengar setelah setengah detik, yaitu setelah suara yang sudah menunggu habis | Suara yang menunggu diminta kembali dari kernel dan dikirim ulang dengan volume baru. Di pengujian terdengar dalam 40 sampai 170 ms bila mengecil |
| Kurva volume colokan mengikuti contoh SDK: hampir datar dari 10 sampai 60, lalu curam | 0,6 dB tiap angka. Angka lama dikonversi sekali supaya kerasnya tetap; kunci simpanannya baru (`volume-dac`) |

| Keputusan | Alasan |
|---|---|
| Skala volume tetap 0 sampai 100, tidak 0 sampai 120 seperti Disc | Skala yang sama dipakai Bluetooth dan USB. Kurva Disc secara lengkap juga belum diketahui |
| Kesehatan baterai dihitung sendiri dan baru tampil setelah 20% | Alat ukurnya tidak memberi kapasitas. Lebih baik kosong daripada menebak |
| Layar kunci: sampul sebagai piringan dan warna yang diburamkan, tanpa jam | Dipilih setelah membandingkan enam sampul yang berbeda (ramai, putih, gelap, foto). Latar yang diburamkan digelapkan ke tepi supaya sampul putih tidak menjadi abu-abu rata |
| Halaman "Privasi" menjadi "Lirik & internet", dengan "Boleh" dan "Tidak", bukan "Nyala" dan "Mati" | Orang awam mencari menurut isinya, bukan menurut istilahnya. Pilihannya izin, bukan fungsi; di bawah tiap izin tertulis akibatnya, juga setelah ditolak |
| Kode tombol tidak dibaca langsung dari perangkat keras | Itu memerlukan `/dev/mem`. Jeda driver sebelum tekanan tunggal dilaporkan tetap ada |

**Pengujian yang gagal sekali saja.** Saat seluruh pengujian dijalankan bersamaan, satu pemeriksaan Bluetooth gagal, lalu lulus 24 kali berturut-turut. Penyebabnya ternyata kesalahan di aplikasinya. Headphone terakhir hanya dipanggil bila antarmuka sempat melihat keadaan "sedang menyala"; kalau radionya sudah siap sebelum pandangan pertama, headphone tidak pernah dipanggil dan lagunya menunggu selamanya. Di Disc radionya butuh lebih dari 10 detik, jadi belum pernah terjadi. Sekarang ada pengujian yang sengaja melambatkan antarmukanya. Kegagalan yang jarang tetap harus dicari sebabnya, bukan diulang sampai lulus.

#### Sumber lirik lain
| Sumber | Yang ditemukan | Dipakai |
|---|---|---|
| Genius | API resminya tidak memberi teks lirik, menurut dokumentasi [LyricsGenius](https://docsearch.algolia.com/mcp/docs/repo/johnwmillr/lyricsgenius) dan [apis.io](https://apis.io/apis/genius/genius-songs-api/) karena pembatasan hukum. Menyalinnya dari halaman web bisa melanggar ketentuan mereka. Perlu token, dan liriknya tanpa waktu | Tidak langsung |
| YouTube | [`captions.download`](https://developers.google.com/youtube/v3/docs/captions/download) hanya untuk video yang boleh disunting pemilik akun, dan [ketentuannya](https://developers.google.com/youtube/terms/developer-policies) melarang jalur yang tidak didokumentasikan. API lirik YouTube Music yang resmi tidak ditemukan | Tidak langsung |
| Musixmatch | Perlu kunci pribadi, yang tidak bisa disembunyikan di aplikasi yang kodenya terbuka. Belum dicoba | Tidak |
| [lyrics.ovh](https://github.com/NTag/lyrics.ovh) | Tanpa kunci, tetapi hanya teks, tanpa judul atau durasi untuk memeriksa kecocokannya | Tidak |
| [LRCMux](https://github.com/f1nniboy/lrcmux) | Jawabannya berbentuk sama dengan LRCLIB. Bertanya ke Deezer, KuGou, YouTube Music, Genius, NetEase, dan LRCLIB | Ya, bila dinyalakan |

Cakupannya diukur pada 28 Desember 2026 dengan 60 lagu:

| | LRCLIB, sinkron | LRCLIB, tanpa waktu | Instrumental | Tidak ada |
|---|---|---|---|---|
| 30 lagu terkenal | 29 | 0 | 1 | 0 |
| 30 lagu yang kurang dikenal | 23 | 2 | 1 | 4 |

Untuk enam lagu yang tidak punya lirik sinkron itu, LRCMux punya tiga. Jadi sumber cadangan berguna, tetapi LRCLIB saja sudah cukup untuk kebanyakan lagu. Dua lagu lain hanya punya teks tanpa waktu; itu sebabnya lirik tanpa waktu sekarang juga ditampilkan.

LRCMux mati sejak awal karena tiga hal: judul dan durasi dalam jawabannya milik lagu yang dikenalinya, bukan milik lirik yang ditemukannya, jadi waktunya kurang pasti; situsnya tidak menyebutkan pengelola dan tidak memuat pernyataan privasi; dan layanan di belakangnya ditanyai lewat jalur yang tidak didokumentasikan.

#### Peninjauan sebelum rilis
Dua peninjau membaca ulang kodenya secara terpisah, satu untuk tampilan dan satu untuk jalur suara. Semua temuannya diperiksa ulang, lalu dibuatkan pengujian yang gagal pada kode lama.

| Ditemukan | Akibatnya | Sekarang |
|---|---|---|
| Halaman yang menunggu digambar dianggap pekerjaan, juga saat layar mati | Setelah lagu berganti di layar gelap, perulangan utama berputar sekitar 124 kali per detik dan memboroskan baterai. Sudah ada sejak 1.3.0 | Kurang dari satu putaran per detik |
| Waktu layar untuk lirik hanya berlaku selama liriknya sudah ada | Layar padam saat lagu berganti, juga dengan pilihan **Tidak mati** | Berlaku sampai halamannya ditinggalkan |
| Aliran USB yang baru mulai dari keras suara yang masih menunggu, bukan yang terdengar | Volume dinaikkan lalu lagu diganti: sampai 7,5 dB lebih keras sekaligus | Mulai dari yang terakhir terdengar |
| Batas volume Disc tidak diterjemahkan ke skala baru | Batas 72 menjadi 6 dB lebih keras daripada di 1.3.0 | Kerasnya sama seperti di 1.3.0 |
| Isi penyangga Bluetooth diukur dari tundaan yang dilaporkan headphone, dan alsa-lib baru memulai aliran saat penyangganya penuh | Pada headphone yang melaporkan 40 ms atau lebih, aliran kehabisan data saat jeda, lalu senyap hampir 2 detik muncul lagi | Diukur di sisi Disc (`snd_pcm_avail_update`), dan aliran dimulai sendiri (`snd_pcm_start`) |
| Senyap saat jeda dihitung sebagai musik | Posisi setelah melompat selagi dijeda terlalu awal 110 sampai 170 ms | Hanya musik yang dihitung |
| Volume USB yang diturunkan tepat sebelum ujung penyangga memudar dalam beberapa sampel | Sesekali terdengar bunyi tik halus | Pudarnya selalu bertahap |
| Lompatan alat ukur baterai ikut dihitung sebagai arus | Baterai sehat bisa tampak aus | Hitungannya dimulai lagi |
| Pembulatan bobot lengkung bisa menjadi −1 | Garis terang satu piksel di latar buram dari sampul hitam atau merah murni | Bobotnya tidak pernah di bawah 0 |
| LVGL 8.4 menghitung transparansi huruf dua kali | Baris yang akan datang jauh lebih redup daripada yang diminta | Nilainya dikoreksi, dan kontrasnya diperiksa di setiap latar |

Pustaka Bluetooth tiruan sebelumnya terlalu ramah: alirannya mulai sejak sampel pertama dan pulih sendiri. Sekarang ia meniru alsa-lib, termasuk tundaan tambahan dari headphone (`tests/fake_alsa.c`).

### 1.4.1
Pencarian lirik belum ikut ditinjau sebelum 1.4.0 disalin ke kartu pengguna. Peninjau ketiga membacanya sebelum kodenya diunggah, jadi 1.4.0 hanya pernah ada di kartu itu.

| Ditemukan | Akibatnya | Sekarang |
|---|---|---|
| Menolak **Lirik online** tidak menghentikan pencarian untuk lagu-lagu berikutnya, bila lirik lagu yang diputar sudah ada | Sampai 5 judul masih terkirim setelah izinnya ditarik | Semua pencarian berhenti seketika, juga yang masih mengantre. Pengujiannya memakai server yang sengaja lambat |
| Menyambungkan Wi-Fi dari Pengaturan langsung mencari lirik | Judul terkirim tanpa layar lirik dibuka | Hanya layar lirik dan kartu lirik yang mencari |
| Teks izin tidak menyebut durasi, dan tidak menyebut bahwa LRCMux juga ditanya saat LRCLIB tidak menjawab | Izinnya kurang lengkap | Keduanya disebut |
| Membuka daftar Wi-Fi menghentikan pencarian tanpa memberi tahu layarnya | "Mencari lirik…" tanpa akhir, sejak 1.3.0 atau sebelumnya | Dicari lagi begitu kembali |
| Hasil **Cari lagi** datang setelah pengguna memilih file lirik | Pilihannya tergantikan dan terlupakan | Memilih file mengakhiri pencarian |
| LRCLIB menjawab 400 untuk durasi di atas satu jam | Lagu panjang selalu "Lirik belum bisa dimuat", dan lagu berikutnya tidak dicari | Dicari tanpa durasi |
| Lagu yang tidak ada di LRCLIB ditanyakan lagi ke sana tiap diputar, selama LRCMux bermasalah | Boros baterai, dan tidak sopan kepada LRCLIB | Tiap sumber diingat sendiri. Bila tidak ada yang boleh ditanya, Wi-Fi tidak dinyalakan |
| Aturan 14 hari memakai jam Disc, yang bisa kembali ke tahun 2020 | Lagu yang tidak ditemukan tidak pernah dicari lagi dengan sendirinya | Selama jamnya salah, dihitung 10 kali putar |
| Jawaban berisi sejuta bagian kecil, atau waktu tanpa satu kata pun | Memori bisa habis, dan Disc memulai ulang | Yang pertama ditolak, yang kedua tidak dianggap lirik |
| Kata-kata yang sudah didapat baru tampil setelah semua sumber menjawab | Menunggu tanpa perlu | Tampil begitu ada, sambil mencari yang sinkron |
| Teks izin sumber cadangan terpotong dalam bahasa Indonesia; yang diperiksa hanya tiga bahasa lain | Kalimat terakhirnya hilang | Teksnya diringkas, dan keempat bahasa diperiksa |
| Laporan otomatis disusun sebelum pesan "Lagu ini tidak bisa diputar" tampil | Layar membeku selama puluhan program kecil dijalankan | Pesannya tampil dulu, laporannya 0,3 detik kemudian |

Temuan terakhir datang dari pengujian yang gagal sekali saja: di emulator yang sibuk, laporannya makan waktu lebih dari 6 detik. Dua pemeriksaan lain gagal karena komputernya yang sibuk: laptopnya memakai baterai, jadi prosesornya dilambatkan. Yang mengukur waktu sekarang berjalan sendirian lebih dulu, dan bagian lain paling banyak dua per inti prosesor.

### 1.5.0
Pemicunya pemakaian 1.4.0: tombol daya langsung membuka kunci layar, padahal pengguna mengharapkan harus digeser; dan pembukaannya terasa lama dengan layar kosong, sehingga tidak jelas apakah Disc-nya mati.

**Hasil 1.4.0 di Disc** (`jejak.txt`, 28 Desember 2026): berjalan 543 detik, ditutup normal, memori 75 sampai 84 MB.

| Terlihat | Artinya |
|---|---|
| `sound: ran dry` hanya dua kali, keduanya saat aliran Bluetooth baru dibuka (48 kHz, lalu 44,1 kHz), dan tidak pada tiga pergantian lagu dan satu lompatan | Aliran yang dibiarkan terbuka bekerja |
| `player: on to the next song without a break, opened in 35 ms` | Lagu tanpa jeda tetap bekerja |
| 1,2 detik antara baris pertama dan `settings read`. Di 1.1.3, 1.1.4, dan 1.1.6 langkah yang sama 0,0 detik | Yang ditunggu tulisan pertama ke kartu yang baru dipasang, atau `sqlite3` yang pertama kali dimuat |
| `bluetooth: on -1 in 10437 ms`, lalu `on 0 in 11936 ms, … loader 11 s` | Percobaan pertama dibatalkan pengguna sendiri tanpa sadar: satu-satunya baris yang bisa diketuk selama Bluetooth menyala justru mematikannya. Hampir seluruh waktunya dipakai pemuat firmware chip |

| Sebab | Perbaikan |
|---|---|
| Tiap langkah pembukaan menunggu `fdatasync` ke kartu, sekitar sepuluh kali. Di simulator, dengan kartu yang butuh satu detik per tulisan, layarnya kosong 10,2 detik | Utas tersendiri yang menulis, dengan urutan baris yang tetap. Dengan kartu yang sama halaman pertama muncul dalam kurang dari setengah detik |
| Layar kosong sampai semuanya siap | Logo digambar lebih dulu |
| `mlock` membaca seluruh program dari kartu sebelum halaman pertama | Dikerjakan utas lain sesudahnya |
| Ketukan sebelum halaman pertama tampil disimpan driver, lalu mengenai halaman itu | Dibuang |
| Pustaka decoder dimuat sebelum jejak dimulai, jadi masalah di situ tidak meninggalkan catatan | Jejak dimulai tepat setelah logo |
| Menurut [kode programnya di Android](https://android.googlesource.com/platform/system/bluetooth/+/refs/heads/eclair-release/brcm_patchram_plus/brcm_patchram_plus.c), firmware chip dikirim dengan kecepatan awal port, lalu baru dinaikkan ke 3 Mbit per detik | Beberapa versi punya `--use_baudrate_for_download`. Skripnya menanyakan itu lewat `--help`, dan memakainya bila ada |

| Keputusan | Alasan |
|---|---|
| Logo tidak ditahan lebih lama dari yang perlu | Logo yang ditahan memperlambat justru hal yang dikeluhkan |
| Garisnya mengikuti langkah yang sudah selesai, bukan animasi | Tiap gambar menunggu panel, jadi animasi memperlambat pembukaan. Kalau pembukaannya macet, terlihat di langkah mana |
| Pembukaan setelah kunjungan yang terputus tetap menunggu kartu | Di situ langkah terakhir yang tercatat paling berharga |
| Apa pun yang gagal setelah cara cepat memuat firmware mengembalikan cara lama untuk seterusnya | Pemuat di Disc belum pernah dilihat isinya. Lebih baik 11 detik yang pasti daripada Bluetooth yang tidak pernah menyala |
| Jejak mencatat lama Wi-Fi menyambung dan lirik dicari | Di 1.4.0 halaman Wi-Fi terbuka 69 detik, dan tidak ada yang menunjukkan sebabnya |

**Pengujian yang hanya gagal saat komputernya sibuk.** Satu pemeriksaan Bluetooth, "cara cepat dan cara lama dua-duanya gagal", lulus sendirian tetapi gagal empat dari lima kali saat bagian lain ikut berjalan. Sebabnya pemuat tiruan yang "rusak" sempat menampakkan pengendali Bluetooth sebelum mati; pemuat asli tidak begitu. Mencari sebab itu menunjukkan celah yang sungguhan: bila cara cepat berhasil tetapi layanan sesudahnya gagal, cara cepat akan dicoba lagi setiap kali dan cara lama tidak pernah mendapat giliran.

**Tinjauan sebelum rilis.** Peninjau terpisah tidak menemukan jalan melewati kunci, dan tidak menemukan yang membuat macet. Yang ditemukan, masing-masing dibuat dulu ujinya sampai gagal:

| Temuan | Perbaikan |
|---|---|
| "Menunggu headphone…" tidak pernah selesai bila headphone-nya dilepas selagi masih disambungkan | Tidak ada lagi yang ditunggu, jadi lagunya mulai |
| Tombol daya ditekan selagi jari di garis waktu: waktunya berhenti berjalan sampai lagu berganti | Tempat yang sedang dicari dilupakan |
| Gagalnya cara cepat baru diingat setelah cara lama berhasil. Yang membatalkan di tengah jalan menunggu percuma lagi tiap kali | Diingat begitu gagal |
| Kernel menunggu chip yang diam 10 detik tiap percobaan, sampai 100 percobaan | Dibatasi dengan jam: 8 detik untuk cara cepat, 25 detik untuk cara lama |
| Folder data penuh menghentikan skrip Bluetooth, karena `: >` yang gagal menutup `sh` | Kegagalan menulis diabaikan |
| Baris jejak tercatat dua kali sesudah program berhenti mendadak | Barisnya diambil dulu, baru ditulis |
| Sentuhan yang datang bersamaan dengan tombol daya menyalakan layar lagi | Yang tersisa di antrean dibuang selama sentuhannya tidur |
| Sentuhan ditidurkan selagi jari menempel, jadi sapuan pertama sesudahnya bisa hilang | Ditidurkan sesudah jarinya diangkat |
| Panel sentuh yang menolak dibangunkan membuat kunci tidak bisa dibuka; yang menolak ditidurkan membuat program berputar 800 kali per detik dalam gelap | Dibangunkan sampai tiga kali; dicoba lagi semenit kemudian |

### 1.5.1
Pemicunya laporan pengguna: setelah timer tidur habis Disc masih menyala, jadi baterainya terbuang. Sambil memeriksa jejaknya ditemukan masalah kedua: pindah lagu bisa menunggu belasan detik.

**Hasil 1.5.0 di Disc** (`jejak.txt`, 28 Desember 2026): berjalan 81 menit, ditutup normal, memori 72 sampai 84 MB.

| Terlihat | Artinya |
|---|---|
| `opened: logo after 59 ms, decoder 71, first page 198` | Logo tampil dalam 0,06 detik dan halaman pertama dalam 0,2 detik. Di 1.4.0 langkah pertamanya saja 1,2 detik |
| `bluetooth: on 0 in 7877 ms, … loader 7 s, quick` | Cara cepat ada di Disc: 7,9 detik, bukan 11,9 |
| `sound: USB card … at 192000 Hz, 32 bit`, `sound: USB took 4 s` | AkLIAM PD6 menerima 192 kHz. Juga 88,2 dan 96 kHz |
| `sound: USB gave back 18683 of 21770 frames for a new volume` | Driver USB mengembalikan suara yang menunggu, jadi volume berubah seketika |
| `battery: holds 1341 mAh, from 78 % to 58 %` | Kesehatan baterai terhitung: 92% dari 1.450 mAh |
| `opened in 12640 ms`, dan 4,9 detik untuk melanjutkan dari jeda | Lihat di bawah |

**Lagu yang menunggu Wi-Fi.** Dari semua lagu di jejak itu hanya sedikit yang lama terbuka, dan suaranya selalu baru keluar tepat sebelum `wifi: off`. Sebabnya: pustaka suara membuka kartu suara tanpa `O_CLOEXEC`, sedangkan `run_script` menjalankan `wifi.sh` tanpa menutup apa pun. `wpa_supplicant` yang ditinggalkannya ikut memegang kartu suara, dan kernel menahan pembukaan berikutnya sampai semua pemegangnya selesai. Jadi pindah lagu, melompat, atau melanjutkan selagi lirik dicari menunggu sampai pencariannya usai. Ini sudah ada sejak lirik dicari lewat Wi-Fi, dan tidak terlihat di uji karena kartu suara tiruannya tidak pernah "sibuk". Sekarang program lain tidak mewarisi apa pun, kartu suara tiruannya meniru aturan kernel itu, dan `pemutar lain` mengujinya.

**Sebabnya Disc tidak mati** ada dua, dan keduanya sama asalnya. Di Disc, player bawaan yang menjalankan timer tidur dan mati otomatis. Menurut [keterangan FiiO](https://fiio.com/newsinfo/1111815.html), timer tidurnya mematikan Disc sepenuhnya, dan Auto Power-off mematikannya setelah 5 sampai 120 menit tanpa lagu dan tanpa sentuhan. Player itu berhenti selama Rimakata terbuka, sedangkan timer Rimakata hanya menjeda lagu.

| Keputusan | Alasan |
|---|---|
| Disc dimatikan dengan `/sbin/poweroff`, setelah semuanya ditutup dan ditulis (`sync`) | Cara yang sama dengan [contoh resmi SDK](https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application). Di 1.3.0 ini ditunda karena caranya belum diketahui |
| Mati sepenuhnya, bukan tidur | Player bawaan juga begitu, dan cara menidurkan Disc tidak disebut di SDK maupun catatan komunitas |
| Semenit setelah timer habis, bukan seketika | Yang ternyata belum tidur masih bisa menekan sesuatu |
| Layar tetap gelap, dan Rimakata menunggu sampai dihentikan sistem | Kalau keluar lebih dulu, player bawaan muncul sebentar dan menerangi kamar |
| Selama pengisi daya terpasang, Disc tetap menyala dengan layar mati | Baterainya tidak terpakai. Menurut SDK, urusan pengisian saat Disc mati dan menyala lagi hanya dijalankan player bawaan, jadi akibatnya kalau dimatikan selagi diisi belum diketahui |
| `POWER_SAVE` hanya diikuti untuk 60 detik sampai sehari | Disc yang mati karena salah baca lebih mengganggu daripada yang tetap menyala |
| Kalau `poweroff` tidak ada atau aplikasinya bukan root, Rimakata berhenti di "Timer tidur selesai". Kalau `poweroff` gagal, Rimakata keluar seperti biasa dan alasannya ditulis di `jejak-menyala.txt` | Tidak menjanjikan yang tidak bisa dilakukan. Nama filenya tersendiri supaya tidak tertimpa saat Rimakata dibuka lagi |

**Tinjauan sebelum rilis.** Setiap temuan dibuat dulu ujinya sampai gagal. Yang pertama paling penting, karena mengerjakan kebalikan dari timer tidur:

| Temuan | Perbaikan |
|---|---|
| Timer habis, dan lagu yang seharusnya menunggu ternyata rusak: Rimakata melewatinya dalam gelap dan **memutar lagu berikutnya** | Lagu rusak hanya dilewati selama musik memang sedang berjalan |
| Tertidur dengan jempol di layar: layar dan Disc menyala terus | Jari yang diam lebih dari semenit (geseran sampai 8 piksel dianggap diam) tidak lagi dihitung sebagai dipakai. Jari yang terlepas dalam gelap juga bukan ketukan |
| "Akhir lagu ini" tidak pernah tiba kalau lagunya dijeda atau headphone-nya mati, sedangkan mati otomatis di Disc tidak aktif | Ditunggu paling lama sepuluh menit |
| "Sebentar lagi Disc mati" bisa muncul belakangan, padahal musiknya sudah diputar lagi | Pesan itu mengikuti keadaannya, tidak disimpan. Begitu tidak benar lagi, pesannya hilang |
| Peringatannya hanya sekali | Muncul lagi 15 detik sebelum mati kalau layarnya menyala, juga untuk mati otomatis tanpa timer |
| `poweroff` yang tidak pernah selesai membuat Rimakata menunggu selamanya; yang dihentikan sinyal dianggap penolakan | Ditunggu paling lama 30 detik, dan hanya kode keluar yang bukan nol berarti ditolak |
| Penutupan yang macet meninggalkan Disc gelap sampai baterainya habis | Setelah 90 detik Disc tetap diminta mati. Kalau 60 detik kemudian masih menyala, Rimakata berhenti paksa supaya player bawaan kembali |
| Dipasang dengan cara lama, Disc dianggap tidak sedang diisi | Kabelnya dikenali dari arah arus. Peninjau mengusulkan kata "Full" dan "Not charging" dari `status`, tetapi di Disc isinya kosong |

### 1.6.0
Pengguna meminta halaman tentang aplikasi, cek versi, dan pembaruan dari GitHub "secara *seamless*". Aplikasi berjalan sebagai root, jadi pembaruan sendiri adalah jalan masuk paling berbahaya yang bisa ditambahkan. Karena itu keputusannya berangkat dari sana.

| Keputusan | Alasan |
|---|---|
| Daftar rilis `dist/terbaru` ditandatangani (ECDSA P-256), dan kunci umumnya tertanam di program | HTTPS hanya membuktikan bahwa GitHub yang menjawab. Tanda tangan membuktikan bahwa pembuatnya yang merilis, juga kalau akun GitHub-nya diambil alih |
| Hanya saat diketuk; tidak ada pengecekan sendiri atau pengingat | Sesuai janji di halaman privasi: tidak ada yang dihubungi tanpa sebab yang terlihat |
| Dua alamat: `raw.githubusercontent.com`, lalu `api.github.com` | Yang pertama menyimpan jawabannya lima menit, jadi sesaat setelah rilis bisa memberi daftar baru dengan file lama. Yang kedua tidak |
| Tiap file diperiksa di memori, ditulis sebagai `nama.baru`, dan baru diganti setelah semuanya ada | Listrik yang putus di mana pun meninggalkan versi lama yang utuh. Sisanya dibersihkan saat pengecekan berikutnya |
| Tiap file diganti satu per satu: file lama dipegang terbuka, nama diganti, lalu folder, file barunya, dan seluruh kartu disimpan, baru file lama dilepas | Di FAT, mengganti nama saja belum menulis apa-apa; lihat [Sistem](#sistem) |
| Program `rimakata` diganti paling akhir | Selama program lamanya masih ada, pembaruannya bisa diulang. Akibatnya, semua file lain dari versi baru harus tetap bisa dipakai program lama: skripnya untuk menutup diri (`bt.sh off`), dan juga `libdisc_hw.so.1`, karena daya yang putus di tengah penggantian meninggalkan program lama dengan pustaka baru |
| Hanya file yang berbeda yang diunduh | Biasanya cukup programnya, sekitar 2 MB |
| Program baru dibuka dengan `execv` di proses yang sama | Bagi firmware aplikasinya tidak pernah ditutup, jadi player bawaan tidak muncul di antaranya. Gambar terakhir bertahan sampai logo versi baru tampil |
| Versi baru menunggu kalau layarnya mati atau terkunci | Membuka diri memotong lagu beberapa detik; itu tidak boleh terjadi dalam gelap |
| Timer tidur diserahkan ke versi baru, sebagai `sisa/lama` dalam milidetik di belakang `lanjut <geseran layar>` | Tanpa itu, lagu dilanjutkan tanpa timer dan bisa menyala semalaman. Yang mengirim adalah versi lama, jadi bentuknya harus tetap dikenali versi-versi berikutnya; tambahan ditaruh di belakangnya |
| Versi baru meneruskan `jejak.txt` versi lama | Pembukaan biasa memulai file itu dari kosong. Kalau di sini juga begitu, catatan pembaruannya sendiri hilang tepat ketika dibutuhkan |

**Yang ditemukan saat mengujinya:** unduhan yang selesai tepat di antara dua langkah gambar membuka versi baru selagi layar masih menulis persennya. Sekarang halamannya sendiri yang menentukan: dibuka setelah "Membuka versi baru" tampil.

**Ditemukan saat ditinjau ulang:**

| Temuan | Perbaikan |
|---|---|
| Sesudah "terpasang", kartu FAT32 bisa sampai semenit lamanya masih menunjuk ke ruang program lama, padahal ruang itu sudah dibebaskan. Daya yang putus di antaranya meninggalkan Rimakata yang tidak bisa dibuka | Urutan penggantian di atas. Kartu tiruan di `tests/fake_hw.c` sekarang mengikuti aturan FAT dan menghentikan uji kalau urutannya salah |
| Timer tidur hilang saat versi baru mengambil alih, dan lagunya tetap berjalan | Sisa timernya diserahkan |
| Catatan pembaruan di `jejak.txt` ditimpa oleh versi baru | Versi baru meneruskan file yang sama |
| Sesuatu yang macet saat menutup diri membiarkan "Membuka versi baru…" di layar, dan tidak ada yang menjawab sentuhan | Batas 90 detik sekarang berlaku untuk semua penutupan, bukan hanya saat Disc dimatikan. Setelah itu player bawaan kembali. Alarmnya dilepas sebelum `execv`: ia ikut ke program baru dan akan menghentikannya |
| Rilis yang lebih tua, asal lebih baru dari yang sedang berjalan, bisa menggantikan versi yang sudah terpasang tetapi belum dibuka | Versi yang terakhir dipasang diingat, dan yang lebih tua dari itu tidak ditawarkan |
| Alamat kedua boleh mengirim dalam potongan. Potongan yang sangat kecil membuat jawabannya lebih panjang dari yang mau diterima | Kelonggarannya mengikuti ukuran file |
| Kalau versi baru tidak bisa dibuka, alasannya tidak tercatat | Ditulis di `jejak.txt`, sesudah `closed` |

**Merilis versi baru.** Urutannya penting; rilis yang salah ditolak setiap Disc. `tools/cek_rilis.py` memeriksa isi commit, bukan foldernya, jadi akhir baris yang diubah Git juga ketahuan.

- **Kunci pribadinya** hanya ada di komputer pembuat. Buat cadangannya. Kalau hilang, versi yang sudah terpasang tidak bisa lagi diperbarui dari Disc; semua orang harus memasang ulang lewat kartu dengan kunci baru.
- **`app.json` yang berubah** tidak ikut berlaku lewat pembaruan, karena firmware menyimpan salinannya saat pemasangan. Rilis seperti itu perlu meminta pengguna mengetuk `app.json` sekali lagi.
- **File baru** boleh ditambah: yang ada di daftar diunduh semua. File yang dihapus dari rilis tetap tertinggal di kartu.
- Baris yang diawali `#` di daftar dilewati oleh 1.6.0, untuk hal yang baru dikenal versi sesudahnya.

### 1.6.1
Pengguna ingin mencoba pembaruan dari Disc, jadi perlu versi yang lebih baru dari 1.6.0. Isinya diambil dari daftar ide yang belum dikerjakan: jam di layar kunci, playlist yang terisi sendiri, dan ukuran huruf lirik, ditambah penulisan playlist yang aman, yang masih menjadi risiko sejak 1.6.0.

| Keputusan | Alasan |
|---|---|
| Jam dibaca dari baris `Date` di jawaban server lirik dan GitHub | Jam Disc bisa kembali ke tahun 2020 begitu dinyalakan. Bertanya ke server waktu (NTP) berarti menghubungi pihak baru tanpa diminta, dan jawabannya tidak bisa dibuktikan. Server yang memang sudah dihubungi menyebutkan jamnya, dan sertifikatnya sudah diperiksa |
| Jam Disc tidak diubah | Itu milik firmware, dan jam yang meloncat selagi musik berjalan bisa mengganggu program lain |
| Tidak ada jam sebelum Wi-Fi dipakai sekali | Tempat yang kosong lebih baik daripada jam yang salah. Menyalakan Wi-Fi demi jam melanggar janji di halaman privasi |
| Jam di kiri piringan sampul, menit di kanannya | Dibandingkan dengan jam di atas sampul memakai tiruan gambarnya. Di atas, jamnya harus kecil atau sampulnya mengecil; di samping, tempatnya memang kosong |
| Dua daftar otomatis ada di halaman Playlist, bukan di beranda | Beranda sudah penuh dengan enam petak yang mudah diketuk |
| "Baru ditambahkan" memakai waktu file ditulis ke kartu, dan lagu yang belum dikenal lebih baru dari semua yang sudah dikenal | Sebagian komputer menyalin juga tanggal lama filenya. Tanpa aturan kedua, album yang baru disalin bisa muncul di tengah |
| Daftar koleksi tetap bisa dibaca 1.6.0 | Yang kembali ke versi lama tidak perlu menunggu semua lagunya dibaca ulang |
| Sebuah lagu dihitung setelah setengahnya terdengar, paling lama empat menit | Yang dilewati belum tentu disukai |
| Semua hitungan dibagi dua setiap 1.000 kali dengar | Selera berubah. Sekaligus membatasi ukurannya |
| Hitungan disimpan tanpa nama lagu | Yang tidak perlu ditulis tidak ditulis |
| Mengetuk lagu yang sedang berjalan di "Sering diputar" tidak mengubah antreannya, walaupun urutan di halamannya sudah lain | Yang mengetuknya ingin kembali ke pemutar |
| Menyimpan suka dan playlist menunggu sampai kartunya benar-benar menyimpannya | Di kartu yang lambat ketukannya bisa terasa sedikit lebih lama, tetapi isinya tidak pernah tinggal separuh |
| Tiga ukuran, dan baris yang tidak muat memakai ukuran di bawahnya | Kalimat yang harus digulir atau kata yang terpotong lebih mengganggu daripada huruf yang lebih kecil |

**Ditemukan sambil mengerjakannya:**

| Temuan | Perbaikan |
|---|---|
| Kata yang lebih lebar dari layar menimpa baris di bawahnya. Sudah ada sejak 1.0; terlihat begitu hurufnya besar | Kata seperti itu diteruskan di baris berikutnya, di antara dua huruf |
| Lirik yang tingginya lebih dari 32.000 piksel (sekitar 400 baris dua-dua) bertumpuk di akhir, karena batas lama untuk koordinat 16 bit | Batasnya dihapus; koordinat LVGL di Disc memang 32 bit |
| "Sering diputar" berubah urutan selagi halamannya terbuka, jadi yang diputar bisa berbeda dari yang diketuk | Yang masuk ke antrean adalah lagu-lagu yang tampil di halaman itu |
| `api.github.com` menyebut jam sampai semenit di belakang, karena jawabannya disimpan sebentar | Jam yang sudah diketahui tidak mundur untuk selisih di bawah dua menit |

**Ditemukan oleh dua peninjau sebelum dirilis.** Masing-masing membaca separuh perubahannya dan membuktikan temuannya dengan program sendiri. Tiap perbaikan dimulai dari pengujian yang gagal:

| Temuan | Perbaikan |
|---|---|
| Lagu yang dipindah ke folder lain membawa tag dari daftar lama. Lagu tanpa tag album jadi tetap terdaftar dengan nama folder lamanya; di 1.6.0 tidak begitu | Hanya waktunya yang dibawa, tag-nya dibaca lagi |
| Dengan kartu TF yang lain, semua lagunya dianggap lebih baru dari lagu di kartu pertama, jadi "Baru ditambahkan" berubah menjadi urutan album | Aturan "yang belum dikenal lebih baru" hanya dipakai bila paling sedikit separuh lagu yang dikenal masih ada |
| Satu lagu yang ditambahkan ke album yang terakhir masuk mengangkat seluruh albumnya ke puncak | Waktu yang diberikan padanya berjarak lebih dari satu jam |
| Mengganti huruf besar dan kecil di nama folder membuat semua lagunya baru | Namanya dibandingkan seperti di kartu, yang tidak membedakannya |
| Kartu yang dilepas di tengah pembacaan menyisakan koleksi yang separuh, dan waktu lagu lainnya hilang | Folder musiknya dibandingkan sebelum dan sesudah dibaca. Kalau bukan lagi folder yang sama, hasilnya dibuang |
| Setelah dibuka lagi, "Sering diputar" mengulang lagu yang baru saja didengar | Antreannya mengingat kapan ia dibuat, dan yang terdengar sesudah itu ditaruh di depan |
| Lagu yang lebih panjang dari delapan menit dihitung sekali lagi setiap kali aplikasinya dibuka di tengahnya | Yang sudah lewat batasnya saat aplikasi ditutup dianggap sudah dihitung |
| Lirik yang ditulis dalam satu baris panjang meloncat sampai 48 kata saat ukuran hurufnya diganti | Yang diingat adalah bagian yang sedang dibaca, bukan baris berikutnya |
| Di ukuran Normal, satu dari seratus baris terlipat lain dari 1.6.0 | Hanya kata yang lebih lebar dari halamannya yang dipotong. Dibandingkan pada 8.791 baris: tidak ada yang beda |
| Baris panjang tanpa satu spasi pun butuh belasan kali lebih lama | Tiap huruf diukur sekali saja |
| Baris lirik Mandarin bisa dimulai dengan `，` atau `！`. Sudah ada di 1.6.0 | Tanda penutup tetap bersama huruf di depannya |
| "Lyrics background" terpotong di menu lirik berbahasa Inggris. Sudah ada di 1.6.0 | Di menu itu cukup "Background" |
| Tidak ada pengujian yang tahu kalau isi playlist diberi nama sebelum benar-benar ada di kartu | Kartu tiruannya sekarang menolak file seperti itu |

### 1.12.5
Pengguna bertanya apa lagi yang bisa membuat Rimakata nyaman dan menarik, dengan melihat proyek lain untuk Disc. Dari usulannya ia memilih tiga, lalu menambahkan yang keempat selagi dikerjakan:

| Yang dibuat | Dasarnya |
|---|---|
| Wajah layar kunci dan jam meja | [BitPlay](https://github.com/Builds-by-Navaneesh/snowsky-disc-app-bitplay) dan [discfw](https://github.com/olegantonyan/discfw) punya tampilan piringan hitam; layar kunci Rimakata baru satu tampilan |
| Panel cepat dan kecerahan | Player bawaan, [diskOS](https://github.com/b0hemia/diskOS), discfw, dan BitPlay punya panel yang ditarik dari atas. Di Rimakata kecerahan siang belum bisa diubah sama sekali |
| Wi-Fi lebih cepat menyambung | 6, 9,7, dan 19,6 detik di Disc pengguna. Skripnya menunggu dengan langkah satu detik, mengulang pencarian yang baru saja dimulainya sendiri, dan selalu mencari di semua saluran |
| Zona waktu menurut wilayah | Permintaan pengguna: memilih GMT menurut wilayah, dengan keterangan tempatnya |

Radio lewat internet sempat dibicarakan, dan pengguna memutuskan tidak perlu.

| Keputusan | Alasan |
|---|---|
| Angka tetap yang awal, dan gambarnya sama titik demi titik dengan 1.12.4 | Yang memperbarui tidak boleh menemukan layar kunci yang lain tanpa memintanya |
| Wajahnya dipilih dari gambar seukuran layar, dan yang terlihat itu yang dipakai | Tidak ada contoh kecil yang harus dibayangkan, dan tidak ada tombol simpan |
| Hanya label piringan yang berputar, dan hanya selama layarnya terang | Kurang dari seperempat layar yang digambar ulang. Piringannya sendiri tidak terlihat berputar juga di piringan sungguhan |
| Jam meja hanya selama pengisi daya terpasang, redup, dan mati sejak awal | Layar adalah bagian yang paling banyak memakai daya |
| Kecerahannya disimpan bersama nilai Disc saat itu, dan tidak dipakai lagi kalau nilai Disc sudah lain | Setelan Disc tidak pernah ditulis. Nilai yang lain berarti pengguna menggantinya di sana, dan yang terakhir itu yang dimaksud |
| `terang` sekarang juga memuat cahaya yang sedang dipakai | Dulu Rimakata hanya bisa lebih redup daripada Disc, jadi cahaya yang lebih terang selalu berarti diganti di Disc. Sekarang tidak lagi. Versi lama membaca dua angka pertamanya seperti biasa |
| Zona waktu sebagai tabel sendiri, dari basis data IANA 2026f | `setenv("TZ")` tidak aman selagi utas lain berjalan, dan isi `/usr/share/zoneinfo` di Disc belum diketahui. Tiap baris dibandingkan ujinya dengan aturan resminya, sampai detiknya, untuk 2027 sampai 2037 |
| Kota yang aturannya belum pasti tidak dicantumkan, misalnya Havana dan Gaza | Jam yang salah lebih buruk daripada tempat yang tidak ada di daftar |
| Kalimantan dibagi dua baris | Barat dan Tengah WIB; Timur, Selatan, dan Utara WITA. IANA tidak punya nama sendiri untuk yang kedua, jadi `Asia/Balikpapan` adalah satu-satunya nama buatan sendiri |
| Jam dan menitnya tidak bisa diputar dengan tangan | Disc bisa lupa jamnya setiap kali dimatikan, jadi itu harus diulang terus. Zona waktunya cukup dipilih sekali |
| Saluran Wi-Fi terakhir disimpan dengan nomor yang dihitung dari nama jaringannya | Nama jaringan tidak ditulis di tempat yang tidak membutuhkannya |

Yang ditemukan selama mengerjakannya:

| Kesalahan | Sejak | Perbaikannya |
|---|---|---|
| Geseran waktu lirik untuk headphone hilang kalau pengaturnya ditinggalkan tanpa centang, misalnya dengan usapan dari tepi kiri, lalu headphone-nya tersambung ulang | versi yang sudah beredar | `go` dan `go_back` menyimpannya lewat `keep_timing`. Terlihat karena panel cepat menambah satu cara lagi untuk meninggalkannya |
| Rangkuman bulan yang paling tua bisa dihapus beberapa jam terlalu cepat di pergantian bulan, kalau zona yang dipilih lain dari zona Disc | pengerjaan versi ini | Zonanya dikenal dulu, baru bulannya ditentukan (`ui_start`) |

Dua peninjauan sebelum terbit, satu untuk layar dan cahaya dan satu untuk Wi-Fi dan simpanan, membaca kodenya lalu sekali lagi perbaikannya:

| Kesalahan | Sejak | Perbaikannya |
|---|---|---|
| Jam meja: lagu yang rusak menghentikan musiknya sampai pagi; pesan timer, baterai, dan telinga lewat tanpa ada yang melihat; lirik dicari untuk halaman yang tidak dilihat siapa pun | pengerjaan versi ini | `power_unwatched`: selama belum ada sentuhan atau tombol, layar yang dibiarkan menyala dihitung seperti layar yang mati |
| Di kamar yang gelap, jam meja menampilkan pil putih saat timer tidurnya habis | pengerjaan versi ini | Pesannya baru tampil begitu ada yang datang. Kalau ada dua, satu demi satu |
| Selama Rimakata menunggu headphone, pesan yang lain tertahan di belakang **Menunggu headphone…**, misalnya bahwa unduhan liriknya terhenti | pengerjaan versi ini | `is_said`: hanya pesan yang hilang sendiri dalam beberapa detik yang ditunggu selesai |
| Persen baterai dan sisa timer di layar kunci berhenti di angka saat layarnya terkunci, kalau halaman di bawahnya sebuah daftar | pengerjaan versi ini | Keduanya diperbarui di halaman mana pun Rimakata ditinggalkan. Perbaikan pertamanya menyusun ulang layar kunci tanpa henti; uji lama yang menghitung penyusunan ulang menangkapnya |
| Tombol di samping dan di headphone tidak bekerja di layar kunci kalau di bawahnya **Cek perangkat** | pengerjaan versi ini | Halaman itu hanya menangkap tombol selagi terlihat |
| Jari yang tertidur di atas jam meja membuat prosesornya bekerja terus | pengerjaan versi ini | Jari yang diam tidak dihitung sebagai dipakai (`ui_busy`) |
| Rimakata berhenti mendadak, lalu kecerahan yang lebih rendah dipilih di Disc: pembukaan berikutnya menimpanya | pengerjaan versi ini | Hanya cahaya yang memang ditinggalkan Rimakata yang dikembalikan. Yang dibandingkan adalah nilai sesudah dibulatkan driver-nya (`as_read`), karena lampunya mungkin hanya mengenal beberapa tingkat. Jumlahnya ada di `/sys`, dan file di sana selalu mengaku 4096 byte: pembaca yang membatasi ukurannya lebih kecil menolaknya |
| Dibuka lewat panel cepat di atas halaman yang sejenis, keduanya berbagi ingatan: pilihan di **Layar mati setelah** mengubah **Lama layar kunci**, **Unduh lirik** menyebut daftar yang lain, dan **Wi-Fi** berhenti di "Mencari Wi-Fi…" | pengerjaan versi ini | Tiap halaman menyimpan sendiri apa yang sedang dipilih (`place.which`), dan daftar Wi-Fi yang kosong mencari sendiri |
| Goresan dari tepi atas yang ternyata ke samping menahan daftarnya sampai jarinya diangkat | pengerjaan versi ini | Daftarnya dilepas begitu jelas bukan panel yang dimaksud |
| Garis waktu lagu di Piringan menabrak baris baterai | pengerjaan versi ini | Barisnya enam piksel lebih rendah |
| Jaringan yang dipilih di daftar Wi-Fi kalah oleh yang terakhir tersambung | pengerjaan versi ini | `wifi_first`: yang baru dipilih dicoba dulu |
| Di saluran terakhir tersambung, tetapi dari sana tidak ada yang bisa dihubungi: setiap pencarian lirik mengulanginya | pengerjaan versi ini | Catatannya dihapus kalau selama sambungan itu tidak satu server pun terjangkau. Server yang diam sesudah terhubung tidak dihitung |
| Saluran yang sudah tidak dipakai memperlambat setiap sambungan tiga detik; router yang lambat menerima atau lambat memberi alamat memulai pencarian penuh | pengerjaan versi ini | Sesudah dua kali meleset berturut-turut dilewati selama delapan sambungan. Yang sedang diterima ditunggu dua kali lebih lama, dan alamat diminta empat kali |
| Sambungan yang dibatalkan lalu langsung diulang mengira `wpa_supplicant` miliknya sendiri yang sedang berhenti itu milik program lain | versi yang sudah beredar | `wait_for_the_end`, dan hanya kalau memang miliknya yang sedang berhenti |
| Dibatalkan tepat saat radionya baru dinyalakan, Wi-Fi tetap menyala tanpa dipakai, juga sesudah Rimakata ditutup | versi yang sudah beredar | `wifi.sh` menandai radio yang dinyalakannya, dan `down` mematikannya juga kalau belum sempat ada yang lain. Milik program lain tidak disentuh |
| Nomor proses dari sambungan yang dulu tertinggal di `pid`. Kalau sambungan berikutnya dibatalkan sebelum menulis nomornya sendiri, `down` menghentikan program lain yang kebetulan memakai nomor itu | versi yang sudah beredar | `wifi.sh` menghapus `pid` lama sebelum mulai |
| Daftar Wi-Fi dibuka, lalu sambungannya dibatalkan tepat saat alamatnya sudah didapat: jaringan yang dipilih sesudah itu dilewati, karena sudah ada alamat dari yang sebelumnya | pengerjaan versi ini | Sambungan yang dipotong selalu dimulai lagi dari awal (`ending`) |

Batas yang diketahui dan dibiarkan: sambungan yang dibuat lewat saluran terakhir tetap di saluran itu selama tersambung. Satu kali meleset cukup untuk melupakan jaringan yang dipilih dengan tangan, kalau yang lain lalu tersambung. Berganti lagu selagi jaringan dicari tetap membatalkan pencarian itu.

Uji `layar-panel3` sampai `layar-panel6` menarik panel di lebih dari 50 halaman, menutupnya, lalu membandingkan gambarnya dengan sebelum ditarik: sama titik demi titik, juga tempat gulirannya.

### 1.12.4
Tiga keluhan pengguna sesudah semalam memakai 1.12.3, dan yang ditemukan di `jejak.txt` serta di kodenya:

| Keluhan | Sebabnya |
|---|---|
| Mengunduh terjemahan cukup lama | Menyambungkan Wi-Fi saja butuh 6, 9,7, dan 19,6 detik di Disc pengguna, dan selama itu lagunya tidak boleh berganti: unduhannya berhenti |
| Jatah habis, tetapi masih mencari | **Unduh terjemahan** tetap ditawarkan walau jatahnya habis, dan ketukannya menulis "Sedang diterjemahkan" dulu. Sesudah Disc dimatikan jamnya hilang, jadi Rimakata tidak tahu lagi bahwa jatahnya habis dan menyalakan Wi-Fi |
| Jeda di tengah sebuah album lewat Bluetooth | Sebagian lagunya 44,1 kHz dan sebagian 48 kHz. Tiap kali lajunya berganti, alirannya dibuka ulang, dan headphone senyap 1,87 detik |

Jejak yang sama menunjukkan layar lirik dibuka dan ditutup sembilan kali dalam 21 detik. Itu mungkin karena **Unduh terjemahan** hanya setinggi 4 mm dan menempel di bawah tombol kembali; belum terbukti. Tawaran itu sekarang tidak ada lagi.

| Keputusan | Alasan |
|---|---|
| Satu tombol dengan lima keadaan, tanpa halaman tunggu dan tanpa tawaran di tempat judul | Keadaannya terlihat di tempat ia diketuk, dan liriknya tetap bisa dibaca |
| Unduhan jalan terus saat lagu, halaman, atau layar berganti, dan beberapa lagu boleh diantre | Yang lama adalah menyambungkan Wi-Fi-nya. Beberapa lagu sekaligus hanya butuh satu sambungan |
| Antreannya tidak disimpan | Rimakata yang dibuka lagi tidak boleh mengirim sesuatu yang tidak baru saja diketuk |
| Satu detik sesudah dimulai, ketukan tidak diterima | Ketukan ganda karena ragu akan memulai lalu langsung menghentikannya |
| Bila jamnya tidak diketahui dan terakhir jatahnya habis, ketukan pertama bertanya satu kali | Jam baru diketahui dari jawaban sebuah server, jadi tanpa bertanya jatah hari berikutnya tidak akan pernah terpakai |
| Laju headphone ditanyakan dengan mencoba, dari 48 kHz | BlueALSA tidak menyebutkannya, tetapi menolak laju lain selama penyesuaian tidak diizinkan. Ia sendiri memilih laju tertinggi yang diterima headphone |
| Penyesuai lajunya dibuat sendiri (`src/rate.c`), bukan yang di alsa-lib | Yang di alsa-lib membuka ulang aliran untuk tiap laju, dan tanpa pustaka tambahan hanya menarik garis lurus di antara dua sampel. Penyaringnya sama dengan milik DSD; kesalahannya lebih dari 90 dB di bawah suaranya sampai 20 kHz |
| Lewat colokan dan USB tidak ada yang disesuaikan | DAC menerima semua laju, dan suara aslinya yang dicari pemakainya |

`translate_ask`, `translate_now`, `translate_retry`, dan `translate_connected` dibuang bersama jeda-jedanya. `lyrics_expect` di `src/lyrics.c` tidak dipakai siapa pun lagi selain ujinya; file itu sengaja tidak disentuh.

Jawaban MyMemory selalu memuat `Retry-After`, juga yang berhasil: jumlah detik sampai tengah malam UTC, bukan permintaan untuk menunggu. Karena itu angkanya hanya dipakai saat jatahnya memang habis.

Peninjauan sebelum terbit menemukan tujuh kesalahan yang tidak ditemukan ujinya:

| Yang terjadi | Sebabnya, dan perbaikannya |
|---|---|
| Mengetuk unduh lalu melewati lagu satu per detik menghabiskan jatah sehari dalam 11 detik, tanpa satu baris pun | Tiap lagu memutus permintaan yang sedang berjalan, dan yang terputus langsung dikirim lagi. Sekarang tidak ada yang dikirim sebelum dua detik tanpa ganti lagu, dan tiap permintaan yang hilang menggandakan waktu itu sampai satu menit |
| Ketukan untuk sebuah lagu mengirim lirik lagu berikutnya | Lagunya berakhir di antara jari yang turun dan yang naik. Tandanya sekarang hanya berlaku untuk lirik yang digambar bersamanya (`view.words`) |
| Bahasa menu diganti, dan antrean dalam bahasa yang lama tetap diteruskan | Hanya terjadi bila lagu yang sedang diputar tidak punya lirik, karena pemeriksaannya ikut dilewati |
| Lingkarannya digambar 65 sampai 70 kali sedetik | Tiap putaran layar menggambarnya lagi. Sekarang 60 milidetik satu langkah |
| Wi-Fi menyala satu kali untuk jatah yang sudah habis | `due` hanya bertanya apakah ada yang menunggu, bukan apakah masih ada jatahnya |
| Rimakata tertutup bila tidak ada memori untuk penyesuai laju tepat di antara dua lagu | Sisa suaranya dimintakan ke penyaring yang tidak jadi dibuat. Sekarang lagunya berhenti dengan pesan, dan bisa diputar lagi |
| Dijeda, headphone dilepas: Info lagu masih menyebut laju headphone | Laju di tempat yang baru memang baru diketahui sesudah alirannya terbuka di sana (`ao_arrived`). Sampai saat itu halamannya tidak menyebut apa pun |

Perbaikannya dibaca lagi, sampai tidak ada yang tersisa. Di dalamnya sendiri masih ada tiga yang salah:

| Yang terjadi | Sebabnya, dan perbaikannya |
|---|---|
| "Memeriksa jatah…" terputus, dan unduhannya berhenti tanpa sepatah kata | Pertanyaan itu sengaja hanya diajukan satu kali, tetapi akhirnya tidak dikabarkan. Sekarang lagu yang masih dilihat mendapat "Belum bisa diterjemahkan" |
| Info lagu sempat menyebut laju tempat yang lama untuk headphone yang baru, dan "2×" bisa menetap bila lajunya sama | `ao_arrived` sudah benar begitu alirannya terbuka, padahal penyesuainya masih dibuat dan lajunya baru ditulis sesudah itu. Sekarang semuanya diberitahukan sekaligus, di bawah satu kunci (`ao_arrive`) |
| Kembali dari ujung sebuah lagu, saat lagu berikutnya sudah dikirim: baris **Keluaran** di Info lagu bisa hilang sampai 5 detik | Di sela itu lajunya memang belum diketahui, dan sesudah diketahui layarnya tidak dikabari, karena keadaan pemutarnya tidak berubah. Sekarang dikabari (`learned` di `src/player.c`) |

Permintaan yang sedang berjalan tetap diputus oleh lagu yang berganti, dan jatahnya tetap terpakai, paling banyak 480 huruf. Membiarkannya selesai lebih baik lagi, tetapi itu mengubah `src/http.c` dan `src/lyrics.c`, yang juga melayani pembaruan.

### 1.12.3
**Terjemahan dipilih di layar lirik,** atas permintaan pengguna setelah memakai 1.12.2 di Disc: "terjemahannya muncul harus diaktifkan dulu, meskipun terjemahan sudah pernah di download". Satu sakelar mengurus dua hal, menampilkan dan mengirim. Yang sudah tersimpan ikut tersembunyi begitu izinnya mati, dan pilihannya ada di dalam menu.

| Keputusan | Alasan |
|---|---|
| Tombol di baris bawah layar lirik; pengatur waktu lirik pindah ke `•••` | Dipilih pengguna. Empat tombol tidak muat di sana tanpa berdempetan, dan waktu lirik jarang diatur |
| Unduh per lagu, bukan sendiri begitu diizinkan | Dipilih pengguna. Jatah sekitar 7 lagu sehari hanya terpakai untuk lagu yang memang dibaca terjemahannya |
| Yang tersimpan tampil tanpa izin dan tanpa Wi-Fi | Izinnya tentang apa yang dikirim. Menampilkan yang sudah ada tidak mengirim apa pun |
| Yang gagal tidak dicoba lagi sendiri | Yang meminta sudah tahu dan bisa mengetuknya lagi. Wi-Fi tidak menyala tanpa sebab yang terlihat |
| Unduhan selesai walau layarnya mati | Sudah diminta dengan sengaja, dan hanya beberapa detik |
| Yang belum mengizinkan tidak melihat tawaran | Terjemahan dari file menyala sejak awal, jadi tawarannya akan muncul di tiap lagu bagi yang tidak pernah memintanya |

Uji ketukan ganda menemukan satu kesalahan sebelum terbit: ketukan kedua pada **Unduh terjemahan** jatuh ke tombol kembali di belakangnya. Selama mengunduh, tempat itu sekarang menahan ketukan.

Peninjauan menemukan empat lagi. Semuanya diperbaiki sebelum terbit, dan masing-masing punya uji yang gagal sebelum perbaikannya:

| Yang terjadi | Sebabnya | Sekarang |
|---|---|---|
| Tombol terjemahan membuka halaman izin yang sudah disetujui | Terjemahannya datang selagi orang menggulir liriknya. Hasilnya ditahan sampai ia selesai, dan tombolnya belum tahu | Tombolnya menghitung yang sudah datang (`translation_used`) |
| Unduhan berhenti diam-diam saat headphone atau kartu terlepas, atau lagunya diulang | Liriknya dibaca ulang dan dianggap lirik baru | Lirik yang sama tidak diganti (`watch_lyrics`, `take_song`), kecuali filenya sekarang membawa terjemahan sendiri |
| Pesan "Dengan terjemahan" menutupi **Unduh terjemahan** selama 1,8 detik, dan ketukan padanya mengirim liriknya | Pesan tampil di tempat judul, dan tidak menahan ketukan | Pesan tampil di bawah tawarannya, dan tawaran itu sendiri sudah menjadi jawaban |
| **Pakai** mengirim lagu yang sedang diputar, bukan yang tadi dipilih | Lagunya berganti selagi halaman izin dibaca | Hanya lagu yang dipilih yang diunduh (`translation.meant`) |

Perbaikannya dibaca sekali lagi, dan itu menemukan tiga yang kecil di dalam perbaikannya sendiri: pesan "Tanpa terjemahan" yang tertinggal di sebelah tombol yang sudah menyala lagi, pesan yang tetap rendah setelah halamannya ditinggalkan, dan terjemahan milik file yang kalah dari yang diunduh. Ketiganya juga diperbaiki dengan ujinya.

Pemeriksaan lengkapnya menemukan satu kesalahan di pemutar yang lebih tua dari perubahan ini. Sejak blok suara pertama dikirim, posisi lagu dibawa maju oleh jam, padahal suaranya baru mulai sesudah cukup banyak yang menunggu. Begitu suaranya keluar, posisinya mundur lagi: 1 sampai 4 milidetik di emulator, dan sampai 43 milidetik di tiruan dengan kartu yang lambat lewat Bluetooth. Sekarang posisinya ikut menunggu suara pertama (`ao_begun`), seperti yang sudah dijanjikan di Aturan perilaku. Ujinya `pemutar-awal`: lagu dari kartu yang lambat, lewat colokan dan lewat Bluetooth, enam pemeriksaannya gagal dengan pemutar yang lama. Peninjau menemukan bahwa perbaikan pertamanya membuat posisi sesudah jeda bisa diam sampai blok berikutnya datang. Karena itu lewat colokan dan USB awal suaranya dihitung dari banyaknya yang sudah dikirim, dan hanya Bluetooth yang bertanya kepada penggeraknya; ujinya sekarang juga melihat lompatan maju.

Yang diketahui dan dibiarkan, karena lebih tua dari perubahan ini: membuka halaman Wi-Fi, headphone yang terlepas, atau lagu yang mulai lagi di tengah unduhan memutus permintaan yang sedang berjalan (`lyrics_request`), dan potongan yang sama dikirim sekali lagi. Ruginya paling banyak 480 dari 5.000 huruf sehari. Lewat Bluetooth, posisi lagu masih mundur sesudah jeda (0,1 sampai 0,26 detik di tiruan) dan sesudah melompat (0,2 sampai 0,35 detik): keheningan yang menjaga sambungannya dan simpanan headphone memang masih di depan lagunya. Di layar lirik, baris sebelumnya bisa menyala sekejap karena itu.

Mengenali bahasa dan mencocokkan simpanan sekarang terjadi sekali untuk tiap lagu yang liriknya punya waktu, juga bila terjemahan mati. Diukur sebagai kode MIPS di emulator: sekitar 1 milidetik untuk 100 baris, dan 13 milidetik untuk 1.000 baris.

`translate_connected`, `lyrics_expect`, dan jeda 1,5 detik di `src/translate.c` melayani cara lama. Layar tidak memakainya lagi; ujinya masih, dan membuangnya menunggu versi yang memang mengubah `src/lyrics.c`.

### 1.12.2
**Terjemahan online.** Nomornya pilihan pemilik proyek. 1.12.1 hanya menampilkan terjemahan yang sudah ada di file lirik. Di kartu pengguna tidak satu pun dari 392 file `.lrc` memuatnya: LRCLIB hampir selalu hanya punya bahasa aslinya. Pengguna lalu memilih supaya Rimakata menerjemahkannya lewat internet, asalkan batasnya disebut.

Layanan yang dibandingkan pada 31 Desember 2026:

| Layanan | Jatah gratis | Kenapa ya atau tidak |
|---|---|---|
| [MyMemory](https://mymemory.translated.net/doc/usagelimits.php) | 5.000 huruf sehari, tanpa akun | **Dipakai.** Satu-satunya yang ditemukan yang boleh dipanggil program tanpa akun atau kunci, dan mengenal bahasa Indonesia |
| [DeepL](https://support.deepl.com/hc/en-us/articles/360021200939-DeepL-API-Free), Google Cloud, Azure | 500.000 sampai 2 juta huruf sebulan | Tiap pengguna harus membuat akun, umumnya dengan kartu pembayaran, lalu mengetik kunci yang panjang di layar 360 piksel. Satu kunci bersama di dalam program bisa dibaca siapa pun |
| LibreTranslate | Yang dihosting berbayar | Memasang server sendiri terlalu banyak diminta dari pengguna |
| Alamat Google Terjemahan yang tidak resmi | Tidak disebut | Tidak diizinkan, dan bisa berhenti kapan saja |

| Keputusan | Alasan |
|---|---|
| Batasnya disebut di halaman izin, di Pengaturan, dan di menu lirik | Permintaan pengguna. "Sekitar 7 lagu" dihitung dari lirik di kartunya: rata-rata 702 huruf tiap lagu setelah baris yang berulang dibuang |
| Alamat surel tidak ditawarkan, walau jatahnya menjadi sepuluh kali | Data pribadi tidak pernah keluar dari Disc, juga dengan izin |
| Dikirim per potongan paling besar 480 byte, satu per satu | Layanannya menolak lebih dari 500 byte, dan [syaratnya](https://mymemory.translated.net/terms-and-conditions) melarang menerjemahkan lebih dari satu paragraf sekaligus |
| Bahasa yang sama dikenali di Disc | Mengirim lagu Indonesia ke penerjemah Indonesia hanya membuang jatah |
| Jatahnya dihitung di Disc | Layanannya baru memberi tahu setelah habis. Yang dijawab dengan kesalahan tidak dihitung, jadi angkanya bisa sedikit lebih besar daripada yang sebenarnya |
| Disimpan di memori Disc, bukan di samping lagunya | Kartu pengguna tidak ditulisi tanpa diminta, dan terjemahan mesin tidak boleh tampak seperti lirik aslinya |
| Tidak ada unduhan terjemahan untuk seluruh album | Jatahnya habis dalam satu album, dan lagu yang sedang dibuka tidak kebagian |

Yang ditemukan selama membuatnya:

| Yang terjadi | Sekarang |
|---|---|
| Semua pengujian dengan server tiruan lulus, tetapi layanan yang sesungguhnya ditolak. Sertifikatnya ditandatangani Amazon, yang belum ada di daftar kepercayaan Rimakata | Lima sertifikat akar ditambahkan (`tools/make_roots.py`), dan bagian uji `jaringan` memastikan semuanya ada |
| Jatahnya dianggap kembali tengah malam UTC, sedangkan layanannya menyebut waktunya sendiri, bisa sampai 24 jam | `jatah` menyimpan kapan jatah barunya datang, menurut jawaban layanannya |
| "Jatah terjemahan habis" hanya muncul kalau jatahnya habis selagi layar lirik terbuka. Kalau sudah habis sebelumnya, atau kabarnya datang saat layar mati, tidak ada yang tahu kenapa terjemahannya tidak ada | Disebut sekali, saat liriknya dilihat |
| Setelah lama tanpa Wi-Fi, percobaan berikutnya bisa sejam lagi. Di rumah, menunya tetap menyebut "Tidak ada internet" walau lirik lagu itu sendiri baru saja datang lewat Wi-Fi | Tanpa sambungan selalu dicoba lagi tiap 5 menit, dan seketika begitu pencarian lirik mendapat sambungan (`translate_connected`). Yang makin lama hanya jeda setelah jawaban yang tidak berguna |
| Beberapa tulisan di menu terpotong, misalnya "Wi-Fi belum…" | Kalimatnya dipendekkan, dan semua tulisan yang bisa muncul di baris itu diperiksa muat dalam empat bahasa |
| Satu potongan yang sudah berbahasa sama membuat seluruh lagunya dianggap begitu. Lagu dua bahasa berhenti diterjemahkan di tengah, untuk seterusnya (peninjauan) | Jawaban itu hanya berlaku untuk baris-baris di potongannya |
| Layar menitipkan pekerjaan ke utas jaringan, dan utas itu menyalakan Wi-Fi tanpa bertanya lagi. Tanpa sambungan, tiap lagu yang dilihat sekilas menyalakan radionya sekali lagi. Yang keluar dari layar lirik lalu kembali membaca "Sedang diterjemahkan", padahal tidak ada yang berjalan (peninjauan) | Tepat sebelum Wi-Fi menyala utas itu bertanya (`due` di `src/translate.c`) apakah masih diinginkan, dan berapa lama lagi. Sambungan yang gagal diingat walau tidak ada yang melihat |
| Berpindah lagu di tengah permintaan membuang jawabannya, dan jatah yang ditampilkan tidak berkurang (peninjauan) | Yang sudah berangkat dihitung (`HTTP_UNHEARD` di `src/http.h`) |
| Karena perbaikan di atas, pekerjaan lain sempat menyela di jeda 1,5 detik sebelum terjemahannya dimulai. Yang terberat: selama **Unduh lirik** menunggu server lirik yang sibuk, terjemahannya ikut menunggu sampai dua menit (peninjauan kedua) | Selama ada terjemahan yang akan datang, **Unduh lirik** dan pengecekan versi baru tidak dimulai (`run` di `src/lyrics.c`) |
| Di album yang liriknya belum ada, terjemahan lagu pertama menunggu pencarian lirik sampai lima lagu berikutnya: 5 detik dengan server yang butuh 0,7 detik tiap jawaban (peninjauan kedua) | Didahulukan, juga di tengah pencarian itu (`beside_step`) |
| Layar lirik yang dibuka setengah detik di tengah lagu tetap menyalakan Wi-Fi, karena 1,5 detiknya dihitung sejak lagunya mulai (peninjauan kedua) | Dihitung sejak layarnya dibuka |

**Tentang MyMemory:** `langpair=Autodetect|id` mengenali bahasanya sendiri. Baris baru di dalam teks dipertahankan. Bahasa yang sama dijawab HTTP 200 dengan `responseStatus` 403. Jatah yang habis, menurut [laporan orang lain](https://github.com/terryyin/translate-python/issues/84), dijawab 429 dengan sisa waktunya; itu belum pernah dialami sendiri. Jatahnya tampaknya dihitung untuk tiap alamat internet, jadi dua Disc di rumah yang sama berbagi.

### 1.12.1
**Terjemahan lirik**, atas permintaan pengguna, dan ketukan ganda pada baris Bluetooth. Sisanya memperbaiki perpindahan headphone.

| Keputusan | Alasan |
|---|---|
| Terjemahan hanya dari file lirik | LRCLIB dan LRCMux tidak menyediakannya. Penerjemah mesin berarti alamat internet baru, lirik yang dikirim keluar, dan jatah harian yang kecil; itu keputusan pemilik proyek dan belum diminta |
| Dinilai dari seluruh file, bukan tiap baris | Dua suara yang bernyanyi bersamaan juga ditulis dengan waktu yang sama. Kalau digabung, salah satunya hilang saat terjemahan dimatikan |
| Lebih dari tiga baris pada satu waktu dibiarkan | Itu keterangan lagu, seperti pencipta dan penata musik di detik nol |
| Yang tidak dikenali sebagai dua bahasa tampil seperti dulu | Lebih baik terjemahannya jadi baris biasa daripada ada kata yang hilang |

Sebelum ini, file dua bahasa tampil sebagai baris-baris terpisah, dan hanya terjemahannya yang menyala.

Peninjau yang tidak ikut menulisnya menemukan lima hal, semuanya sebelum terbit. Yang terberat: setelah Bluetooth gagal menyala, ketukan untuk mencobanya lagi ikut dibuang; sekarang hanya ketukan yang membalikkan yang pertama yang dibuang. Di file tiga baris yang banyak barisnya berulang, baris tengahnya bisa hilang. Dan satu uji tidak mungkin gagal: ia mencari sebuah pilihan di menu tanpa menggulirnya, untuk lagu yang bahkan tidak punya lirik.

**Dari Disc dengan 1.12.0:** tombol headphone, 18 menit Bluetooth tanpa putus, dan PD6 di volume 80 berjalan baik. Tetapi ada satu `laporan.txt` "suara gagal". Isinya: suara hilang di tengah lagu, `bt.sh connect` sedang berjalan, dan sentuhan terakhir tepat di baris headphone kedua. Jadi penggunanya berpindah dari satu headphone ke yang lain.

| Sebab | Perbaikan |
|---|---|
| Headphone yang dilepas langsung tidak menerima suara, sedangkan perintah untuk melepasnya baru selesai 1,6 detik kemudian. Rimakata menunggu perintah itu sebelum memberi tahu layar. Selama itu pemutarnya mengira suaranya rusak | Yang diminta langsung terlihat (`show_wish` di `src/bt.c`), jadi suaranya dipindah sebelum headphone-nya pergi |
| Suara yang dipindahkan tepat saat pemutar menyerah tetap dianggap gagal | Lompatan sesudah kegagalan adalah awal yang baru, dan kabar tentang jalur yang lama diabaikan (`src/player.c`) |
| Selama 1,6 detik itu layarnya tidak berubah. Orang mengetuk lagi, dan headphone yang baru saja tersambung disambungkan sekali lagi dari awal | Ketukan kedua pada baris yang sama dalam 0,6 detik dianggap bagian dari yang pertama |
| Dibatalkan tepat saat headphone-nya tersambung: disebut "Bluetooth terputus", dan musiknya berhenti | Selama ada keinginan yang lebih baru, kabar dari pekerjaan yang lama tidak ditampilkan |
| Headphone yang menyambung sendiri dilindungi dari ketukan yang terlambat selama 1,5 detik, dihitung dari awal. Di Disc menyambung butuh sampai 2,6 detik, jadi perlindungannya habis sebelum diperlukan | Dihitung lagi sejak tersambung |
| Selama **Cari perangkat** berjalan, mengetuk headphone yang sedang dipakai menyambungkannya lagi, bukan melepasnya (peninjauan) | Pencariannya dihentikan, dan headphone langsung dilepas |
| Timer tidur mengecilkan suara di 12 detik terakhir. Kalau headphone dilepas saat itu, volumenya dikembalikan untuk colokan, dan headphone tetap pelan sampai aplikasi dibuka lagi (peninjauan) | Volume semua jalur dikembalikan (`loud_again` di `src/ui.c`) |

| Keputusan | Alasan |
|---|---|
| Saat berpindah headphone, lagunya menunggu | Kalau tidak, lagunya berjalan lewat colokan selama tiga empat detik, dan orang kehilangan bagian itu |
| Melepas yang lama tidak dipotong oleh keinginan berikutnya | Kalau dipotong, dua headphone bisa tersambung sekaligus |
| Laporan memuat langkah-langkah terakhir, dari memori | Jejak kunjungan yang gagal itu sudah tertimpa: hanya dua kunjungan yang disimpan. File jejaknya juga berhenti ditulis setelah 128 KB |

Di pengujian 1.12.0 semua ini tidak terlihat, karena headphone tiruannya terlalu ramah: selalu dilepas seketika. Sekarang ia berlaku seperti di Disc, dan 1.12.0 gagal di sana dengan cara yang sama.

Perbaikan pertamanya hanya mengobati akibatnya, yaitu kegagalan yang salah sebut. Setelah dibaca ulang barulah terlihat bahwa sebab bersamanya satu: programnya bertindak dulu dan baru kemudian memberi tahu. Perbaikan itu juga membawa satu kesalahan baru: suara yang gagal selagi jari memegang garis waktu membuat lagunya berjalan di balik pesan "Suara belum siap" begitu jarinya diangkat. Itu tidak pernah terbit.

Peninjau yang tidak ikut menulisnya menemukan dua kesalahan bertanda "peninjauan" di atas, keduanya sudah ada di 1.12.0, dan tiga di perbaikan ini: lagu bisa menunggu selamanya bila pencarian diminta tepat sesudah headphone dipilih, ketukan yang diabaikan memperpanjang 0,6 detiknya, dan pencarian bisa mulai walau ada keinginan yang lebih baru. Dua hal mula-mula dibiarkan, karena jarang dan sudah ada sejak dulu. Yang pertama masih begitu: headphone yang menyambung sendiri tepat saat yang lain sedang disambungkan tetap tersambung berdua, tanpa suara di yang pertama. Yang kedua, ketukan ganda pada baris **Bluetooth** yang mematikan lalu menyalakannya lagi, kemudian diperbaiki atas permintaan pengguna.

### 1.12.0
Permintaan pengguna: lima usulan perbaikan sekaligus, ditambah tiga yang datang di tengahnya: zip di Releases, menu Pengaturan yang terlalu banyak digulir, dan daftar fitur baru yang mudah dimengerti.

| Keputusan | Alasan |
|---|---|
| Tombol headphone lewat D-Bus yang ditulis sendiri (`src/remote.c`) | Tekanannya sampai di BlueZ, dan BlueZ meneruskannya hanya kepada pemutar yang mendaftar. Disc tidak punya pustaka D-Bus yang bisa diandalkan aplikasi, dan yang diperlukan hanya sedikit |
| Headphone diberi tahu apakah musik berjalan, tetapi tidak judulnya | Banyak headphone memilih "putar" atau "jeda" dari keadaan itu. Judul adalah data yang tidak perlu keluar |
| "Putar" yang datang sebelum jalur suaranya siap ditunggu paling lama 20 detik | Tombol ditekan orang begitu headphone tersambung. Lagunya tidak boleh berbunyi lewat colokan, dan tidak boleh mulai lama sesudahnya |
| Nama yang mirip baru dicari bila tidak ada yang persis cocok | Orang yang mengetik dengan benar tidak boleh terganggu tebakan |
| Rangkuman bulanan menyimpan hash letak lagu, bukan judulnya | Nama dibaca dari kartu saat halamannya dibuka. File simpanannya tidak menceritakan apa-apa kepada orang lain |
| Pemakaian baterai dihitung dari arus, hanya selagi musik berjalan dan layar mati | Persen baterai berubah terlalu jarang, dan layar yang menyala memakai lebih banyak daripada musiknya |
| Pengaturan dikelompokkan, tiga yang paling sering dijadikan petak di atas | Dua puluh baris harus digulir lima kali. Sekarang semuanya paling jauh tiga ketukan |
| Kabar versi baru mati sejak awal, menumpang Wi-Fi yang memang menyala, dan hanya berupa titik | Rimakata berjanji tidak menghubungi siapa pun tanpa diminta, dan menyalakan Wi-Fi itu mahal |
| Tulisan "Yang baru" satu file (`assets/yang-baru.txt`), dan yang terbaru ikut di `dist/terbaru` yang bertanda tangan | Orang yang belum memperbarui bisa membaca apa yang ditawarkan. Program lama melewati baris yang tidak dikenalnya |
| Zip juga ditaruh di Releases, oleh GitHub Actions; `dist/` di `main` tetap seperti semula | Releases lebih mudah ditemukan dan unduhannya terhitung. Semua Disc yang sudah memakai Rimakata membaca `dist/`, jadi itu tidak boleh pindah |
| Jejak kunjungan sebelumnya selalu disimpan | Yang terputus sesudah menit pertama tadinya hilang begitu Rimakata dibuka lagi |
| Program rilis yang sesungguhnya dijalankan dengan layar tiruan sebelum terbit (`periksa.sh program`) | Pengujian lain memakai program yang dibangun khusus untuk diuji |

**Ditemukan oleh ujinya sendiri**, sebelum dirilis:
- Bulan yang tertua dihapus satu bulan terlambat, jadi tersimpan 14.
- Tulisan di bawah "Kabar versi baru" terpotong dalam tiga bahasa.

Beberapa uji lama ikut berubah karena janjinya berubah: letak setelan, halaman yang terbuka sesudah pembaruan, dan pencarian "lampuk" yang sekarang menemukan "Lampu Jalan". Uji `utama` mengira gembok hanya ada di layar kunci; sekarang ikon itu juga ada di Pengaturan, dan ujinya mencari judul halamannya.

**Ditemukan oleh dua peninjau** yang tidak ikut menulisnya, sebelum dirilis:

| Temuan | Perbaikan |
|---|---|
| Setelah Disc dinyalakan ulang, tanggalnya tidak diketahui sampai sebuah server menyebutnya. Kabar versi baru lalu tidak pernah menyalakan Wi-Fi sendiri, jadi orang yang liriknya sudah lengkap tidak pernah melihat titiknya | Selama tanggalnya tidak diketahui, sepuluh kunjungan yang lebih dari semenit dianggap tiga hari |
| Satu bacaan yang gagal membuat hitungan sebulan ditimpa dari nol | File yang ada tetapi tidak terbaca tidak ditulis ulang, seperti file setelan |
| Pencarian yang mirip, sekitar dua puluh kali lebih lama daripada yang tepat, dijalankan pada setiap huruf | Dijalankan setelah jarinya diam 0,3 detik, sedikit demi sedikit |
| Headphone yang mengirim "putar" sendiri sesaat setelah tersambung, dan yang jalur suaranya selalu gagal, membuat Rimakata menyambung terus sampai baterainya habis | "Putar" dalam delapan detik pertama tidak dianggap tekanan orang |
| Sesudah pembaruan, "Menunggu headphone…" menutupi judul Yang baru | Pesan itu tidak ditampilkan saat Rimakata dibuka dengan halaman tersebut |
| Rilis yang terputus saat diunggah tertinggal sebagai draf di GitHub, dan dianggap sudah ada | Draf dibuat ulang, dan zip yang sudah terbit dibandingkan isinya |

Hitungan **Sering diputar** (`src/plays.c`) punya kelemahan yang sama dengan rangkuman bulanan sejak 1.6.1, dan ikut diperbaiki.

**Perbaikannya lalu dibaca ulang,** dan lagi-lagi kesalahan yang paling berat ada di sana:
- Setelah ditunda, pencarian yang mirip masih dikerjakan sekaligus. Di koleksi besar layarnya tertahan lebih dari 0,4 detik, dan ketukan pada tombol hapus yang jatuh di saat itu terbaca sebagai "ditahan": seluruh katanya hilang. Sekarang paling lama 8 milidetik setiap kali. Hasilnya disimpan, jadi **Cari** tidak mengulangnya.
- Batas "dikirim headphone sendiri" semula lima detik, sama dengan saat Rimakata menyambungkan tombolnya. Headphone yang mengirim "putar" begitu tombolnya tersambung selalu lolos dari batas itu.
- "Putar" dari headphone yang baterainya habis diabaikan juga berjam-jam kemudian, setelah diisi lagi. Sekarang paling lama dua menit.
- Satu bagian perbaikan rangkuman bulanan tidak diuji: file untuk hari yang belum diketahui, yang tidak terbaca.
- Bacaan ketiga: selama pencarian bertahap itu belum selesai, menekan **123** membuat halamannya bertuliskan "Nama playlist".

**Ditemukan karena laptopnya kepanasan.** Di dua putaran lengkap terakhir ada enam pemeriksaan yang gagal, tiap kali di bagian yang lain. Prosesornya sudah 76 °C dan tinggal sekitar 40% dari kecepatan awalnya. Empat di antaranya memang soal ujinya, yang menunggu sekian milidetik. Dua sisanya kesalahan sungguhan yang sudah ada sejak lama: bila pembacaan kartu selesai selagi jari menekan sebuah baris, halaman yang dibuka baris itu mengambil posisi gulir daftar sebelumnya, jadi terbuka sudah tergulir. Di Disc kartunya dibaca ulang beberapa detik setiap kali Rimakata dibuka, tepat saat orang mulai mengetuk-ngetuk. Posisi gulir sekarang hanya disimpan untuk halaman yang memang sedang tampil (`keep_scroll` di `src/ui.c`), dan ujinya menahan pembacaan kartu sampai jarinya menekan (`layar-geser`). Supaya laptopnya tidak sepanas itu lagi, paling banyak 18 bagian berjalan sekaligus di 12 inti, bukan 24.

Perbaikan ujinya juga dibaca peninjau, dan tiga di antaranya ternyata menjadi terlalu sabar: tetap lulus walau yang dijaganya dihapus. Yang terpenting adalah jari yang sudah menempel di layar sebelum logonya hilang (`stale` di `src/main.c`). Ketiganya dipertajam lagi, lalu dicoba dengan kode yang sengaja dirusak.

Satu kekhawatiran peninjau ternyata tidak berlaku: headphone tidak bisa menaikkan volume BlueALSA. Versi 4.0.0 mengabaikan volume dari headphone selama `--a2dp-volume` tidak dipakai, dan `bt.sh` tidak memakainya ([`bluez.c`](https://github.com/arkq/bluez-alsa/blob/v4.0.0/src/bluez.c)).

Yang diketahui dan dibiarkan: bila DAC dicabut tepat selagi jari menekan tombol di pertanyaan pengisian, atau sambungannya hilang selagi jari menekan tombol di pertanyaan volume, Rimakata mundur satu halaman terlalu jauh. Tidak ada daya atau volume yang berubah, dan 1.11.0 juga begitu.

**Saat 1.12.0 diunggah,** `.github/workflows/rilis.yml` masuk sebagai commit tersendiri di depannya. GitHub mungkin menolak rilis yang dibuat Actions bila menunjuk commit yang mengubah file workflow; ini belum dipastikan, dan dengan begitu tidak perlu.

### 1.11.0
Permintaan pengguna: papan ketik QWERTY, karena susunan lama tidak familier, dan teks yang bisa digeser dengan sentuhan.

| Keputusan | Alasan |
|---|---|
| Tombolnya selebar 31 piksel dan setinggi 59 | Sepuluh huruf sebaris tidak muat lebih lebar di layar bulat. Tingginya bisa ditambah, lebarnya tidak |
| Huruf yang ditekan terlihat di baris ketikan, tidak di gelembung di atas tombolnya | Gelembung di baris paling atas terpotong tepi layar, dan gelembung "p" tidak terlihat sama sekali |
| Teks yang panjang ikut jari; penandanya hanya pindah oleh ketukan | Seperti di ponsel. Kalau jari selalu memindahkan penanda, menggeser ke kanan dari akhir teks tidak akan berbuat apa-apa, padahal itu gerakan untuk melihat awalnya |
| Di teks yang pendek jari menggeser penandanya | Satu huruf hanya selebar 12 piksel dan tertutup jari. Dengan menggeser, tempatnya bisa ditepatkan sambil dilihat |
| Teks yang digeser adalah satu label utuh di balik jendela, dan yang berubah hanya letaknya | Versi pertamanya menyusun ulang teks yang terlihat, jadi melompat 8 sampai 14 piksel tiap kali satu huruf keluar. Sekarang gerakannya sama persis dengan jarinya, dan tidak ada huruf yang diukur selagi jarinya bergerak |
| Gerakan 12 piksel yang pertama tidak ikut menggeser | Kalau ikut, teksnya melompat sejauh itu saat mulai bergerak |
| Tanda titik-titik baru merapat ke huruf yang utuh setelah jarinya diangkat | Teksnya sendiri tidak bergerak lagi; huruf yang terpotong saja yang tertutup |
| Di antara baris ketikan dan tombol huruf ada 8 piksel yang tidak bereaksi | Jari yang mengincar baris teratas dan sedikit terlalu tinggi tadinya memindahkan penandanya |

Satu kesalahan ditemukan ujinya: menggambar ulang papan ketik juga sebuah kejadian di LVGL, dan ikut dianggap "jari diangkat", jadi huruf di bawah jari hilang lagi dari baris ketikan.

Yang terberat ditemukan peninjau yang tidak ikut menulisnya, sebelum dirilis. Setelah **Sambung**, sandinya dihapus dari memori tetapi letak penandanya tidak, jadi satu ketukan huruf yang sudah menunggu membaca di luar isinya dan menghentikan Rimakata.

Sebab yang lebih dalam sudah ada sejak versi lama. Selagi Disc sibuk, ketukan menunggu, lalu dibaca berurutan tanpa menggambar halaman di antaranya. Ketukan kedua jadi mengenai tombol halaman yang sudah ditinggalkan: **Simpan** dua kali membuat dua playlist, tanda silang dua kali kembali dua halaman, dan sebuah album terbuka dua kali. 1.8.0 sampai 1.10.0 memeriksanya satu per satu di beberapa tempat saja. Sekarang `ui_touch`, tempat semua sentuhan masuk, membuang yang dimulai sebelum halaman barunya terlihat.

Peninjau kedua membaca perbaikan itu dan menemukan celahnya: halaman baru sudah tersusun tetapi belum tergambar saat ketukan kedua dibaca, jadi ketukan itu memutar lagu yang belum pernah terlihat. Halaman baru sekarang digambar saat itu juga, dan yang sudah menunggu dibaca sebelum ada yang boleh berlaku di sana. Dua lagi dari tinjauan yang sama:

- Usapan yang langsung diikuti ketukan hilang, karena jarak dan arahnya ditimpa ketukan itu. Membuka kunci juga begitu.
- Jari yang menempel lagi terlalu cepat menahan halaman lama sampai diangkat.

Saat memperbaikinya ketahuan bahwa pembuangan yang pertama terlalu rajin: dua ketukan di panah kembali yang terbaca sekaligus hanya mundur satu langkah, padahal di 1.10.0 dua. Panah itu sekarang dikecualikan.

Peninjau ketiga hanya membaca bagian sentuhannya, dan menemukan yang paling berbahaya. Di halaman "Lagu ini tidak bisa diputar" dengan timer tidur menyala, semua ketukan dibuang sampai timernya habis. Halaman itu tidak menampilkan sisa waktunya, jadi `refresh` selalu mengira tulisannya sudah lama dan menyusun ulang halamannya tanpa henti. Itu sudah terjadi sejak timer tidur ada (1.1.4) dan menghabiskan baterai, tetapi tombolnya masih bekerja; tanda "belum terlihat" yang baru menunggu halamannya tenang, dan itu tidak pernah datang. Sekarang penggambarannya berhenti, dan tandanya dicabut begitu halamannya tergambar, tenang atau tidak. Setiap uji layar juga gagal bila sebuah halaman disusun ulang 60 putaran berturut-turut. Dari tinjauan yang sama:

- Koleksi yang selesai dibaca bisa menggeser baris di bawah jari, dan ketukan yang menunggu memutar lagu lain. Sekarang ketukan itu dibuang, hanya bila daftarnya memang berubah. Yang belum tertangkap: di komputer hanya judul lagunya yang diganti, atau hanya file playlist yang ditambah.
- Pengecualian untuk panah kembali tidak berlaku lagi setelah layar terkunci.

Uji `laju` menangkap satu akibat sampingan. Gambar pertama halaman baru sekarang dibuat di `ui_step`, sebelum putaran utama mulai memperhatikan apakah ada yang digambar, jadi aplikasinya tidur sampai 8 milidetik tepat sesudahnya dan gerakan pertama di halaman itu terlambat. `main.c` sekarang memperhatikannya sejak sebelum `ui_step`.

Peninjau pertama juga menemukan beberapa uji yang tidak mungkin gagal, misalnya mencari "la" di halaman yang selalu bertuliskan "35 lagu". Uji papan ketik sekarang membaca baris ketikannya huruf demi huruf, mencari penandanya di gambar layar, dan mengukur geserannya dalam piksel. Satu uji lama gagal sekali lalu lulus lagi: ia mengetuk tepat di atas tombol halaman lirik saat baris berikutnya mulai, dan selama kira-kira 25 milidetik baris yang sedang bergeser lewat di bawah jarinya. Uji itu sekarang mengetuk di bagian lagu yang tenang. DSD sebagai kode MIPS juga gagal sekali: emulatornya butuh 88% dari satu inti prosesor untuk mengejar waktu, jadi gangguan kecil saja membuat suaranya putus. Untuk bagian itu jam ujinya sekarang berjalan sepertiga kecepatan (`RIMAKATA_PELAN`).

**Hasil di Disc** (`jejak.txt` dan `laporan.txt`, 31 Desember 2026): dipasang lewat **Cek pembaruan**, dan program di kartu sama persis dengan yang dirilis. Kunjungan yang tercatat terbuka dalam 0,16 detik, berjalan 107 detik, dan ditutup dengan normal; memorinya 78 sampai 83 MB, tanpa satu pun catatan kegagalan. Ruang kartu dan memori Disc terbaca dalam 0 milidetik. Pengguna memastikan papan ketiknya QWERTY. Yang belum diketahui: apakah hurufnya mudah kena, dan apakah teksnya nyaman digeser.

### 1.10.0
Permintaan pengguna: mode malam, ganti nama playlist, urutan lagu dan album, dan huruf menu yang lebih besar, dalam versi yang "lebih stabil dan optimal, benar-benar mendekati tanpa bug". Karena itu sebagian besar waktunya dipakai untuk memeriksa yang sudah ada, dengan sub agent untuk kestabilan, kenyamanan, dan kecepatan.

| Keputusan | Alasan |
|---|---|
| Mode malam meredupkan lampu layar, bukan mengganti warna | Menunya sudah hitam. Yang menyilaukan di kamar gelap adalah lampunya |
| Kecerahannya dipilih di halaman yang sudah seredup itu, dan halamannya terbuka sendiri saat pertama kali dinyalakan | Angka persen tidak memberi tahu apa yang masih terbaca. Kalau kegelapan, pilihannya ada di bawah jari |
| Menurut jam menunggu sampai jamnya diketahui | Jam Disc bisa kembali ke tahun 2020; layar yang gelap di siang hari terasa rusak |
| Urutan dipilih lewat tulisan di bawah judul halaman | Terlihat tanpa dicari, dan sekaligus menyebut urutan yang sedang berlaku |
| Album diurutkan menurut tahun lagu yang paling baru di dalamnya | Lagu di album kumpulan punya tahunnya sendiri-sendiri |
| Huruf menu punya dua ukuran, bukan penggeser | Tiap ukuran bisa diuji di semua halaman dan semua bahasa |
| Layar putar tidak ikut membesar | Susunannya sudah pas di layar bulat, dan judulnya sudah besar |

**Ditemukan dalam pemeriksaan.** Yang bertanda * sudah ada di 1.9.0 atau sebelumnya:

| Temuan | Perbaikan |
|---|---|
| * Lontaran daftar hanya 15 sampai 74 piksel, jadi terasa berat. Setiap laporan sentuhan diikuti satu bacaan kosong, dan LVGL membagi dua kecepatannya karena itu | Kecepatannya dihitung sendiri dari waktu kejadian milik kernel: sekitar 270 piksel untuk usapan yang sama, dan nol kalau jarinya berhenti dulu |
| * Daftar bergulir 40 sampai 50 gambar sedetik, dengan celah sampai 50 ms, karena gambar berikutnya baru dimulai menurut jadwalnya sendiri | Mengikuti irama panel: 60 gambar sedetik di layar tiruan, celah terpanjang 17 ms |
| * Tombol kecil di tepi layar mudah luput dari jari | Terasa sampai 56 piksel, tanpa mengambil tempat tombol lain. Panah kembali punya tempat 136 × 58 |
| * Ketukan di dekat tombol bawah layar lirik bisa memindahkan lagu ke baris di baliknya | Baris di bawah itu tidak bisa diketuk |
| * Program bantu yang macet, misalnya saat menyalakan Bluetooth, bisa ditunggu tanpa batas | Tiap program punya batas waktu |
| * Satu gambar sampul yang aneh bisa meminta memori sangat besar | Paling banyak 20 MB sekali minta |
| * Setelan yang sedang tidak terbaca bisa tertimpa setelan kosong | Yang tidak terbaca tidak ditulis ulang |
| * Album yang artisnya hanya ada di sebagian lagunya bisa terpecah atau tertukar urutannya | Satu pemilik untuk satu album, dan pembandingnya konsisten |
| * Membuat laporan di **Cek perangkat** menahan layar | Dikerjakan utasnya sendiri |
| Huruf besar menumpuk di baris yang tingginya tetap | Tinggi baris mengikuti hurufnya, dan pengujian memeriksa bahwa tidak ada dua tulisan yang bertumpuk di halaman mana pun |

**Ditemukan oleh dua peninjau** setelah semuanya selesai. Yang satu memeriksa layarnya, yang lain semua di bawahnya. Tidak ada yang sempat dirilis:

| Temuan | Perbaikan |
|---|---|
| Koleksi dengan rata-rata lebih dari dua nama artis atau genre per lagu menulis melewati memorinya, jadi halaman Artis bisa membuat Rimakata berhenti mendadak | Tempatnya ikut bertambah, dan diuji dengan enam nama per lagu |
| Folder yang hanya berubah huruf besarnya di luar A sampai Z ("élan" menjadi "Élan") tercatat dua kali, dan semua lagunya ikut ganda untuk seterusnya | Kartu tidak membedakan huruf besar di abjad mana pun. Yang ukuran dan tanggalnya sama, dan namanya hanya berbeda di huruf seperti itu, dianggap file yang sama |
| File setelan yang rusak permanen tidak pernah diganti, jadi pilihan baru selalu hilang | Dilindungi untuk satu kunjungan. Kalau dua kunjungan berturut-turut gagal membacanya, file itu disisihkan |
| Ketukan ganda di ikon Pengaturan membuka halamannya lalu langsung menutupnya, karena tempat panah kembali sekarang lebih lebar. Sebaliknya, satu ketukan kembali yang berlebih membuka Pengaturan atau Cari | Ketukan kedua di tempat yang sama diabaikan sebentar |
| Dengan lirik Besar, baris berikutnya terlihat jelas tetapi tidak bisa diketuk | Batasnya mengikuti letak baris itu |
| **Tambah lagu** dari menu playlist kembali ke menunya, dengan jumlah lagu yang lama | Kembali ke lagunya |
| Beranda memakai huruf biasa kalau lagu terakhir sudah tidak ada di kartu | Ukurannya dipilih setelah halamannya pasti |
| Kecerahan lama bisa kembali kalau Rimakata terputus di malam hari lalu layarnya dicerahkan dari Disc | Yang lebih terang yang dipakai |

Yang diketahui dan dibiarkan: sampul kecil di kartu (sekitar 400 KB tiap album) tidak dihapus kalau albumnya dihapus. Menghapus sesuatu dari kartu orang secara otomatis lebih berisiko daripada ruang yang dipakainya.

### 1.9.0
Empat ide yang dipilih pengguna dari delapan usulan: suara untuk tiap headphone, perintah untuk seluruh isi album, Terakhir diputar, dan perkenalan singkat. Di tengah jalan pengguna meminta dua lagi: informasi ruang kartu, dan jam di layar kunci yang mudah dibaca orang awam. Menu untuk mengirim laporan ke GitHub sempat dibahas, lalu dibatalkan pengguna.

**Dari `jejak.txt` 1.8.0 di Disc:**

| Yang terlihat | Akibatnya |
|---|---|
| Pembaruan dari 1.6.1 ke 1.8.0 langsung dari Disc: 2,2 MB dalam 7,4 detik, logo 67 ms setelah versi barunya dijalankan, halaman pertama setelah 223 ms | Terbukti di Disc, termasuk bahwa firmware menganggap aplikasinya tetap berjalan setelah `execv` |
| Unduh lirik untuk 653 lagu selagi musik berjalan lewat Bluetooth: 186 sudah punya, 389 ditanyakan, 237 ditemukan. Sekali dihentikan, lalu diteruskan; Wi-Fi-nya menyala 12 menit | Terbukti di Disc |
| Headphone putus di tengah unduhan itu (`No such device`), dan tersambung lagi sendiri setelah 8 detik. Lagunya tetap dijeda 106 detik, sampai tombol putar ditekan | Lagunya sekarang lanjut sendiri. Apakah Wi-Fi yang membuatnya putus belum diketahui: 44 menit kemudian headphone putus lagi, dan saat itu Wi-Fi mati |
| Dua kali Wi-Fi gagal menyambung setelah 20 detik, tanpa petunjuk sebabnya | Jejaknya sekarang menyebut sampai mana sambungannya |

| Keputusan | Alasan |
|---|---|
| Jam 72 piksel sebagai "21:45", dengan hari dan tanggal, lalu lagunya sebagai kartu kecil | Jam di kiri dan menit di kanan sampul, seperti sejak 1.6.1, tidak terbaca sebagai jam. Dipilih dari tiga tiruan gambar: sampul di tengah di bawah jam, jam besar dengan kartu lagu, dan jam kecil di atas sampul besar |
| Susunan lama tetap dipakai selama jamnya belum diketahui | Tempat jam yang kosong akan terlihat rusak |
| Tanggal hanya hari, tanggal, dan bulan | Tahunnya tidak perlu diingatkan, dan barisnya tetap muat di layar bulat dalam empat bahasa |
| 1 GB berarti satu miliar byte | Sama dengan yang tercetak di kartu, jadi kartu 128 GB tertulis 128 GB. Windows menunjukkan angka yang lebih kecil; itu dijelaskan di panduan |
| Musik dihitung dari ukuran file di koleksi, bukan dengan membaca kartu | Sudah diketahui, jadi seketika |
| Ruang kartu ditanyakan di utas tersendiri, hanya saat Pengaturan dibuka | Di kartu FAT32, pertanyaan yang pertama membuat kernel membaca seluruh tabelnya, dan itu bisa beberapa detik |
| Equalizer dan crossfeed per alat, dengan pilihan colokan sebagai dasarnya | Yang tidak pernah mengubahnya tidak melihat bedanya, dan arti simpanan 1.8.0 tetap sama |
| Colokan punya satu pilihan | Disc tidak tahu headphone mana yang dicolokkan |
| Musik lanjut sendiri hanya dalam dua menit, di headphone yang sama, dan kalau tidak ada yang disentuh sesudahnya | Musik yang tiba-tiba berbunyi setengah jam kemudian, atau di headphone lain, mengagetkan |
| Terakhir diputar mencatat album dan daftar, bukan lagu | Yang dicari biasanya "yang tadi", dan antrean sudah memuat lagunya |
| Ikon ketiga di beranda, bukan petak ketujuh | Enam petaknya tetap besar |
| Cara pakai tampil sendiri hanya di pembukaan yang pertama | Yang sudah memakainya tidak perlu diajari lagi setelah pembaruan |
| Jejak Wi-Fi hanya berisi jumlah jaringan dan satu kata keadaan dari `wpa_supplicant` | Nama jaringan tidak boleh sampai ke file yang mungkin dibagikan |

**Ditemukan sambil mengerjakannya:**

| Temuan | Perbaikan |
|---|---|
| Kalau jamnya menjadi diketahui tepat saat layar kunci dibuat, jam besarnya bisa tergambar di atas latar untuk susunan tanpa jam | Halaman dan latarnya memakai satu jawaban |

**Ditemukan oleh dua peninjau.** Yang satu memeriksa suara dan data, yang lain layarnya. Tiap perbaikan dimulai dari pengujian yang gagal:

| Temuan | Perbaikan |
|---|---|
| Kalau Bluetooth tersambung tetapi suaranya gagal, musiknya mencoba menyala sendiri tanpa henti: 17 kali menyambung dalam 6,5 menit, dan Disc tidak pernah mati sendiri | Hanya sekali. Sesudah itu baru boleh lagi setelah lima detik musik terdengar, atau setelah tombol putar ditekan |
| Headphone yang dilepas lewat menu, lalu kembali dalam dua menit, membuat musik berbunyi sendiri | Melepasnya atau mematikan Bluetooth mengakhiri penantian itu |
| Playlist yang ada di kartu tetapi gagal terbaca, atau lebih dari 4 MB, dianggap kosong. Lagu berikutnya yang ditambahkan menggantikan seluruh isinya. Begitu juga daftar suka | Yang tidak terbaca utuh tidak pernah ditulis ulang, dan halamannya menyebut **Playlist tidak terbaca** alih-alih menawarkan untuk menghapusnya. Daftar suka dibaca sekali lagi sebelum diubah |
| Jumlah sambungan Bluetooth dan keadaan "tersambung" ditulis dalam dua langkah. Layar yang melihat tepat di antaranya tidak akan pernah memindahkan suaranya ke headphone | Satu langkah. Pengujiannya melihat terus-menerus selama 150 sambungan, dan menangkap celah itu ratusan kali di kode lama |
| Kalau skrip Wi-Fi tidak bisa dijalankan, isi memori yang belum diisi bisa ikut tertulis di jejak | Jawabannya dikosongkan dulu |
| Halaman Equalizer dan Crossfeed masih menyebut alat yang lama setelah headphone tersambung, padahal ketukan di sana sudah berlaku untuk yang baru | Halamannya digambar ulang |
| Yang mencoba geseran di halaman kedua **Cara pakai** malah menutup panduannya | Gerakan yang sedang diajarkan membawa ke halaman berikutnya |
| Ketukan ganda di ikon **Terakhir diputar** membuka halamannya lalu langsung menutupnya, karena panah kembalinya ada di tempat yang sama | Ketukan di panah itu diabaikan selama 0,4 detik pertama |
| **Terakhir diputar** menyebut folder teratas menurut nama foldernya di sistem, `sdcard`, dan bahasa Inggrisnya memakai bentuk jamak | Namanya sama dengan di halamannya sendiri, dan jenisnya tunggal |
| Kartu yang dicabut selagi halaman **Penyimpanan** terbuka tetap terlihat ada | Ditanyakan lagi tiap lima detik selama halamannya terlihat |
| 999,5 GB ditulis "1000 GB" | 1 TB |

Yang diketahui dan dibiarkan: sebuah album hilang dari **Terakhir diputar** kalau lagu yang mewakilinya dihapus dari kartu.

### 1.8.0
Dua ide yang dipilih pengguna dari delapan usulan: mengunduh lirik banyak lagu sekaligus, dan mengatur urutan antrean serta playlist. Lembar CUE dilewati, karena pengguna tidak punya filenya.

| Keputusan | Alasan |
|---|---|
| Lirik diunduh lewat menu daftar lagunya, bukan otomatis | Judul lagu baru dikirim setelah diminta, dan pengguna tahu untuk berapa lagu |
| Semua lagu diperiksa dulu tanpa Wi-Fi | Album yang sudah lengkap selesai seketika, dan jumlah yang dicari sudah pasti saat Wi-Fi menyala |
| Satu sambungan, satu per satu, dengan jeda | LRCLIB gratis dan dipakai bersama. Seribu lagu serentak akan terlihat seperti serangan |
| Lagu yang sedang diputar menyela antrean unduhan | Yang membuka layar lirik menunggu lagu itu, bukan lagu ke-400 |
| Gagang di kanan, bukan tekan lama | Tekan lama sudah berarti menu lagu. Gagang juga terlihat, jadi tidak perlu ditebak |
| Mengeluarkan lagu tanpa pertanyaan, dengan **Urungkan** | Pertanyaan di tiap lagu menyebalkan bila yang dikeluarkan sepuluh. Salah ketuk tetap mudah diperbaiki |
| Tempat sampah di halaman playlist diganti titik tiga | Isinya sekarang tiga, dan menghapus tidak lagi hanya satu ketukan dari daftarnya |
| Hanya antrean yang diubah sendiri yang disimpan sebagai daftar | Yang lain cukup dari sumbernya, dan tetap ikut berubah bila albumnya bertambah |

**Ditemukan sambil mengerjakannya:**

| Temuan | Perbaikan |
|---|---|
| Geseran di tepi huruf yang lebih dari 1,5 detik menelan geseran berikutnya, jadi geser kembali kadang harus dua kali. Sudah ada sejak daftar huruf dibuat | Tandanya dihapus begitu jari diangkat |

**Ditemukan oleh dua peninjau.** Yang satu memeriksa unduhan lirik, yang lain urutan. Tiap perbaikan dimulai dari pengujian yang gagal:

| Temuan | Perbaikan |
|---|---|
| Satu lagu yang selalu gagal di server menghalangi semua lagu sesudahnya, juga setelah **Coba lagi** | Dilewati dulu, dan ditanyakan sekali lagi di akhir |
| Dengan sumber cadangan menyala, satu jawaban 429 dari LRCLIB menghentikan seluruh unduhan | Istirahat yang pendek ditunggu; kalau panjang, sumber cadangan meneruskannya |
| Melarang Wi-Fi Disc baru berlaku setelah unduhannya selesai | Sambungannya diputus saat itu juga |
| Sandi Wi-Fi yang salah tidak bisa diketik ulang dari halaman unduhan dan pembaruan | Papan ketik muncul lagi setelah gagal tersambung |
| Nama file yang terlalu panjang, atau folder yang hilang, disebut "kartu tidak bisa ditulis" | Liriknya disimpan di memori Disc, dan unduhannya jalan terus |
| `jejak.txt` penuh setelah sekitar 2.500 lagu | Unduhan banyak lagu hanya menulis ringkasannya |
| Aplikasi berhenti mendadak kalau kartunya hilang saat baris playlist dilepas | Baris yang tidak ada lagi isinya tidak digambar |
| Dua ketukan cepat pada minus membuang lagu yang salah, karena ketukan kedua dibaca sebelum halamannya digambar ulang. Simulatornya tidak pernah membaca dua sentuhan sekaligus | Ketukan seperti itu dibuang, dan layar tiruannya sekarang bisa menirukannya |
| **Urungkan** masih ada setelah antrean baru dimulai, dan menyelipkan lagu lama ke sana | Hilang bersama antreannya |
| Halaman antrean melompat ke lagu yang diputar setiap kali digambar ulang selagi berada di puncak | Hanya saat pertama dibuka |
| Tombol ke **Atur urutan** ikut tergulir, jadi biasanya tidak terlihat | Tetap di bawah layar |

### 1.7.0
Sisa daftar ide yang disetujui pengguna: lagu panjang, folder, crossfeed yang awalnya mati, dan DSD, yang tadinya ditandai "perlu diteliti dulu". Ditambah urutan acak yang tetap sama setelah aplikasinya dibuka lagi.

| Keputusan | Alasan |
|---|---|
| Di lagu yang lebih dari 20 menit, tombol di samping putar menjadi lompatan 15 detik | Di konser dan podcast, yang dicari biasanya bagian lain dari lagu yang sama. Pindah lagu masih ada di geseran jari dan tombol fisik, jadi tidak perlu tombol ketujuh di layar bulat |
| Lagu panjang berlanjut hanya bila dipilih sendiri | Yang mengetuknya ingin meneruskan. Yang gilirannya datang di antrean mulai dari awal, seperti lagu lain |
| Dari mana ia berlanjut selalu diberitahukan | Lagu yang mulai di tengah tanpa keterangan terasa rusak |
| Folder ada di halaman Lagu, bukan petak ketujuh di beranda | Beranda sudah penuh. Yang mencari menurut folder juga menemukannya di menu lagu |
| Folder disusun dari koleksi, bukan dari kartu | Terbuka seketika, dan hanya menampilkan folder yang memang berisi lagu |
| Dari urutan acak hanya angka awal dan lagu pertamanya yang disimpan | Beberapa angka cukup untuk ribuan lagu |
| Crossfeed punya tiga kekuatan, tanpa penggeser | Nilainya dari bs2b, yang sudah lama dipakai orang. Kode aslinya tidak disalin |
| DSD dibaca sendiri, tidak lewat dekoder firmware | Belum diketahui apa yang diberikan dekoder itu untuk DSD. Kalau salah, bit DSD yang disangka PCM terdengar sebagai derau keras |
| DSD menjadi PCM 176,4 kHz, tidak dikirim mentah | Volume, equalizer, crossfeed, dan jaga telinga bekerja pada PCM. Lewat colokan, volumenya memang diatur DAC, tetapi lewat USB dan Bluetooth tidak |
| Kerasnya tidak dinaikkan 6 dB seperti di sebagian pemutar | Rekaman DSD boleh melewati 0 dB. Menaikkannya bisa memotong suaranya |
| DST ditolak | Pemampatan yang rumit, dan jarang di luar cakram SACD |

**Ditemukan sambil mengerjakannya:**

| Temuan | Perbaikan |
|---|---|
| Derau DSD di atas 20 kHz masih ada di 176,4 kHz. Lewat Bluetooth, pengubah laju milik sistem melipatnya ke dalam musik | Jalur kedua langsung ke 44,1 atau 48 kHz, dengan derau itu dibuang lebih dulu |
| DAC USB kecil yang tidak menerima 176,4 kHz menolak lagunya | Dicoba lagi lewat jalur yang sama dengan Bluetooth |
| Di emulator, DSD64 butuh empat kali waktu equalizer 10 pita, dan kehabisan suara kalau dua puluh pengujian berjalan bersamaan | Di `tests/mips.sh` bagian itu berjalan sendiri, setelah yang lain selesai |

Hasil pembacaannya dibandingkan dengan ffmpeg pada file yang sama: keras, sisi, dan arah gelombangnya sama. Beban di emulator untuk satu detik musik: DSD64 0,40 detik, DSD128 0,50, DSD256 0,63, equalizer 10 pita pada 96 kHz 0,11, dan crossfeed 0,015. Di Disc belum diukur.

**Ditemukan oleh dua peninjau sebelum dirilis.** Yang satu memeriksa suaranya, yang lain layar dan simpanannya. Masing-masing membuktikan temuannya dengan program sendiri, dan tiap perbaikan dimulai dari pengujian yang gagal:

| Temuan | Perbaikan |
|---|---|
| Lagu DSD yang sudah terbuka gagal bila DAC USB kecil dicolokkan di tengahnya. Jalur sempitnya hanya dicoba saat lagu dibuka | Lagu DSD dibuka ulang di tempat yang sama setiap kali jalan keluarnya berganti: colokan, kabel, atau Bluetooth |
| Bunyi tik di antara lagu DSD yang menyatu, seperti di rekaman konser. Tiap file disaring seolah di sekelilingnya senyap | Ujung lagu disaring bersama awal lagu berikutnya, dan sebaliknya. Rekaman yang dipotong dua lalu disambung sama persis dengan yang utuh |
| Crossfeed memotong puncak rekaman yang sudah ditekan sampai batasnya, sampai 9% sampelnya | Hasilnya diturunkan 1 dB |
| Mengganti crossfeed membuat equalizer mulai dari awal, jadi bas turun sesaat | Kurva yang sama meneruskan ingatannya |
| DST yang diberi nama `.wav` tetap sampai ke dekoder firmware | Yang dilihat isinya, bukan namanya |
| Tombol putar besar di folder sebuah konser yang sedang berjalan melemparnya kembali ke awal, dan tempatnya hilang | Yang sudah berjalan selalu diteruskan dari tempatnya sekarang |
| Tempat yang tersimpan terhapus bila konsernya kemudian mulai sendiri di antrean | Hanya akhir lagu, atau pengguna yang memulainya dari awal, yang menghapusnya. Mengetuk lagunya dalam semenit pertama membawanya ke tempat itu |
| Jam di pesan berbahasa Inggris terpotong setelah satu jam: "was at 1:1…" | Kalimatnya dipendekkan |
| "Dilanjutkan dari …" bisa muncul di layar kunci untuk lagu yang sudah lewat | Pesan itu hilang bersama lagunya |
| Halaman folder mengurutkan semua lagu di kartu setiap kali digambar: 0,3 detik di PC untuk 20.000 lagu | Yang diurutkan hanya foldernya dan lagu yang tampil |
| Playlist yang memuat lagu yang sama dua kali dilanjutkan dari kemunculan yang pertama | Tempatnya di daftar ikut disimpan (`ke` di `terakhir`) |
| "DSD jadi PCM + EQ + Crossfeed + Balance" terpotong di Info lagu | Perubahan dari DSD punya baris sendiri, **Konversi** |

## 3. Yang dipelajari tentang Disc

**Pasti** berarti terlihat langsung di Disc atau tertulis di SDK. **Kuat** berarti beberapa petunjuk sejalan, tetapi belum dibuktikan langsung.

### Decoder
| Fakta | Sumber | Kepastian |
|---|---|---|
| `GetAudioMediaInfoSimple` tidak memberi info yang bisa dipakai. Pakai `GetAudioMediaInfo`. | Uji di Disc | Kuat |
| Satu lagu, satu utas. Tiap lagu: `wzInitAllFileHandle`, info, buka, baca, tutup, `WzCloseAllFileHandle`. Tanpa ini, keadaan lagu sebelumnya terbawa. | Disc Albums; 1.0.1 jalan dengan cara ini | Kuat |
| `AudioCodecSeek` memakai milidetik. Dengan detik, lagu kembali ke awal. Header SDK tidak menyebut satuannya. | Disc Albums | Kuat |
| Lagu mono datang sebagai satu kanal. Rimakata tetap mendeteksinya sendiri. | Disc Albums | Kuat |

### Suara
| Fakta | Sumber | Kepastian |
|---|---|---|
| PCM di `hw:0,3`, dua kanal, `S32_LE`. | SDK | Pasti |
| Sebelum mengganti sample rate: tutup PCM, atur DAC, buka PCM lagi. Setelah itu suara dinyalakan lagi (*unmute*). | SDK | Pasti |
| Saat pindah posisi atau lagu, PCM juga harus ditutup dan dibuka ulang. Memakai PCM yang sudah dihentikan membuat senyap tanpa error. | Uji 1.0.1 di Disc, contoh SDK, Disc Albums | Kuat; perbaikannya belum dicoba di Disc |
| Periode 20 ms × 25, mulai setelah 4 periode, berjalan baik. | Disc Albums; 1.0.1 memakainya | Pasti |
| `pcm_writei` dari tinyalsa 1.1.1 mengembalikan 0 pada tulisan pertama yang berhasil. | Contoh SDK | Pasti |
| Suara kadang "maju" lebih cepat dari jam, tanda jalurnya rusak. Disc Albums mengawasinya dan membuka ulang PCM. | Disc Albums | Belum terlihat di Rimakata |
| Volume Disc berjalan dari 0 sampai 120, satu angka tiap tekan. `MAX_VOL` memakai skala yang sama. | Catatan komunitas; `MAX_VOL` 100 terbaca di Disc | Kuat |
| CS43131 meredam 0,5 dB tiap angka; 255 berarti senyap. | SDK | Pasti |
| Kernel 4.4 mengizinkan aplikasi menarik kembali suara yang belum diputar (`snd_pcm_playback_rewind`), juga untuk `snd-usb-audio`. | [Kode kernel 4.4](https://raw.githubusercontent.com/torvalds/linux/v4.4/sound/core/pcm_native.c); `jejak.txt` 1.5.0 lewat USB: 18.683 dari 21.770 | Pasti untuk USB |
| Kartu suara hanya bisa dibuka satu program. Pembukaan berikutnya menunggu sampai semua pemegangnya menutupnya, juga program yang sekadar mewarisinya. `pcm_open` dari tinyalsa membuka tanpa `O_CLOEXEC`. | Isi pustakanya; tujuh pembukaan di `jejak.txt` 1.5.0 yang cocok dengan `wifi: off` | Pasti |
| Headphone Bluetooth senyap 1,87 detik setiap aliran baru dimulai. | `jejak.txt` 1.3.0 | Pasti |
| Headphone pengguna melaporkan tundaan 183 ms, tidak lebih dari isi penyangga BlueALSA (200 ms). Headphone lain mungkin menambahkan tundaannya sendiri. | `laporan.txt` 1.3.0 | Pasti |
| BlueALSA di Disc punya `--keep-alive=SEC`, dan `bluetoothctl` berversi 5.54. | `laporan.txt` 1.3.0 | Pasti |
| Setelah jeda 1,6 dan 2,6 detik, suara lewat Bluetooth lanjut tanpa senyap. | `jejak.txt` 1.12.0 | Pasti |
| Headphone yang dilepas langsung tidak menerima suara; perintah untuk melepasnya baru selesai 1,6 detik kemudian. | `laporan.txt` dan `jejak-lalu.txt` 1.12.0 | Pasti |
| BlueALSA hanya menerima satu sample rate, yang disepakati dengan headphone saat tersambung, dan memilih yang tertinggi. Laju lain ditolak selama penyesuaian tidak diizinkan, jadi mencoba satu per satu memberi tahu yang mana. | Kode [BlueALSA](https://github.com/arkq/bluez-alsa) 4.0.0 dan alsa-lib 1.1.9 serta 1.2.4 | Kuat; belum pernah terbaca di Disc |
| Menyambungkan headphone yang sudah dikenal butuh 1,5 sampai 2,6 detik. | Empat sambungan di `jejak.txt` dan `jejak-lalu.txt` 1.12.0 | Pasti |

### Tombol di headphone Bluetooth
| Fakta | Sumber | Kepastian |
|---|---|---|
| Disc menjalankan `dbus-daemon --system` dan bluealsa 4.0.0, dan semua program berjalan sebagai root. | `laporan.txt` 1.11.0 | Pasti |
| BlueZ meneruskan tombol AVRCP kepada pemutar yang didaftarkan lewat `org.bluez.Media1.RegisterPlayer`, sebagai panggilan `org.mpris.MediaPlayer2.Player`. | Kode BlueZ 5.54; `jejak.txt` 1.12.0: jeda, putar, dan lagu berikutnya sampai | Pasti |
| Pendaftaran hilang bersama sambungan D-Bus-nya, dan harus diulang bila `bluetoothd` dimulai lagi. | Kode BlueZ 5.54 | Pasti |

### Tombol
Kode 1 (tekan) dan 0 (lepas) untuk tekanan pendek datang **hampir bersamaan** (selisih 0 sampai 2 ms di laporan). Jadi lama tekanan tidak bisa dihitung dari kode pendek.

| Kode | Arti | Sumber | Kepastian |
|---|---|---|---|
| 250 | Putar, pendek | Uji di Disc | Pasti |
| 251 / 252 | Vol+ / Vol−, pendek | Uji di Disc | Pasti |
| 259 dan 265 | Daya, pendek; driver bergantian memakainya | Disc Albums | Kuat |
| 266 / 267 | Vol+ / Vol−, ditekan dua kali. Dua tekanan datang sebagai **satu** kejadian | Terlihat di Disc saat ditekan beruntun; [catatan discfw](https://github.com/olegantonyan/discfw/blob/master/docs/STOCK_KERNEL.md) | Pasti |
| 263 / 262 | Vol+ / Vol−, ditahan (berulang) | Catatan discfw | Kuat; belum terekam di laporan |
| 268 / 269 | Putar, ditahan / ditekan dua kali | Disc Albums | Kuat |
| 264 | Daya, ditahan; urusan sistem | Catatan discfw | Kuat |

Driver sendiri yang membedakan ketiga gerakan. Karena itu `ui_key` hanya memakai tekanannya dan tidak lagi menghitung waktu.

### Sistem
| Fakta | Sumber | Kepastian |
|---|---|---|
| Ikon layar utama 144×144. | Disc Albums | Kuat; hasil di Disc belum dikonfirmasi |
| Bahasa sistem berupa angka di `/usr/data/fiio/db/sysconfig.db`, tabel `SYSCONFIG`, kolom `LANGUAGE`. | Uji di Disc | Pasti |
| `LANGUAGE`: 0 Mandarin sederhana, 1 Mandarin tradisional, 2 Inggris, 3 Jepang, 4 Korea, 5 Spanyol, 6 Italia, 7 Jerman, 8 Portugis, 9 Rusia, 100 belum dipilih. Bahasa yang belum ada di Rimakata memakai Inggris. | [Catatan snowsky-disc-qemu](https://github.com/eudj1n/snowsky-disc-qemu/blob/2.x/emulator/docs/settings.md); 2 terlihat di Disc | Kuat |
| Wi-Fi lewat `wifi.sh`, HTTPS dengan pemeriksaan sertifikat, dan LRCLIB berfungsi. | Uji di Disc (file `.lrc` baru muncul di kartu) | Pasti |
| RAM total sekitar 117 MB (120312 kB); sekitar 78 MB tersedia saat Rimakata berjalan. | Uji di Disc | Pasti |
| Watchdog diberi makan setiap detik oleh skrip `fiio_init.sh`. Bila skrip itu tertahan sekitar 10 detik, seluruh Disc dimulai ulang. | Catatan komunitas (eudj1n, discfw, diskOS) | Kuat |
| Tahan tombol daya sekitar 3 detik kembali ke tampilan bawaan. Butuh `long_press_exit: "y"`. | SDK | Pasti |
| Kartu TF ada di `/tmp/sdcard`; data aplikasi di `/usr/data/rimakata`. | `src/main.c` | Pasti |
| Di kartu FAT32, `rename` baru mengubah ingatan kernel. `fsync` pada folder hanya menulis bahwa nama lamanya hilang; nama barunya ditulis lewat `fsync` pada filenya. Kalau kernel kebetulan sudah mulai menulisnya sendiri, `fsync` itu tidak menunggunya; `syncfs` menunggu semuanya. Ruang file yang digantikan dibebaskan begitu tidak ada yang membukanya. | [Kode FAT kernel 4.4](https://raw.githubusercontent.com/torvalds/linux/v4.4/fs/fat/namei_vfat.c) (`vfat_rename`, `fat_file_fsync`, `fat_evict_inode`) dan [`__generic_file_fsync`](https://raw.githubusercontent.com/torvalds/linux/v4.4/fs/libfs.c) | Pasti |
| Di kartu FAT32, `statfs` yang pertama setelah kartunya dipasang menghitung sisa ruang dari seluruh tabelnya, kecuali kartunya dipasang dengan `usefree`. Untuk 128 GB itu sekitar 16 MB bacaan. Sesudahnya jawabannya seketika. | [Kode FAT kernel 4.4](https://raw.githubusercontent.com/torvalds/linux/v4.4/fs/fat/inode.c) (`fat_statfs`) dan [`fat_count_free_clusters`](https://raw.githubusercontent.com/torvalds/linux/v4.4/fs/fat/fatent.c) | Pasti; lamanya di Disc belum diukur |
| Aplikasi pihak ketiga yang berhenti mendadak membuat sebuah skrip me-reset dan memulai ulang Disc ke sistem bawaan. Jadi perangkat yang memulai ulang tidak selalu berarti memori habis atau watchdog. | [Panduan resmi FiiO](https://view.officeapps.live.com/op/view.aspx?src=https%3A%2F%2Ffiio-firmware.fiio.net%2FDISC%2FDISC%2520Third-Party%2520App%2520Development%2520and%2520Installation%2520Guide.docx) | Pasti |
| Saat aplikasi pihak ketiga dibuka, yang tetap berjalan dari sistem bawaan hanya pengelola baterai. Itu dengan `power_manage: "y"`; Rimakata memakai `"n"`, lihat 1.1.4. | Panduan resmi FiiO | Pasti |
| ADB dinyalakan di Settings → System settings → About device: geser ke kiri, lalu ketuk baris terakhir. | Panduan resmi FiiO | Pasti |
| Membaca satu byte colokan dari `/dev/aw35615` mengisi byte-nya tetapi mengembalikan 0. Pengukur tegangannya mengembalikan 4. | `jejak.txt` 1.2.0 | Pasti |
| Pengukur itu memberi 1553 sampai 1771 bila ada daya di kabel, dan 47 sampai 49 bila tidak. Rimakata memakai batas 500. | `jejak.txt` 1.2.0 | Pasti |
| Sesaat setelah port dibalik menjadi penerima, sisa 5 V dari Disc sendiri masih terbaca (1771); sedetik kemudian hilang (47). | `jejak.txt` 1.2.0 | Pasti |
| `current_now` dalam µA dan negatif saat baterai dipakai: −136000 dengan layar menyala, sekitar 800 dengan pengisi daya terpasang tetapi pengisian belum dinyalakan. | `jejak.txt` 1.2.0 | Kuat |
| Resolusi `current_now` 800 µA. Kapasitas yang terukur di Disc pengguna 1.341 dari 1.450 mAh. | `laporan.txt` 1.11.0 | Kuat |
| Pengukur baterai (`cw221X-bat`) memberi `capacity`, `current_now`, `voltage_now`, dan `temp`, tetapi tidak memberi kapasitas dalam mAh. `status` kosong, jadi tidak ada kata "Charging". | `laporan.txt` 1.3.0 | Pasti |
| Zona waktu Disc ada di `/usr/data/localtime`, dan `/etc/localtime` menunjuk ke sana. | `laporan.txt` 1.12.3 | Pasti |
| Jam Disc tidak bisa dipercaya: 1 Maret 2020 pada hari kartunya dibaca (28 Desember 2026). Zona waktunya benar. Sejak 1.6.1 Rimakata membaca jamnya dari jawaban server, tanpa mengubah jam Disc. | `laporan.txt` 1.3.0 | Pasti |
| `CHARGE_PROTECT` di tabel `SYSCONFIG`: 1 berarti pengisian berhenti di 80%. | Catatan komunitas; 1 terlihat di Disc | Kuat |
| BlueZ 5.54: `bluetoothctl --timeout N` selalu menunggu N detik penuh. | Kode BlueZ 5.54 dan `jejak.txt` 1.1.3 sampai 1.2.0 | Pasti |
| `/tmp` adalah tmpfs yang kosong setiap kali Disc dinyalakan. | Catatan snowsky-disc-qemu | Kuat |
| `POWER_SAVE`: mati otomatis dalam detik, 0 berarti tidak. `LIGTH_ON_TIME` (begitu ejaannya): 3 = 2 menit, 7 = tidak pernah. | Catatan snowsky-disc-qemu dan diskOS; 600 dan 4 terlihat di Disc | Kuat |
| Timer tidur dan Auto Power-off bawaan mematikan Disc sepenuhnya. Pilihan Auto Power-off 5 sampai 120 menit. | [Keterangan FiiO](https://fiio.com/newsinfo/1111815.html) | Pasti |
| Aplikasi mematikan Disc dengan menjalankan `/sbin/poweroff` sebagai root, setelah layar, sentuhan, dan suara ditutup dan `sync`. | [Contoh SDK](https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application) | Pasti caranya; dari Rimakata belum dicoba di Disc |
| Disc Albums meminta firmware V2.73 ke atas. | Disc Albums | Belum diketahui apakah berlaku untuk Rimakata |

### Data player bawaan
Berasal dari catatan komunitas. Tabel setelan sudah terbaca di Disc sungguhan (1.1.1); sisanya belum dipastikan. Yang diambil hanya faktanya, bukan kodenya. Sumber: [setelan](https://github.com/eudj1n/snowsky-disc-qemu/blob/2.x/emulator/docs/settings.md) dan [equalizer](https://github.com/eudj1n/snowsky-disc-qemu/blob/2.x/research/docs/reports/peq.md) dari snowsky-disc-qemu, serta [diskOS](https://github.com/b0hemia/diskOS/blob/main/docs/RE_CATALOGUE.md).

| Data | Letak |
|---|---|
| Setelan | `/usr/data/fiio/db/sysconfig.db`, tabel `SYSCONFIG`, satu baris |
| Favorit | `/usr/data/fiio/db/song.db`, tabel `MY_LOVE` |
| Playlist | `song.db`, tabel `PLAYLIST_INFO` dan `CUSTOM_PLAYLIST` |
| Equalizer | `EQ_TYPE` di setelan menunjuk `STYLE_PRESET` di tabel `PEQ`; 1–10 bawaan, 11–20 buatan pengguna |
| Balans | `BALANCE_VOL`: byte rendah 0–20 dalam setengah dB, bit 8 berarti ke kanan |
| Tombol volume | `KEY_SINGLE_CLICK_SLE`, `KEY_DOUBLE_CLICK_SLE`, `KEY_LONG_PRESS_SLE`: 0 ganti lagu, 1 volume |
| Jaringan Wi-Fi | `/usr/data/wpa_supplicant.conf` |
| Layar kunci | `/usr/data/fiio/db/theme.db`, tabel `CUSTOM_THEME`; baris dengan `USE` 1 yang dipakai |

Preset bawaan mungkin tidak punya kurva di `PEQ`. Dalam hal itu Rimakata memakai kurvanya sendiri dan menulis "Mirip".

### Mode Disc
Membuka aplikasi menghentikan player bawaan, Wi-Fi, dan Bluetooth, apa pun modenya. Keterangan resmi: [mode kerja FiiO](https://www.fiio.com/newsinfo/1111815.html).

| Mode | Untuk Rimakata |
|---|---|
| Pure Music | Mode yang dianjurkan |
| Storage | Aplikasi tidak bisa dibuka; dipakai untuk menyalin file |
| USB AUDIO | Disc menjadi pengirim digital ke DAC lewat Type-C. Sejak 1.1.4 Rimakata mengirim suaranya ke DAC itu; sudah bersuara di AkLIAM PD6 |
| USB DAC, AirPlay, terima Bluetooth | Fungsinya milik player bawaan. Membuka Rimakata di mode ini belum dicoba. |

Kalau suara gagal dan `WORK_MODE` bukan 0, Rimakata menyarankan pindah ke Pure Music.

## 4. Pengujian

```sh
tools/siapkan.sh             # sekali saja: SDK, Mbed TLS, emulator ke ~/rimakata-dev
bash tools/periksa.sh        # menyebut semua pemeriksaan: beberapa bagian saja, semuanya, MIPS, atau seluruh rangkaian sebelum rilis
```

Bagian uji mana yang menjaga fitur mana ada di [peta fitur](fitur.md).

| Lapisan | File | Yang diperiksa |
|---|---|---|
| Inti | `tests/test_core.c` | LRC, tag semua format (`tests/contoh/`) termasuk file yang dirusak acak, simpanan, koleksi, folder, antrean, playlist, equalizer, crossfeed, DSD, basis data Disc |
| Pemutar | `tests/test_player.c` | Setiap sampel yang keluar: tidak hilang, tidak terulang, waktunya benar; setelan DAC; jalur Bluetooth dengan `libasound` tiruan |
| Lirik dan jaringan | `tests/test_net.c`, `net.sh` | Pencocokan, server palsu, sertifikat, Wi-Fi, jaringan milik Disc |
| Program lain selagi musik berjalan | `tests/test_player.c lain` | Kartu suara tiruan yang tetap sibuk selama masih dipegang program mana pun, seperti di kernel |
| Bluetooth | `tests/bt.sh` | `src/bt.sh` yang asli dengan program firmware tiruan |
| Aplikasi utuh | `tests/sim.c`, `ui.sh` | Kode layar yang sama di layar tiruan: sentuhan, tombol, buka-tutup, kartu dilepas, kartu lambat, baterai, setelan Disc, timer tidur dan mati otomatis, ketukan acak |
| Program utama | `tests/test_main.c` | `main()` yang asli dengan layar, sentuhan, dan tombol tiruan: gambar pertama adalah logo, ketukan di atas logo tidak membuka apa pun, penutupannya rapi, dan urutan mematikan Disc benar, dengan `poweroff` tiruan |
| Sampul dan jejak | `tests/test_cover.c`, `tests/gambar/` | Semua jenis JPEG dibandingkan dengan hasil pembaca lain, puncak memori, gambar rusak, memori sempit, mode aman |
| Pembaruan | `tests/test_update.c`, `tests/test_main.c lagi` | Rilis bertanda tangan di server HTTPS tiruan: daftar dan file yang diubah, kunci orang lain, nama yang keluar folder, putus di tengah, kartu penuh atau terkunci, dibatalkan, daya putus; lalu seluruh jalannya sampai program baru terbuka. `dist/terbaru` milik proyek ini diperiksa dengan kunci yang tertanam |
| Alat rilis | `tests/rilis.sh` | `buat_terbaru.py` dan `cek_rilis.py` di repositori sementara, dengan rilis yang benar dan yang salah |
| Kartu sungguhan | `MUSIK=<folder> RIMAKATA_MEMORY=98 bash tests/ui.sh <sim> real` | Semua daftar dibuka sampai habis dengan memori sebesar Disc; gagal bila puncaknya melewati 45 MB. Tidak ikut `make test`. |
| Layar sebagai kode MIPS | `tests/mips-layar.sh` | Kode layar yang sama dengan milik Disc, di qemu, dan tombol headphone |
| Dari versi yang sudah beredar | `tests/silang.sh` | Program versi lama mengambil rilis yang programnya versi ini, lalu versi ini melanjutkan dengan simpanan dan koleksi peninggalannya |
| GitHub yang sesungguhnya | `tests/asli.c` | Kode pembaruan 1.6.0 mengambil dan memasang rilis yang sedang dilayani, ke kartu tiruan |
| Tombol headphone | `tests/test_remote.c`, `tests/bus.py` | Bus dan BlueZ tiruan yang juga mengirim pesan rusak, lalu `dbus-daemon` yang asli |
| Program rilis | `tests/program.sh` | `dist/apps/rimakata/rimakata` yang akan diterbitkan, di qemu dengan layar, sentuhan, dan suara tiruan: dibuka, disentuh, ditutup |
| Dokumen | `tools/cek_dokumen.py` | Tautan, dan peta fitur menyebut setiap bagian uji dan file |
| MIPS | `tests/mips.sh` | Biner cocok dengan firmware, semua simbol ada, dan inti serta pemutar berjalan sebagai kode MIPS di qemu |

Basis data Disc dibuat oleh `tests/make_stock.py`; `tests/alat/sqlite3` menggantikan perintah `sqlite3` firmware.

**Hasil 1.12.5:** 133.558 pemeriksaan di PC dalam 216 bagian, 7.851 pemeriksaan layar sebagai kode MIPS dalam 49 bagian, dan inti, pemutar, sampul, serta jejak juga sebagai kode MIPS. Program yang dirilis dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan, dan versi-versi yang sudah beredar mengambil versi ini lalu membukanya sendiri. Uji jaringan dan pembaruan milik 1.6.0 juga lulus dengan `wifi.sh` yang baru. Belum pernah dijalankan di Disc sungguhan.

Pemeriksaan lengkapnya dijalankan satu kali, dan tiga bagian gagal di sana. Ketiganya kesalahan alat ujinya, dan programnya tidak berubah, jadi yang diulang hanya bagian itu dan seluruh tahap layar di emulator:
- **`layar-urut4`** menyentuh **Urungkan** sebelum halamannya digambar ulang. Di komputer yang sibuk, 300 milidetik bisa berarti satu langkah saja, dan sentuhan pada halaman yang belum sempat terlihat memang sengaja diabaikan. Dengan memaksanya satu langkah, gagalnya sama persis. Sekarang ujinya menunggu sampai halamannya terlihat.
- **`layar-wajah`** di emulator membandingkan layar saat lampunya menyala dengan sesaat kemudian. Yang berbeda 8 titik di ujung garis lagunya, yang memang berjalan terus. Sekarang garis itu tidak ikut dibandingkan.
- **`layar-folder`** di emulator tidak pernah mendapat daftar lagunya. Ini [kesalahan QEMU](https://gitlab.com/qemu-project/qemu/-/issues/285) yang sudah dikenal: program yang dijalankan dari beberapa utas kadang macet sebelum sempat mulai. Prosesnya masih ada sesudah ujinya gagal: keluarannya sudah dipindah ke pipa, tetapi isinya masih QEMU, menunggu kunci yang tidak akan dilepas siapa pun. Saat dipancing, itu muncul satu kali dari 3.600 pembukaan. Di Disc tidak ada QEMU, dan `popen` milik glibc 2.29 tidak lagi memakai `fork`. Penangkalnya, `G_SLICE=always-malloc`, sekarang dipasang `tools/periksa.sh`. Ampuhnya belum diukur sendiri, karena kejadiannya terlalu jarang.

Sebelumnya 95 kerusakan yang disengaja dicoba satu per satu, dan ujinya menangkap 93. Dua sisanya tidak mengubah apa pun yang bisa terlihat. Panel di layar terkunci ditolak oleh dua penjaga, dan yang dirusak hanya satu. Redup yang tidak berakhir sesudah pengisi daya dicabut tidak bisa terjadi lagi sejak `power_stays` diperbaiki. Bentuk yang lebih keras dari keduanya termasuk di 93 yang tertangkap.

**Hasil 1.12.4:** 96.060 pemeriksaan di PC dalam 197 bagian, 5.504 pemeriksaan layar sebagai kode MIPS dalam 42 bagian, dan inti, pemutar, sampul, serta jejak juga sebagai kode MIPS. Program yang dirilis dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan, dan versi-versi yang sudah beredar mengambil versi ini lalu membukanya sendiri. Belum pernah dijalankan di Disc sungguhan. Pemeriksaan lengkapnya dijalankan satu kali. Satu bagian gagal di sana, `lagi`: Wi-Fi tiruan membaca berapa lama ia menyambung dari berkas `lama`, padahal bagian itu menyimpan program versi lama dengan nama yang sama. Itu kesalahan di alat ujinya (sekarang `wifi-lama`), dan programnya tidak berubah, jadi hanya bagian yang memakai berkas itu yang diulang. Sebelumnya 48 kerusakan yang disengaja dicoba satu per satu, dan ujinya menangkap 47. Yang lolos: aliran yang tidak ditutup bila memorinya habis tepat saat headphone berganti di antara dua lagu.

**Hasil 1.12.3:** 95.476 pemeriksaan di PC dalam 191 bagian, 5.367 pemeriksaan layar sebagai kode MIPS dalam 38 bagian, dan inti, pemutar, sampul, serta jejak juga sebagai kode MIPS. Program yang dirilis dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan, dan versi-versi yang sudah beredar mengambil versi ini lalu membukanya sendiri. Belum pernah dijalankan di Disc sungguhan. Pemeriksaan lengkapnya dijalankan dua kali. Yang pertama gagal di satu tempat, `pemutar-basic` di emulator: posisi lagunya mundur sesaat. Itu kesalahan di aplikasinya, bukan di ujinya (bab 2), jadi programnya berubah dan seluruhnya diulang.
- Kegagalan itu hanya muncul 13 kali dari 840 percobaan di emulator yang sibuk, dan uji yang sama sudah lulus di tiap versi sebelumnya. Mengulangnya sampai lulus akan menyembunyikannya. Yang menunjukkan sebabnya adalah mencatat semua angkanya tepat saat posisinya mundur; dua dugaan sebelum itu gugur oleh pengukurannya sendiri.
- Uji lamanya menolak langkah mundur sekecil apa pun, padahal 1 milidetik sudah bisa datang dari pembulatan. Sekarang batasnya 10 milidetik, dan `pemutar-awal` menangkap kesalahan aslinya setiap kali, bukan sesekali.

**Hasil 1.12.2:** 96.596 pemeriksaan di PC dalam 187 bagian, 5.599 pemeriksaan layar sebagai kode MIPS dalam 38 bagian, dan inti, pemutar, sampul, serta jejak juga sebagai kode MIPS. Program yang dirilis dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan, dan versi-versi yang sudah beredar mengambil versi ini lalu membukanya sendiri. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Tiap perbaikan dicoba juga dengan merusaknya lagi di salinan; kalau itu tidak ketahuan, ujinya yang dipertajam. Semuanya lulus pada akhirnya; dua hal gagal dulu, dan sebabnya ujinya sendiri:
- File baru di `src` yang dipakai uji inti juga harus masuk ke daftar di `tests/mips.sh`. `semua` dan `bangun` tidak memakai daftar itu, jadi baru `mips` yang menemukannya.
- Uji tombol headphone menghitung utas tepat sesudah `pthread_join`. Sistem membangunkan penunggunya sedikit sebelum utas itu hilang dari `/proc/self/task`, dan di emulator yang sibuk selisihnya cukup untuk salah hitung: 16 dari 60 kali. Sekarang ia menunggu utas itu sungguh hilang, dan 60 dari 60 kali lulus.

**Hasil 1.12.1:** 90.374 pemeriksaan di PC dalam 175 bagian, 5.133 pemeriksaan layar sebagai kode MIPS dalam 37 bagian, dan inti, pemutar, sampul, serta jejak juga sebagai kode MIPS. Program yang dirilis dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan, dan versi-versi yang sudah beredar mengambil versi ini lalu membukanya sendiri. Semuanya lulus pada akhirnya; empat uji gagal dulu, dan sebabnya selalu ujinya sendiri:
- Halaman **Yang baru** masih dicari dengan isi versi sebelumnya. Jalankan `layar-tentang*` begitu `assets/yang-baru.txt` berubah, sebelum pemeriksaan lengkap.
- Sesudah lagu terakhir, lanjutannya dipilih acak dari seluruh kartu, dan kali ini yang terpilih file yang sengaja rusak. Di Disc itu juga bisa terjadi: lagu rusak yang terpilih sendiri menghentikan musik dengan pesan, selama layarnya menyala.
- Di emulator yang sibuk satu langkah bisa lebih lama dari 200 milidetik, jadi halamannya diperiksa sebelum digambar ulang.
- Jari tiruan di `laju` tersendat 40 milidetik sebelum diangkat, dan luncurannya jadi pendek, seperti seharusnya. Sekarang gerakannya diulang hanya bila jarinya sendiri terlambat.

**Hasil 1.12.0:** 88.038 pemeriksaan di PC dalam 169 bagian (jumlahnya sedikit berubah karena ketukan acak; kenaikannya terutama dari pemeriksaan bahwa tulisan di halaman-halaman baru muat dalam empat bahasa), dan 24.228 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, tombol headphone, dan 31 bagian layar. Semuanya lulus. Program yang dirilis juga dijalankan apa adanya dengan layar dan jari tiruan, 59 pemeriksaan. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.11.0, 1.10.0, 1.9.0, dan 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.11.0:** 51.528 pemeriksaan di PC dalam 143 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 19.143 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, dan 28 bagian layar. Semuanya lulus. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.10.0, 1.9.0, 1.8.0, dan 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.10.0:** 42.911 pemeriksaan di PC dalam 132 bagian (jumlahnya sedikit berubah karena ketukan acak; kenaikannya terutama dari pemeriksaan bahwa tulisan di setiap halaman muat dan tidak bertumpuk), dan 20.438 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, dan 22 bagian layar. Semuanya lulus. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.9.0, 1.8.0, dan 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.9.0:** 19.664 pemeriksaan di PC dalam 113 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 14.435 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, dan 18 bagian layar. Semuanya lulus. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.8.0 dan 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.8.0:** 17.638 pemeriksaan di PC dalam 102 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 13.133 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, dan 23 bagian layar. Semuanya lulus. ThreadSanitizer untuk bagian yang baru hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.7.0:** 15.256 pemeriksaan di PC dalam 92 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 10.885 sebagai kode MIPS: inti, pemutar termasuk Bluetooth dan DSD, sampul, jejak, dan dua puluh bagian layar. Semuanya lulus. ThreadSanitizer, selain `on_crash` di bawah ini, hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Belum pernah dijalankan di Disc.

**Hasil 1.6.1:** 12.100 pemeriksaan di PC dalam 86 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 9.251 sebagai kode MIPS: inti, pemutar termasuk Bluetooth, sampul, jejak, dan dua puluh bagian layar. Semuanya lulus. ThreadSanitizer, selain `on_crash` di bawah ini, hanya menunjuk kode uji. Lipatan 8.791 baris lirik di ukuran Normal sama dengan 1.6.0. Paketnya identik saat dibangun ulang dari salinan bersih. Program 1.6.0 yang sudah dirilis juga mengambil versi ini dan membukanya sendiri di layar tiruan. Musik yang sedang diputar oleh 1.6.0 (album, suka, playlist, genre, artis) dilanjutkan oleh 1.6.1 di lagu, posisi, dan antrean yang sama; hanya urutan acak yang dibuat baru, seperti setiap kali aplikasinya dibuka.

**Hasil 1.6.0:** 10.481 pemeriksaan di PC dalam 80 bagian (jumlahnya sedikit berubah karena ketukan acak), dan 7.683 sebagai kode MIPS: inti, pemutar termasuk Bluetooth, sampul, jejak, dan empat belas bagian layar. Semuanya lulus. ThreadSanitizer, selain `on_crash` di bawah ini, hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih. Kode jaringannya juga dijalankan terhadap GitHub yang sesungguhnya, dengan file milik proyek lain: file 4,2 MB datang utuh dari kedua alamat.

**Hasil 1.5.1:** 10.052 pemeriksaan di PC dalam 73 bagian, dan sekitar 7.500 sebagai kode MIPS: inti, pemutar termasuk Bluetooth, sampul, jejak, dan dua belas bagian layar. Semuanya lulus. ThreadSanitizer, selain `on_crash` di bawah ini, hanya menunjuk kode uji. Paketnya identik saat dibangun ulang dari salinan bersih.

**Hasil 1.5.0:** sekitar 9.490 pemeriksaan di PC dalam 62 bagian (jumlahnya sedikit berubah karena bagian ketukan acak), dan sekitar 8.300 sebagai kode MIPS: inti, pemutar termasuk Bluetooth, sampul, jejak, dan dua puluh bagian layar. Semuanya lulus. ThreadSanitizer hanya menunjuk `on_crash` di `src/guard.c`: penulis baris terakhir sebelum program berhenti mendadak sengaja membaca antreannya tanpa kunci, karena yang memegang kunci itu mungkin sudah tidak berjalan.

Pengujian PC memakai AddressSanitizer dan UBSan. Tangkapan layar simulator disimpan bila `SHOTS=<folder>` diisi.

**`make test` yang lulus belum berarti aplikasinya terbangun untuk Disc.** Kompiler SDK lebih tua dan menolak beberapa baris yang diterima kompiler PC. Jalankan `make package` juga, dan pastikan `Rimakata <versi>` yang benar ada di dalam program sebelum menyalinnya ke kartu.

**Perebutan data antar-utas** diperiksa terpisah dengan ThreadSanitizer: `bash tools/periksa.sh ras layar-play`. Peringatan yang tersisa di 1.1.0 semuanya menunjuk `tests/sim.c` dan `tests/test_player.c`: kode uji membaca penghitung perangkat tiruan selagi utas lain mengisinya. Peringatan yang menunjuk `src/` harus diperiksa.

### Pelajaran terpenting
1.0.0 lulus ratusan pemeriksaan lalu gagal di Disc, karena perangkat tiruannya lebih ramah daripada yang asli. Aturannya sekarang: **setiap kesalahan yang ditemukan di Disc dijadikan aturan di perangkat tiruan** (`RULE(...)` di `tests/fake_decoder.c` dan `tests/fake_hw.c`), sampai pengujian gagal dengan cara yang sama. Baru setelah itu kodenya diperbaiki.

Contohnya, decoder tiruan kini menghentikan program kalau dua lagu dibuka bersamaan, dan fungsi info ringkasnya sengaja tidak memberi apa-apa.

Pelajaran kedua: skrip uji harus menghapus program lama sebelum membangun. Pernah terjadi kompilasi gagal, lalu program uji lama yang berjalan dan melaporkan "lulus".

Pelajaran ketiga, dari 1.1.0: simulator di PC punya memori ribuan MB, jadi kehabisan memori tidak pernah terlihat. Sekarang `RIMAKATA_MEMORY` membuat aplikasi melihat memori sebesar Disc, dan puncaknya ikut diperiksa.

Pelajaran keempat, dari 1.7.0: pengujian yang gagal sekali dari puluhan putaran tetap punya sebab. `tentang2` gagal karena `tests/net.sh` menghapus `/tmp/rimakata-wifi` selagi bagian lain menulis ke sana, dan `crossfeed` bisa berhenti mendadak karena ujinya mencabut tempat rekaman yang masih dipakai pemutar. Keduanya kesalahan di pengujian, dan baru pasti setelah kegagalannya bisa diulang dengan sengaja.

Pelajaran kelima, dari 1.11.0: dengan baterai laptop bekerja kira-kira setengah kecepatan, dan empat bagian gagal dengan pesan yang menyesatkan. Ujinya menunggu selama waktu tertentu, bukan sampai yang ditunggu datang. Laporan lagu rusak ditunggu 6 detik dan baru datang setelah 8,7. Bagian yang dihentikan batas waktu melaporkan "wpa_supplicant tertinggal". Ketukan yang tertahan setengah detik oleh komputernya berubah menjadi tekan lama. Sekarang ujinya menunggu sampai selesai dan menyebut lamanya, bagian yang terpotong mengatakannya, dan setiap pemeriksaan layar yang gagal menyebut apa yang sedang tampil. Di 1.12.0 masih tersisa tiga yang seperti itu (`pemutar-charge`, `tombol`, `pembaruan-kabar`): satu menunggu 80 milidetik, dua lagi membaca sesuatu yang baru ditulis utas lain sesaat kemudian. Satu putaran lengkap harus diulang karenanya. Dengan keterlambatan yang disengaja gagalnya persis sama. Jeda yang tetap sekarang hanya untuk memastikan sesuatu tidak terjadi.

### Membaca `jejak.txt`, `jejak-restart.txt`, dan `jejak-menyala.txt`
Setiap baris berisi detik sejak dibuka, memori yang masih tersedia, dan langkahnya. `jejak.txt` memuat kunjungan terakhir. Kunjungan sebelumnya ada di `jejak-lalu.txt` bila ditutup dengan normal, dan di `jejak-restart.txt` bila terputus, kapan pun itu terjadi (sampai 1.11.0 hanya yang terputus dalam menit pertamanya). Baris terakhirnya adalah langkah terakhir yang sempat tercatat sebelum perangkat dimulai ulang.
- **Memori turun di bawah 20 MB** sebelum berhenti: kehabisan memori.
- **Berhenti tepat setelah `sound: filter …` atau `sound: opening the DAC`** dengan memori lega: curigai driver DAC.
- **`bluetooth: connect 0, … stream ready`**: headphone tersambung dan jalur suaranya ada. `no way for the sound`: tersambung tanpa jalur suara.
- **`sound: Bluetooth took 5 s, loudest … dB`**: suara benar-benar terkirim, sekeras itu. Sekitar −10 dB wajar pada volume 50%; di bawah −40 dB nyaris tidak terdengar.
- **`port: host, looked after by Rimakata`**: pendaftaran baru dipakai dan portnya mode USB Audio. `by the Disc`: `app.json` perlu diketuk lagi.
- **`usb: …`** dan **`sound: USB card …`**: nama DAC, format, dan volumenya. `still no DAC after 10 s`: tidak ada yang tersambung.
- **`opened: logo after A ms, decoder B, first page C; started by one that is D ms older`**: waktu sejak program dijalankan. D adalah umur program yang menjalankannya: kalau kecil, itu skrip yang dibuat untuk pembukaan ini, dan kira-kira selama itulah Disc bersiap sebelum Rimakata mulai.
- **`started by the version before`**: versi ini dibuka oleh pembaruan. Baris di atasnya, sampai `closed`, milik versi sebelumnya, dan detiknya dihitung dari pembukaannya sendiri.
- **`the new version was not opened: …`**, sesudah `closed`: pembaruannya sudah di kartu, tetapi sistem menolak menjalankannya dari dalam Rimakata. Player bawaan muncul, dan Rimakata bisa dibuka lagi seperti biasa.
- **`loader … s, quick`**: firmware chip Bluetooth dikirim dengan kecepatan penuh. `the quick way failed`: dicoba, tidak jadi, dan seterusnya memakai cara lama. Tanpa keduanya: pemuatnya tidak punya pilihan itu.
- **`wifi: … networks in … ms`**, **`wifi: on in … ms`**, dan **`lyrics: … after … ms`**: berapa lama tiap bagian pencarian lirik. `no connection after`: jaringannya tidak menjawab. Sejak 1.9.0 ada sebabnya:
  - `8 networks near, SCANNING`: jaringan yang tersimpan tidak ada di sekitar, atau terlalu jauh. `0 networks near`: radionya tidak menangkap apa pun.
  - `ASSOCIATING`, `ASSOCIATED`, atau `4WAY_HANDSHAKE`: jaringannya ada, tetapi menolak; sandinya mungkin salah.
  - `joined but no address`: tersambung, tetapi router tidak memberi alamat.
  - `another program has it`: Wi-Fi sedang dipegang program lain.
  - `looking called off`: pencarian jaringannya dibatalkan, bukan gagal.
  - Sejak 1.12.5 baris `on in` diikuti lama tiap langkahnya dalam milidetik: `radio` (menyalakan dan mulai mencari), `joined` (sampai tersambung), dan `address` (sampai mendapat alamat), lalu kuat sinyalnya dalam dBm (`signal -60`; di bawah -75 lemah). `where it was`: ditemukan di saluran yang terakhir. `not where it was`: di sana tidak ada, jadi semua saluran dicari. Yang gagal juga menyebut `the radio doesn't come on`, `wpa_supplicant doesn't answer`, atau `wpa_supplicant stopped by itself`.
- **`the panel, pulled from x,y`** dan **`down from x,y: back`** (sejak 1.12.5): jari yang turun di sana menarik panel cepat, atau membawa kembali dari layar putar. Kalau yang satu sering terjadi padahal yang lain yang dimaksud, angkanya menunjukkan di mana batasnya seharusnya.
- **`locked: it is charged and stays lit`** (sejak 1.12.5): jam meja. Layarnya meredup dan terkunci, tidak mati.
- **`translation: asked for, … in the line`** (sejak 1.12.4): tombol terjemahan diketuk, dan sebanyak itu lagu menunggu. `there is nothing to be had for … min`: jatahnya habis, dan sesudah sekian menit ada lagi (0: belum diketahui). `called off`: dihentikan di tombolnya.
- **`translation: done, … lines from … requests in … ms, …% of the day left`**: satu giliran, dihitung sejak Wi-Fi tersambung. Kata pertamanya adalah akhirnya: `done`, `no more today` (jatah habis), `no network` (sebabnya di baris `wifi:` di atasnya), `no use` (jawabannya tidak bisa dipakai), atau `broken off` (ada yang lebih mendesak; ia diteruskan sesudahnya). Sebelum 1.12.4 kata itu tidak ada. Jawaban yang tidak menjadi terjemahan disebut di `laporan.txt`: `translation from …: 200, the same language, after … ms`. Angka di tengahnya jawaban server; `-2` berarti permintaannya berangkat tetapi jawabannya tidak sampai, `-1` berarti berangkat pun tidak.
- **`sound: Bluetooth at their own rate, 48000 Hz, volume …`** (sejak 1.12.4): aliran ke headphone dibuka, dengan laju milik headphone itu. Selama headphone-nya sama, baris ini hanya muncul lagi sesudah lama tidak ada suara. Tanpa `their own rate`: lajunya tidak terjawab, dan tiap laju lagu yang lain membuka aliran baru.
- **`screen: dark`** dan **`screen: lit`** (sejak 1.12.4): layar mati dan menyala, karena apa pun.
- **`storage: card … of … MB left, … ms; inside …`**: ruang kartu dan memori Disc, dan berapa lama kartunya butuh untuk menjawab.
- **`sound: equalizer …, crossfeed …`**: pilihan suara berganti karena alatnya berganti.
- **`bluetooth: back soon, the music goes on`**: headphone kembali dalam dua menit, jadi lagunya diteruskan.
- **`headphone buttons: …`**: pendaftaran tombol headphone. `BlueZ knows the player` dan `connected`: siap. `these headphones have none`: headphone itu tidak punya tombol yang dikirim. `headphone button: next` dan sejenisnya: sebuah tekanan sampai. Kalau baris itu tidak ada saat tombolnya ditekan, tekanannya tidak sampai ke Rimakata.
- **`report`**: sebuah laporan mulai ditulis. Langkah-langkah di atasnya juga ada di akhir `laporan.txt`.
- **`battery: music through … takes … mA, … % an hour, in the dark`**: rata-rata pemakaian baterai dengan layar mati, setelah menit-menit pertama lalu tiap jam.
- **`update: a newer version was heard of`** dan **`this is the newest`**: hasil Kabar versi baru.
- **`page N`**: halaman yang dibuka, menurut urutan `screen_id` di `src/ui.c`. Sejak 1.12.0 juga 52 Suara, 53 Tampilan, 54 Disc & bantuan, 55 Yang baru, 56 Rangkuman bulanan, 57 satu bulan. Sejak 1.12.2 juga 58 Terjemahan online. Sejak 1.12.5 juga 59 Panel cepat, 60 Wajah layar kunci, 61 Zona waktu, 62 satu wilayahnya.
- **`the Disc was not switched off: …`**, baris terakhir `jejak-menyala.txt`: Rimakata sudah menutup semuanya dan meminta Disc mati, tetapi Disc tetap menyala. `poweroff ended with …`: sistem menolak. `it is still on`: perintahnya diterima, tetapi tidak terjadi apa-apa dalam 30 detik.
- **`crash: signal 11 at …`**: kesalahan kode. Alamatnya bisa dicari dengan `mips-linux-gnu-addr2line`.
- **Berhenti di tempat lain dengan memori lega**: bandingkan jarak waktunya dengan 10 detik watchdog.

Sejak 1.5.0 baris-baris itu ditulis utas tersendiri. Bila kartunya sedang lambat, baris terakhir sebelum Disc memulai ulang bisa hilang. Pembukaan berikutnya memakai mode aman, dan selama menit pertamanya tiap baris sudah ada di kartu sebelum langkah berikutnya dimulai.

## 5. Membaca `laporan.txt`

File ini ada di `apps/rimakata/` pada kartu TF. Rimakata menulisnya sendiri saat lagu atau suara gagal (paling sering tiap 10 detik), atau lewat **Pengaturan → Disc & bantuan → Cek perangkat → Simpan laporan**. Laporan baru menimpa yang lama. Isinya bisa memuat nama file lagu, tetapi tidak nama Wi-Fi atau sandi.

1. **Versi.** Pastikan baris `Rimakata x.y.z` adalah versi yang sedang dicari kesalahannya.
2. **`[notes: s what]`.** Daftar kegagalan, didahului detiknya.
   - `song failed: … | info … | file rate … | open … read …`: `info` dan `open` negatif berarti ditolak decoder. `file rate 0` berarti `tags.c` tidak mengenali filenya.
   - `PCM …` atau `DAC …`: masalah jalur suara.
   - `TLS with …`: masalah HTTPS atau sertifikat.
   - **Kosong padahal suaranya hilang** juga petunjuk: perangkat menerima data tetapi tidak membunyikannya.
3. **`[song]`.** Lagu terakhir, posisinya, dan angka keadaan: 0 diam, 1 membuka, 2 memutar, 3 jeda, 4 selesai, 5 file gagal, 6 suara gagal.
4. **`[library]`.** Kalau jumlah album sama dengan jumlah folder, tag kemungkinan tidak terbaca.
5. **`Audio` di bagian atas.** Ukuran penyangga PCM dalam frame. 0 berarti PCM tertutup. 24000 berarti setengah detik pada 48 kHz.
6. **`[keys: ms code value]`.** Bandingkan dengan tabel tombol. Kode baru ditambahkan ke tabel itu.
7. **`[settings of the Disc]`.** Setelan yang terbaca, hanya angka. `-` berarti basis datanya tidak terbaca. Bandingkan dengan menu Settings.
8. **`[files]`.** `libfiio_decoder.so: no` berarti lagu tidak bisa diputar. `no` pada basis data berarti setelan atau favorit Disc tidak ikut. `no` pada `bluetoothd`, `libasound`, `bluealsa.conf`, atau `.hcd` berarti Bluetooth tidak bisa menyala.
9. **`[tables of …]`** dan **`[equalizer presets that can be read]`.** Susunan tabel, tanpa isinya, dan preset yang punya kurva.
10. **`[Bluetooth programs]`** dan **`[programs]`.** Program yang tersedia dan yang sedang berjalan.
11. **`[memory]`.** Lihat `MemAvailable`, bukan `MemFree`. Linux memakai sisa memori sebagai cache.
12. **`[the last steps]`** (sejak 1.12.1). Sekitar seratus langkah terakhir, dengan bentuk yang sama seperti di `jejak.txt`. Jejaknya sendiri sering sudah tertimpa saat kartunya sampai di komputer.

## 6. Yang belum diketahui dan langkah berikutnya

**Baru diuji dengan tiruan, belum pernah di Disc:**
- **Bahwa perangkat tidak memulai ulang pada pemakaian lama.** 1.5.0 berjalan 81 menit tanpa memulai ulang, dengan memori tetap 72 sampai 84 MB; pemakaian berjam-jam belum dicoba.
- **Tampilan baru**, termasuk kelancaran menggulir dan apakah tepi bulatnya pas.
- **Membaca basis data Disc**: `sysconfig.db` sudah terbaca; favorit, playlist, dan kurva equalizer belum dipastikan. Bentuk tabelnya diketahui dari catatan komunitas saja.
- **Equalizer.** Belum dibandingkan dengan suara player bawaan, dan belum diketahui preset bawaan mana yang punya kurva.
- **Wi-Fi bersama** dengan file jaringan milik Disc.
- **USB Audio**: penjaga volumenya, dan DAC selain PD6. Suaranya sudah terbukti di 1.1.4, dan 192 kHz di 1.5.0.
- **Lanjut otomatis dan timer tidur.** Lagu tanpa jeda sudah terbukti: 12 kali di `jejak.txt` 1.2.1 lewat AkLIAM PD6 (29 sampai 45 ms), dan sekali di 1.3.0 lewat Bluetooth (43 ms).
- **Mematikan Disc** setelah timer tidur dan setelah lama tidak dipakai (1.5.1), termasuk apakah layarnya tetap gelap sampai mati.
- **Yang baru di 1.12.5:** wajah layar kunci, jam meja, panel cepat, kecerahan, zona waktu, dan Wi-Fi yang mencoba saluran terakhir dulu. Yang paling belum pasti: apakah jari mudah menemukan tepi atasnya tanpa menarik panel saat bermaksud kembali atau menggulir, apakah labelnya berputar mulus di prosesor Disc, apakah cahaya yang lebih terang daripada setelan Disc sungguh dipakai lalu kembali, berapa tingkat yang dikenal lampu layarnya, dan apakah jam meja tetap menyala sesudah baterainya penuh. Untuk Wi-Fi: apakah `wpa_supplicant` milik Disc menyebut `freq=` dan menjawab `signal_poll`, dan apakah `sleep` di sana menerima pecahan detik. Semuanya ada cadangannya: tanpa `freq=` tidak ada saluran yang diingat, dan tanpa pecahan detik skripnya melihat tiap detik seperti dulu.
- **Yang baru di 1.12.4:** terjemahan yang diunduh di latar belakang, dan satu laju untuk headphone Bluetooth. Yang paling belum pasti: laju mana yang dipakai headphone pengguna, apakah jedanya sungguh hilang, dan apakah panah kecil di tombolnya dimengerti pada pandangan pertama. Juga berapa lama prosesor Disc membuat penyesuai lajunya di antara dua lagu: perkiraannya 15 milidetik, dan sampai 120 untuk lagu 192 kHz ke atas. Angkanya ada di `jejak.txt`, di baris `on to the next song without a break, opened in … ms`.
- **Yang baru di 1.12.3:** memilih terjemahan di layar lirik. Pengguna sudah memakainya di Disc; yang belum pasti, apakah tombol di tepi bawah layar itu mudah kena.
- **Yang baru di 1.12.2:** terjemahan online. Layanannya sudah menjawab kode yang sama di komputer, tiga detik setelah liriknya dibuka. Di Disc pengguna terjemahannya muncul setelah diizinkan. Yang paling belum pasti: berapa lama menunggunya lewat Wi-Fi Disc, apakah jatahnya sungguh cukup untuk tujuh lagu, dan kapan tepatnya jatah baru datang.
- **Yang baru di 1.12.1:** terjemahan lirik, ketukan ganda pada baris Bluetooth, berpindah headphone di tengah lagu, dan melepasnya. Yang paling belum pasti: berapa lama lagunya menunggu sampai headphone yang baru bersuara.
- **Yang baru di 1.12.0:** rangkuman bulanan, pemakaian baterai, dan Kabar versi baru. Tombol di headphone sudah terbukti untuk jeda, putar, dan lagu berikutnya dengan layar menyala; belum untuk lagu sebelumnya, dan belum dengan layar mati. Yang paling belum pasti: apakah persen tiap jam yang ditampilkan (7,4% lewat Bluetooth) cocok dengan lamanya baterai yang sesungguhnya.
- **Yang baru di 1.11.0:** papan ketik QWERTY dan teks yang digeser; keduanya sudah terlihat di Disc, kenyamanannya belum diketahui. Yang paling belum pasti: apakah tombol selebar 31 piksel, sekitar 4 mm, kena di huruf yang dimaksud.
- **Yang baru di 1.10.0:** mode malam, guliran, huruf menu yang besar, urutan, dan ganti nama playlist. Yang paling belum pasti: tingkat kecerahan mana yang masih terbaca di layar Disc yang sesungguhnya, dan apakah prosesornya sanggup menggambar 60 kali sedetik.
- **Yang baru di 1.9.0:** jam besar dan tanggalnya, Penyimpanan, suara untuk tiap headphone, lanjut sendiri setelah Bluetooth putus, Terakhir diputar, dan perintah untuk seluruh isi album. Yang paling belum pasti: berapa lama kartu besar menjawab saat ditanya sisa ruangnya, apakah menyimpan ke kartu harus menunggu selama itu (kartu 64 GB pengguna menjawab dalam 0,25 detik), dan apakah lanjut sendiri terasa membantu atau mengagetkan.
- **Pengisian baterai**: ikon 1.2.1, penundaan karena suhu, dan apakah DAC kembali terbaca setelah **Isi baterai**.
- **Yang baru di 1.8.0:** atur urutan. Yang paling belum pasti: apakah gagang di kanan cukup lebar untuk jari. Unduh banyak lirik sudah terbukti; berapa baterai yang dipakainya belum diukur.
- **Yang baru di 1.7.0:** lagu panjang, folder, urutan acak, crossfeed, dan DSD. Yang paling belum pasti: apakah prosesor Disc sanggup memutar DSD256 dan DSD512 selagi layarnya bergerak, seberapa hangat Disc karenanya, dan bagaimana DSD terdengar di sebelah lagu PCM.
- **Yang baru di 1.6.1:** jam dari jawaban server, Baru ditambahkan, Sering diputar, dan ukuran lirik. Yang paling belum pasti: waktu yang diberikan kartu exFAT untuk file baru, dan apakah zona waktunya masih terbaca.
- **Pindah lagu selagi lirik dicari** (1.5.1): harus secepat biasanya.
- **Bluetooth**: ketepatan liriknya belum diukur. Menyambung ulang setelah putus sudah terbukti sekali, setelah 8 detik; putus yang kedua tidak pulih dalam dua percobaan sebelum jejaknya berakhir. Belum diketahui juga apakah Wi-Fi yang menyala lama, seperti saat mengunduh banyak lirik, membuat headphone lebih mudah putus; Wi-Fi 2,4 GHz dan Bluetooth berbagi frekuensi.
- **Yang baru di 1.4.0 dan 1.4.1**, selain aliran Bluetooth: kurva volume baru, pilihan layar, layar kunci, latar lirik, kesehatan baterai, lirik tanpa waktu, dan sumber cadangan.

**Diketahui, belum diperbaiki:**
- Lewat colokan dan USB, suara yang dimulai kurang dari 80 milidetik sebelum akhir lagu tidak terdengar, dan sesudahnya hening sekitar 4 detik: alirannya baru berjalan sesudah 80 milidetik terisi. Itu terjadi bila penggeser ditarik sampai ke ujung dan lagu berikutnya tidak bisa menyambung, misalnya karena lajunya lain. Bukan hal baru di 1.12.4. Ditemukan saat peninjauannya, dan sengaja tidak disentuh, karena versi itu berjanji tidak mengubah kedua jalan ini.

**Harus dibuktikan di Disc:**
- Suara tetap ada setelah pindah posisi, ganti lagu, dan jeda lama, dengan PCM yang ditutup dan dibuka ulang.
- Ketepatan lirik. Posisi dihitung dari `pcm_get_delay`. Kalau driver tidak bisa memberi tahu, jam dipakai sebagai gantinya.
- Kode saat tombol volume ditahan, berapa cepat ulangannya, dan arah lagu berikutnya di player bawaan.
- Ikon 144×144 tampil utuh.
- Perilaku di mode selain Pure Music.
- Pemakaian baterai dibanding player bawaan. Belum pernah diukur; angka di **Disc & bantuan → Baterai** baru menyebut milik Rimakata sendiri. Caranya: dua jam lagu yang sama lewat alat yang sama dengan layar mati, sekali di Rimakata dan sekali di player bawaan, lalu bandingkan turunnya persen.

**Langkah berikutnya:** Disc terakhir diketahui memakai 1.12.3. Setelah diperbarui ke versi terbaru, coba berurutan:
1. **Buka lirik sebuah lagu yang belum punya lirik, tunggu sampai Wi-Fi mati lagi, lalu buka lirik lagu yang lain.** Di `jejak.txt`, baris `wifi: on in …` yang kedua harus diakhiri `where it was`, dan lebih singkat daripada yang pertama. Sebelum 1.12.5 lamanya 6 sampai 20 detik.
2. **Tarik panel cepat** dari tepi atas di beranda, di sebuah daftar, dan di layar putar, lalu geser kecerahannya sampai 100 %. Tutup Rimakata: kecerahan Disc harus kembali. Kalau panelnya turun padahal yang dimaksud kembali, lihat angka di baris `the panel, pulled from` dan `down from`.
3. **Pilih wajah Piringan, putar musik, lalu lihat layar kuncinya.** Labelnya harus berputar mulus, dan `sound: ran dry` tidak boleh muncul. Nyalakan **Jam meja** dan sambungkan pengisi daya semalam: paginya layarnya masih menyala redup, dengan jam yang benar.
4. **Putar album yang mencampur 44,1 dan 48 kHz lewat Bluetooth.** Tidak boleh ada jeda di antara lagunya. `jejak.txt` harus memuat `sound: Bluetooth at their own rate, … Hz` satu kali saja, dan **Info lagu** menyebutkan penyesuaiannya. Tanpa kata `their own rate`, catat angkanya.
5. **Ketuk tombol terjemahan di dua lagu berturut-turut, lalu matikan layar.** Semenit kemudian kedua terjemahannya harus ada, dan `jejak.txt` memuat `translation: done`. Sesudah jatahnya habis, ketukan harus langsung menjawab kapan ada lagi, tanpa baris `wifi:` sesudahnya.
6. **Pindah dari satu headphone ke yang lain di tengah lagu**, lalu lepaskan dari halaman Bluetooth. Lagunya harus menunggu lalu lanjut di headphone yang baru, dan setelah dilepas langsung lanjut lewat colokan. `jejak.txt` tidak boleh memuat `trouble`. **Tekan juga tombol headphone** untuk lagu sebelumnya, dan semuanya sekali lagi dengan layar mati: satu `headphone button: …` untuk tiap tekanan.
7. **Putar sebuah lagu, lalu perbarui** lewat **Pengaturan → Tentang Rimakata → Cek pembaruan**. Matikan dan nyalakan layar: layar kunci harus menampilkan jam dan tanggal yang benar. Bandingkan dengan jam lain, juga setelah satu dua jam. Pilih juga kotamu di **Zona waktu**, tutup Rimakata, lalu buka lagi: pilihannya harus masih ada.
8. **Buka Pengaturan → Disc & bantuan → Penyimpanan.** Bandingkan dengan kartunya di komputer (ingat, 1 GB di sini satu miliar byte), dan lihat di `jejak.txt` berapa lama jawabannya.
9. **Pasang timer tidur 15 menit, lalu biarkan.** Enam belas menit kemudian Disc harus mati: tekanan pendek pada tombol daya tidak menyalakan layar. Baris terakhir di `jejak.txt` sebelum `closed` harus `the sleep timer is over, and not used for 60 s: the Disc is switched off`. Kalau Disc tetap menyala, `jejak-menyala.txt` memuat alasannya.
10. **Putar lagu yang liriknya belum ada, buka layar lirik, lalu langsung pindah lagu beberapa kali.** Suaranya harus menyusul seketika. `opened in … ms` di `jejak.txt` seharusnya di bawah 150, juga di antara `wifi: on` dan `wifi: off`.
11. **Matikan headphone 10 detik selagi lagu berjalan, lalu nyalakan lagi.** Lagunya harus lanjut sendiri, dan `jejak.txt` memuat `back soon, the music goes on`. Ulangi, dan jeda lagunya sebelum headphone kembali: ia harus tetap dijeda.
12. **Colok dan cabut pengisi daya di beranda** untuk melihat apakah petirnya muncul dan hilang seketika.
13. **Salin sebuah album baru ke kartu,** lalu lihat apakah ia di puncak **Baru ditambahkan**, dalam urutannya sendiri.
14. **Buka lirik lagu yang tidak ada di LRCLIB**, lalu nyalakan **Sumber cadangan** dan coba lagi. `lyrics from api.lrcmux.dev: … after … ms` di `laporan.txt` menunjukkan jawabannya.
15. **Setelah 1.7.0 terpasang, putar sebuah file `.dsf`** lewat colokan, lalu lewat Bluetooth, selama beberapa menit dengan layar lirik terbuka. `jejak.txt` tidak boleh memuat `ran dry`, kecuali saat aliran Bluetooth baru dibuka. Mulai dengan volume rendah.
16. **Setelah 1.8.0 terpasang, unduh lirik satu album selagi musik berjalan.** `jejak.txt` tidak boleh memuat `ran dry`, dan harus berakhir dengan `wifi: off`.
17. **Ganti-ganti crossfeed selagi sebuah lagu berjalan**, dan dengarkan apakah ada bunyi tik.
18. **Pilih equalizer yang berbeda di headphone Bluetooth dan di colokan**, lalu berpindah-pindah. Halaman Equalizer harus menyebut alat yang benar, dan pilihannya ikut berganti.
19. **Setelah 1.10.0 terpasang, nyalakan mode malam di kamar yang gelap,** pilih yang masih enak dibaca, lalu keluar ke player bawaan: kecerahannya harus kembali seperti semula.
20. **Lontarkan daftar lagu yang panjang**, pelan dan cepat, dan lihat apakah gerakannya mulus dan berhenti di tempat yang wajar.

Setelah itu coba setiap butir di atas, lalu simpan laporan dari **Pengaturan → Disc & bantuan → Cek perangkat**. Laporan itu memuat susunan tabel, preset equalizer yang terbaca, dan program Bluetooth yang tersedia. Setiap perbedaan dengan tiruan dijadikan aturan baru di pengujian.
