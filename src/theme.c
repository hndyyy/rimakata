#include "theme.h"

#include <string.h>

#include "draw.h"
#include "util.h"

/* The original eight: accent only, on black. They are kept as they were, so that nobody's choice changes. */
#define O(name, accent) {(name), {0x000000, 0xFFFFFF, 0, 0, 0}, 0, 0}

/* The ones that came later: full palettes, with their own ground and ink. */
#define F(name, ground, ink, dim, accent, wash, surf, raise) \
    {(name), {(ground), (ink), (dim), (accent), (wash)}, (surf), (raise)}

static const theme_preset themes[] = {
    O("Koral",     0xFF86A5),
    O("Jingga",    0xFF9466),
    O("Madu",      0xFFCB52),
    O("Limau",     0xC4F04A),
    O("Mint",      0x57E0B0),
    O("Langit",    0x66C4FF),
    O("Lavender",  0xB09CFF),
    O("Perak",     0xE6E6EC),
    /* Catppuccin */
    F("Catppuccin Mocha",     0x1E1E2E, 0xCDD6F4, 0xA6ADC8, 0xCBA6F7, 0x302D41, 0x313244, 0x45475A),
    F("Catppuccin Macchiato", 0x24273A, 0xCAD3F5, 0xA6ADA8, 0xC6A0F6, 0x36293F, 0x363A4F, 0x494D64),
    F("Catppuccin Frappe",    0x303446, 0xC6D0F5, 0xA5ADCE, 0xCA9EE6, 0x41374E, 0x414559, 0x51576D),
    F("Catppuccin Latte",     0xEFF1F5, 0x4C4F69, 0x6C6F85, 0x8839EF, 0xE6E0F0, 0xE6E9EF, 0xDCE0E8),
    /* Nord */
    F("Nord",                 0x2E3440, 0xECEFF4, 0xD8DEE9, 0x88C0D0, 0x3B4252, 0x3B4252, 0x434C5E),
    /* Dracula */
    F("Dracula",              0x282A36, 0xF8F8F2, 0xBABABA, 0xBD93F9, 0x3A3142, 0x44475A, 0x44475A),
    /* Gruvbox */
    F("Gruvbox Dark",         0x282828, 0xEBDBB2, 0xA89984, 0xD3869B, 0x3C2832, 0x3C3836, 0x504945),
    /* Tokyo Night */
    F("Tokyo Night",          0x1A1B26, 0xC0CAF5, 0xA9B1D6, 0xBB9AF7, 0x24223B, 0x24283B, 0x414868),
    /* Rose Pine */
    F("Rose Pine",            0x191724, 0xE0DEF4, 0x908CAA, 0xC4A7E7, 0x211F30, 0x26233A, 0x2A2837),
    /* Solarized */
    F("Solarized Dark",       0x002B36, 0x93A1A1, 0x657B83, 0x268BD2, 0x07323E, 0x073642, 0x094048),
    F("Solarized Light",      0xFDF6E3, 0x586E75, 0x93A1A1, 0x268BD2, 0xEDE0CB, 0xEEE8D5, 0xEEE8D5),
    /* Pastel */
    F("Pastel Pink",          0x1A1221, 0xF0E0F0, 0xC0A0C0, 0xF5A3C7, 0x2A1A2A, 0x2A1A2A, 0x3A2535),
    F("Pastel Mint",          0x1A2520, 0xE0F5ED, 0xA0C0B0, 0x87D4BE, 0x20302A, 0x20302A, 0x2A3A34),
    F("Pastel Lavender",      0x1E1A2E, 0xE8E0F5, 0xB0A0C8, 0xB8A0E8, 0x2A2540, 0x2A2540, 0x352F50),
    F("Pastel Peach",         0x221A18, 0xF5E8E0, 0xC0A8A0, 0xF5B894, 0x2A201E, 0x2A201E, 0x3A2A28),
    F("Pastel Sky",           0x182228, 0xE0F0F5, 0xA0B8C0, 0x94D2E8, 0x1E2A30, 0x1E2A30, 0x28343A),
    /* Kanagawa */
    F("Kanagawa",             0x1F1F28, 0xDCD7BA, 0x938AA9, 0x957FB8, 0x2A2A37, 0x2A2A37, 0x363646),
    /* Everforest */
    F("Everforest Dark",      0x2D353B, 0xD3C6AA, 0x9DA992, 0xA7C080, 0x343F44, 0x343F44, 0x3D484D),
    /* Custom: set by hand */
    F("Custom",               0x000000, 0xFFFFFF, 0xBBADB3, 0xFF86A5, 0x3B0D22, 0x241B20, 0x3A2D34),
};

/* What the custom one is: it begins as the first theme, and is changed by hand. */
palette custom_palette = {0x000000, 0xFFFFFF, 0xBBADB3, 0xFF86A5, 0x3B0D22};
uint32_t custom_surface = 0x241B20, custom_raised = 0x3A2D34;
bool custom_set;

int theme_count(void)
{
    return (int)ARRAY_LEN(themes);
}

const theme_preset *theme_get(int i)
{
    return i >= 0 && i < (int)ARRAY_LEN(themes) ? &themes[i] : &themes[0];
}

/* For the original eight: the ground is black, the ink is white, and the rest is taken from the accent, as draw_theme did. */
static uint32_t tint(uint32_t accent, double grey, double share)
{
    uint32_t v = 0;
    for (int shift = 16; shift >= 0; shift -= 8)
        v = v << 8 | (uint32_t)(grey + (accent >> shift & 255) * share);
    return v;
}

void theme_apply(int i)
{
    const theme_preset *t = theme_get(i);
    if (i < THEME_ORIGINAL) {
        uint32_t accent = t->colors.accent;
        plain_colors = (palette){.ground = 0x000000, .ink = 0xFFFFFF, .dim = tint(accent, 157, 0.12),
                                 .accent = accent, .wash = tint(accent, 0, 0.22)};
        surface_color = tint(accent, 17, 0.08);
        raised_color = tint(accent, 30, 0.115);
    } else if (custom_set && i == (int)ARRAY_LEN(themes) - 1) {
        theme_apply_custom();
    } else {
        plain_colors = t->colors;
        surface_color = t->surface;
        raised_color = t->raised;
    }
    colors = plain_colors;
}

void theme_apply_custom(void)
{
    plain_colors = custom_palette;
    surface_color = custom_surface;
    raised_color = custom_raised;
    colors = plain_colors;
}
