"""Gambar di docs/gambar, disusun dari layar yang disimpan pengujian. Pakai: SHOTS=<folder> make test, lalu buat_gambar.py <folder>"""
import sys
from PIL import Image, ImageDraw

LISTS = {
    "pembuka": ("D1-pembuka", "D3-bt-menyala", "D4-menunggu"),
    "layar": ("67-baterai", "68-baterai-player", "05-lirik"),
    "baru": ("92-jam", "N1-penyimpanan", "L1-eq-bluetooth"),
    "malam": ("R1-malam", "S2-depan-id", "Q1-urutkan"),
    "cara": ("M0-ganti-lagu", "M1-kembali", "M2-buka-kunci"),
    "riwayat": ("L5-beranda", "L7-riwayat", "L3-menu-album"),
    "daftar": ("02-album", "03-isi-album", "18-isi-playlist"),
    "playlist": ("93-daftar", "93-baru", "93-sering"),
    "urutan": ("J1-dibawa", "J2-urungkan", "J5-menu-playlist"),
    "unduh": ("K0-mulai", "K1-berjalan", "K2-selesai"),
    "folder": ("H0-folder", "H1-isi-folder", "G1-dilanjutkan"),
    "suara": ("H7-crossfeed", "H2-dsd", "H3-dsd-info"),
    "huruf": ("98-lirik-0-1", "98-lirik-1-1", "98-lirik-2-1"),
    "terjemahan": ("V1-terjemahan", "V2-terjemahan-dua-panjang", "V4-tanpa-terjemahan"),
    "terjemah-online": ("V7-izin", "V20-arti", "V17-setelan-id"),
    "bagikan": ("80-bagikan-lirik", "76-bagikan-info", "78-bagikan-sampul"),
    "warna": ("61-warna", "62-beranda-Langit", "66-player-timer-nanti"),
    "cari": ("A5-cari-senja", "A6-hasil-senja", "B0-lanjut"),
    "pilihan": ("88-layar", "89-latar-1", "91-baterai-sehat"),
    "sumber": ("94-tanpa-waktu", "96b-lirik-internet", "97-cadangan"),
    "tentang": ("F0-tentang", "F3-tersedia", "F13-yang-baru"),
    "rangkuman": ("94-november", "94-november-tabel", "94-bulan-bulan"),
    "disc": ("25-bluetooth", "23-setelan-disc", "09-geser-waktu"),
    "wifi": ("30-tanpa-wifi", "33-wifi", "34-papan-ketik"),
    "cek": ("22-pengaturan", "28-cek"),
}
mask = Image.new("L", (1440, 1440), 0)
ImageDraw.Draw(mask).ellipse((0, 0, 1439, 1439), fill=255)
mask = mask.resize((360, 360), Image.LANCZOS)
for name, shots in LISTS.items():
    sheet = Image.new("RGBA", (384 * len(shots) - 24, 360), (0, 0, 0, 0))
    for i, shot in enumerate(shots):
        sheet.paste(Image.open(f"{sys.argv[1]}/{shot}.png").convert("RGB"), (i * 384, 0), mask)
    sheet.save(f"docs/gambar/{name}.png", optimize=True)
