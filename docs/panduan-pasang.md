# Cara memasang Rimakata di Snowsky Disc

Rimakata adalah pemutar musik dengan lirik berjalan. Aplikasinya disimpan di kartu TF dan firmware Disc tidak diubah.

![Beranda, layar putar, dan lirik](gambar/layar.png)

> **Versi 1.12.5.** Memutar lagu, lirik lewat Wi-Fi, unduh banyak lirik sekaligus, headphone Bluetooth yang menyambung ulang sendiri, USB Audio, pengisian baterai, pencarian, lagu tanpa jeda, kunci layar, pembukaan yang cepat, dan memperbarui langsung dari Disc sudah berjalan di Disc sungguhan. Fitur yang lebih baru sebagian baru lulus di simulator; [daftarnya ada di sini](../README.md#yang-perlu-dipastikan-di-disc). Cadangkan isi kartu TF dulu, dan mulai mendengarkan dengan volume rendah. Aplikasi pihak ketiga di Disc berjalan dengan akses penuh ke sistem, jadi pasang hanya dari sumber yang kamu percaya. Jangan memakai 1.1.0, karena Disc bisa memulai ulang.

## Siapkan
- Snowsky Disc dengan firmware terbaru. Pastikan ada menu **Settings → App management**. Kalau belum ada, [perbarui firmware](https://www.fiio.com/newsinfo/1111807.html) dulu. Aplikasi sejenis, Disc Albums, meminta V2.73 ke atas.
- Kartu TF berformat FAT32 atau exFAT, berisi lagumu.
- Komputer dan pembaca kartu.

## 1. Salin ke kartu TF
1. Unduh **[rimakata.zip](https://github.com/devarify/rimakata/releases/latest/download/rimakata.zip)**, atau [dari sini](https://github.com/devarify/rimakata/raw/main/dist/rimakata.zip) kalau tautan itu tidak terbuka. Isinya sama. Jangan memakai tombol **Code → Download ZIP** atau file **Source code** di GitHub, karena isinya kode sumber.
2. Ekstrak di komputer, lalu buka foldernya sampai terlihat folder `apps`.
3. Salin folder `apps` itu ke bagian paling luar kartu TF. Kalau kartu sudah punya folder `apps`, gabungkan saja.
4. Keluarkan kartu dengan aman (*eject*) dari komputer.

Susunannya harus seperti ini:

```text
Kartu TF
├── apps
│   └── rimakata
│       ├── app.json
│       ├── bt.sh
│       ├── icon.png
│       ├── libdisc_hw.so.1
│       ├── LISENSI.txt
│       ├── rimakata
│       └── wifi.sh
└── (lagu-lagumu)
```

## 2. Pasang di Disc
1. Masukkan kartu TF, lalu nyalakan Disc. Kalau kartunya diisi lewat kabel USB, keluar dulu dari mode Storage.
2. Di layar utama, buka **Browse files**.
3. Masuk ke `apps`, lalu `rimakata`.
4. Ketuk `app.json`. Saat muncul "Install this app?", pilih **OK**.
5. Setelah muncul "App installed", ketuk **OK**. Kembali ke layar utama, geser sampai terlihat **Rimakata**, lalu ketuk. Logonya tampil selama aplikasinya disiapkan.

Pemasangan cukup sekali. Kartu TF harus tetap terpasang karena aplikasinya ada di sana. Saat pertama dibuka, Rimakata membaca semua lagu di kartu, jadi tunggu sampai koleksinya muncul.

**Ganti ke bahasa Indonesia.** Disc tidak punya pilihan bahasa Indonesia, jadi Rimakata terbuka dalam bahasa Inggris, atau Mandarin kalau Disc memakai Mandarin. Di beranda, ketuk ikon roda gigi, pilih **Appearance**, lalu **Language**, lalu **Indonesia**. Nama menu di halaman ini memakai bahasa Indonesia.

**Belum tahu cara memakainya?** Tiga gerakan utama diperagakan saat Rimakata pertama kali dibuka: ganti lagu, kembali, dan buka kunci. Halaman itu bisa dibuka lagi di **Pengaturan → Disc & bantuan → Cara pakai**.

![Cara pakai: ganti lagu, kembali, buka kunci, dan panel cepat](gambar/cara.png)

### Panduan resmi dari FiiO
FiiO menerbitkan **DISC Third-party Application Development and Installation Guide**, dalam bahasa Inggris dan bergambar: [buka di browser](https://view.officeapps.live.com/op/view.aspx?src=https%3A%2F%2Ffiio-firmware.fiio.net%2FDISC%2FDISC%2520Third-Party%2520App%2520Development%2520and%2520Installation%2520Guide.docx) atau [unduh file Word-nya](https://fiio-firmware.fiio.net/DISC/DISC%20Third-Party%20App%20Development%20and%20Installation%20Guide.docx). Langkah di halaman ini mengikuti panduan itu:

| Panduan resmi | Untuk Rimakata |
|---|---|
| *Copy all application files to the TF card. Compressed packages must be extracted first.* | Ekstrak `rimakata.zip` dulu, lalu salin folder `apps`. File zip-nya sendiri tidak bisa dipasang. |
| *Open Browse files, locate the application and tap Install.* | **Browse files → apps → rimakata**, lalu ketuk `app.json`. |
| *Return to the home screen, find the application and tap it to open.* | Geser layar utama sampai terlihat **Rimakata**, lalu ketuk. |
| *How to Uninstall a Third-Party Application: Settings → App management.* | Lihat [Menghapus](#menghapus). |

Menurut panduan yang sama, tampilan dan aplikasi bawaan ditutup selama aplikasi pihak ketiga terbuka, dan Disc memulai ulang ke sistem bawaan kalau aplikasinya berhenti mendadak. Panduan itu juga menyebut pengelola baterai bawaan tetap berjalan; untuk Rimakata itu tidak berlaku, karena Rimakata mengatur pengisian sendiri. Panduan itu berlaku untuk semua aplikasi pihak ketiga; FiiO tidak membuat atau memeriksa Rimakata.

## 3. Wi-Fi untuk lirik
Jaringan yang sudah tersimpan di Settings milik Disc langsung dipakai, jadi biasanya tidak ada yang perlu diatur. Untuk jaringan lain:
1. Di beranda, ketuk ikon roda gigi, lalu **Lirik & internet**, lalu **Wi-Fi**.
2. Pilih jaringan, ketik sandinya, lalu ketuk **Sambung**.

Kalau belum ada jaringan yang tersimpan, tombol **Sambungkan Wi-Fi** di halaman lirik membuka daftar yang sama.

![Tidak ada Wi-Fi, pilih Wi-Fi, dan ketik sandi](gambar/wifi.png)

Lirik dicari di LRCLIB dan disimpan di kartu, jadi lagu yang sama tidak perlu Wi-Fi lagi. Kalau yang ada baru kata-katanya, tertulis **Tanpa waktu, geser sendiri**, dan liriknya digeser dengan jari.

**Mau membawa lirik untuk di jalan?** Buka album atau playlist, ketuk `•••` di atas daftar lagunya, lalu **Unduh lirik**. Untuk semua lagu: **Pengaturan → Lirik & internet → Unduh lirik semua lagu**. Musik tetap bisa diputar, dan halamannya boleh ditinggal. Untuk koleksi besar, sambungkan pengisi daya.

**Banyak lirik yang tidak ditemukan?** Nyalakan **Pengaturan → Lirik & internet → Sumber cadangan**. Lagu yang lirik sinkronnya tidak didapat dari LRCLIB lalu dicari juga di Genius, YouTube Music, dan lainnya, lewat layanan bernama LRCMux. Waktunya bisa meleset, dan data lagunya terkirim ke LRCMux; baca dulu [penjelasannya](privasi.md#sumber-cadangan).

![Lirik tanpa waktu, halaman Lirik & internet, dan izin Sumber cadangan](gambar/sumber.png)

**Malas mengetik di layar kecil?** Di komputer, buat file `wifi.txt` di folder `apps/rimakata`. Baris pertama nama Wi-Fi, baris kedua sandinya. Rimakata membacanya saat dibuka, lalu menghapusnya. Kalau muncul "wifi.txt tidak bisa dipakai", periksa isinya (sandi 8 sampai 63 huruf), lalu salin lagi.

**Tidak mau memakai internet?** Matikan **Pengaturan → Lirik & internet → Lirik online**. Yang dibaca, disimpan, dan dikirim Rimakata dijelaskan di [halaman privasi](privasi.md).

**Tidak ada Wi-Fi?** Salin file `.lrc` ke samping lagu dengan nama yang sama, misalnya `Lagu.flac` dan `Lagu.lrc`.

## 4. Headphone Bluetooth
1. Pasangkan headphone di Settings milik Disc seperti biasa. Headphone baru juga bisa dicari dari Rimakata.
2. Di Rimakata, ketuk ikon roda gigi di beranda, lalu **Bluetooth**.
3. Ketuk **Bluetooth** untuk menyalakan. Ini bisa makan waktu belasan detik; mengetuknya lagi tidak mempercepat. Ketuk **Batal** kalau tidak jadi.
4. Ketuk nama headphone dan tunggu sampai tertulis **Tersambung**.

Headphone terakhir disambungkan lagi sendiri saat Rimakata dibuka berikutnya, dan lagunya menunggu sampai tersambung. Selama itu tertulis **Menunggu headphone…**; tekan putar kalau mau mendengarkan lewat colokan. Kalau sambungannya putus, lagu dijeda dan headphone dicoba lagi selama beberapa menit. Kalau headphone yang sama kembali dalam dua menit, lagunya lanjut sendiri; setelah lebih lama, tekan putar.

**Tombol di headphone** langsung bekerja: putar, jeda, lagu berikutnya, dan sebelumnya, juga saat layar Disc mati. Tekanan mana untuk apa mengikuti headphone-nya.

**Berpindah ke headphone lain:** ketuk namanya di halaman Bluetooth. Lagunya menunggu beberapa detik, lalu lanjut di sana dari tempat yang sama. Mengetuk headphone yang sedang tersambung melepaskannya, dan lagunya lanjut lewat colokan.

**Punya lebih dari satu headphone?** Equalizer dan crossfeed diingat sendiri-sendiri untuk tiap headphone Bluetooth dan tiap DAC USB. Sambungkan headphone-nya, buka **••• → Equalizer**, lalu pilih. Di puncak halamannya tertulis untuk siapa pilihan itu. Yang belum pernah diatur memakai pilihan untuk headphone kabel.

![Logo saat dibuka, Bluetooth yang sedang menyala, dan lagu yang menunggu headphone](gambar/pembuka.png)

**Lirik mendahului suara di headphone?** Ketuk **•••** di layar lirik, lalu **Atur waktu lirik**. Ketuk **Untuk lagu ini** sampai menjadi **Untuk headphone ini**, lalu ketuk + beberapa kali. Ini berlaku untuk semua lagu di headphone itu.

![Bluetooth, setelan dari Disc, dan pengatur waktu lirik](gambar/disc.png)

## Di mana setelannya?
**Yang paling cepat: panel cepat.** Tarik jari dari tepi paling atas layar ke bawah, dari halaman mana pun. Di sana ada kecerahan layar, **Bluetooth**, **USB Audio**, **Equalizer**, **Timer tidur**, dan **Mode malam**, masing-masing dengan keadaannya. Geser ke atas untuk menutupnya.

![Panel cepat, wajah layar kunci, dan zona waktu](gambar/panel.png)

Semua setelan ada di ikon roda gigi, di beranda atau di bawah panel itu. Tiga petak paling atasnya **Bluetooth**, **USB Audio**, dan **Equalizer**. Sisanya:

| Kelompok | Isinya |
|---|---|
| **Suara** | Crossfeed, Jaga telinga, Lanjut otomatis |
| **Tampilan** | Mode malam, Warna menu, Huruf menu, Ukuran lirik, Terjemahan lirik, Latar lirik, Bahasa |
| **Layar & kunci** | Kapan layar mati, juga saat membaca lirik, layar kunci dan wajahnya, jam meja, dan zona waktu |
| **Lirik & internet** | Wi-Fi, Pakai Wi-Fi Disc, Lirik online, Sumber cadangan, Terjemahan online, Unduh lirik semua lagu, Kabar versi baru |
| **Disc & bantuan** | Baterai, Penyimpanan, Setelan dari Disc, Cek perangkat, Cara pakai |
| **Tentang Rimakata** | Versi, Cek pembaruan, Yang baru |

## Setelan yang mengikuti Disc
| Setelan di Disc | Di Rimakata |
|---|---|
| Wi-Fi | Jaringan yang tersimpan di Disc langsung dipakai, tanpa mengetik sandi lagi |
| Bluetooth | Headphone yang sudah dipasangkan di Disc muncul di **Pengaturan → Bluetooth** begitu Bluetooth dinyalakan di sana. Yang terakhir dipakai disambungkan sendiri |
| Equalizer | Kurva EQ yang aktif diterapkan juga. Bisa diganti khusus di Rimakata lewat **••• → Equalizer**, untuk tiap headphone, tanpa mengubah Disc. Preset bertanda **Mirip** memakai kurva buatan Rimakata |
| Balance, filter DAC, DRE, volume maksimum | Diikuti |
| Fungsi tombol volume | Diikuti |
| Mati otomatis (**Auto Power-off**) | Diikuti: kalau selama itu tidak ada lagu yang berjalan dan Disc tidak disentuh, Disc mati |
| Bahasa | Diikuti; bahasa yang belum ada memakai Inggris |
| Kecerahan layar | Diikuti, sampai kamu menggesernya di panel cepat. Setelan di Disc tidak berubah, dan kalau kamu menggantinya di sana, itu yang dipakai lagi |
| Zona waktu | Diikuti. Bisa dipilih sendiri untuk Rimakata saja, lihat [Zona waktu](#zona-waktu) |
| Favorit dan playlist | Favorit masuk ke **Disukai**, playlist muncul bertanda **Disc** |

Rimakata hanya membaca setelan itu dan tidak pernah mengubahnya. Sebagian besar hasil bacaannya terlihat di **Pengaturan → Disc & bantuan → Setelan dari Disc**. Ubah setelan di Settings milik Disc, lalu buka lagi Rimakata. Satu pengecualian: headphone baru yang dipasangkan lewat Rimakata bisa ikut tersimpan di Disc.

## Mode Disc
Disc punya beberapa mode kerja di **Settings → Working Mode**.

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

## Volume, layar, dan baterai
| Yang diinginkan | Caranya |
|---|---|
| Volume naik pelan-pelan | Tiap tekan tombol mengubah satu angka. Di halaman volume (ketuk papan volume yang muncul), geser, atau tahan − dan + |
| Menahan tombol supaya volumenya terus berjalan | Di Disc: **Settings → System settings → Custom volume settings → Long press → Adjust volume** |
| Layar lebih cepat atau lebih lama menyala | **Pengaturan → Layar & kunci → Layar mati setelah**. Untuk lirik yang sedang berjalan: **Saat membaca lirik** |
| Layar lebih terang atau lebih redup | Tarik dari tepi atas layar, lalu geser kecerahannya. Ini hanya berlaku di Rimakata |
| Mengatur layar kunci | **Pengaturan → Layar & kunci**: **Kunci layar** untuk menyalakan atau mematikannya, **Lama layar kunci**, dan **Mulai mengunci** |
| Mengganti tampilan layar kunci | **Pengaturan → Layar & kunci → Wajah layar kunci**, lalu geser ke samping: **Angka**, **Jarum**, **Sampul**, atau **Piringan** yang berputar mengikuti musik. Yang terlihat itu yang dipakai |
| Menjadikan Disc jam di meja | Nyalakan **Pengaturan → Layar & kunci → Jam meja**, lalu sambungkan pengisi daya. Layarnya meredup dan menampilkan jam, tanpa mati. Untuk malam hari, pakai bersama **Mode malam** |
| Mengganti warna di belakang lirik | `•••` → **Latar lirik** di layar lirik, atau **Pengaturan → Tampilan** |
| Huruf lirik lebih besar | `•••` → **Ukuran lirik** di layar lirik, atau **Pengaturan → Tampilan** |
| Menerjemahkan lirik | Di layar lirik, ketuk tombol terjemahan di kiri bawah. Yang sudah ada langsung tampil. Panah kecil di tombol itu berarti belum ada: ketuk untuk mengunduhnya, lalu lanjutkan mendengarkan. Kamu boleh mengganti lagu, mengunduh lagu lain, atau mematikan layar. Pertama kali ada halaman penjelasan; pilih **Pakai**. Liriknya dikirim ke MyMemory, sekitar 7 lagu sehari, dan sisa jatahnya ada di **Pengaturan → Lirik & internet → Terjemahan online**. Kalau file liriknya sudah memuat dua bahasa, itu yang dipakai, tanpa internet |
| Menampilkan lirik tanpa terjemahan | Ketuk tombol yang sama sekali lagi. Pilihannya diingat untuk semua lagu |
| Menghentikan unduhan terjemahan | Ketuk lingkaran yang berputar. Yang sudah datang disimpan, dan sisanya bisa diunduh nanti |
| Menggeser waktu lirik | `•••` → **Atur waktu lirik** di layar lirik |
| Tulisan di menu lebih besar | **Pengaturan → Tampilan → Huruf menu → Besar** |
| Layar tidak menyilaukan di malam hari | **Pengaturan → Tampilan → Mode malam**, lalu **Menurut jam** atau **Selalu**. Kecerahannya kamu pilih sendiri. **Menurut jam** baru bekerja setelah jamnya diketahui, lihat baris berikut |
| Melihat jam dan tanggal di layar kunci | Pakai Wi-Fi sekali setelah Disc dinyalakan: buka lirik lagu yang belum punya lirik di kartu, atau ketuk **Cek pembaruan**. Jam Disc sendiri bisa kembali ke tahun 2020 begitu dinyalakan, jadi Rimakata membaca jam dari jawaban server |
| Jamnya meleset satu jam atau lebih | Zona waktunya belum tepat. Pilih di **Pengaturan → Layar & kunci → Zona waktu**, lihat [Zona waktu](#zona-waktu) |
| Mengetahui sisa ruang kartu | **Pengaturan → Disc & bantuan → Penyimpanan**. Di sana juga terlihat berapa yang dipakai musik, dan sisa memori Disc |
| Kembali ke yang tadi didengarkan | Ketuk ikon jam di puncak beranda: 20 album, playlist, atau folder yang terakhir kamu putar |
| Memutar satu album setelah lagu ini, atau memasukkannya ke playlist | Buka albumnya, ketuk `•••` di atas daftar lagunya, lalu **Putar setelah ini** atau **Tambah ke playlist**. Berlaku juga untuk artis, folder, dan playlist |
| Mencari lagu yang baru disalin, atau yang sering didengar | **Playlist → Baru ditambahkan** dan **Playlist → Sering diputar**. Keduanya terisi sendiri |
| Mengatur antrean | Di layar putar, buka antrean, lalu ketuk ikon dua panah di bawahnya. Tarik gagang di kanan, atau ketuk ikon minus untuk mengeluarkan lagu |
| Mengurutkan album atau lagu menurut artis, tahun, atau yang terbaru | Buka **Album** atau **Lagu**, lalu ketuk tulisan kecil di bawah judulnya |
| Mengganti nama playlist | Buka playlist buatanmu, ketuk `•••` di atas daftar, lalu **Ganti nama** |
| Mengatur urutan playlist | Buka playlist buatanmu, ketuk `•••` di atas daftar, lalu **Atur urutan** |
| Mencari lagu menurut folder di kartu | **Lagu**, lalu ikon folder di samping tombol putar. Tombol putar di sana memutar semua isinya, juga folder di dalamnya |
| Meneruskan konser atau podcast | Pilih lagi lagunya. Yang lebih dari 20 menit berlanjut dari tempat terakhir, dan di layar putar ada tombol mundur dan maju 15 detik. Untuk memulainya dari awal, geser garis waktunya ke ujung kiri |
| Suara di headphone terasa terlalu terpisah kiri dan kanan | **Pengaturan → Suara → Crossfeed**, lalu coba **Ringan** dulu. Untuk speaker, biarkan mati |
| Musik berhenti dan Disc mati setelah kamu tertidur | `•••` → **Timer tidur** di layar putar. Setelah waktunya habis musik berhenti, dan semenit kemudian Disc mati. Tombol atau sentuhan memberi semenit lagi |
| Melihat yang paling sering kamu dengarkan bulan ini | **Playlist → Rangkuman bulanan**: jam mendengarkan, artis, dan lagu teratas. Geser ke samping untuk kartu berikutnya. Hitungannya mulai sejak 1.12.0 dan hanya ada di Disc |
| Mengetahui berapa baterai yang dipakai musik | **Pengaturan → Disc & bantuan → Baterai**. Setelah sepuluh menit musik dengan layar mati, tertulis berapa persen tiap jam dan berapa jam baterai penuh bertahan |
| Mengetahui kesehatan baterai | **Pengaturan → Disc & bantuan → Baterai**. Kapasitasnya baru muncul setelah baterai terisi atau terpakai 20% selagi Rimakata terbuka, dan hasilnya perkiraan |

![Layar kunci dengan jam dan tanggal, Penyimpanan, dan equalizer untuk satu headphone](gambar/baru.png)

![Pilihan layar, latar lirik, dan kesehatan baterai](gambar/pilihan.png)

### Zona waktu
Biasanya tidak perlu diatur: Rimakata mengikuti zona waktu yang kamu pilih di Settings milik Disc. Sedang bepergian, atau jamnya meleset?
1. Buka **Pengaturan → Layar & kunci → Zona waktu**, lalu pilih wilayahnya.
2. Di tiap baris tertulis tempat-tempatnya dan jam berapa di sana sekarang. Pilih yang cocok dengan jam di sekitarmu.

| Indonesia | Tempatnya |
|---|---|
| **WIB, GMT+7** | Sumatra, Jawa, Kalimantan Barat, Kalimantan Tengah |
| **WITA, GMT+8** | Bali, Nusa Tenggara, Sulawesi, Kalimantan Timur, Kalimantan Selatan, Kalimantan Utara |
| **WIT, GMT+9** | Maluku, Papua |

- **Kotamu tidak ada di daftar?** Pilih tempat lain yang jamnya sama.
- **Jam musim panas** ikut berganti sendiri di negara yang memakainya. Kalau sebuah negara mengubah aturannya sesudah versi ini terbit, pilih tempat lain yang jamnya sama.
- **Jam dan menitnya** tidak diputar dengan tangan. Keduanya datang lewat Wi-Fi, cukup sekali setiap kali Disc dinyalakan, karena Disc bisa lupa jamnya begitu dimatikan.
- Pilihan ini hanya untuk Rimakata. Setelan di Disc tidak berubah; **Ikuti Disc** mengembalikannya.

## Tombol yang perlu diingat
| Tindakan | Hasil |
|---|---|
| Geser ke kanan mulai dari tepi kiri layar | Kembali, di semua layar kecuali papan ketik |
| Tarik dari tepi paling atas layar ke bawah | Panel cepat: kecerahan, Bluetooth, USB Audio, Equalizer, timer tidur, dan mode malam. Geser ke atas menutupnya |
| Geser kiri / kanan dari tengah, di layar putar atau lirik | Lagu berikutnya / sebelumnya |
| Geser ke atas di layar putar | Buka lirik |
| Geser ke bawah di layar putar | Kembali ke daftar |
| Geser kanan di daftar | Kembali |
| Geser kiri di daftar | Buka layar putar |
| Ketuk `•••` di atas daftar lagu | Untuk seluruh isinya: putar setelah ini, tambah ke playlist, dan unduh lirik. Di playlist buatanmu ada juga atur urutan, ganti nama, dan hapus playlist |
| Ketuk ikon jam di puncak beranda | Terakhir diputar |
| Ketuk `•••`, atau tahan sebuah lagu | Menu lagu: suka, tambah ke playlist, buka album atau artis, info lagu, bagikan. Dari daftar ada juga putar setelah ini; dari layar putar atau lirik ada timer tidur, volume, equalizer, dan pilih file lirik |
| Ketuk kaca pembesar di beranda | Cari lagu dari judul, artis, atau album. Cukup sebagian kata, spasi boleh dilewat, dan salah ketik satu huruf pun lagunya tetap ketemu. Tahan tombol hapus untuk mengosongkan |
| Ketuk atau geser teks yang sedang diketik | Ketuk untuk memperbaiki huruf di tengah. Geser untuk melihat awal teks yang panjang |
| Ketuk papan volume yang muncul, atau `•••` → Volume di layar putar atau lirik | Buka halaman volume: geser untuk mengubahnya, atau ketuk − dan + untuk satu angka. Tahan − atau + supaya terus berjalan |
| Tekan tombol volume sekali, dua kali, atau tahan | Volume atau ganti lagu, sesuai pilihanmu di Settings milik Disc |
| Tombol putar | Putar atau jeda, juga saat layar mati |
| Tombol di headphone Bluetooth | Putar, jeda, dan ganti lagu, juga saat layar mati |
| Tekan tombol daya saat layar menyala | Layar mati, musik tetap berjalan |
| Tekan tombol daya atau sentuh layar yang sudah mati | Layar menyala dalam keadaan terkunci, supaya tidak terpencet di saku: jam dan tanggal, sampul, judul, dan cincin tipis yang menunjukkan jalannya lagu. **Geser ke atas** untuk membuka. Kalau didiamkan, layar mati lagi dan setelah itu hanya tombol daya yang menyalakannya. Lamanya bisa diatur, atau kuncinya dimatikan, di **Pengaturan → Layar & kunci** |
| Tahan tombol daya 3 detik | Keluar ke player bawaan |

Kamu juga bisa keluar lewat **Pengaturan → Keluar ke player Disc**.

**Player bawaan berhenti selama Rimakata terbuka.** Firmware Disc hanya mengizinkan satu aplikasi memakai layar dan suara. Keluar dari Rimakata untuk kembali ke player bawaan.

## Memperbarui
**Langsung dari Disc, sejak 1.6.0.** Perlu Wi-Fi dan sekitar 2 MB.
1. Buka **Pengaturan → Tentang Rimakata**, lalu ketuk **Cek pembaruan**.
2. Kalau ada versi baru, fitur-fitur barunya tertulis di sana. Ketuk **Perbarui**. Garis di tepi layar terisi mengikuti unduhannya. Lagu tetap berjalan, dan geser kembali membatalkannya.
3. Rimakata terbuka lagi sendiri dan melanjutkan lagunya. Timer tidur yang terpasang tetap jalan. Halaman **Yang baru** terbuka sekali; geser kembali untuk menutupnya. Daftar itu selalu ada di **Tentang Rimakata → Yang baru**.

**Mau diberi tahu kalau ada versi baru?** Nyalakan **Pengaturan → Lirik & internet → Kabar versi baru**. Rimakata lalu mengecek GitHub sekali sehari, biasanya selagi Wi-Fi menyala untuk lirik. Kalau ada yang baru, titik kecil muncul di ikon roda gigi. Memasangnya tetap kamu yang memutuskan.

![Tentang Rimakata, versi baru dengan daftar fiturnya, dan halaman Yang baru](gambar/tentang.png)

Versi yang lama baru diganti setelah semua unduhannya lengkap dan cocok. Kalau unduhannya putus, tidak ada yang berubah; ketuk **Coba lagi**. Kalau layarnya kamu matikan selagi mengunduh, versi baru menunggu dibuka sampai layarnya kamu buka lagi.

**Lewat kartu, untuk semua versi.** Cara ini wajib untuk pindah dari 1.5.1 atau sebelumnya.
1. Salin folder `apps/rimakata` yang baru ke kartu, timpa yang lama.
2. Di Disc, ketuk lagi `app.json` dan setujui. **Jangan lewatkan langkah ini kalau datang dari versi sebelum 1.1.4:** tanpa itu, USB Audio tidak akan jalan.

Lirik, playlist, dan pengaturanmu tetap ada. Setelah pembaruan, koleksi bisa dibaca ulang sekali, jadi pembukaan pertama lebih lama.

## Menghapus
1. Di Disc, buka **Settings → App management**, ketuk **Rimakata**, lalu pilih **OK** pada "Uninstall this app?".
2. File di kartu TF tidak ikut terhapus. Hapus folder `apps/rimakata` di komputer kalau memang tidak dipakai lagi; lirik unduhan di samping lagu tetap ada.

## Kalau ada masalah
| Masalah | Yang bisa dicoba |
|---|---|
| "Install failed, check app.json and the executable" | Yang diketuk harus `apps/rimakata/app.json` di bagian paling luar kartu, dan file `rimakata` harus ada di folder yang sama. Hapus folder `rimakata-main` kalau ada di kartu, lalu ulangi langkah 1. |
| Ketuk `app.json` tidak terjadi apa-apa | Perbarui firmware. Pastikan semua file ada di `apps/rimakata`, bukan di `apps/rimakata/rimakata` atau langsung di `apps`. |
| Rimakata tidak ada di layar utama | Ulangi langkah 2 dan pastikan pemasangan disetujui. |
| Rimakata tidak mau terbuka | Pastikan kartu TF terpasang. Salin ulang foldernya, lalu pasang lagi. |
| Disc memulai ulang saat Rimakata dibuka | Pastikan versinya 1.1.1 atau lebih baru. Buka sekali lagi: Rimakata akan memakai **mode aman**. Lalu kirim `jejak.txt`, `jejak-lalu.txt`, dan `jejak-restart.txt` dari `apps/rimakata` seperti di bawah. Kalau tetap terjadi, hapus Rimakata dari Disc. |
| Tertulis "Dibuka dengan mode aman" | Pembukaan sebelumnya terputus. Setelah semenit berjalan baik atau ditutup seperti biasa, pembukaan berikutnya normal lagi. |
| "Belum ada lagu" | Simpan lagu di luar folder `apps`. Format yang didukung: FLAC, MP3, WAV, M4A, AAC, OGG, Opus, APE, WMA, AIFF, dan DSD (`.dsf`, `.dff`). |
| "Lagu ini tidak bisa diputar" | File `.dff` yang dimampatkan dengan DST memang belum bisa; ubah dulu di komputer menjadi `.dsf`. DSD lainnya butuh versi 1.7.0. Kalau terjadi pada banyak lagu, pastikan versinya 1.0.1 atau lebih baru (**Pengaturan → Disc & bantuan → Cek perangkat**). Kalau masih terjadi, kirim laporannya seperti di bawah. |
| Ikon di layar utama terpotong atau masih yang lama | Perbarui ke versi terbaru, lalu ketuk lagi `app.json` dan setujui. |
| "Wi-Fi gagal tersambung" | Dekati router, lalu ketuk **Coba lagi**. Kalau sandinya salah, ketuk **Pilih Wi-Fi** dan ketik lagi. Jaringan khusus WPA3 dan Wi-Fi kantor yang meminta nama pengguna belum didukung. |
| "Lirik tidak ditemukan" | Periksa judul, artis, dan album di tag lagu, lalu ketuk **Cari lagi**. Tanpa itu, Rimakata baru mencari lagi setelah 14 hari, atau setelah lagunya diputar 10 kali bila jam Disc kembali ke tahun 2020. Kalau memang belum ada di LRCLIB, nyalakan **Pengaturan → Lirik & internet → Sumber cadangan**, atau pakai file `.lrc`. |
| "Kartu TF tidak bisa ditulis" saat mengunduh lirik | Kartunya penuh, terkunci, atau perlu diperiksa di komputer. Lihat sisa ruangnya di **Pengaturan → Disc & bantuan → Penyimpanan**. Lirik yang sudah diunduh tetap ada; setelah kartunya beres, ketuk **Coba lagi**. |
| Terjemahan lirik tidak muncul | Ketuk tombol terjemahan di kiri bawah layar lirik, lalu lihat pesannya. **Mengunduh terjemahan:** tunggu, atau lanjutkan mendengarkan; menyambungkan Wi-Fi saja bisa butuh 20 detik. **Jatah terjemahan habis:** pesannya menyebutkan kapan ada lagi. **Memeriksa jatah:** Disc baru dinyalakan dan belum tahu jam berapa sekarang, jadi ia bertanya sekali. **Tidak ada internet:** periksa Wi-Fi-nya. **Belum bisa diterjemahkan:** layanannya sedang terganggu; coba lagi nanti. **Sudah dalam bahasa ini:** liriknya dianggap sudah berbahasa sama dengan menu. **Tidak ada terjemahan:** layanannya tidak punya, atau **Lirik online** kamu tolak. Tombolnya tidak ada? Berarti liriknya tanpa waktu. |
| Lirik tidak bergerak dan tertulis "Tanpa waktu, geser sendiri" | Yang ditemukan baru kata-katanya, tanpa catatan waktu. Geser dengan jari, atau ketuk ikon putar ulang di kiri bawah untuk mencari yang sinkron. |
| Tertulis "Instrumental" padahal lagunya berlirik | Catatan di LRCLIB keliru. Ketuk **Buka file .lrc** untuk memakai lirik sendiri. |
| Lirik terlalu cepat atau lambat | Ketuk **•••** di layar lirik, lalu **Atur waktu lirik**, lalu − atau +. |
| Suara hilang setelah menggeser waktu lirik atau memajukan lagu | Kemungkinan besar kesalahan versi 1.0.1. Perbarui ke versi terbaru; kalau masih terjadi, kirim laporannya. |
| "Suara belum siap" | Ketuk **Coba lagi**. Kalau muncul lagi, keluar dari Rimakata, pilih **Settings → Working Mode → Pure Music** di Disc, lalu buka lagi. |
| Tertulis "Instal ulang untuk USB" | Disc masih memakai pendaftaran lama. Keluar, ketuk `app.json` sekali lagi di Browse files, lalu pilih OK. |
| "DAC USB belum terbaca" | Pastikan alat penerima di mode USB DAC. Sambungkan dulu dari player bawaan sampai bersuara, lalu buka Rimakata tanpa mencabut kabel. Kalau tetap kosong, kirim `jejak.txt` dan laporannya. |
| Suara USB pelan | Naikkan volume di Rimakata. Sejak 1.1.5, angka yang sama lebih pelan daripada di 1.1.4. |
| Musik lewat USB berhenti-berhenti | Kecilkan volume di DAC-nya. Kalau tetap berhenti, tutup Rimakata dan kirim `jejak.txt` dari `apps/rimakata`. |
| Suara USB terlalu kencang di angka kecil | Volume DAC terlalu tinggi. Kecilkan di DAC-nya, lalu atur dari sana. |
| Bluetooth tersambung tetapi tidak bersuara | Pastikan versinya 1.1.3 atau lebih baru, lalu naikkan volume; Bluetooth punya volume sendiri. Kalau tetap senyap, kirim `jejak.txt` dari `apps/rimakata`. |
| Equalizer tertulis "Tidak terbaca" | Preset **User** yang aktif di Disc kosong atau tidak bisa dibaca, jadi lagu diputar tanpa EQ. Simpan ulang preset itu di Disc, atau pilih preset lain di **••• → Equalizer**. |
| "Bluetooth gagal menyala" | Tutup dan buka lagi Rimakata, lalu coba sekali lagi. Kalau tetap gagal, kirim laporannya. |
| Baterai tidak terisi | Pastikan versinya 1.2.0 atau lebih baru; di 1.1.4 sampai 1.1.7 pengisian tidak pernah berjalan. Lalu lihat ikon baterai di puncak beranda. **Petir dengan isi putih:** pengisian ditahan, karena batas 80% di Settings milik Disc sudah tercapai atau suhu baterai tidak cocok. **Tanpa petir:** tidak ada daya dari kabel; coba kabel atau pengisi daya lain. Di mode **USB Audio**, kabel dipakai untuk memberi daya ke DAC: cabut DAC, buka **Pengaturan → Isi baterai**, lalu colokkan pengisi daya. Kalau tetap tidak terisi, biarkan pengisi daya terpasang 15 menit dengan Rimakata terbuka, simpan laporan seperti di bawah, lalu kirim `laporan.txt` dan `jejak.txt`. Sementara itu, isi baterai dengan Rimakata tertutup. |
| **Cek pembaruan**: "Belum ada Wi-Fi yang tersimpan" | Ketuk **Pilih Wi-Fi**. Setelah tersambung, pemeriksaannya lanjut sendiri. Pesan ini juga muncul kalau **Pakai Wi-Fi Disc** kamu tolak di **Pengaturan → Lirik & internet**. |
| **Cek pembaruan**: "GitHub tidak menjawab" | Coba lagi sebentar kemudian. Kalau Wi-Fi-mu meminta masuk lewat halaman web, pakai Wi-Fi lain. |
| **Cek pembaruan**: "Unduhannya tidak cocok, jadi tidak dipasang" | Yang diterima bukan rilis yang ditandatangani, jadi dibuang; versimu tidak berubah. Beberapa menit setelah versi baru terbit ini bisa terjadi sebentar. Coba lagi sepuluh menit kemudian, atau perbarui lewat kartu. |
| **Cek pembaruan**: "Kartu TF tidak bisa ditulis" | Kartunya penuh atau terkunci. Sisakan sedikitnya 5 MB. |
| Rimakata tidak terbuka lagi setelah diperbarui | Perbarui sekali lagi lewat kartu. Pengaturan dan playlist tetap ada. |
| Lagu berikutnya baru berbunyi setelah beberapa detik | Di 1.5.0 dan sebelumnya ini terjadi kalau kamu pindah lagu selagi lirik dicari. Pasang 1.5.1 atau lebih baru. |
| Lagu DSD lebih pelan daripada lagu lain | DSD memang direkam dengan ruang lebih. Naikkan volumenya, lalu turunkan lagi sebelum memutar lagu biasa. |
| Tombol lagu sebelumnya dan berikutnya tidak ada | Lagunya lebih dari 20 menit, jadi tombolnya menjadi mundur dan maju 15 detik. Geser layar ke kiri atau kanan untuk pindah lagu. |
| Musik terus berjalan setelah albumnya habis | Itu **Lanjut otomatis**. Matikan di **Pengaturan → Suara → Lanjut otomatis**. |
| Layar menyala tetapi tombolnya tidak bisa diketuk, dan ada gambar gembok | Itu kunci layar. Geser ke atas untuk membukanya. Matikan di **Pengaturan → Layar & kunci → Kunci layar** kalau tidak perlu. |
| Disc mati sendiri selagi Rimakata terbuka | Timer tidurnya habis, atau Disc lama tidak dipakai dan **Auto Power-off** di Settings milik Disc aktif. Nyalakan seperti biasa, lalu buka lagi Rimakata: lagu dan posisinya tersimpan. |
| Disc tidak mati setelah timer tidur | Selama pengisi daya terpasang memang tetap menyala, dengan layar mati. Kalau tidak sedang diisi, pastikan versinya 1.5.1 atau lebih baru, lalu kirim `jejak.txt` dan, kalau ada, `jejak-menyala.txt` dari `apps/rimakata`. |
| Penyimpanan menunjukkan angka yang lebih besar daripada Windows | Isinya sama. Rimakata menghitung 1 GB sebagai satu miliar byte, seperti yang tercetak di kartu; Windows memakai 1.073.741.824 byte. Kartu 128 GB ditulis sekitar 119 GB di Windows. |
| "Menghitung…" di Penyimpanan tampil lama | Kartu besar bisa butuh beberapa detik saat pertama kali ditanya. Kalau tertulis "Kartu TF tidak terbaca", keluarkan dan pasang lagi kartunya, lalu periksa di komputer. |
| Musik lanjut sendiri setelah headphone tersambung lagi | Itu disengaja kalau headphone yang sama kembali dalam dua menit setelah putus. Kalau kamu yang menjeda lagunya, atau melepas headphone lewat menu Bluetooth, ia tetap dijeda. |
| "Playlist tidak terbaca" | File playlist-nya ada, tetapi kartunya tidak bisa membacanya. Isinya tidak diubah oleh Rimakata. Keluarkan dan pasang lagi kartunya; kalau tetap begitu, periksa kartunya di komputer. |
| Layar kunci tidak menampilkan jam | Jamnya baru diketahui setelah Wi-Fi dipakai sekali sejak Disc dinyalakan. Ketuk **Cek pembaruan** di **Pengaturan → Tentang Rimakata**, misalnya. Zona waktunya mengikuti Disc; kalau di Disc belum dipilih, pilih di **Pengaturan → Layar & kunci → Zona waktu**. |
| "Sering diputar" masih kosong | Sebuah lagu baru masuk setelah setengahnya terdengar. Hitungannya dimulai di 1.6.1. |
| Panel cepat tidak turun | Mulai dari tepi paling atas, dekat tengah. Panelnya tidak ada di layar kunci, papan ketik, kartu untuk difoto, dan selama pembaruan. |
| Layar terlalu cepat mati | Pilih waktu yang lebih lama di **Pengaturan → Layar & kunci → Layar mati setelah**. |
| Volume berhenti naik dan tertulis "Batas volume Disc" | Batas itu diatur di Settings milik Disc. Naikkan di sana, lalu buka lagi Rimakata. Angkanya bisa berbeda, karena skala Disc sampai 120 dan skala Rimakata sampai 100. Batas 100 di Disc, misalnya, menjadi 83 di sini. |
| Angka volume berubah setelah pembaruan | Mulai 1.4.0 skalanya dibuat merata. Angkanya berubah sekali, misalnya dari 40 menjadi 43, tetapi kerasnya sama. |
| Tombol di headphone Bluetooth tidak menanggapi | Pastikan lagunya memang terdengar di headphone itu, dan versinya 1.12.0 atau lebih baru. Lihat **Pengaturan → Disc & bantuan → Cek perangkat**: angka tombol muncul saat headphone ditekan. Kalau tidak muncul, matikan dan nyalakan lagi Bluetooth, lalu kirim `jejak.txt`. |
| Setelan yang dulu ada di Pengaturan tidak ketemu | Sejak 1.12.0 setelan dikelompokkan, lihat [Di mana setelannya?](#di-mana-setelannya) |
| Titik kecil di ikon roda gigi | Ada versi baru. Buka **Pengaturan → Tentang Rimakata**. Titiknya hilang setelah diperbarui, atau kalau **Kabar versi baru** dimatikan. |
| Headphone Bluetooth tidak tersambung | Pastikan headphone menyala, dekat, dan tidak sedang tersambung ke ponsel. Rimakata mencoba beberapa kali sendiri; ketuk namanya di **Pengaturan → Bluetooth** untuk mencoba sekarang juga. |
| Layar tidak menanggapi sentuhan setelah mati | Tekan tombol daya, lalu geser ke atas. Layar sentuh ikut tidur untuk menghemat baterai. |
| Logo Rimakata tampil lebih dari sepuluh detik | Tahan tombol daya 3 detik untuk keluar, lalu buka lagi. Kalau tetap begitu, periksa kartu TF di komputer dan kirim `jejak.txt` dari `apps/rimakata`. |
| Aplikasi macet | Tahan tombol daya 3 detik untuk keluar. |

### Melaporkan masalah
1. Buka **Pengaturan → Disc & bantuan → Cek perangkat**.
2. Tekan dan tahan tombol putar dan kedua tombol volume satu per satu. Jangan menahan tombol daya, karena itu menutup Rimakata.
3. Ketuk **Simpan laporan**.
4. Buat [issue di GitHub](https://github.com/devarify/rimakata/issues), ceritakan masalahnya dan versi firmware-mu, lalu lampirkan `apps/rimakata/laporan.txt` dari kartu TF.

Kalau Disc memulai ulang, lampirkan `jejak.txt`, `jejak-lalu.txt`, dan `jejak-restart.txt` dari folder yang sama. Yang pertama jejak kunjungan terakhir, yang kedua kunjungan sebelumnya, dan yang ketiga kunjungan terakhir yang terputus. Isinya langkah aplikasi beserta waktunya, sisa memori, ukuran kartu, dan nama DAC USB, tanpa nama lagu atau nama Wi-Fi.

Kalau lagu atau suara gagal, laporan tersimpan sendiri, jadi langkah 1 sampai 3 boleh dilewati. Laporan memuat nama file lagu yang terakhir diputar dan langkah-langkah terakhir aplikasi, tetapi tidak nama Wi-Fi atau sandi.

![Pengaturan dan Cek perangkat](gambar/cek.png)

*Gambar di halaman ini diambil dari simulator.*
