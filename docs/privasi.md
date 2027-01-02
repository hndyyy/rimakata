# Privasi dan keamanan

Halaman ini menjelaskan apa saja yang dibaca, disimpan, dan dikirim Rimakata, serta cara memeriksanya sendiri.

## Ringkasnya
- Tidak ada akun, iklan, atau pelacakan.
- Yang dihubungi sendiri hanya [LRCLIB](https://lrclib.net), untuk mencari lirik. Ini bisa dimatikan. Server kedua, [LRCMux](https://lrcmux.dev), baru dihubungi kalau kamu menyalakan **Sumber cadangan**, dan [MyMemory](https://mymemory.translated.net) kalau kamu menyalakan **Terjemahan online**. GitHub hanya dihubungi saat kamu mengetuk **Cek pembaruan**, atau sekali sehari kalau kamu menyalakan **Kabar versi baru**.
- Sandi Wi-Fi tidak pernah dikirim dan tidak pernah ditulis ke laporan.
- Setelan dan basis data Disc hanya dibaca. Firmware tidak diubah.

## Yang dikirim lewat internet
| Dikirim | Kapan |
|---|---|
| Judul, artis, album, dan durasi lagu yang diputar serta sampai 5 lagu berikutnya di antrean | Saat layar lirik atau kartu lirik dibuka dan lirik sinkron lagu itu belum ada di kartu |
| Judul, artis, album, dan durasi tiap lagu dari album, playlist, atau koleksi yang kamu pilih, kecuali yang liriknya sudah ada | Setelah kamu mengetuk **Unduh lirik**, lalu **Mulai** (sejak 1.8.0) |
| Baris-baris lirik lagu yang kamu pilih, dan bahasa menu Rimakata. Judul, artis, dan nama file tidak ikut | Hanya kalau kamu menyalakan **Terjemahan online**, dan hanya untuk lagu yang tombol terjemahannya kamu ketuk (sejak 1.12.3; di 1.12.2 untuk tiap lagu yang liriknya kamu buka) |
| Permintaan daftar rilis dan file aplikasinya, tanpa data apa pun tentangmu atau lagumu | Saat kamu mengetuk **Cek pembaruan** atau **Perbarui** (sejak 1.6.0) |
| Permintaan daftar rilis yang sama, tanpa file aplikasinya | Paling banyak sekali sehari, hanya kalau kamu menyalakan **Kabar versi baru** (sejak 1.12.0) |
| Nama dan versi aplikasi (`Rimakata/1.12.5`) | Bersama semua permintaan di atas |

Seperti semua server, yang dihubungi juga melihat alamat internetmu. Permintaannya lewat HTTPS dan sertifikat servernya diperiksa. Kalau server lirik meminta waktu istirahat, Rimakata menurutinya. Tidak ada laporan atau statistik yang dikirim; `laporan.txt` dan `jejak.txt` hanya ada di kartumu sampai kamu sendiri membagikannya.

**Jam dan tanggal di layar kunci** tidak menambah apa pun yang dikirim. Setiap jawaban server menyebutkan jamnya, dan Rimakata membacanya dari jawaban untuk permintaan di tabel di atas. Tidak ada yang dihubungi hanya untuk mengetahui jam, dan jam Disc tidak diubah.

**Menolak pencarian lirik:** ketuk **Pengaturan → Lirik & internet → Lirik online** sampai tertulis **Tidak**. Pencarian dan unduhan lirik yang sedang berjalan langsung berhenti, dan tidak ada lagi yang diterjemahkan. Setelah itu, Rimakata hanya memakai lirik di kartu dan di dalam file lagu. Wi-Fi baru menyala kalau kamu sendiri membuka **Pengaturan → Lirik & internet → Wi-Fi** atau mengetuk **Cek pembaruan**, atau kalau **Kabar versi baru** menyala.

### Pembaruan
Rimakata tidak mengecek versi baru dengan sendirinya, kecuali kamu menyalakan **Pengaturan → Lirik & internet → Kabar versi baru**. Pilihan itu mati sejak awal. Setelah dinyalakan, daftar rilis dibaca paling banyak sekali sehari, selagi Wi-Fi menyala untuk lirik; kalau tiga hari tidak ada kesempatan seperti itu, Wi-Fi dinyalakan sebentar untuk itu saja. Disc lupa tanggalnya setiap kali dimatikan; selama itu, sepuluh kali pemakaian dianggap tiga hari. Yang terjadi sesudahnya hanya sebuah titik di ikon roda gigi. Tidak ada yang diunduh atau dipasang sampai kamu mengetuk **Perbarui**.

Setelah kamu mengetuk **Cek pembaruan**, daftar rilis diambil dari repositori ini di GitHub (`raw.githubusercontent.com`; kalau itu tidak menjawab, `api.github.com`). Begini yang lain dicegah menyelipkan sesuatu:
- **Daftarnya ditandatangani** (ECDSA P-256). Kunci pribadinya hanya ada di komputer tempat rilis dibuat, tidak di GitHub. Jadi orang yang berhasil mengubah isi repositori pun tidak bisa mengirim program lain ke Disc-mu lewat tombol ini.
- **Tiap file dicocokkan** dengan ukuran dan SHA-256 di daftar itu, di memori, sebelum ditulis ke kartu.
- **Versi hanya bisa naik.** Rilis lama yang tanda tangannya sah pun tidak akan dipasang, juga tidak di atas versi baru yang sudah terpasang tetapi belum dibuka.
- **Yang diganti hanya file aplikasinya** di `apps/rimakata`. Lagu, playlist, dan pengaturanmu tidak disentuh.

Unduhan `rimakata.zip` dari halaman Releases dihitung oleh GitHub, seperti untuk semua proyek di sana. Yang terlihat hanya jumlahnya, bukan siapa yang mengunduh. Pembaruan lewat Disc tidak ikut terhitung.

### Sumber cadangan
Mati sejak awal. Setelah dinyalakan di **Pengaturan → Lirik & internet**, hanya lagu yang lirik sinkronnya tidak didapat dari LRCLIB yang ditanyakan ke LRCMux, dengan data yang sama seperti di tabel di atas. "Tidak didapat" berarti LRCLIB tidak punya, atau sedang tidak bisa menjawab. LRCMux lalu mencarinya di layanan lain: Deezer, KuGou, YouTube Music, Genius, dan NetEase. Yang menghubungi layanan-layanan itu LRCMux, bukan Disc, jadi mereka tidak melihat alamat internetmu.

Yang perlu kamu tahu sebelum menyalakannya, menurut keadaan pada 28 Desember 2026:
- [Kodenya terbuka](https://github.com/f1nniboy/lrcmux), tetapi situsnya tidak menyebutkan siapa yang mengelola server umumnya dan tidak memuat pernyataan privasi.
- Menurut kodenya, server itu bisa mencatat alamat internetmu bersama lagu yang ditanyakan. Apakah itu dilakukan, dan berapa lama disimpan, tidak disebutkan.
- Layanan-layanan itu ditanyai lewat jalur yang tidak didokumentasikan pemiliknya, jadi sumber ini bisa berhenti bekerja sewaktu-waktu.

Mengetuknya sekali lagi langsung mematikannya. Pencarian yang sedang berjalan ikut dihentikan, juga untuk lagu-lagu berikutnya. Lirik yang sudah tersimpan di kartu tetap ada.

### Terjemahan online
Mati sejak awal. Sebelum dinyalakan, sebuah halaman menyebutkan apa yang dikirim, ke mana, dan batasnya. Setelah itu, mengetuk tombol terjemahan yang berpanah kecil mengirim baris-baris lirik lagu itu ke [MyMemory](https://mymemory.translated.net), layanan milik Translated di Italia, untuk diterjemahkan. Tiap baris hanya dikirim sekali, dan hasilnya disimpan di Disc; ia baru dikirim lagi kalau jawabannya tidak sampai atau tidak bisa dipakai, kalau bahasa menunya diganti, atau kalau memori Disc terlalu penuh untuk menyimpannya (sisa 16 MB atau kurang). **Pakai** di halaman penjelasan yang dibuka dari layar lirik juga berarti lagu itu. Membuka atau memutar lagu saja tidak mengirim apa pun. Yang sudah kamu ketuk diselesaikan walau kamu menutup layar liriknya atau mengganti lagu (sejak 1.12.4). Mengetuk lingkaran yang berputar membatalkannya untuk lagu itu, dan mematikan **Terjemahan online** atau mengganti bahasa menu membatalkan semua yang menunggu. Kalau jatahnya habis, tidak ada yang dikirim sampai ada jatah baru; hanya setelah Disc dinyalakan ulang Rimakata bisa bertanya sekali lagi, karena saat itu ia belum tahu jam berapa. Lagu yang dikenali sudah berbahasa sama dengan menu tidak dikirim. Kalau Rimakata tidak mengenali bahasanya, layanannya yang menjawab bahwa bahasanya sudah sama.

Yang perlu kamu tahu sebelum menyalakannya, menurut [syarat layanannya](https://mymemory.translated.net/terms-and-conditions) pada 31 Desember 2026:
- **Teks yang dikirim disimpan jangka panjang di sana**, dipakai untuk memperbaiki layanan mereka dan mitranya, dan bisa diteruskan ke mesin penerjemah mitra itu.
- Alamat internet dan waktunya bisa ikut dicatat.
- [Tanpa akun, jatahnya](https://mymemory.translated.net/doc/usagelimits.php) 5.000 huruf sehari, sekitar 7 lagu.

Judul, artis, dan nama file tidak ikut dikirim, kecuali kalau tertulis sebagai baris di dalam liriknya sendiri. Alamat surel tidak pernah dikirim: MyMemory memberi jatah sepuluh kali lebih banyak kepada yang menyebutkan alamat surelnya, tetapi Rimakata sengaja tidak menawarkannya.

Mematikannya berlaku seketika: tidak ada baris baru yang dikirim. Terjemahan yang sudah tersimpan di Disc tetap bisa ditampilkan, karena itu tidak mengirim apa pun.

## Yang diberitahukan ke headphone Bluetooth
Supaya tombol di headphone bekerja, Rimakata mendaftar sebagai pemutar di layanan Bluetooth milik Disc sendiri (sejak 1.12.0). Headphone hanya diberi tahu apakah musik sedang berjalan atau dijeda. Judul, artis, dan panjang lagu tidak dikirim ke sana.

## Yang dibaca dari Disc
| Data | Untuk apa |
|---|---|
| `/usr/data/wpa_supplicant.conf`, berisi nama dan sandi Wi-Fi yang tersimpan di Disc | Menyambung tanpa mengetik sandi lagi |
| `/usr/data/fiio/db/sysconfig.db` | Bahasa, mode, equalizer, balance, batas volume, fungsi tombol, mati otomatis |
| `/usr/data/fiio/db/song.db` | Favorit, playlist, dan kurva equalizer |
| `/usr/data/fiio/db/theme.db` | Susunan layar kunci bawaan, tanpa gambarnya. Hanya untuk `laporan.txt` |
| Zona waktu Disc | Jam dan tanggal di layar kunci dan panel cepat, jam mulainya mode malam, dan bulan mana yang dihitung di **Rangkuman bulanan**. Kalau kamu memilih zona sendiri di **Pengaturan → Layar & kunci**, itu yang dipakai. Pilihan itu hanya ada di Disc |
| Kecerahan layar Disc | Titik awal penggeser di panel cepat (sejak 1.12.5), dan untuk mengembalikannya begitu Rimakata ditutup |
| Ukuran dan sisa ruang kartu TF dan memori Disc | Halaman **Penyimpanan** (sejak 1.9.0). Isi kartunya tidak dibaca untuk ini |
| Lagu, sampul, lirik, dan playlist di kartu TF | Memutar dan menampilkannya |

File Wi-Fi itu memang berisi sandi, jadi begini perlakuannya:
- Program Wi-Fi milik sistem butuh satu file berisi semua jaringan. Rimakata menyusunnya di `/tmp`, yang ada di RAM, dengan izin baca hanya untuk pemiliknya, lalu menghapusnya begitu perintahnya selesai. Sejak 1.12.5 ada juga satu file berisi jaringan yang terakhir berhasil saja, di tempat yang sama dan dengan perlakuan yang sama.
- Sampai versi 1.2.1, file sementara itu dibuat di memori tetap Disc sebelum dihapus. Versi 1.3.0 tidak lagi melakukannya, dan membersihkan sisanya kalau ada.
- Tidak mau file itu dibaca sama sekali? Pilih **Tidak** di **Pengaturan → Lirik & internet → Pakai Wi-Fi Disc**, lalu tambahkan jaringannya sendiri di Rimakata.

## Yang disimpan
| Tempat | Isi |
|---|---|
| `/usr/data/rimakata` di memori Disc | Lagu dan posisi terakhir, pilihan di Pengaturan, kapasitas baterai yang terukur, alamat headphone Bluetooth terakhir, daftar koleksi, berapa kali tiap lagu kamu dengarkan, rangkuman tiap bulan, rata-rata pemakaian baterai, 20 daftar yang terakhir kamu putar, equalizer dan crossfeed untuk tiap headphone dan DAC, tempat terakhir di lagu yang lebih dari 20 menit, jam yang terakhir disebut server, antrean yang kamu ubah sendiri, geseran waktu lirik, lirik unduhan tanpa waktu, terjemahan lirik dan jatahnya, jaringan Wi-Fi yang ditambahkan di Rimakata, saluran Wi-Fi yang terakhir berhasil, versi yang terakhir dibuka, kapan versi baru terakhir dicek dan nomornya, kecerahan layar Disc selama Rimakata memakai yang lain, dan tiga tanda: kunjungan yang belum ditutup, setelan yang gagal dibaca, dan chip Bluetooth yang perlu dinyalakan dengan cara lama |
| `apps/rimakata` di kartu TF | Playlist, sampul yang diperkecil, `laporan.txt`, `jejak.txt`, dan `jejak-lalu.txt` |
| Di samping lagu | Lirik unduhan yang sinkron (`.lrc`) |

- Sandi Wi-Fi yang diketik di Rimakata disimpan sebagai kunci WPA, bukan teks aslinya. Kunci itu tetap cukup untuk masuk ke jaringan tersebut, jadi perlakukan seperti sandi.
- Hitungan untuk **Sering diputar** ditulis tanpa judul dan tanpa nama file: sebuah nomor untuk tiap lagu, berapa kali terdengar, dan urutannya. Nomor itu dihitung dari letak filenya, jadi hanya yang memegang Disc beserta kartunya yang bisa mencocokkannya. Hitungan itu tidak pernah dikirim dan tidak ikut ditulis di `laporan.txt`.
- **Rangkuman bulanan** (folder `bulan`, sejak 1.12.0) memakai nomor yang sama: satu file untuk tiap bulan, berisi berapa lama kamu mendengarkan, dan untuk tiap lagu berapa kali dan berapa lama. Paling banyak 13 bulan. Tidak pernah dikirim, dan tidak ikut ditulis di `laporan.txt`. Nama artis dan judul di kartunya dibaca dari lagu yang ada di kartu TF saat halamannya dibuka. Memotret dan membagikannya terserah kamu.
- Antrean yang kamu susun sendiri disimpan dengan nomor yang sama (`antrean`), tanpa judul dan tanpa nama file. File itu dihapus begitu kamu memutar daftar lain.
- Tempat terakhir di lagu panjang disimpan dengan nomor yang sama, paling banyak untuk 100 lagu.
- **Terakhir diputar** (`riwayat`, sejak 1.9.0) disimpan dengan namanya, karena tanpa nama halamannya tidak bisa dibuka lagi: nama album, artis, genre, playlist, atau folder, dan kata yang kamu cari. Paling banyak 20, dan yang lebih lama dihapus. File itu hanya ada di memori Disc, tidak di kartu. Isinya tidak pernah dikirim, dan tidak ikut ditulis di `laporan.txt` maupun `jejak.txt`.
- Saluran Wi-Fi yang terakhir berhasil (`wifi-dekat`, sejak 1.12.5) disimpan dengan nomor yang dihitung dari nama jaringannya, tanpa nama itu sendiri. Diganti begitu yang tersambung jaringan lain, dan tidak pernah dikirim.
- Terjemahan dari internet (folder `terjemah`, sejak 1.12.2) disimpan dengan nomor yang dihitung dari liriknya, tanpa judul. Isinya hanya baris-baris terjemahannya. Di sebelahnya, `jatah` memuat berapa huruf yang sudah dikirim dan kapan jatah barunya datang.
- Pilihan suara untuk tiap headphone dan DAC (`suara`, sejak 1.9.0) disimpan dengan nomor yang dihitung dari alamat headphone atau nama DAC-nya, tanpa alamat dan nama itu sendiri. Paling banyak untuk 50 alat.
- `wifi.txt` dihapus dari kartu setiap kali Rimakata dibuka, baik isinya bisa dipakai maupun tidak.
- `jejak.txt` memuat langkah aplikasi beserta waktunya, sisa memori, dan nama DAC USB. Sejak 1.5.0 juga berapa lama Wi-Fi menyambung dan lirik dicari, dan berapa banyak jaringan yang terlihat. Sejak 1.9.0 juga di tahap mana Wi-Fi gagal menyambung, serta ukuran dan sisa ruang kartu dan memori Disc. Nama lagu, nama Wi-Fi, dan alamat perangkat tidak ditulis. Sejak 1.12.0 juga tombol headphone yang ditekan, rata-rata pemakaian baterai, dan hasil pengecekan versi. Sejak 1.12.5 juga lama tiap langkah menyambungkan Wi-Fi dan kuat sinyalnya, dan di mana jari menarik panel cepat. `jejak-lalu.txt` adalah jejak kunjungan sebelumnya, `jejak-restart.txt` kunjungan terakhir yang terputus, dan `jejak-menyala.txt` disimpan kalau Disc tidak mau mati; jenis isinya sama.
- `laporan.txt` memuat nama file lagu yang terakhir diputar, setelan Disc berupa angka, dan daftar program yang berjalan. Sejak 1.12.1 juga sekitar seratus langkah terakhir aplikasi, dengan isi seperti `jejak.txt`. Nama Wi-Fi dan sandi tidak ditulis, dan alamat perangkat Bluetooth disamarkan. Laporan dari versi 1.1.3 dan sebelumnya masih memuat alamat headphone, jadi jangan dibagikan.

## Yang diubah di Disc
Rimakata tidak menulis ke setelan atau basis data player bawaan. Dua hal bisa ikut berubah karena memakai program sistem:
- headphone yang dipasangkan lewat Rimakata bisa ikut dikenal Disc
- volume Bluetooth milik sistem dinaikkan selama headphone dipakai, lalu dikembalikan

## Memeriksa sendiri
Kodenya ada di repositori ini. Tempat yang paling berguna untuk dibaca:

| Yang ingin diperiksa | File |
|---|---|
| Alamat yang dihubungi | [`src/main.c`](../src/main.c) |
| Yang dikirim, dan pemeriksaan sertifikat | [`src/lyrics.c`](../src/lyrics.c), [`src/http.c`](../src/http.c) |
| Lirik yang dikirim untuk diterjemahkan | [`src/translate.c`](../src/translate.c) |
| Perlakuan terhadap sandi Wi-Fi | [`src/wifi.c`](../src/wifi.c), [`src/wifi.sh`](../src/wifi.sh) |
| Pembaruan dan tanda tangannya | [`src/update.c`](../src/update.c), [`assets/pembaruan.pub`](../assets/pembaruan.pub) |
| Isi laporan | [`src/report.c`](../src/report.c) |
| Pembacaan basis data Disc | [`src/stock.c`](../src/stock.c) |
| Jam dari server, zona waktu, dan hitungan lagu | [`src/clock.c`](../src/clock.c), [`src/zone.c`](../src/zone.c), [`src/plays.c`](../src/plays.c), [`src/months.c`](../src/months.c) |
| Yang diberitahukan ke headphone | [`src/remote.c`](../src/remote.c) |
| Terakhir diputar, dan suara untuk tiap headphone | [`src/store.c`](../src/store.c) |
| Ukuran kartu dan memori | [`src/storage.c`](../src/storage.c) |

**File yang diunduh tidak berubah di jalan?** Bandingkan sidik jarinya dengan [`dist/SHA256SUMS`](../dist/SHA256SUMS):

```sh
sha256sum rimakata.zip                        # Linux atau macOS dengan coreutils
certutil -hashfile rimakata.zip SHA256        # Windows
```

**Programnya benar dibuat dari kode ini?** Sejak 1.3.0 tidak ada jam pembuatan di dalamnya, jadi kode yang sama menghasilkan program yang sama. Di Linux atau WSL2:

```sh
tools/siapkan.sh && make -j8 package
cd dist && sha256sum -c SHA256SUMS && git diff --stat   # tidak boleh ada yang berubah
```

`libdisc_hw.so.1` berasal dari SDK FiiO dan hanya tersedia sebagai biner, jadi isinya tidak bisa diperiksa dari kode ini.

## Melaporkan celah keamanan
Buka [issue di GitHub](https://github.com/devarify/rimakata/issues). Jangan menempelkan sandi atau isi `wpa_supplicant.conf`.
