<p align="center"><img src="assets/logo-terang.png" alt="Rimakata" width="360"></p>

# Rimakata

Pemutar musik dengan lirik berjalan untuk Snowsky Disc: album, artis, genre, playlist, lagu yang disukai, antrean, dan lirik yang mengikuti lagu. Setelan Wi-Fi, Bluetooth, dan equalizer diambil dari Disc, jadi tidak perlu diatur dua kali. Dipasang dari kartu TF; firmware tidak diubah.

> **Status 1.12.2:** memutar lagu, lirik lewat Wi-Fi, unduh banyak lirik sekaligus, headphone Bluetooth dan tombolnya, USB Audio ke AkLIAM PD6, pengisian baterai, pencarian, lagu tanpa jeda, kunci layar, pembukaan yang cepat, dan pembaruan langsung dari Disc sudah terbukti di Disc sungguhan. **Yang lain baru lulus pengujian di komputer, belum dipastikan di Disc:** terjemahan online (1.12.2), terjemahan dari file lirik dan berpindah headphone di tengah lagu (1.12.1), rangkuman bulanan, pemakaian baterai tiap jam, kabar versi baru, pencarian yang memaafkan salah ketik, dan susunan Pengaturan yang lebih ringkas. Begitu juga sebagian fitur dari versi sebelumnya; daftarnya ada di [Yang perlu dipastikan di Disc](#yang-perlu-dipastikan-di-disc). **Jangan memakai 1.1.0: pada percobaan pertama, Disc memulai ulang.**

Yang baru di tiap versi tertulis di [Releases](https://github.com/devarify/rimakata/releases), dan di Disc di **Pengaturan → Tentang Rimakata → Yang baru**.

![Beranda, layar putar, dan lirik](docs/gambar/layar.png)

![Layar kunci dengan jam dan tanggal, Penyimpanan, dan equalizer untuk satu headphone](docs/gambar/baru.png)

![Mode malam, beranda dengan huruf besar, dan pilihan urutan](docs/gambar/malam.png)

![Daftar album, isi album, dan playlist](docs/gambar/daftar.png)

![Halaman Playlist, Baru ditambahkan, dan Sering diputar](docs/gambar/playlist.png)

![Mengatur urutan antrean, lagu yang dikeluarkan, dan menu playlist](docs/gambar/urutan.png)

![Folder, isinya, dan pemutar untuk lagu panjang](docs/gambar/folder.png)

![Pilihan crossfeed, lagu DSD, dan info lagunya](docs/gambar/suara.png)

![Lirik dalam ukuran Normal, Besar, dan Paling besar](docs/gambar/huruf.png)

![Tiga kartu Bagikan: lirik, info lagu, dan album](docs/gambar/bagikan.png)

![Warna menu, beranda berwarna Langit, dan timer tidur](docs/gambar/warna.png)

![Cari lagu, hasilnya, dan sakelar Lanjut otomatis](docs/gambar/cari.png)

![Pilihan layar, latar lirik, dan kesehatan baterai](docs/gambar/pilihan.png)

## Pasang
1. [Unduh rimakata.zip](https://github.com/devarify/rimakata/releases/latest/download/rimakata.zip) ([tautan lain](https://github.com/devarify/rimakata/raw/main/dist/rimakata.zip) kalau yang itu tidak terbuka), ekstrak, lalu salin folder `apps` ke bagian paling luar kartu TF. Jangan memakai tombol **Code → Download ZIP** atau file **Source code**; isinya kode sumber.
2. Di Disc, buka **Browse files**, masuk ke `apps/rimakata`, ketuk `app.json`, lalu pilih **OK**.
3. Kembali ke layar utama, geser ke **Rimakata**, lalu ketuk.

Langkah ini mengikuti [panduan resmi FiiO untuk memasang aplikasi pihak ketiga](https://view.officeapps.live.com/op/view.aspx?src=https%3A%2F%2Ffiio-firmware.fiio.net%2FDISC%2FDISC%2520Third-Party%2520App%2520Development%2520and%2520Installation%2520Guide.docx) (bahasa Inggris, bergambar).

Langkah lengkap dengan gambar, cara menghapus, dan mengatasi masalah ada di **[panduan pasang](docs/panduan-pasang.md)**.

### Memperbarui
Sejak 1.6.0, versi baru bisa diambil langsung dari Disc: buka **Pengaturan → Tentang Rimakata**, ketuk **Cek pembaruan**, lalu **Perbarui**. Rimakata mengunduhnya lewat Wi-Fi, memeriksanya, lalu membuka dirinya lagi dan melanjutkan lagunya. Kartu tidak perlu dicabut.

![Tentang Rimakata, versi baru dengan daftar fiturnya, dan halaman Yang baru](docs/gambar/tentang.png)

- **Apa yang baru terlihat dulu.** Sebelum tombol **Perbarui** tertulis fitur-fitur barunya, dan sesudahnya daftarnya terbuka sekali. Mau melihatnya lagi? Ketuk **Yang baru** di halaman yang sama.
- **Tidak ada yang diperiksa diam-diam.** GitHub baru dihubungi saat kamu mengetuk **Cek pembaruan**. Mau diberi tahu? Nyalakan **Pengaturan → Lirik & internet → Kabar versi baru**. GitHub lalu dicek sekali sehari, dan kalau ada versi baru, titik kecil muncul di ikon roda gigi. Tidak ada yang diunduh sendiri.
- **Yang dipasang hanya rilis yang ditandatangani** dengan kunci pembuat Rimakata. Kalau isinya berbeda sedikit saja, unduhan dibuang dan versi yang lama tetap dipakai.
- **Dari 1.5.1 atau sebelumnya,** salin 1.6.0 ke kartu sekali dengan [cara lama](docs/panduan-pasang.md#memperbarui).

## Tombol dan sentuhan
Tiga gerakan yang paling sering dipakai diperagakan di **Cara pakai**, yang tampil sekali saat Rimakata pertama kali dibuka. Mau melihatnya lagi? Buka **Pengaturan → Disc & bantuan → Cara pakai**.

![Cara pakai: ganti lagu, kembali, dan buka kunci](docs/gambar/cara.png)

| Tindakan | Hasil |
|---|---|
| Geser ke kanan mulai dari tepi kiri layar | Kembali, di semua layar kecuali papan ketik |
| Geser kiri / kanan dari tengah, di layar putar atau lirik | Lagu berikutnya / sebelumnya |
| Geser ke atas di layar putar | Buka lirik |
| Geser ke bawah di layar putar | Kembali ke daftar |
| Geser kanan di daftar | Kembali |
| Geser kiri di daftar | Buka layar putar |
| Ketuk `•••`, atau tahan sebuah lagu | Menu lagu: suka, tambah ke playlist, buka album atau artis, info lagu, bagikan. Dari daftar ada juga putar setelah ini; dari layar putar atau lirik ada timer tidur, volume, equalizer, dan pilih file lirik |
| Ketuk `•••` di atas daftar lagu | Untuk seluruh isi album, artis, folder, atau playlist itu: putar setelah ini, tambah ke playlist, dan [unduh lirik](#unduh-banyak-lirik-sekaligus). Di playlist buatanmu ada juga atur urutan, ganti nama, dan hapus playlist |
| Ketuk tulisan kecil di bawah judul **Album** atau **Lagu** | [Urutkan](#urutan-lagu-dan-album) menurut nama, artis, tahun, atau yang terbaru |
| Ketuk ikon dua panah di bawah antrean | [Atur urutan](#mengatur-urutan): tarik gagang di kanan, atau ketuk ikon minus untuk mengeluarkan lagu |
| Ketuk ikon jam di puncak beranda | [Terakhir diputar](#terakhir-diputar) |
| Ketuk kaca pembesar di beranda | Cari lagu dari judul, artis, atau album. Cukup sebagian kata, spasi boleh dilewat, dan salah ketik satu huruf pun lagunya tetap ketemu. Tahan tombol hapus untuk mengosongkan |
| Ketuk atau geser teks yang sedang diketik | Ketuk untuk memperbaiki huruf di tengah. Geser untuk melihat awal teks yang panjang |
| Ketuk papan volume yang muncul, atau `•••` → Volume di layar putar atau lirik | Buka halaman volume: geser untuk mengubahnya, atau ketuk − dan + untuk satu angka. Tahan − atau + supaya terus berjalan |
| Tekan tombol volume sekali, dua kali, atau tahan | [Volume](#volume) atau ganti lagu, sesuai pilihanmu di Settings milik Disc |
| Tombol putar | Putar atau jeda, juga saat layar mati |
| Tombol di headphone Bluetooth | [Putar, jeda, dan ganti lagu](#tombol-di-headphone), juga saat layar mati |
| Tekan tombol daya saat layar menyala | Layar mati, musik tetap berjalan |
| Tekan tombol daya atau sentuh layar yang sudah mati | Layar menyala dalam keadaan terkunci, supaya tidak terpencet di saku: [jam dan tanggal](#timer-tidur-layar-dan-baterai), lalu sampul, judul, dan cincin tipis yang menunjukkan jalannya lagu. **Geser ke atas** untuk membuka. Kalau didiamkan, layar mati lagi dan setelah itu hanya tombol daya yang menyalakannya. Lamanya bisa diatur, atau kuncinya dimatikan, di **Pengaturan → Layar & kunci** |
| Tahan tombol daya 3 detik | Keluar ke player bawaan |

### Tombol di headphone
Tombol di headphone Bluetooth memutar, menjeda, dan mengganti lagu, juga selagi Disc ada di saku. Tidak ada yang perlu diatur. Dua kali tekan dan tiga kali tekan mengikuti headphone-nya; di kebanyakan headphone artinya lagu berikutnya dan sebelumnya. Yang diberitahukan Rimakata ke headphone hanya apakah musik sedang berjalan, tanpa judul lagu.

### Volume
Volume berjalan dari 0 sampai 100, satu angka tiap tekan; dua tekanan cepat dihitung dua. Di colokan headphone dan USB, satu angka berarti sekitar 0,6 dB. Volume colokan, Bluetooth, dan USB diingat sendiri-sendiri.

- **Ingin menahan tombol supaya volumenya terus berjalan?** Di Disc, buka **Settings → System settings → Custom volume settings → Long press**, lalu pilih **Adjust volume**.
- **Muncul "Batas volume Disc"?** Itu batas volume maksimum dari Settings milik Disc. Angkanya bisa berbeda, karena skala Disc sampai 120 dan skala Rimakata sampai 100. Batas 100 di Disc, misalnya, menjadi 83 di sini.
- **Setelah pembaruan dari 1.3.0 atau sebelumnya,** angka volume colokan bisa berubah sekali, misalnya dari 40 menjadi 43. Kerasnya sama; hanya skalanya yang dibuat merata.

## Yang diambil dari setelan Disc
| Setelan di Disc | Di Rimakata |
|---|---|
| Wi-Fi | Jaringan yang tersimpan di Disc langsung dipakai, tanpa mengetik sandi lagi |
| Bluetooth | Headphone yang sudah dipasangkan di Disc muncul di **Pengaturan → Bluetooth** begitu Bluetooth dinyalakan di sana. Yang terakhir dipakai disambungkan sendiri |
| Equalizer | Kurva EQ yang aktif diterapkan juga. Bisa diganti khusus di Rimakata lewat **••• → Equalizer**, [untuk tiap headphone](#suara-untuk-tiap-headphone), tanpa mengubah Disc. Preset bertanda **Mirip** memakai kurva buatan Rimakata |
| Balance, filter DAC, DRE, volume maksimum | Diikuti |
| Fungsi tombol volume | Diikuti |
| Mati otomatis (**Auto Power-off**) | Diikuti: kalau selama itu tidak ada lagu yang berjalan dan Disc tidak disentuh, Disc mati |
| Bahasa | Diikuti; bahasa yang belum ada memakai Inggris |
| Favorit dan playlist | Favorit masuk ke **Disukai**, playlist muncul bertanda **Disc** |

Rimakata hanya membaca setelan itu dan tidak pernah mengubahnya. Sebagian besar hasil bacaannya terlihat di **Pengaturan → Disc & bantuan → Setelan dari Disc**. Ubah setelan di Settings milik Disc, lalu buka lagi Rimakata. Satu pengecualian: headphone baru yang dipasangkan lewat Rimakata bisa ikut tersimpan di Disc.

![Bluetooth, setelan dari Disc, dan pengatur waktu lirik](docs/gambar/disc.png)

### Mode Disc
| Mode Disc | Rimakata |
|---|---|
| **Pure Music** | Pakai mode ini |
| Storage | Tidak bisa dibuka, karena kartu sedang dipakai komputer |
| USB Audio | Suara dikirim ke DAC atau DAP di Type-C, lihat [USB Audio](#usb-audio). Sudah bersuara di AkLIAM PD6 |
| USB DAC, AirPlay, penerima Bluetooth | Fungsi itu milik player bawaan dan tidak ada di Rimakata. Kembalikan ke Pure Music dulu. Belum diuji |

### USB Audio
Disc bisa mengirim suara digital lewat Type-C ke alat lain: DAC (pengubah suara digital, biasanya dengan colokan headphone) atau DAP (pemutar musik). Rimakata mengikuti mode yang dipilih di Disc:
1. Di Disc, pilih mode **USB Audio**. Di alat penerima, pilih mode USB DAC, lalu sambungkan kabelnya.
2. Putar satu lagu dari player bawaan sampai terdengar di alat penerima.
3. Tanpa mencabut kabel, buka Rimakata. Nama DAC muncul di **Pengaturan → USB Audio**.

Volume USB terpisah dan mulai dari 25. Untuk mengirim suara tanpa diubah, **kecilkan dulu volume DAC sampai hampir nol**, naikkan volume Rimakata ke 100, matikan equalizer, pastikan **Balance** di Disc berada di tengah, lalu atur kerasnya dari DAC. ReplayGain tetap diterapkan pada lagu yang punya tag-nya, dan terlihat di Info lagu. Batas volume maksimum di Disc tidak berlaku untuk USB. Kalau kabel dicabut, lagu dijeda. Selama DAC terpasang, baterai Disc tidak terisi, karena kabelnya dipakai untuk memberi daya ke DAC. Untuk mengisi, cabut DAC, lalu pilih **Pengaturan → Isi baterai**.

### Jaga telinga
Rimakata tidak bisa mengukur keras suara di telinga, karena volume DAC dan kepekaan headphone tidak terlihat dari Disc. Yang dijaga:
- **Volume USB:** di atas 40, Rimakata bertanya dulu apakah volume DAC sudah dikecilkan. Pertanyaan ini muncul lagi setiap kali DAC disambungkan, dan volume ditahan di 40 sampai dijawab.
- **Awal yang pelan:** saat DAC baru tersambung, suara naik bertahap dari senyap.
- **Istirahat:** setelah 60 menit mendengarkan muncul pengingat. Jeda 5 menit memulai hitungan dari awal. Kalau layar mati, pengingat muncul saat layar dinyalakan.

Pertanyaan volume dan pengingat bisa dimatikan di **Pengaturan → Suara → Jaga telinga**. Untuk colokan headphone dan Bluetooth, batas volume maksimum di Disc tetap berlaku.

## Lirik
Rimakata memakai lirik pertama yang tersedia, dengan urutan ini:
1. file yang kamu pilih sendiri
2. file `.lrc` di samping lagu dengan nama yang sama (`Lagu.flac` dan `Lagu.lrc`)
3. lirik di dalam file lagu
4. [LRCLIB](https://lrclib.net), lewat Wi-Fi Disc
5. sumber cadangan, kalau kamu menyalakannya

Judul, artis, dan durasi (selisih kurang dari 3 detik) harus cocok. Kalau meragukan, lirik tidak ditampilkan, jadi lagu dengan tag yang rapi paling mudah ditemukan. Lirik yang diunduh disimpan sebagai `.lrc` di samping lagu, sehingga berikutnya tidak perlu Wi-Fi. File yang sudah ada tidak pernah ditimpa.

### Terjemahan lirik
Terjemahannya tampil kecil di bawah tiap baris, dan bisa datang dari dua tempat:
- **File liriknya sendiri.** Banyak file `.lrc` memuat dua bahasa: tiap baris ditulis dua kali dengan waktu yang sama, aslinya dulu, lalu terjemahannya. Ini tidak butuh internet.
- **Internet, kalau kamu mengizinkannya.** Di layar lirik, ketuk **••• → Terjemahan lirik**, baca apa yang akan terjadi, lalu pilih **Pakai**. Liriknya diterjemahkan [MyMemory](https://mymemory.translated.net) ke bahasa menu Rimakata.

![Izin terjemahan online, hasilnya di bawah tiap baris, dan sisa jatahnya di Pengaturan](docs/gambar/terjemah-online.png)

Terjemahan lewat internet **terbatas**:
- **Sekitar 7 lagu sehari.** MyMemory memberi 5.000 huruf sehari tanpa akun. Sisanya terlihat di **Pengaturan → Lirik & internet → Terjemahan online**. Kalau habis, liriknya tetap tampil seperti biasa, dan jatah baru datang paling lama 24 jam kemudian.
- **Jatahnya dihemat.** Lagu yang sudah diterjemahkan disimpan di Disc, jadi berikutnya tampil tanpa Wi-Fi dan tanpa memakai jatah. Lagu yang dikenali sudah berbahasa sama dengan menu tidak dikirim, begitu juga lagu yang cuma kamu lewati.
- **Hasil mesin.** Lirik penuh kiasan, jadi artinya bisa keliru.
- **Liriknya dikirim ke MyMemory dan disimpan di sana.** Karena itu pilihan ini mati sejak awal; lihat [privasi](docs/privasi.md#terjemahan-online).

Mau menyembunyikan semua terjemahan? Matikan di menu yang sama, atau di **Pengaturan → Tampilan**.

![Terjemahan dari file lirik, baris yang panjang, dan terjemahan yang dimatikan](docs/gambar/terjemahan.png)

### Lirik tanpa waktu
**Tanpa waktu, geser sendiri** di atas lirik berarti yang ada baru kata-katanya, tanpa catatan kapan tiap baris dinyanyikan. Lirik seperti itu tidak bergerak sendiri. Ketuk ikon putar ulang di kiri bawah untuk mencari yang sinkron. **Instrumental** berarti lagu itu tercatat memang tidak berlirik.

![Lirik tanpa waktu, halaman Lirik & internet, dan izin Sumber cadangan](docs/gambar/sumber.png)

### Unduh banyak lirik sekaligus
Buka album, artis, folder, playlist, atau **Lagu**, ketuk `•••` di atas daftarnya, lalu **Unduh lirik** dan **Mulai**. Untuk seluruh koleksi, ada juga di **Pengaturan → Lirik & internet → Unduh lirik semua lagu**. Setelah itu liriknya ada di kartu, jadi bisa dibaca di jalan tanpa Wi-Fi.

- **Yang sudah punya lirik sinkron dilewati**, dan itu diperiksa dulu tanpa menyalakan Wi-Fi.
- **Musiknya tetap jalan, halamannya boleh ditinggal.** Kalau sudah selesai, muncul pemberitahuan.
- **Koleksi besar butuh waktu**, karena lagunya ditanyakan satu per satu supaya LRCLIB, layanan gratis, tidak terbebani. Boleh dihentikan kapan saja; yang sudah diunduh tetap tersimpan, dan lain kali dilewati.
- **Wi-Fi menyala selama itu**, jadi baterai lebih cepat berkurang. Untuk banyak lagu, sambungkan pengisi daya.

![Unduh lirik, sedang berjalan, dan hasilnya](docs/gambar/unduh.png)

### Sumber cadangan
Banyak lagu yang tidak ditemukan? Nyalakan **Pengaturan → Lirik & internet → Sumber cadangan**. Lagu yang lirik sinkronnya tidak didapat dari LRCLIB lalu dicari lewat [LRCMux](https://github.com/f1nniboy/lrcmux), yang mencarinya di Deezer, KuGou, YouTube Music, Genius, dan NetEase. Pilihan ini mati sejak awal, karena:
- **Waktunya bisa meleset.** LRCMux memberi tahu judul dan durasi lagu yang dikenalinya, bukan milik lirik yang ditemukannya. Geser dengan ikon pengatur kalau perlu.
- **Datanya pergi ke pihak lain**, yang tidak menyebutkan siapa pengelolanya. Yang dikirim sama dengan yang dikirim ke LRCLIB, lihat [halaman privasi](docs/privasi.md#sumber-cadangan).

Genius dan YouTube tidak dihubungi langsung. API resmi Genius tidak memberi teks lirik, dan API resmi YouTube hanya mengizinkan [mengunduh teks dari video yang boleh kamu sunting](https://developers.google.com/youtube/v3/docs/captions/download). Perbandingan semua sumber yang diperiksa ada di [catatan pengembangan](docs/catatan-pengembangan.md#sumber-lirik-lain).

Lirik terlalu cepat atau lambat? Ketuk ikon pengatur di kiri bawah layar lirik, lalu − atau +. Hanya liriknya yang bergeser, musik tetap berjalan, dan pilihannya diingat untuk lagu itu. Lewat Bluetooth, liriknya bisa mendahului suara di semua lagu: ketuk tulisan **Untuk lagu ini** di atas sampai menjadi **Untuk headphone ini**, lalu geser per 0,1 detik. Cukup sekali untuk tiap headphone. Mengetuk sebuah baris memindahkan lagu ke baris itu.

### Wi-Fi
Jaringan yang sudah tersimpan di Disc dipakai langsung. Jaringan lain bisa ditambahkan di Rimakata. Bila lebih mudah mengetik di PC, buat `apps/rimakata/wifi.txt`: baris pertama nama Wi-Fi, baris kedua sandinya. File itu dihapus begitu Rimakata dibuka, juga kalau isinya tidak bisa dipakai.

Wi-Fi hanya menyala saat mencari atau mengunduh lirik, memilih jaringan, atau mengecek pembaruan, termasuk untuk **Kabar versi baru** kalau kamu menyalakannya. Untuk lirik, yang dikirim hanya judul, artis, album, dan durasi lagu yang diputar dan sampai 5 lagu berikutnya di antrean, atau semua lagu yang kamu minta lewat **Unduh lirik**, serta nama dan versi aplikasi. Mau tanpa internet sama sekali? Matikan **Pengaturan → Lirik & internet → Lirik online**, dan jangan mengetuk **Cek pembaruan**. Jaringan khusus WPA3 dan Wi-Fi kantor yang meminta nama pengguna belum didukung.

## Privasi
Rimakata tidak punya akun, iklan, atau pelacakan. Sandi Wi-Fi dibaca dari Disc hanya untuk menyambung, tidak pernah dikirim, dan salinan sementaranya hanya ada di RAM. Di **Pengaturan → Lirik & internet** kamu memilih sendiri: **Lirik online** dan **Pakai Wi-Fi Disc** bisa ditolak, dan **Sumber cadangan** baru dipakai kalau kamu menyalakannya. GitHub hanya dihubungi saat kamu mengecek pembaruan, atau sekali sehari kalau kamu menyalakan **Kabar versi baru**. Daftar lengkap yang dibaca, disimpan, dan dikirim, beserta cara memeriksanya sendiri, ada di [docs/privasi.md](docs/privasi.md).

## Info lagu dan Bagikan
**••• → Info lagu** menampilkan yang biasa dicari audiophile: format dan resolusi (misalnya FLAC 24/96), bitrate, sample rate, bit depth, kanal, rasio kompresi, durasi, dan ukuran file. Untuk lagu yang sedang diputar ada juga sample rate yang dikirim ke DAC, dan apa saja yang mengubah suaranya (equalizer, crossfeed, ReplayGain, balance, volume USB, penggandaan sample rate, atau konversi dari DSD). Angkanya dibaca dari file lagu.

**••• → Bagikan** membuka layar bersih untuk difoto. Kartu lagu yang sedang diputar ikut berganti saat lagu berikutnya mulai; jeda dulu kalau ingin memotretnya dengan tenang. Geser ke samping untuk berpindah di antara tiga kartu:
- **Album:** sampul besar, judul, artis, album, dan resolusi lagu.
- **Info lagu:** tabel bitrate, sample rate, bit depth, dan lainnya.
- **Lirik:** potongan lirik di atas warna sampul, hanya untuk lagu yang sedang diputar. Geser naik atau turun untuk memilih baris. Lirik yang belum ada dicari dulu lewat Wi-Fi.

Dibuka dari layar lirik, kartu lirik tampil lebih dulu, mulai dari baris yang sedang dinyanyikan.

Layar tetap terang selama 3 menit. Ketuk untuk kembali.

## Mengatur urutan
Antrean dan playlist buatanmu bisa disusun dengan jari:
- **Antrean:** dari layar putar, buka antrean, lalu ketuk ikon dua panah di bawahnya.
- **Playlist:** buka playlist-nya, ketuk `•••` di atas daftar, lalu **Atur urutan**.

Tarik gagang di kanan sebuah lagu ke tempat barunya. Di dekat tepi atas atau bawah, daftarnya ikut bergulir. Ikon minus di kiri mengeluarkan lagu dari daftar, bukan dari kartu, dan **Urungkan** yang muncul lima detik mengembalikannya. Lagu yang sedang diputar bisa dipindah, tetapi tidak bisa dikeluarkan dari antrean. Playlist milik Disc hanya bisa dibaca, jadi urutannya tidak bisa diubah.

**Ganti nama** sebuah playlist ada di menu `•••` yang sama. Isi dan tempatnya di Terakhir diputar ikut pindah ke nama barunya.

## Urutan lagu dan album
Halaman **Album** dan **Lagu** bisa diurutkan. Ketuk tulisan kecil di bawah judulnya, misalnya **Nama**, lalu pilih:
- **Nama** atau **Judul:** menurut abjad, seperti sebelumnya.
- **Artis:** menurut nama artis, lalu albumnya.
- **Tahun:** yang paling baru dirilis di atas. Yang tidak punya tahun di tag-nya ada di bawah.
- **Terbaru:** yang terakhir disalin ke kartu di atas.

Pilihannya diingat untuk tiap halaman. Selagi digulir cepat di tepi kanan, yang tampil huruf pertamanya, atau tahunnya. Lagu yang diputar dari halaman **Lagu** berlanjut dalam urutan yang sedang tampil.

## Playlist yang terisi sendiri
Dua daftar di puncak halaman **Playlist** tidak perlu diurus:
- **Baru ditambahkan:** 100 lagu yang terakhir masuk ke kartu, yang terbaru di atas. Album yang disalin utuh tetap berurutan. Lagu yang hanya dipindah ke folder lain tidak dianggap baru.
- **Sering diputar:** 50 lagu yang paling sering kamu dengarkan. Sebuah lagu dihitung setelah setengahnya terdengar, atau empat menit kalau lagunya panjang. Yang dilewati tidak dihitung. Setelah banyak lagu, hitungan lama menyusut, jadi daftarnya mengikuti seleramu yang sekarang. Hitungannya hanya ada di Disc dan [tidak pernah dikirim](docs/privasi.md#yang-disimpan).

## Rangkuman bulanan
Buka **Playlist → Rangkuman bulanan** untuk melihat berapa jam kamu mendengarkan bulan ini, berapa lagu, serta tiga artis dan tiga lagu yang paling sering diputar. Ada dua kartu, tanpa tombol, jadi enak difoto untuk dibagikan: geser ke samping untuk berpindah, ketuk untuk kembali.
- **Mulai dihitung sejak 1.12.0,** dan disimpan sampai 13 bulan. Kalau sudah lebih dari satu bulan, daftarnya tampil dulu.
- **Hitungannya hanya ada di Disc,** tanpa judul lagu, dan [tidak pernah dikirim](docs/privasi.md#yang-disimpan).
- **"Belakangan ini"** berarti tanggalnya belum diketahui. Begitu Wi-Fi dipakai sekali, hitungannya masuk ke bulan yang benar.

![Rangkuman bulanan: jam mendengarkan, artis dan lagu teratas, dan daftar bulannya](docs/gambar/rangkuman.png)

## Folder
Lebih suka mencari lagu menurut susunan foldernya? Buka **Lagu**, lalu ketuk ikon folder di samping tombol putar. Folder tampil lebih dulu, lalu lagu di dalamnya.
- **Tombol putar dan acak** di puncak halaman memutar semuanya, juga yang ada di folder-folder di dalamnya.
- **Mengetuk sebuah lagu** memutar lagu-lagu di folder itu saja, mulai dari lagu yang diketuk.
- **••• → Buka folder** di menu sebuah lagu membawamu ke tempat filenya.

## Lagu panjang
Untuk konser, podcast, atau rekaman lain yang lebih dari 20 menit:
- **Mundur dan maju 15 detik:** dua tombol di samping tombol putar berganti menjadi lompatan 15 detik. Pindah lagu tetap bisa dengan menggeser layar.
- **Tempatnya diingat:** kalau lagu itu kamu pilih lagi, ia berlanjut dari tempat terakhir, dan tertulis "Dilanjutkan dari …". Ingin dari awal? Geser garis waktunya ke ujung kiri. Tempat dalam semenit pertama dan semenit terakhir tidak diingat.

## Terakhir diputar
Ikon jam di puncak beranda membuka 20 album, artis, playlist, folder, genre, atau pencarian yang terakhir kamu putar, yang terbaru di atas. Yang sedang berjalan diberi warna. Mengetuknya membuka halamannya, jadi kamu bisa meneruskan dari lagu mana pun. Yang sudah tidak ada di kartu tidak ditampilkan. Daftarnya hanya ada di Disc dan [tidak pernah dikirim](docs/privasi.md#yang-disimpan).

![Beranda, Terakhir diputar, dan menu sebuah album](docs/gambar/riwayat.png)

## Suara untuk tiap headphone
Equalizer dan [crossfeed](#crossfeed) diingat sendiri-sendiri untuk tiap headphone Bluetooth dan tiap DAC USB. Di puncak kedua halamannya tertulis untuk siapa pilihan itu, misalnya **Untuk Headphone Biru**. Ganti headphone, dan suaranya ikut berganti.
- **Headphone atau DAC yang belum pernah diatur** memakai pilihan untuk headphone kabel. Mengubah pilihan di sana tidak mengubah headphone yang sudah punya pilihan sendiri.
- **Colokan headphone punya satu pilihan** untuk semua headphone kabel, karena Disc tidak tahu headphone mana yang dicolokkan.

## Crossfeed
Di headphone, suara kiri hanya sampai ke telinga kiri. Di depan speaker, telinga kanan ikut mendengarnya, sedikit lebih pelan dan lebih lambat. Crossfeed menirukan itu untuk nada rendah dan tengah, jadi rekaman yang suaranya terpisah jauh, seperti banyak rekaman stereo tahun 1960-an, terasa lebih wajar dan tidak cepat melelahkan. Pilih **Ringan**, **Sedang**, atau **Kuat** di **Pengaturan → Suara → Crossfeed**. Awalnya mati, dan selama mati suaranya tidak disentuh. Untuk speaker, biarkan mati.

## DSD
File `.dsf` dan `.dff` dari DSD64 sampai DSD512 bisa diputar. Rimakata mengubahnya menjadi PCM 176,4 kHz 32 bit (192 kHz untuk keluarga 48 kHz), jadi volume, equalizer, dan crossfeed tetap bekerja, dan lagunya bisa dikirim ke DAC mana pun. Lewat Bluetooth, atau ke DAC yang tidak menerima 176,4 kHz, hasilnya 44,1 atau 48 kHz. Info lagu menuliskannya di baris **Konversi**.
- **Album konser tetap menyatu.** Lagu-lagu DSD yang bersambungan disambung tanpa jeda dan tanpa bunyi tik.
- **Volumenya mungkin terasa lebih pelan** daripada lagu lain. DSD memang direkam dengan ruang lebih, dan Rimakata tidak menaikkannya diam-diam.
- **DSD tidak dikirim mentah-mentah** ke DAC (DSD native atau DoP).
- **File `.dff` yang dimampatkan dengan DST** belum bisa diputar. Ubah dulu di komputer menjadi `.dsf`.

## Musik yang tidak terputus
- **Tanpa jeda antar lagu:** lagu berikutnya disiapkan sebelum lagu ini habis, jadi album live dan konser tersambung utuh. Ini berlaku untuk lagu dengan sample rate yang sama. Kalau berbeda, DAC harus diatur ulang dan ada jeda singkat.
- **Lanjut otomatis:** setelah lagu terakhir, musik berlanjut dengan lagu dari artis atau genre yang sama di kartumu, atau lagu lain kalau keduanya tidak ada. Matikan di **Pengaturan → Suara → Lanjut otomatis** kalau ingin musik berhenti di akhir daftar.

## Timer tidur, layar, dan baterai
- **Timer tidur:** **••• → Timer tidur** di layar putar. Pilih 15 sampai 90 menit, atau berhenti di akhir lagu. Selama terpasang, ikon bulan dan sisa menitnya tampil di puncak beranda dan layar putar. Kalau memakai menit, cincin tipis di tepi layar putar ikut menyusut. Suara mengecil dalam 12 detik terakhir, lalu lagu dijeda. Semenit kemudian Disc mati sepenuhnya, supaya baterainya tidak terbuang. Belum tidur? Tiap tombol atau sentuhan memberi semenit lagi; membuka kunci layar atau memutar lagu membatalkannya. Kalau layarnya menyala, "Sebentar lagi Disc mati" tampil 15 detik sebelumnya.
- **Mati otomatis:** kalau **Auto Power-off** di Settings milik Disc aktif, waktunya juga berlaku di Rimakata: Disc mati setelah selama itu tidak ada lagu yang berjalan dan tidak ada tombol atau sentuhan. Lagu dan posisinya tersimpan. Selama pengisi daya terpasang, Disc tetap menyala dengan layar mati.
- **Lama layar menyala:** **Pengaturan → Layar & kunci**. Layar mati setelah 15 detik sampai 5 menit tanpa sentuhan (awalnya 30 detik). Untuk lirik yang sedang berjalan ada pilihan sendiri, dari 30 detik sampai tidak mati sama sekali (awalnya 5 menit).
- **Layar kunci:** di halaman yang sama ada lama tampilnya (5 sampai 60 detik), dan apakah layar langsung terkunci begitu mati atau baru setelah 5 sampai 60 detik.
- **Jam dan tanggal di layar kunci** memakai format 24 jam, misalnya 21:45, dengan hari dan tanggal di bawahnya. Keduanya baru tampil setelah Wi-Fi dipakai sekali sejak Disc dinyalakan, untuk mencari lirik atau mengecek pembaruan. Jam Disc sendiri bisa kembali ke tahun 2020 begitu dinyalakan, jadi Rimakata membaca jam dari jawaban server. Tidak ada yang dihubungi hanya untuk jam, dan jam Disc tidak diubah. Selama jamnya belum diketahui, sampulnya yang tampil besar.
- **Latar lirik:** warna album, sampul yang diburamkan, hitam, atau salah satu dari delapan warna gelap. Buka dari **Pengaturan → Tampilan**, atau lewat `•••` di layar lirik.
- **Ukuran lirik:** Normal, Besar, atau Paling besar, di tempat yang sama dengan latarnya. Baris yang terlalu panjang untuk ukuran itu dikecilkan sendiri, supaya tetap terbaca sekaligus.
- **Huruf menu:** **Pengaturan → Tampilan → Huruf menu**, Normal atau Besar. Yang membesar semua daftar, menu, dan setelan. Layar putar tetap, dan lirik punya ukurannya sendiri.
- **Mode malam:** **Pengaturan → Tampilan → Mode malam** meredupkan layar supaya tidak menyilaukan di kamar yang gelap. Pilih **Menurut jam** (awalnya 21:00 sampai 06:00) atau **Selalu**. Saat pertama kali dinyalakan, layarnya langsung meredup di halaman **Kecerahan malam**, jadi kamu bisa memilih yang masih enak dibaca. **Menurut jam** baru bekerja setelah [jamnya diketahui](#timer-tidur-layar-dan-baterai). Kecerahan di Settings milik Disc tidak diubah, dan layarnya tidak pernah menjadi lebih terang daripada itu.
- **Warna menu:** **Pengaturan → Tampilan → Warna menu**, delapan pilihan. Layar putar tetap mengikuti warna sampul.
- **Baterai:** persennya tampil di puncak beranda dan layar putar, dengan peringatan di 20% dan 10%.
- **Pemakaian baterai:** **Pengaturan → Disc & bantuan → Baterai** juga menulis berapa persen yang dipakai tiap jam selama musik berjalan dan layarnya mati, dan berapa jam baterai penuh akan bertahan. Colokan, Bluetooth, dan USB dihitung sendiri-sendiri, dan angkanya muncul setelah sepuluh menit. Dengan itu kamu bisa membandingkannya dengan player bawaan.
- **Kesehatan baterai:** **Pengaturan → Disc & bantuan → Baterai** menampilkan suhu, arus, tegangan, dan kapasitas yang masih tersisa dibandingkan baterai baru (1.450 mAh). Kapasitas itu dihitung dari arus yang lewat, jadi baru muncul setelah baterai terisi atau terpakai 20% selagi Rimakata terbuka. Anggap sebagai perkiraan; angkanya bisa meleset beberapa persen.

## Penyimpanan
**Pengaturan → Disc & bantuan → Penyimpanan** menunjukkan sisa ruang kartu TF, berapa yang terpakai, dan berapa di antaranya musik. Cincin di tepi layar menggambarkannya. Di bawahnya ada sisa memori Disc sendiri. Sisa ruang kartu juga langsung terlihat di daftar **Disc & bantuan**.
- **Lainnya** adalah semua yang bukan lagu: lirik, sampul, aplikasi, file lain, dan sedikit ruang yang memang hilang karena cara kartu membagi tempatnya.
- **Angkanya lebih besar daripada di Windows?** Isinya sama. 1 GB di sini satu miliar byte, seperti yang tercetak di kartu. Windows menghitung 1.073.741.824 byte sebagai 1 GB, jadi kartu 128 GB ditulis sekitar 119 GB.

## Yang perlu diketahui
- **Format:** FLAC, MP3, WAV, M4A, AAC, OGG, Opus, APE, WMA, AIFF, dan [DSD](#dsd) (`.dsf`, `.dff`). Lagu WMA tampil dengan nama file dan foldernya, karena tag WMA belum dibaca.
- **Belum ada:** streaming. Pilihan gain tinggi atau rendah di Disc belum diikuti.
- **Playlist** disimpan sebagai file `.m3u8` di `apps/rimakata/playlist`. File `.m3u` dan `.m3u8` lain di kartu ikut tampil, tetapi tidak diubah.
- **Pencarian** hanya bisa diketik dengan huruf Latin. Huruf beraksen tetap ketemu: "beyonce" menemukan Beyoncé. Kalau tidak ada yang cocok, yang mirip ditampilkan: "semja" menemukan Senja.
- **ReplayGain** diterapkan bila tag-nya ada di lagu. Info lagu menunjukkannya.
- **Sampul:** JPEG sampai kira-kira 8.000 × 8.000 piksel bisa dipakai. PNG di atas kira-kira 1.500 × 1.500 piksel tidak dibuka, supaya memori Disc tidak habis; albumnya memakai gambar pengganti.
- **Mode aman:** kalau Rimakata terputus dalam menit pertamanya, pembukaan berikutnya tidak langsung memutar lagu dan tidak membaca sampul baru. Setelah satu menit berjalan baik, atau ditutup seperti biasa, semuanya kembali normal.
- **Bluetooth terputus:** lagu dijeda, tidak dilanjutkan lewat colokan headphone, lalu headphone dicoba disambungkan lagi selama beberapa menit. Kalau headphone yang sama kembali dalam dua menit, lagunya lanjut sendiri. Setelah lebih lama, atau kalau kamu yang menjeda lagunya atau melepas headphone-nya, tekan putar. Kalau layar sedang mati, pemberitahuannya muncul saat layar dinyalakan.
- **Membuka Rimakata dengan headphone Bluetooth:** lagu yang sedang diputar menunggu sampai headphone tersambung, jadi awalnya tidak terlewat. Selama itu tertulis "Menunggu headphone…". Kalau headphone tidak menjawab, lagu berlanjut lewat colokan. Tekan putar kalau tidak mau menunggu.
- **Saat dibuka,** logo Rimakata tampil dulu. Garis di sekelilingnya menyala satu per satu sampai halaman pertama siap. Sebelum logo itu muncul, Disc sedang menutup player bawaan; bagian itu tidak bisa dipercepat dari Rimakata.
- **Player bawaan berhenti** selama Rimakata terbuka dan kembali saat Rimakata ditutup. Ini aturan firmware: hanya satu yang bisa memakai layar dan suara. Untuk kembali, tahan tombol daya 3 detik atau pilih **Pengaturan → Keluar ke player Disc**.
- **Melanjutkan:** lagu dan posisi terakhir diingat saat aplikasi dibuka lagi. Antreannya disusun ulang dari album, folder, atau playlist yang sama, dan urutan acaknya tetap. Antrean yang kamu ubah sendiri, dengan **Putar setelah ini** atau **Atur urutan**, disimpan apa adanya. Lagu yang ditambahkan **Lanjut otomatis** ke antrean yang tidak kamu ubah tidak ikut.
- **Mengisi baterai:** selama Rimakata terbuka, Rimakata yang mengatur pengisian, dengan perintah yang sama seperti firmware. Petir di ikon baterai berarti pengisi daya terpasang:
  - **Isi hijau:** baterai sedang terisi.
  - **Isi putih:** pengisian ditahan. Batas 80% aktif di Settings milik Disc dan sudah tercapai ("Pengisian dibatasi 80%"), atau baterai di atas 55 °C atau di bawah 0 °C ("Pengisian ditunda: suhu"). Untuk mengisi sampai penuh, matikan batas itu di Settings milik Disc.
- **Mengisi di mode USB Audio:** cabut DAC, lalu pilih **Pengaturan → Isi baterai**. Untuk memakai DAC lagi, cabut pengisi daya, keluar dari Rimakata, putar lagu dari player bawaan sampai terdengar di DAC, lalu buka Rimakata lagi. Kembalinya DAC ini belum dicoba di Disc.
- **Hemat baterai:** layar redup, lalu mati sendiri setelah 30 detik, atau 5 menit di layar lirik. Saat mengetik, paling cepat semenit. Lamanya bisa diganti di **Pengaturan → Layar & kunci**. Sekitar semenit setelah layar mati sendiri, layar sentuh ikut tidur; nyalakan dengan tombol daya.
- **Bahasa:** mengikuti Disc bila terbaca. Disc tidak punya bahasa Indonesia, jadi Rimakata terbuka dalam bahasa Inggris; ganti di **Settings → Appearance → Language**. Pilihannya Indonesia, Inggris, Mandarin sederhana, dan Mandarin tradisional.

## Yang perlu dipastikan di Disc
Pada pemakaian pertama, mulai dengan volume rendah dan periksa:
- [x] aplikasi terpasang, terbuka, dan sentuhan bekerja
- [x] lagu terputar, Wi-Fi tersambung, dan lirik muncul (1.0.1)
- [x] terbuka tanpa memulai ulang Disc (1.1.1 sampai 1.1.6, 3 sampai 20 menit)
- [x] headphone Bluetooth tersambung dan bersuara (1.1.3)
- [x] DAC atau DAP di Type-C muncul dan bersuara di mode USB Audio (AkLIAM PD6), sampai 192 kHz (1.5.0)
- [x] halaman volume dengan penggeser (1.1.7)
- [x] di mode USB Audio, baterai terisi lewat **Isi baterai** selama Rimakata terbuka (1.2.0)
- [x] pencarian menemukan lagu (1.2.0)
- [x] headphone Bluetooth tersambung dalam 2 sampai 3 detik setelah Bluetooth menyala; sebelumnya sekitar 27 detik (1.3.0)
- [x] sentuhan pada layar yang mati hanya menampilkan layar kunci (1.3.0)
- [x] di mode Pure Music, baterai terisi begitu pengisi daya dipasang (1.3.0)
- [x] lagu berikutnya mulai tanpa jeda (1.2.1 lewat USB Audio, 1.3.0 lewat Bluetooth)
- [x] pindah lagu dan melompat lewat Bluetooth tidak lagi diikuti senyap 2 detik, selama sample rate lagunya sama (1.4.0)
- [x] logo muncul 0,06 detik setelah Rimakata dibuka, dan halaman pertama setelah 0,2 detik (1.5.0)
- [x] tombol daya menampilkan layar kunci, dan geser ke atas membukanya (1.5.0)
- [x] Bluetooth menyala dalam 8 detik; sebelumnya 12 (1.5.0)
- [x] volume baru langsung terdengar lewat USB, tidak lagi menunggu suara yang sudah dikirim (1.5.0)
- [x] kesehatan baterai terhitung setelah terpakai 20% (1.5.0)
- [x] **Cek pembaruan** menemukan versi baru di GitHub, dan **Perbarui** memasangnya dalam 8 detik, lalu Rimakata terbuka lagi (dari 1.6.1 ke 1.8.0)
- [x] **Unduh lirik** menyelesaikan 653 lagu selagi musik berjalan lewat Bluetooth, lalu Wi-Fi mati lagi (1.8.0)
- [x] headphone yang sempat putus tersambung lagi sendiri setelah 8 detik (1.8.0)
- [ ] headphone Bluetooth tidak putus selama lirik diunduh. Di 1.8.0 itu terjadi sekali dalam 12 menit; belum diketahui apakah karena Wi-Fi-nya
- [x] tombol di headphone Bluetooth memutar, menjeda, dan memilih lagu berikutnya (1.12.0)
- [x] jeda pendek lewat Bluetooth tidak lagi diikuti senyap 2 detik (1.4.0)
- [ ] tombol di headphone juga bekerja saat layar mati, dan untuk lagu sebelumnya (1.12.0)
- [ ] terjemahan online muncul beberapa detik setelah lirik lagunya dibuka, dan sisa jatahnya terlihat di Pengaturan (1.12.2)
- [ ] berpindah ke headphone lain di tengah lagu: lagunya menunggu, lalu lanjut di sana (1.12.1)
- [ ] lirik dua bahasa tampil dengan terjemahan di bawah barisnya (1.12.1)
- [ ] ketukan ganda di baris Bluetooth hanya mematikan atau menyalakan sekali (1.12.1)
- [ ] pemakaian baterai muncul setelah sepuluh menit musik dengan layar mati, dan angkanya masuk akal (1.12.0)
- [ ] **Rangkuman bulanan** terisi setelah beberapa lagu, di bulan yang benar (1.12.0)
- [ ] **Kabar versi baru** memunculkan titik di ikon roda gigi begitu versi berikutnya terbit (1.12.0)
- [ ] semua setelan mudah ditemukan di susunan Pengaturan yang baru (1.12.0)
- [ ] tombol huruf QWERTY kena di huruf yang dimaksud, dan teks yang diketik mudah digeser (1.11.0)
- [ ] mode malam nyaman di kamar gelap, dan kecerahan biasa kembali setelah Rimakata ditutup (1.10.0)
- [ ] daftar bergulir halus, dan guliran cepat terasa wajar (1.10.0)
- [ ] huruf menu yang besar muat di semua halaman (1.10.0)
- [ ] tahun di daftar album cocok dengan tag lagunya (1.10.0)
- [ ] jam 24 jam dan tanggal di layar kunci tampil dan benar setelah Wi-Fi dipakai untuk lirik atau **Cek pembaruan** (1.9.0)
- [ ] **Pengaturan → Disc & bantuan → Penyimpanan** cocok dengan kartunya, dan muncul dalam beberapa detik (1.9.0)
- [ ] equalizer dan crossfeed berganti sendiri saat headphone diganti (1.9.0)
- [ ] musik lanjut sendiri setelah headphone Bluetooth sempat putus, kurang dari dua menit (1.9.0)
- [ ] **Terakhir diputar** memuat yang baru saja diputar, dan mengetuknya membuka halamannya (1.9.0)
- [ ] satu album penuh masuk ke antrean lewat **Putar setelah ini**, dan ke playlist lewat **Tambah ke playlist** (1.9.0)
- [ ] gagang di **Atur urutan** mudah dipegang jari, dan antrean yang diubah masih sama setelah Rimakata dibuka lagi (1.8.0)
- [ ] lagu DSD bersuara lewat colokan, Bluetooth, dan USB, tanpa terputus-putus dan tanpa Disc terasa panas (1.7.0)
- [ ] crossfeed terdengar wajar di ketiga kekuatannya, dan menggantinya tidak menimbulkan bunyi tik (1.7.0)
- [ ] lagu yang lebih dari 20 menit berlanjut dari tempat terakhir, dan tombol 15 detiknya cepat ditanggapi (1.7.0)
- [ ] folder di kartu tampil lengkap, dan tombol putarnya memutar semua isinya (1.7.0)
- [ ] urutan acak tetap sama setelah Rimakata ditutup dan dibuka lagi (1.7.0)
- [ ] lagu yang baru disalin ada di puncak **Baru ditambahkan**, dan **Sering diputar** terisi setelah lagunya didengarkan (1.6.1)
- [ ] lirik mudah dibaca di ketiga ukuran, tanpa kata yang terpotong (1.6.1)
- [ ] pindah lagu selagi lirik dicari sama cepatnya dengan biasanya (1.5.1)
- [ ] semenit setelah timer tidur habis, Disc mati dan layarnya tetap gelap (1.5.1)
- [ ] Disc mati sendiri setelah waktu **Auto Power-off** di Settings milik Disc, kalau tidak ada lagu yang berjalan (1.5.1)
- [ ] volume berubah satu angka tiap tekan, juga saat ditekan cepat (1.4.0)
- [ ] lama layar menyala, layar kunci, dan latar lirik mengikuti pilihan di **Pengaturan** (1.4.0)
- [ ] lirik tanpa waktu tampil dan bisa digeser, dan sumber cadangan menemukan lagu yang tidak ada di LRCLIB (1.4.0)
- [ ] petir di ikon baterai muncul begitu pengisi daya dipasang, dan hilang begitu dicabut (1.2.1)
- [ ] DAC kembali terbaca setelah **Isi baterai** dan Rimakata dibuka lagi
- [ ] pertanyaan volume muncul di atas 40, dan suara USB naik pelan saat DAC tersambung
- [ ] musik berlanjut sendiri setelah lagu terakhir
- [ ] timer tidur menjeda lagu, dan volume kembali seperti semula
- [ ] suara tetap ada setelah memajukan lagu dan setelah menggeser waktu lirik
- [ ] geser kiri dan kanan di layar lirik mengganti lagu
- [ ] geser ke kanan dari tepi kiri kembali, dan tidak tertukar dengan ganti lagu
- [ ] **Pengaturan → Disc & bantuan → Setelan dari Disc** sama dengan isi Settings di Disc
- [ ] favorit dan playlist dari Disc muncul
- [ ] equalizer terdengar sama dengan di player bawaan
- [ ] Wi-Fi yang tersimpan di Disc langsung terpakai
- [ ] lirik tepat waktu lewat Bluetooth
- [ ] baterai lebih awet atau setidaknya setara dengan player bawaan
- [ ] player bawaan, Wi-Fi, dan Bluetooth kembali normal setelah Rimakata ditutup

Ada yang tidak sesuai? Lihat `apps/rimakata/laporan.txt` di kartu TF. Laporan itu tersimpan sendiri saat lagu atau suara gagal. Untuk masalah lain, buka **Pengaturan → Disc & bantuan → Cek perangkat**, tekan dan tahan tombol putar dan kedua tombol volume satu per satu, lalu ketuk **Simpan laporan**. Jangan menahan tombol daya, karena itu menutup Rimakata. Isinya memuat nama file lagu yang terakhir diputar dan langkah-langkah terakhir aplikasi, tetapi tidak nama Wi-Fi maupun sandi.

## Membangun sendiri
Di Linux atau WSL2 (Ubuntu, x86_64):

```sh
tools/siapkan.sh               # unduh SDK dan bahan lain ke ~/rimakata-dev
make -j8 package               # hasil di dist/apps/rimakata
bash tools/periksa.sh semua    # semua pengujian di PC
bash tools/periksa.sh mips     # periksa biner, dan jalankan kode inti serta pemutar sebagai kode MIPS
```

`bash tools/periksa.sh` tanpa apa-apa menyebut pemeriksaan lainnya. Paketnya selalu sama untuk kode yang sama; bandingkan dengan [dist/SHA256SUMS](dist/SHA256SUMS). `make package` juga memperbarui `dist/terbaru`, daftar isi rilis yang dibaca **Cek pembaruan**. Menandatanganinya butuh kunci pribadi, yang tidak ada di repositori ini; tanpa kunci itu daftarnya dibiarkan, dan paketnya tetap bisa dipasang dari kartu. Yang ingin ikut mengubah mulai dari [docs/fitur.md](docs/fitur.md): file dan uji tiap fitur. Rancangannya ada di [docs/rancangan.md](docs/rancangan.md), dan perjalanan pengerjaannya di [docs/catatan-pengembangan.md](docs/catatan-pengembangan.md).

## Tambahan di fork ini

Di atas 1.12.2, fork ini menambah:

- **Bintang lagu** (1–5) di menu lagu, dan dua daftar yang terisi sendiri di halaman Playlist: **Berbintang** (≥4 bintang) dan **Lama tak diputar** (30 hari). Bintang tampil di kanan baris lagu.
- **`dimainkan.csv`** di folder data: satu baris untuk tiap lagu yang terhitung, dengan waktunya, untuk diolah di komputer. Isinya tidak pernah dibaca balik oleh Rimakata.
- **Rangkuman setahun** di puncak halaman bulanan, bila ada lebih dari satu bulan di tahun itu.
- **Kurva equalizer dari kartu**: taruh `ParametricEQ.txt` atau `GraphicEQ.txt` dari AutoEQ di folder `eq/` pada kartu; kurvanya muncul di halaman Equalizer dengan tanda **Dari kartu**.
- **ReplayGain** mengikuti setelan Disc sekali saat pertama dipakai (`SYS_REPLAY_GAIN`: mati, lagu, atau album — mode album hanya memakai gain lagu, karena firmware tidak memberi gain album), bisa dimatikan sendiri, dan ada **tingkat suara** −12…+12 dB untuk semua lagu (Pengaturan → Suara).
- **Lirik per kata** (karaoke) bila filenya memuat `<mm:ss.xx>`: kata yang sudah dinyanyikan putih, yang belum abu-abu. Hanya untuk baris yang muat satu baris.
- **Offset lirik bisa ditulis balik** ke `.lrc` di samping lagu, dari menu `•••` di layar lirik.
- **`.m3u` dari kartu** bisa dijadikan playlist sendiri (Disc & bantuan → Impor .m3u), dan playlist sendiri bisa diekspor sebagai `.m3u` ke folder musik.
- **Cadangan**: satu file `rimakata-cadangan.rkb` di folder musik berisi setelan, hitungan putar, bulan, bintang, offset, dan antrean; bisa dipulihkan dari halaman yang sama.
- **ListenBrainz**: taruh token di `apps/rimakata/listenbrainz.txt` (baris pertama); lagu yang terdengar dikirim saat Wi-Fi memang menyala untuk keperluan lain.
- **Kodek Bluetooth** (SBC, AAC, …) tampil di baris headphone yang tersambung, bila BlueZ atau BlueALSA menyebutkannya.
- **Kanal pembaruan** mengikuti `FORK` di Makefile. Bawaan `devarify/rimakata`; `make FORK=akun/repo` mencari rilis di sana. Hanya rilis yang ditandatangani dengan kunci yang pasangan publiknya ada di `assets/pembaruan.pub` yang mau dipasang.

## Lisensi
Kode Rimakata berlisensi [MIT](LICENSE). Karya pihak lain yang dipakai tetap mengikuti lisensinya masing-masing, lihat [LISENSI.txt](LISENSI.txt). `libdisc_hw.so.1` disertakan sesuai petunjuk [SDK Snowsky Disc](https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application) untuk aplikasi yang dibagikan; SDK itu sendiri belum mencantumkan lisensi. Rimakata bukan produk resmi FiiO.

Terima kasih kepada [Disc Albums](https://github.com/pipe-code/disc-albums) (MIT), yang catatannya menjelaskan cara decoder dan tombol Disc bekerja. Kodenya tidak dipakai di sini.
