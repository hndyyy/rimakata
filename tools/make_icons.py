"""Font ikon kecil dari Material Icons Round. Pakai: make_icons.py MaterialIconsRound-Regular.otf MaterialIconsRound-Regular.codepoints
Hasil: assets/fonts/ikon.otf dan src/icons.h"""
import sys, tempfile
from fontTools import subset
from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.ttLib import TTFont
names = """play_arrow pause skip_next skip_previous shuffle repeat repeat_one favorite favorite_border lyrics queue_music album person sell
playlist_play playlist_add playlist_remove music_note settings more_horiz expand_more chevron_left add remove check check_circle wifi delete
folder_open close backspace graphic_eq refresh logout language memory space_bar keyboard_capslock queue_play_next volume_up tune bluetooth headphones info share usb palette bedtime bolt hearing search all_inclusive lock travel_explore battery_std brightness_6 wallpaper timer thermostat battery_saver keyboard_arrow_up schedule whatshot format_size
replay_15 forward_15 folder compare_arrows drag_handle undo swap_vert file_download remove_circle_outline history lightbulb sd_card edit sort dark_mode auto_awesome calendar_month keyboard notifications""".split()
font, codes = sys.argv[1:3]
table = dict(l.split() for l in open(codes))

def parts(glyph):
    """The closed lines a glyph is drawn with, with the space each one takes."""
    pen, out = RecordingPen(), []
    glyph.draw(pen)
    for op, points in pen.value:
        if op == "moveTo": out.append([])
        out[-1].append((op, points))
    return [(min(x for _, p in o for x, _ in p), o) for o in out]

# There are jumps of 10 and of 5 seconds, but none of 15: the 0 of the one gives way to the 5 of the other. And the digits grow,
# or nobody could read them on a screen as small as this.
f = TTFont(font); drawn, shapes = f.getGlyphSet(), f["CFF "].cff.topDictIndex[0].CharStrings
for way in ("replay", "forward"):
    ten, five = (f.getBestCmap()[int(table[way + n], 16)] for n in ("_10", "_5"))
    ring, one, zero, _ = sorted(parts(drawn[ten]), key=lambda p: p[0])
    left, digit = max(parts(drawn[five]), key=lambda p: p[0])
    pen = T2CharStringPen(drawn[ten].width, drawn)
    side = [x for _, p in ring[1] for x, _ in p]; middle = (min(side) + max(side)) / 2
    grown = lambda x, y: (round((x - 258) * 1.4 + middle), round((y - 216) * 1.4 + 222))
    for by, shape, place in ((0, ring[1], lambda x, y: (x, y)), (0, one[1], grown), (zero[0] - left, digit, grown)):
        for op, points in shape: getattr(pen, op)(*(place(x + by, y) for x, y in points))
    old = shapes[ten]; shapes[ten] = pen.getCharString(old.private, old.globalSubrs)
    table[way + "_15"] = table[way + "_10"]
folder = tempfile.TemporaryDirectory(); font = folder.name + "/ikon.otf"; f.save(font)
subset.main([font, "--unicodes=" + ",".join(table[n] for n in names), "--no-layout-closure", "--layout-features=", "--output-file=assets/fonts/ikon.otf", "--desubroutinize", "--no-hinting"])
with open("src/icons.h", "w", newline="\n") as f:
    f.write("/* Dibuat oleh tools/make_icons.py dari Material Icons (Google, Apache 2.0). */\n#ifndef RK_ICONS_H\n#define RK_ICONS_H\n")
    for n in names:
        f.write('#define IC_%s "%s"\n' % (n.upper(), "".join("\\x%02X" % b for b in chr(int(table[n], 16)).encode())))
    f.write("#endif\n")
