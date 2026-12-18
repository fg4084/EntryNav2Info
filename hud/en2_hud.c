/* En2Info full-screen HUD (EntryNav2 / EntryEvo).
 *
 * Draws the approved v7 EVA orange-red single page at 1280x480:
 *   - static background from /opt/en2info/bg_<lang>.bgra (design/make_hud_bg.py)
 *   - dynamic values from /tmp/en2info.state (written by the En2Info HMI plugin)
 *   - FreeType text from en2-cn.ttf and en2-num.ttf
 *   - Wayland shm surface + IVI LayerManager full-screen layer (same mechanism as surface_probe)
 *
 * Usage:
 *   en2-hud                       live data, Wayland full screen until signalled/stop file
 *   en2-hud --demo                sample data, live Wayland
 *   en2-hud --demo --dump out.bgra   render one frame offline (BGRA raw), no Wayland
 *   --assets DIR (default /opt/en2info), --state PATH (default /tmp/en2info.state)
 *   --lang zh|en (default: $EN2_LANG, then $ASSETS/lang, then zh)
 *   --theme orange|green (default: /var/local/data/EntryNav2Info/settings.txt, then orange)
 *   --settings PATH (persistent settings file), --no-vmost (do not watch OPTION/volume keys)
 *   --duration SEC (0 = forever), --surface 0x... --layer 0x...
 */

#define _GNU_SOURCE
#include "en2_state.h"
#include "vmost_input.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------ colours */
typedef struct {
    uint32_t primary, orange, amber, alert, text, text_dim, track, line;
    uint32_t pill_bg, shift_dim, red_dim, target;
} Palette;

static Palette g_pal = {
    0xFFFF4A1Au, 0xFFFF7A00u, 0xFFFFB24Au, 0xFFE60023u,
    0xFFF2F4FFu, 0xFFA9A3A0u, 0xFF2A1412u, 0xFF3A1614u,
    0xFF140A0Au, 0xFF703E12u, 0xFF680E18u, 0xFFFFB24Au
};

#define COL_PRIMARY  (g_pal.primary)
#define COL_ORANGE   (g_pal.orange)
#define COL_AMBER    (g_pal.amber)
#define COL_ALERT    (g_pal.alert)
#define COL_TEXT     (g_pal.text)
#define COL_TEXT_DIM (g_pal.text_dim)
#define COL_TRACK    (g_pal.track)
#define COL_LINE     (g_pal.line)
#define COL_PILL_BG  (g_pal.pill_bg)
#define COL_SHIFT_DIM (g_pal.shift_dim)
#define COL_RED_DIM  (g_pal.red_dim)
#define COL_TARGET   (g_pal.target)

#define HUD_W 1280
#define HUD_H 480

static uint32_t* g_bg = NULL;
static FT_Library g_ft = NULL;
static FT_Face g_face_cn = NULL;
static FT_Face g_face_num = NULL;
static char g_assets_dir[512] = "/opt/en2info";
static int g_demo = 0;
static int g_lang_en = 0;
static int g_theme_en = 0;
static int g_use_vmost = 1;
static const char* g_settings_path = "/var/local/data/EntryNav2Info/settings.txt";
static volatile sig_atomic_t g_stop = 0;

static void set_theme(int green) {
    if (green) {
        g_pal.primary = 0xFF14FF64u;
        g_pal.orange = 0xFF46FF96u;
        g_pal.amber = 0xFFA0FFC3u;
        g_pal.alert = 0xFFFF2D3Cu;
        g_pal.text = 0xFFE1FFEBu;
        g_pal.text_dim = 0xFF73B996u;
        g_pal.track = 0xFF072315u;
        g_pal.line = 0xFF103E26u;
        g_pal.pill_bg = 0xFF010D07u;
        g_pal.shift_dim = 0xFF144828u;
        g_pal.red_dim = 0xFF3C0E12u;
        g_pal.target = 0xFFFF2D3Cu;
    } else {
        g_pal.primary = 0xFFFF4A1Au;
        g_pal.orange = 0xFFFF7A00u;
        g_pal.amber = 0xFFFFB24Au;
        g_pal.alert = 0xFFE60023u;
        g_pal.text = 0xFFF2F4FFu;
        g_pal.text_dim = 0xFFA9A3A0u;
        g_pal.track = 0xFF2A1412u;
        g_pal.line = 0xFF3A1614u;
        g_pal.pill_bg = 0xFF140A0Au;
        g_pal.shift_dim = 0xFF703E12u;
        g_pal.red_dim = 0xFF680E18u;
        g_pal.target = 0xFFFFB24Au;
    }
}

static void on_signal(int sig) { (void)sig; g_stop = 1; }

static void hlog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[hud] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

/* ------------------------------------------------------------------ FreeType text */
static unsigned long utf8_next(const char** ps) {
    const unsigned char* s = (const unsigned char*)*ps;
    unsigned long c;
    int n;
    if (*s < 0x80) { c = *s; n = 1; }
    else if ((*s & 0xE0) == 0xC0) { c = *s & 0x1F; n = 2; }
    else if ((*s & 0xF0) == 0xE0) { c = *s & 0x0F; n = 3; }
    else if ((*s & 0xF8) == 0xF0) { c = *s & 0x07; n = 4; }
    else { *ps = (const char*)(s + 1); return '?'; }
    s++;
    for (int i = 1; i < n; ++i) {
        if ((*s & 0xC0) != 0x80) {
            *ps = (const char*)s;
            return '?';
        }
        c = (c << 6) | (*s & 0x3F);
        s++;
    }
    *ps = (const char*)s;
    return c;
}

static int text_width(FT_Face face, int size, const char* s) {
    if (!face || !s) return 0;
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)size);
    int w = 0;
    const char* p = s;
    while (*p) {
        unsigned long cp = utf8_next(&p);
        if (FT_Load_Char(face, (FT_ULong)cp, FT_LOAD_DEFAULT) != 0) continue;
        w += (int)(face->glyph->advance.x >> 6);
    }
    return w;
}

/* align: 0 left, 1 right, 2 center. y is the PIL-style ascender-top coordinate. */
static void draw_text_face(uint32_t* fb, int x, int y, FT_Face face, int size,
                           uint32_t color, int align, const char* s) {
    if (!face || !s || !*s) return;
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)size);
    int width = text_width(face, size, s);
    int asc = (int)((face->size->metrics.ascender + 32) >> 6);
    int baseline = y + asc;
    int pen = x;
    if (align == 1) pen -= width;
    else if (align == 2) pen -= width / 2;
    int cr = (color >> 16) & 0xFF;
    int cg = (color >> 8) & 0xFF;
    int cb = color & 0xFF;
    const char* p = s;
    while (*p) {
        unsigned long cp = utf8_next(&p);
        if (FT_Load_Char(face, (FT_ULong)cp, FT_LOAD_RENDER) != 0) continue;
        FT_GlyphSlot g = face->glyph;
        int gx = pen + g->bitmap_left;
        int gy = baseline - g->bitmap_top;
        unsigned bw = g->bitmap.width, bh = g->bitmap.rows;
        const unsigned char* src = g->bitmap.buffer;
        int pitch = g->bitmap.pitch;
        if (src && g->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
            for (unsigned row = 0; row < bh; ++row) {
                int yy = gy + (int)row;
                if (yy < 0 || yy >= HUD_H) continue;
                const unsigned char* sr = src + (long)row * pitch;
                for (unsigned col = 0; col < bw; ++col) {
                    unsigned a = sr[col];
                    if (!a) continue;
                    int xx = gx + (int)col;
                    if (xx < 0 || xx >= HUD_W) continue;
                    uint32_t dst = fb[(size_t)yy * HUD_W + (size_t)xx];
                    int dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
                    int r = (cr * (int)a + dr * (255 - (int)a)) / 255;
                    int gg = (cg * (int)a + dg * (255 - (int)a)) / 255;
                    int b = (cb * (int)a + db * (255 - (int)a)) / 255;
                    fb[(size_t)yy * HUD_W + (size_t)xx] = 0xFF000000u | ((uint32_t)r << 16) |
                                                          ((uint32_t)gg << 8) | (uint32_t)b;
                }
            }
        }
        pen += (int)(g->advance.x >> 6);
    }
}

static void draw_cn(uint32_t* fb, int x, int y, int size, uint32_t color, int align, const char* s) {
    draw_text_face(fb, x, y, g_face_cn, size, color, align, s);
}
static void draw_num(uint32_t* fb, int x, int y, int size, uint32_t color, int align, const char* s) {
    draw_text_face(fb, x, y, g_face_num, size, color, align, s);
}

/* ------------------------------------------------------------------ primitives */
static void fill_rect(uint32_t* fb, int x, int y, int w, int h, uint32_t color) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > HUD_W ? HUD_W : x + w, y1 = y + h > HUD_H ? HUD_H : y + h;
    for (int yy = y0; yy < y1; ++yy) {
        uint32_t* row = fb + (size_t)yy * HUD_W;
        for (int xx = x0; xx < x1; ++xx) row[xx] = color;
    }
}

static void fill_circle(uint32_t* fb, int cx, int cy, int r, uint32_t color) {
    if (r <= 0) return;
    for (int dy = -r; dy <= r; ++dy) {
        int dx = (int)sqrt((double)(r * r - dy * dy));
        fill_rect(fb, cx - dx, cy + dy, 2 * dx + 1, 1, color);
    }
}

static void draw_line(uint32_t* fb, int x0, int y0, int x1, int y1, uint32_t color, int width) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        fill_rect(fb, x0, y0, width, width, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void rounded_fill(uint32_t* fb, int x, int y, int w, int h, int r, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int row = 0; row < h; ++row) {
        int inset = 0;
        int dy = -1;
        if (row < r) dy = r - row - 1;
        else if (row >= h - r) dy = row - (h - r);
        if (dy >= 0) {
            inset = r - (int)(sqrt((double)(r * r - dy * dy)) + 0.5);
            if (inset < 0) inset = 0;
        }
        fill_rect(fb, x + inset, y + row, w - 2 * inset, 1, color);
    }
}

static uint32_t blend_color(uint32_t a, uint32_t b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    int r = ar + (int)((br - ar) * t + 0.5f);
    int g = ag + (int)((bg - ag) * t + 0.5f);
    int bl = ab + (int)((bb - ab) * t + 0.5f);
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

static int round_int(float x) { return x >= 0 ? (int)(x + 0.5f) : (int)(x - 0.5f); }

/* ------------------------------------------------------------------ bars */
static void seg_bar(uint32_t* fb, int x, int y, int w, int h, int n, int lit, float peak, int peak_valid) {
    if (n <= 0) return;
    float gap = 3.0f;
    float sw = (w - gap * (n - 1)) / n;
    if (lit < 0) lit = 0;
    if (lit > n) lit = n;
    for (int i = 0; i < n; ++i) {
        float xx = x + i * (sw + gap);
        uint32_t col;
        if (i < lit) col = blend_color(COL_PRIMARY, COL_ORANGE, i / (float)(lit > 1 ? lit - 1 : 1));
        else col = COL_TRACK;
        fill_rect(fb, round_int(xx), y, round_int(sw), h, col);
    }
    if (peak_valid) {
        if (peak < 0) peak = 0;
        if (peak > 1) peak = 1;
        int px = x + (int)(w * peak);
        fill_rect(fb, px - 1, y - 4, 2, 4, COL_AMBER);
        fill_rect(fb, px - 1, y + h + 1, 2, 3, COL_AMBER);
    }
}

static void rpm_bar(uint32_t* fb, int x, int y, int w, int h, int n, int lit, float peak,
                    int peak_valid, int shift_start, int shift_end, int redline_start, int max_rpm) {
    float gap = 3.0f;
    float sw = (w - gap * (n - 1)) / n;
    int i_shift0 = (int)(shift_start * (float)n / max_rpm + 0.5f);
    int i_shift1 = (int)(shift_end * (float)n / max_rpm + 0.5f);
    int i_red = (int)(redline_start * (float)n / max_rpm + 0.5f);
    if (lit < 0) lit = 0;
    if (lit > n) lit = n;
    for (int i = 0; i < n; ++i) {
        float xx = x + i * (sw + gap);
        uint32_t col;
        if (i >= i_red) col = i < lit ? COL_ALERT : COL_RED_DIM;
        else if (i >= i_shift0 && i < i_shift1) col = i < lit ? COL_AMBER : COL_SHIFT_DIM;
        else col = i < lit ? blend_color(COL_PRIMARY, COL_ORANGE, i / (float)(lit > 1 ? lit - 1 : 1)) : COL_TRACK;
        fill_rect(fb, round_int(xx), y, round_int(sw), h, col);
    }
    if (peak_valid) {
        if (peak < 0) peak = 0;
        if (peak > 1) peak = 1;
        int px = x + (int)(w * peak);
        fill_rect(fb, px - 1, y - 5, 2, 5, COL_TEXT);
        fill_rect(fb, px, y + h + 1, 1, 3, COL_TEXT);
    }
    int xs0 = x + (int)(w * shift_start / (float)max_rpm);
    int xs1 = x + (int)(w * shift_end / (float)max_rpm);
    fill_rect(fb, xs0, y - 8, xs1 - xs0, 1, COL_AMBER);
    fill_rect(fb, xs0 - 1, y - 11, 2, 10, COL_AMBER);
    fill_rect(fb, xs1 - 1, y - 11, 2, 10, COL_AMBER);
    char lab[32];
    snprintf(lab, sizeof lab, g_lang_en ? "SHIFT %d-%d" : "换挡 %d-%d", shift_start, shift_end);
    draw_cn(fb, (xs0 + xs1) / 2, y - 31, 11, COL_AMBER, 2, lab);
    int xr = x + (int)(w * redline_start / (float)max_rpm);
    fill_rect(fb, xr - 1, y - 11, 2, 10, COL_ALERT);
    snprintf(lab, sizeof lab, g_lang_en ? "REDLINE %d+" : "红线 %d+", redline_start);
    draw_cn(fb, xr + 7, y - 31, 11, COL_ALERT, 0, lab);
}

/* ------------------------------------------------------------------ state & maxima */
typedef struct {
    int have_water, water;
    int have_oil, oil;
    int have_power, power_ps;
    int have_torque, torque;
    int have_rpm, rpm;
    int have_speed, speed;
    int have_g;
    float g, lat, lon;       /* max total and max |lat|, |lon| in g */
} Maxima;

static int have_state = 0;
static En2State g_snap;
static Maxima g_max;

static void fill_demo_state(En2State* s) {
    memset(s, 0, sizeof *s);
    s->magic = EN2_STATE_MAGIC;
    s->version = EN2_STATE_VERSION;
    s->size = (uint32_t)sizeof *s;
    s->valid_mask = (1u << 20) - 1u;
    s->rpm = 2350;
    s->torque = 180;
    s->coolant = 92;
    s->oil = 104;
    s->pedal = 24;
    s->pedal_eco = 18;
    s->gear = 8; /* D4 */
    s->speed_actual = 68;
    s->speed_displayed = 68;
    s->accel_lat = 0.58f * 9.81f;
    s->accel_lon = 0.21f * 9.81f;
    s->brake = 0;
    s->steer_angle = 12.5f;
    s->steer_speed = 0.0f;
    s->dsc_active = 0;
    s->start_stop_status = 128;
    s->terminal_status = 13;
    s->vehicle_condition = 11;
    s->terminal_status_30b = 13;
    s->engine_status = 2;
    s->shift_indicator = 0;
    s->time_year = 2026;
    s->time_month = 12;
    s->time_date = 17;
    s->time_hour = 16;
    s->time_minute = 54;
    s->time_second = 0;
    s->time_weekday = 4;
}

static void demo_maxima(Maxima* m) {
    memset(m, 0, sizeof *m);
    m->have_water = 1; m->water = 98;
    m->have_oil = 1; m->oil = 112;
    m->have_power = 1; m->power_ps = 132;
    m->have_torque = 1; m->torque = 240;
    m->have_rpm = 1; m->rpm = 4120;
    m->have_speed = 1; m->speed = 132;
    m->have_g = 1; m->g = 0.72f; m->lat = 0.58f; m->lon = 0.42f;
}

static void maxima_from_state(Maxima* m, const En2State* s) {
    memset(m, 0, sizeof *m);
    uint32_t mv = s->max_valid;
    if (mv & EN2_MAX_WATER) { m->have_water = 1; m->water = s->max_coolant; }
    if (mv & EN2_MAX_OIL) { m->have_oil = 1; m->oil = s->max_oil; }
    if (mv & EN2_MAX_POWER) { m->have_power = 1; m->power_ps = s->max_power_ps; }
    if (mv & EN2_MAX_TORQUE) { m->have_torque = 1; m->torque = s->max_torque; }
    if (mv & EN2_MAX_RPM) { m->have_rpm = 1; m->rpm = s->max_rpm; }
    if (mv & EN2_MAX_SPEED) { m->have_speed = 1; m->speed = s->max_speed; }
    if (mv & EN2_MAX_G) {
        m->have_g = 1;
        m->g = s->max_g;
        m->lat = s->max_g_lat;
        m->lon = s->max_g_lon;
    }
}

/* ------------------------------------------------------------------ snapshot file */
static volatile En2State* g_state_map = NULL;

static int state_try_map(const char* path) {
    if (g_state_map) return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    void* p = mmap(NULL, sizeof(En2State), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return -1;
    g_state_map = (volatile En2State*)p;
    return 0;
}

static int state_snapshot(En2State* out) {
    if (!g_state_map) return 0;
    for (int tries = 0; tries < 50; ++tries) {
        __sync_synchronize();
        uint32_t s1 = g_state_map->seq;
        if (s1 & 1u) continue;
        memcpy(out, (const void*)(const En2State*)g_state_map, sizeof(En2State));
        __sync_synchronize();
        uint32_t s2 = g_state_map->seq;
        if (s1 == s2) {
            if (out->magic != EN2_STATE_MAGIC || out->version != EN2_STATE_VERSION ||
                out->size != (uint32_t)sizeof(En2State)) return 0;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ weekday */
static const char* WEEKDAY_CN[7] = {"日", "一", "二", "三", "四", "五", "六"};
static const char* WEEKDAY_EN[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static int weekday_from_ymd(int y, int m, int d) {
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[(m + 11) % 12] + d) % 7;
}

/* ------------------------------------------------------------------ HUD drawing */
static int pill(uint32_t* fb, int x, int y, const char* text, uint32_t dot) {
    int tw = text_width(g_face_cn, 11, text);
    int w = tw + 28;
    rounded_fill(fb, x, y, w, 20, 3, COL_LINE);
    rounded_fill(fb, x + 1, y + 1, w - 2, 18, 2, COL_PILL_BG);
    fill_circle(fb, x + 11, y + 10, 3, dot);
    draw_cn(fb, x + 18, y + 4, 11, COL_AMBER, 0, text);
    return x + w + 8;
}

static void draw_header(uint32_t* fb, const En2State* st) {
    int px = 492;
    const char* dsc = "DSC --";
    uint32_t dsc_dot = COL_AMBER;
    if (st && (st->valid_mask & EN2_V_DSC)) {
        if (st->dsc_active == 0) { dsc = "DSC ON"; dsc_dot = COL_ORANGE; }
        else { dsc = "DSC ACT"; dsc_dot = COL_ALERT; }
    }
    px = pill(fb, px, 12, dsc, dsc_dot);
    const char* ss = g_lang_en ? "START/STOP --" : "启停 --";
    uint32_t ss_dot = COL_AMBER;
    if (st && (st->valid_mask & EN2_V_STARTSTOP) && (st->valid_mask & EN2_V_ENGINE_STATUS) &&
        st->engine_status == 2) {
        ss = g_lang_en ? "START/STOP READY" : "启停 READY";
        ss_dot = COL_AMBER;
    }
    px = pill(fb, px, 12, ss, ss_dot);
    const char* ign = g_lang_en ? "IGNITION --" : "点火 --";
    uint32_t ign_dot = COL_AMBER;
    if (st && (st->valid_mask & EN2_V_KEY)) {
        if (st->terminal_status > 0) { ign = g_lang_en ? "IGNITION RUN" : "点火 RUN"; ign_dot = COL_PRIMARY; }
        else { ign = g_lang_en ? "IGNITION OFF" : "点火 OFF"; ign_dot = COL_AMBER; }
    } else if (st && (st->valid_mask & EN2_V_ENGINE_STATUS) && st->engine_status == 2) {
        ign = g_lang_en ? "IGNITION RUN" : "点火 RUN";
        ign_dot = COL_PRIMARY;
    }
    px = pill(fb, px, 12, ign, ign_dot);

    int year = 0, month = 0, date = 0, hour = 0, minute = 0;
    if (st && (st->valid_mask & EN2_V_TIME)) {
        year = st->time_year; month = st->time_month; date = st->time_date;
        hour = st->time_hour; minute = st->time_minute;
    } else {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        year = tmv.tm_year + 1900; month = tmv.tm_mon + 1; date = tmv.tm_mday;
        hour = tmv.tm_hour; minute = tmv.tm_min;
    }
    char tbuf[16];
    snprintf(tbuf, sizeof tbuf, "%02d:%02d", hour, minute);
    draw_num(fb, 1196, 14, 19, COL_TEXT, 0, tbuf);
    int wd = (year > 1900 && month >= 1 && month <= 12 && date >= 1) ? weekday_from_ymd(year, month, date) : 0;
    char dbuf[32];
    if (g_lang_en) snprintf(dbuf, sizeof dbuf, "%02d-%02d %s", month, date, WEEKDAY_EN[wd]);
    else snprintf(dbuf, sizeof dbuf, "%02d-%02d 周%s", month, date, WEEKDAY_CN[wd]);
    draw_cn(fb, 1188, 19, 11, COL_AMBER, 1, dbuf);
}

static void draw_temp_card(uint32_t* fb, const En2State* st, const Maxima* m, int x, int y,
                           const char* label, int is_oil) {
    int valid = 0, value = 0, max_valid = 0, max_value = 0;
    int lo = 50, hi = is_oil ? 150 : 130;
    if (st) {
        if (is_oil) {
            if (st->valid_mask & EN2_V_OIL) { valid = 1; value = st->oil; }
        } else {
            if (st->valid_mask & EN2_V_COOLANT) { valid = 1; value = st->coolant; }
        }
    }
    if (is_oil) { max_valid = m->have_oil; max_value = m->oil; }
    else { max_valid = m->have_water; max_value = m->water; }

    char buf[32];
    if (max_valid) snprintf(buf, sizeof buf, g_lang_en ? "MAX %d" : "最高 %d", max_value);
    else snprintf(buf, sizeof buf, g_lang_en ? "MAX --" : "最高 --");
    draw_cn(fb, x + 250 - 12, y + 14, 12, COL_AMBER, 1, buf);

    if (valid) snprintf(buf, sizeof buf, "%d", value);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, x + 14, y + 22, 76, COL_PRIMARY, 0, buf);
    int vw = text_width(g_face_num, 76, buf);
    draw_cn(fb, x + 14 + vw + 6, y + 22 + 54, 19, COL_ORANGE, 0, "°C");

    int lit = valid ? round_int(22.0f * (value - lo) / (hi - lo)) : 0;
    int peak_valid = 0;
    float peak = 0;
    if (max_valid) {
        peak = (max_value - lo) / (float)(hi - lo);
        peak_valid = 1;
    }
    seg_bar(fb, x + 14, y + 153 - 23, 222, 11, 22, lit, peak, peak_valid);
}

static void draw_g(uint32_t* fb, const En2State* st, const Maxima* m, int x, int y) {
    int have_lat = st && (st->valid_mask & EN2_V_ACCEL_LAT);
    int have_lon = st && (st->valid_mask & EN2_V_ACCEL_LON);
    float lat = 0, lon = 0, total = 0;
    int have_total = have_lat && have_lon;
    if (have_lat) lat = st->accel_lat / 9.81f;
    if (have_lon) lon = st->accel_lon / 9.81f;
    if (have_total) total = sqrtf(lat * lat + lon * lon);

    int cx = x + 104, cy = y + 176, rad = 90;
    fill_circle(fb, cx, cy, 2, COL_TARGET);
    if (have_total) {
        float pl = lat, pn = lon;
        if (pl > 2) pl = 2;
        if (pl < -2) pl = -2;
        if (pn > 2) pn = 2;
        if (pn < -2) pn = -2;
        int px = cx + (int)(pl / 2.0f * rad);
        int py = cy - (int)(pn / 2.0f * rad);
        draw_line(fb, cx, cy, px, py, COL_ORANGE, 2);
        fill_circle(fb, px, py, 8, COL_PRIMARY);
        fill_circle(fb, px, py, 3, COL_TEXT);
    }

    int bx = x + 196;
    char buf[64];
    if (have_total) snprintf(buf, sizeof buf, "%.2f", total);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, bx, y + 40, 54, COL_PRIMARY, 0, buf);
    int vw = text_width(g_face_num, 54, buf);
    draw_cn(fb, bx + vw + 6, y + 40 + 38, 19, COL_ORANGE, 0, "g");

    int yy = y + 126;
    if (have_lat) snprintf(buf, sizeof buf, "%.2f", lat);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, bx + 42, yy, 20, COL_PRIMARY, 0, buf);
    if (have_lon) snprintf(buf, sizeof buf, "%.2f", lon);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, bx + 42, yy + 32, 20, COL_PRIMARY, 0, buf);

    int yy2 = yy + 78;
    if (m->have_g) snprintf(buf, sizeof buf, "%.2f g", m->g);
    else snprintf(buf, sizeof buf, "-- g");
    draw_num(fb, bx + 42, yy2, 18, COL_AMBER, 0, buf);
    if (m->have_g) {
        snprintf(buf, sizeof buf, g_lang_en ? "LAT %.2f / LON %.2f" : "横 %.2f / 纵 %.2f", m->lat, m->lon);
    } else snprintf(buf, sizeof buf, g_lang_en ? "LAT -- / LON --" : "横 -- / 纵 --");
    draw_cn(fb, bx, yy2 + 28, 11, COL_TEXT_DIM, 0, buf);
}

static void gear_text(const En2State* st, char* out, size_t n) {
    out[0] = 0;
    if (!st || !(st->valid_mask & EN2_V_GEAR)) { snprintf(out, n, "--"); return; }
    int g = st->gear;
    if (g == 1) snprintf(out, n, "N");
    else if (g == 2) snprintf(out, n, "R");
    else if (g == 3) snprintf(out, n, "P");
    else if (g == 4) snprintf(out, n, "D");
    else if (g >= 5 && g <= 12) snprintf(out, n, "D%d", g - 4);
    else snprintf(out, n, "--");
}

static void draw_hero(uint32_t* fb, const En2State* st, const Maxima* m) {
    int hx = 620, hy = 44;
    char buf[128];
    int have_spd = st && (st->valid_mask & EN2_V_SPEED);
    int have_disp = st && (st->valid_mask & EN2_V_SPEED_DISP);
    if (have_spd) snprintf(buf, sizeof buf, "%d", st->speed_actual);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, hx + 14, hy + 24, 100, COL_PRIMARY, 0, buf);
    int vw = text_width(g_face_num, 100, buf);
    draw_cn(fb, hx + 14 + vw + 8, hy + 24 + 64, 17, COL_ORANGE, 0, "km/h");

    char mixed[128];
    char dispbuf[16], maxbuf[16];
    if (have_disp) snprintf(dispbuf, sizeof dispbuf, "%d", st->speed_displayed);
    else if (have_spd) snprintf(dispbuf, sizeof dispbuf, "%d", st->speed_actual);
    else snprintf(dispbuf, sizeof dispbuf, "--");
    if (m->have_speed) snprintf(maxbuf, sizeof maxbuf, "%d", m->speed);
    else snprintf(maxbuf, sizeof maxbuf, "--");
    snprintf(mixed, sizeof mixed,
             g_lang_en ? "DISPLAY %s · MAX SPEED %s km/h" : "表显 %s · 最高车速 %s km/h",
             dispbuf, maxbuf);
    draw_cn(fb, hx + 14, hy + 120, 11, COL_AMBER, 0, mixed);

    char gb[8];
    gear_text(st, gb, sizeof gb);
    draw_num(fb, hx + 260, hy + 46, 48, COL_TEXT, 2, gb);

    if (st && (st->valid_mask & EN2_V_PEDAL)) snprintf(buf, sizeof buf, "%d%%", st->pedal);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, hx + 80, hy + 190, 26, COL_PRIMARY, 0, buf);
    if (st && (st->valid_mask & EN2_V_PEDAL_ECO)) {
        snprintf(buf, sizeof buf, g_lang_en ? "ECO %d%%" : "经济 %d%%", st->pedal_eco);
    } else snprintf(buf, sizeof buf, g_lang_en ? "ECO --" : "经济 --");
    draw_cn(fb, hx + 330 - 14, hy + 198, 11, COL_AMBER, 1, buf);

    if (st && (st->valid_mask & EN2_V_BRAKE)) snprintf(buf, sizeof buf, "%d", st->brake);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, hx + 80, hy + 226, 26, COL_PRIMARY, 0, buf);

    if (st && (st->valid_mask & EN2_V_STEER)) snprintf(buf, sizeof buf, "%+.1f°", st->steer_angle);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, hx + 80, hy + 262, 26, COL_PRIMARY, 0, buf);
    if (st && (st->valid_mask & EN2_V_STEER_SPEED)) {
        snprintf(buf, sizeof buf, g_lang_en ? "STEER RATE %.1f°/s" : "角速度 %.1f°/s", st->steer_speed);
    } else snprintf(buf, sizeof buf, g_lang_en ? "STEER RATE --" : "角速度 --");
    draw_cn(fb, hx + 330 - 14, hy + 270, 11, COL_AMBER, 1, buf);
}

static void draw_power_card(uint32_t* fb, const En2State* st, const Maxima* m, int y, int is_torque) {
    int x = 960;
    char buf[64], valbuf[32], maxbuf[32], unit[8], extra[32];
    int valid = 0;
    int value = 0;
    if (is_torque) {
        snprintf(unit, sizeof unit, "Nm");
        valid = st && (st->valid_mask & EN2_V_TORQUE);
        value = valid ? st->torque : 0;
        if (m->have_torque) snprintf(maxbuf, sizeof maxbuf, g_lang_en ? "MAX %d Nm" : "最高 %d Nm", m->torque);
        else snprintf(maxbuf, sizeof maxbuf, g_lang_en ? "MAX -- Nm" : "最高 -- Nm");
        extra[0] = 0;
    } else {
        snprintf(unit, sizeof unit, "PS");
        valid = st && (st->valid_mask & EN2_V_TORQUE) && (st->valid_mask & EN2_V_RPM);
        int ps = 0, kw = 0;
        if (valid) {
            ps = round_int((float)st->torque * (float)st->rpm / 7023.5f);
            kw = round_int(ps * 0.73549875f);
        }
        value = ps;
        if (m->have_power) snprintf(maxbuf, sizeof maxbuf, g_lang_en ? "MAX %d PS" : "最高 %d PS", m->power_ps);
        else snprintf(maxbuf, sizeof maxbuf, g_lang_en ? "MAX -- PS" : "最高 -- PS");
        if (valid) snprintf(extra, sizeof extra, "%d kW", kw);
        else snprintf(extra, sizeof extra, "-- kW");
    }
    draw_cn(fb, x + 300 - 12, y + 14, 12, COL_AMBER, 1, maxbuf);
    if (valid) snprintf(valbuf, sizeof valbuf, "%d", value);
    else snprintf(valbuf, sizeof valbuf, "--");
    draw_num(fb, x + 14, y + 20, 76, COL_PRIMARY, 0, valbuf);
    int vw = text_width(g_face_num, 76, valbuf);
    int ux = x + 14 + vw + 6;
    draw_cn(fb, ux, y + 20 + 54, 19, COL_ORANGE, 0, unit);
    if (extra[0]) {
        ux += text_width(g_face_cn, 19, unit) + 8;
        draw_cn(fb, ux, y + 20 + 64, 10, COL_AMBER, 0, extra);
    }
    int lit = valid ? round_int(24.0f * (float)value / (is_torque ? 300.0f : 200.0f)) : 0;
    float peak = 0;
    int peak_valid = 0;
    if (is_torque) {
        if (m->have_torque) { peak = m->torque / 300.0f; peak_valid = 1; }
    } else {
        if (m->have_power) { peak = m->power_ps / 200.0f; peak_valid = 1; }
    }
    (void)buf;
    seg_bar(fb, x + 14, y + 153 - 23, 272, 11, 24, lit, peak, peak_valid);
}

static void draw_rpm(uint32_t* fb, const En2State* st, const Maxima* m) {
    int SY = 368;
    char buf[64];
    int valid = st && (st->valid_mask & EN2_V_RPM);
    if (valid) snprintf(buf, sizeof buf, "%d", st->rpm);
    else snprintf(buf, sizeof buf, "--");
    draw_num(fb, 36, SY + 26, 56, COL_PRIMARY, 0, buf);
    int vw = text_width(g_face_num, 56, buf);
    draw_cn(fb, 36 + vw + 6, SY + 26 + 40, 18, COL_ORANGE, 0, "rpm");
    if (m->have_rpm) snprintf(buf, sizeof buf, g_lang_en ? "MAX %d rpm" : "最高 %d rpm", m->rpm);
    else snprintf(buf, sizeof buf, g_lang_en ? "MAX -- rpm" : "最高 -- rpm");
    draw_cn(fb, 300, SY + 62, 13, COL_AMBER, 0, buf);
    int lit = valid ? round_int(70.0f * (float)st->rpm / 7000.0f) : 0;
    float peak = 0;
    int peak_valid = 0;
    if (m->have_rpm) { peak = m->rpm / 7000.0f; peak_valid = 1; }
    rpm_bar(fb, 300, SY + 34, 946, 16, 70, lit, peak, peak_valid, 5000, 6000, 6000, 7000);
}

static void draw_frame(uint32_t* fb, int have, const En2State* st) {
    memcpy(fb, g_bg, (size_t)HUD_W * HUD_H * 4);
    const En2State* s = have ? st : NULL;
    draw_header(fb, s);
    draw_temp_card(fb, s, &g_max, 20, 44, "水温", 0);
    draw_temp_card(fb, s, &g_max, 20, 205, "机油温度", 1);
    draw_g(fb, s, &g_max, 280, 44);
    draw_hero(fb, s, &g_max);
    draw_power_card(fb, s, &g_max, 44, 0);
    draw_power_card(fb, s, &g_max, 205, 1);
    draw_rpm(fb, s, &g_max);
}

/* ------------------------------------------------------------------ Wayland / LayerManager (from surface_probe) */
struct Wl {
    int fd;
    uint32_t next_id;
    uint32_t registry, compositor, shm, ivi;
    uint32_t surface;
    uint32_t pending_cb;
    int callback_done;
    int error;
    char errmsg[256];
    uint32_t buffers[2];
    int busy[2];
    uint8_t rbuf[65536];
    size_t rlen;
};

#define ILM "/usr/bin/LayerManagerControl"
#define COMPOSITOR_CONF "/etc/wayland/compositor.conf"
#define SURFACE_ID 0x7eac0001u
#define LAYER_ID 0x80000000u

static const char* ilm_path(void) {
    const char* e = getenv("EN2_ILM");
    return (e && *e) ? e : ILM;
}
static const char* compositor_conf_path(void) {
    const char* e = getenv("EN2_COMPOSITOR_CONF");
    return (e && *e) ? e : COMPOSITOR_CONF;
}

static uint32_t wl_new_id(struct Wl* w) {
    uint32_t id = w->next_id++;
    if (id >= 0xf0000000u) { w->error = 1; snprintf(w->errmsg, sizeof w->errmsg, "object id overflow"); }
    return id;
}
static int wl_send(struct Wl* w, uint32_t obj, uint32_t opcode, const uint32_t* args, int nargs, int pass_fd) {
    uint32_t msg[128];
    const uint32_t words = (uint32_t)(2 + nargs);
    if (words * 4u > (uint32_t)sizeof msg || words > 0xffffu) return -1;
    msg[0] = obj;
    msg[1] = (opcode & 0xffffu) | ((words * 4u) << 16);
    for (int i = 0; i < nargs; ++i) msg[2 + i] = args[i];
    struct iovec iov;
    iov.iov_base = msg;
    iov.iov_len = words * 4u;
    struct msghdr mh;
    memset(&mh, 0, sizeof mh);
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
    char cbuf[CMSG_SPACE(sizeof(int))];
    if (pass_fd >= 0) {
        memset(cbuf, 0, sizeof cbuf);
        mh.msg_control = cbuf;
        mh.msg_controllen = CMSG_SPACE(sizeof(int));
        struct cmsghdr* cm = CMSG_FIRSTHDR(&mh);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &pass_fd, sizeof(int));
    }
    ssize_t n;
    do { n = sendmsg(w->fd, &mh, MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    if (n < 0) { w->error = 1; snprintf(w->errmsg, sizeof w->errmsg, "sendmsg: %s", strerror(errno)); return -1; }
    size_t off = (size_t)n, total = words * 4u;
    while (off < total) {
        ssize_t m = send(w->fd, (const char*)msg + off, total - off, MSG_NOSIGNAL);
        if (m < 0) { if (errno == EINTR) continue; w->error = 1; return -1; }
        off += (size_t)m;
    }
    return 0;
}
static int wl_put_string(uint32_t* args, int n, const char* s) {
    size_t len = strlen(s) + 1;
    size_t words = (len + 3) / 4;
    args[n++] = (uint32_t)len;
    uint8_t* dst = (uint8_t*)(args + n);
    memset(dst, 0, words * 4);
    memcpy(dst, s, len);
    return n + (int)words;
}
static const char* wl_get_string(const uint32_t** pp, const uint32_t* end) {
    if (*pp + 1 > end) return NULL;
    uint32_t len = *(*pp)++;
    if (len == 0) return NULL;
    size_t words = (len + 3) / 4;
    if (*pp + words > end) { *pp = end; return NULL; }
    const char* s = (const char*)*pp;
    if (s[len - 1] != '\0') return NULL;
    *pp += words;
    return s;
}
static int wl_registry_bind(struct Wl* w, uint32_t name, const char* iface, uint32_t version, uint32_t* slot) {
    if (*slot) return 0;
    uint32_t id = wl_new_id(w);
    uint32_t args[32];
    int n = 0;
    args[n++] = name;
    n = wl_put_string(args, n, iface);
    args[n++] = version;
    args[n++] = id;
    if (wl_send(w, w->registry, 0, args, n, -1) < 0) return -1;
    *slot = id;
    return 0;
}
static int wl_handle_message(struct Wl* w, uint32_t obj, uint32_t opcode, const uint32_t* args, uint32_t nargs) {
    if (obj == 1 && opcode == 0) {
        if (nargs >= 2) {
            const uint32_t* p = args + 2;
            const char* m = wl_get_string(&p, args + nargs);
            w->error = 1;
            snprintf(w->errmsg, sizeof w->errmsg, "compositor error: %s", m ? m : "?");
        } else { w->error = 1; snprintf(w->errmsg, sizeof w->errmsg, "compositor error"); }
        return -1;
    }
    if (obj == w->registry && opcode == 0) {
        if (nargs < 3) return 0;
        uint32_t name = args[0];
        const uint32_t* p = args + 1;
        const char* iface = wl_get_string(&p, args + nargs);
        if (!iface || p >= args + nargs) return 0;
        uint32_t ver = *p;
        if (ver > 1) ver = 1;
        if (!strcmp(iface, "wl_compositor")) wl_registry_bind(w, name, iface, ver, &w->compositor);
        else if (!strcmp(iface, "wl_shm")) wl_registry_bind(w, name, iface, ver, &w->shm);
        else if (!strcmp(iface, "ivi_application")) wl_registry_bind(w, name, iface, ver, &w->ivi);
        return 0;
    }
    for (int i = 0; i < 2; ++i) {
        if (obj == w->buffers[i] && opcode == 0) { w->busy[i] = 0; return 0; }
    }
    if (w->pending_cb && obj == w->pending_cb && opcode == 0) { w->callback_done = 1; return 0; }
    return 0;
}
static int wl_dispatch(struct Wl* w, int timeout_ms) {
    if (w->error) return -1;
    struct pollfd pfd;
    pfd.fd = w->fd; pfd.events = POLLIN; pfd.revents = 0;
    int r = poll(&pfd, 1, timeout_ms);
    if (r < 0) { if (errno == EINTR) return 0; w->error = 1; return -1; }
    if (r == 0) return 0;
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) { w->error = 1; snprintf(w->errmsg, sizeof w->errmsg, "compositor disconnected"); return -1; }
    if (!(pfd.revents & POLLIN)) return 0;
    if (w->rlen == sizeof w->rbuf) { w->error = 1; return -1; }
    ssize_t n = recv(w->fd, w->rbuf + w->rlen, sizeof w->rbuf - w->rlen, 0);
    if (n < 0) { if (errno == EINTR || errno == EAGAIN) return 0; w->error = 1; return -1; }
    if (n == 0) { w->error = 1; snprintf(w->errmsg, sizeof w->errmsg, "compositor closed"); return -1; }
    w->rlen += (size_t)n;
    size_t off = 0;
    while (w->rlen - off >= 8) {
        const uint32_t* h = (const uint32_t*)(w->rbuf + off);
        uint32_t obj = h[0], opcode = h[1] & 0xffffu, size = h[1] >> 16;
        if (size < 8 || (size & 3u)) { w->error = 1; return -1; }
        if (w->rlen - off < size) break;
        if (wl_handle_message(w, obj, opcode, (const uint32_t*)(w->rbuf + off + 8), (size - 8) / 4) < 0) return -1;
        off += size;
    }
    if (off) { memmove(w->rbuf, w->rbuf + off, w->rlen - off); w->rlen -= off; }
    return 0;
}
static int wl_roundtrip(struct Wl* w) {
    uint32_t cb = wl_new_id(w);
    uint32_t args[1];
    args[0] = cb;
    w->pending_cb = cb;
    w->callback_done = 0;
    if (wl_send(w, 1, 0, args, 1, -1) < 0) return -1;
    while (!w->callback_done) {
        if (wl_dispatch(w, -1) < 0) return -1;
        if (g_stop) return -1;
    }
    w->pending_cb = 0;
    return 0;
}
static int wl_connect_socket(struct Wl* w) {
    char path[512];
    const char* xdg = getenv("XDG_RUNTIME_DIR");
    const char* disp = getenv("WAYLAND_DISPLAY");
    const char* dirs[3];
    int ndirs = 0;
    dirs[ndirs++] = (xdg && *xdg) ? xdg : "/run/system/0";
    if (!xdg || strcmp(dirs[0], "/run/system/0")) dirs[ndirs++] = "/run/system/0";
    if (!xdg || strcmp(dirs[0], "/run/user/0")) dirs[ndirs++] = "/run/user/0";
    const char* name = (disp && *disp) ? disp : "wayland-0";
    for (int i = 0; i < ndirs; ++i) {
        snprintf(path, sizeof path, "%s/%s", dirs[i], name);
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof addr);
        addr.sun_family = AF_UNIX;
        if (strlen(path) >= sizeof addr.sun_path) { close(fd); continue; }
        strcpy(addr.sun_path, path);
        if (connect(fd, (struct sockaddr*)&addr, sizeof addr) == 0) {
            w->fd = fd;
            return 0;
        }
        close(fd);
    }
    return -1;
}
static int wl_setup(struct Wl* w, uint32_t ivi_id, uint32_t** out_pixels) {
    memset(w, 0, sizeof *w);
    w->fd = -1;
    w->next_id = 2;
    if (wl_connect_socket(w) < 0) { hlog("cannot connect to Wayland socket"); return -1; }
    w->registry = wl_new_id(w);
    uint32_t args[1];
    args[0] = w->registry;
    if (wl_send(w, 1, 1, args, 1, -1) < 0) return -1;
    if (wl_roundtrip(w) < 0) return -1;
    if (wl_roundtrip(w) < 0) return -1;
    if (!w->compositor || !w->shm || !w->ivi) { hlog("compositor lacks wl_compositor/wl_shm/ivi_application"); return -1; }
    w->surface = wl_new_id(w);
    args[0] = w->surface;
    if (wl_send(w, w->compositor, 0, args, 1, -1) < 0) return -1;
    uint32_t ivi_surf = wl_new_id(w);
    uint32_t ia[3] = {ivi_id, w->surface, ivi_surf};
    if (wl_send(w, w->ivi, 0, ia, 3, -1) < 0) return -1;
    const size_t one = (size_t)HUD_W * HUD_H * 4;
    const size_t total = one * 2;
    char tmpl[256];
    snprintf(tmpl, sizeof tmpl, "%s/en2-hud-XXXXXX",
             (getenv("XDG_RUNTIME_DIR") && *getenv("XDG_RUNTIME_DIR")) ? getenv("XDG_RUNTIME_DIR") : "/tmp");
    int fd = mkstemp(tmpl);
    if (fd < 0) { snprintf(tmpl, sizeof tmpl, "/tmp/en2-hud-XXXXXX"); fd = mkstemp(tmpl); }
    if (fd < 0) { hlog("mkstemp: %s", strerror(errno)); return -1; }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    unlink(tmpl);
    if (ftruncate(fd, (off_t)total) != 0) { close(fd); return -1; }
    uint32_t* px = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) { close(fd); return -1; }
    memset(px, 0, total);
    uint32_t pool = wl_new_id(w);
    uint32_t pa[2] = {pool, (uint32_t)total};
    if (wl_send(w, w->shm, 0, pa, 2, fd) < 0) { close(fd); munmap(px, total); return -1; }
    close(fd);
    for (int i = 0; i < 2; ++i) {
        uint32_t bid = wl_new_id(w);
        uint32_t ba[6] = {bid, (uint32_t)(one * (size_t)i), HUD_W, HUD_H, HUD_W * 4, 0};
        if (wl_send(w, pool, 0, ba, 6, -1) < 0) { munmap(px, total); return -1; }
        w->buffers[i] = bid;
    }
    if (wl_roundtrip(w) < 0) { munmap(px, total); return -1; }
    *out_pixels = px;
    return 0;
}
static int wl_present(struct Wl* w, int index) {
    uint32_t a[3] = {w->buffers[index], 0, 0};
    if (wl_send(w, w->surface, 1, a, 3, -1) < 0) return -1;
    uint32_t d[4] = {0, 0, HUD_W, HUD_H};
    if (wl_send(w, w->surface, 2, d, 4, -1) < 0) return -1;
    if (wl_send(w, w->surface, 6, NULL, 0, -1) < 0) return -1;
    w->busy[index] = 1;
    return 0;
}
static int choose_buffer(struct Wl* w, int timeout_ms) {
    int waited = 0;
    for (;;) {
        for (int i = 0; i < 2; ++i) if (!w->busy[i]) return i;
        if (w->error) return -1;
        if (waited >= timeout_ms) return -1;
        if (wl_dispatch(w, 20) < 0) return -1;
        waited += 20;
    }
}

static int file_read_all(const char* path, char* buf, size_t cap, size_t* len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t used = 0;
    while (used + 1 < cap) {
        ssize_t n = read(fd, buf + used, cap - 1 - used);
        if (n < 0) { if (errno == EINTR) continue; close(fd); return -1; }
        if (n == 0) break;
        used += (size_t)n;
    }
    close(fd);
    buf[used] = 0;
    *len = used;
    return 0;
}

static int render_order_top_first(int* top_first) {
    char buf[65536 + 1];
    size_t len = 0;
    const char* conf = compositor_conf_path();
    if (file_read_all(conf, buf, sizeof buf, &len) < 0) return -1;
    int found = 0, value = 0, bad = 0;
    char* save = NULL;
    for (char* line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char* hash = strchr(line, '#');
        if (hash) *hash = 0;
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char* k = line;
        while (*k == ' ' || *k == '\t' || *k == '\r') ++k;
        char* ke = eq - 1;
        while (ke >= k && (*ke == ' ' || *ke == '\t' || *ke == '\r')) *ke-- = 0;
        if (strcmp(k, "genivi-flip-renderorder") != 0) continue;
        char* v = eq + 1;
        while (*v == ' ' || *v == '\t') ++v;
        char* ve = v + strlen(v);
        while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t' || ve[-1] == '\r')) *--ve = 0;
        if (!strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "yes") || !strcmp(v, "on")) value = 1;
        else if (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "no") || !strcmp(v, "off")) value = 0;
        else bad = 1;
        ++found;
    }
    if (bad || found > 1) return -1;
    *top_first = (found == 1) ? value : 0;
    return 0;
}

static int ilm_run(const char* cmd, char* out, size_t outsz) {
    if (out && outsz) out[0] = 0;
    FILE* f = popen(cmd, "r");
    if (!f) return -1;
    char buf[1024];
    size_t used = 0;
    while (fgets(buf, sizeof buf, f)) {
        size_t n = strlen(buf);
        if (out && used + 1 < outsz) {
            size_t take = n;
            if (take > outsz - 1 - used) take = outsz - 1 - used;
            memcpy(out + used, buf, take);
            used += take;
            out[used] = 0;
        }
    }
    int st = pclose(f);
    int ok = (st != -1 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
    if (out) {
        if (strstr(out, "Interpreter error:")) ok = 0;
        const char* mark = "LayerManagerService returned: ";
        const char* p = strstr(out, mark);
        if (p && strncmp(p + strlen(mark), "success", 7) != 0) ok = 0;
    }
    return ok ? 0 : -1;
}
static int ilm_get_layer_order(uint32_t layer, uint32_t* ids, int max, int* count) {
    char cmd[256], out[4096];
    snprintf(cmd, sizeof cmd, "%s get layer 0x%x 2>&1", ilm_path(), layer);
    if (ilm_run(cmd, out, sizeof out) < 0) return -1;
    const char* p = strstr(out, "render order:");
    if (!p) return -1;
    p += strlen("render order:");
    while (*p == ' ' || *p == '\t') ++p;
    int bracket = (*p == '[');
    if (bracket) ++p;
    int n = 0;
    for (;;) {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == ']') { ++p; bracket = 0; continue; }
        if (*p == '\0' || *p == '\n' || *p == '\r') break;
        uint32_t value;
        char* end;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            unsigned long v = strtoul(p + 2, &end, 16);
            if (end == p + 2) return -1;
            value = (uint32_t)v;
            p = end;
        } else if (*p >= '0' && *p <= '9') {
            unsigned long dec = strtoul(p, &end, 10);
            if (end == p || *end != '(') return -1;
            p = end + 1;
            if (!(p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))) return -1;
            unsigned long hex = strtoul(p + 2, &end, 16);
            if (end == p + 2 || *end != ')' || hex != dec) return -1;
            value = (uint32_t)hex;
            p = end + 1;
        } else return -1;
        if (n >= max) return -1;
        for (int i = 0; i < n; ++i) if (ids[i] == value) return -1;
        ids[n++] = value;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == ',') { ++p; continue; }
        if (*p == ']') { ++p; bracket = 0; continue; }
        if (*p == '\0' || *p == '\n' || *p == '\r') break;
        return -1;
    }
    *count = n;
    return 0;
}
static int ilm_set_layer_order(uint32_t layer, const uint32_t* ids, int n) {
    char cmd[1024];
    int used = snprintf(cmd, sizeof cmd, "%s set layer 0x%x render order", ilm_path(), layer);
    for (int i = 0; i < n && used < (int)sizeof cmd - 16; ++i)
        used += snprintf(cmd + used, sizeof cmd - (size_t)used, "%s0x%x", i ? "," : " ", ids[i]);
    if (used < (int)sizeof cmd - 3) used += snprintf(cmd + used, sizeof cmd - (size_t)used, " 2>&1");
    char out[2048];
    return ilm_run(cmd, out, sizeof out);
}
static int ilm_simple(const char* fmt, ...) {
    char body[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "%s%s", ilm_path(), body);
    char out[2048];
    return ilm_run(cmd, out, sizeof out);
}
static int ilm_set_surface_opacity(uint32_t surface, double opacity) {
    return ilm_simple(" set surface 0x%x opacity %.2f 2>&1", surface, opacity);
}
static int ilm_wait_surface(uint32_t surface, struct Wl* w, int timeout_ms) {
    int waited = 0;
    while (waited < timeout_ms && !g_stop) {
        char cmd[256], out[4096];
        snprintf(cmd, sizeof cmd, "%s get surface 0x%x 2>&1", ilm_path(), surface);
        if (ilm_run(cmd, out, sizeof out) == 0 &&
            (strstr(out, "resolution") || strstr(out, "visibility"))) return 0;
        if (w) wl_dispatch(w, 100);
        waited += 100;
    }
    return -1;
}
static int ilm_attach_fullscreen(uint32_t surface, uint32_t layer) {
    int top_first = 0;
    if (render_order_top_first(&top_first) < 0) return -1;
    uint32_t order[64];
    int n = 0;
    if (ilm_get_layer_order(layer, order, 64, &n) < 0) return -1;
    /* Make sure a previous dim/peek did not leave this surface translucent. */
    (void)ilm_set_surface_opacity(surface, 1.0);
    if (ilm_simple(" set surface 0x%x visibility 0 2>&1", surface) < 0) return -1;
    if (ilm_simple(" set surface 0x%x source region 0 0 %d %d 2>&1", surface, HUD_W, HUD_H) < 0) return -1;
    if (ilm_simple(" set surface 0x%x destination region 0 0 %d %d 2>&1", surface, HUD_W, HUD_H) < 0) return -1;
    int present = 0;
    for (int i = 0; i < n; ++i) if (order[i] == surface) present = 1;
    if (!present) {
        if (n >= 64) return -1;
        if (top_first) { memmove(order + 1, order, (size_t)n * sizeof order[0]); order[0] = surface; }
        else order[n] = surface;
        ++n;
    }
    if (ilm_set_layer_order(layer, order, n) < 0) return -1;
    if (ilm_simple(" set surface 0x%x visibility 1 2>&1", surface) < 0) return -1;
    return 0;
}
static void ilm_detach(uint32_t surface, uint32_t layer) {
    ilm_simple(" set surface 0x%x visibility 0 2>&1", surface);
    uint32_t order[64];
    int n = 0;
    if (ilm_get_layer_order(layer, order, 64, &n) < 0) return;
    int out = 0;
    for (int i = 0; i < n; ++i) if (order[i] != surface) order[out++] = order[i];
    if (out != n) ilm_set_layer_order(layer, order, out);
}

/* ------------------------------------------------------------------ assets */
static int load_assets(void) {
    char path[1024];
    snprintf(path, sizeof path, "%s/en2-cn.ttf", g_assets_dir);
    FT_Error err = FT_Init_FreeType(&g_ft);
    if (err != 0) { hlog("FT_Init_FreeType error %d", err); return -1; }
    err = FT_New_Face(g_ft, path, 0, &g_face_cn);
    if (err != 0) { hlog("cannot load %s (FT error %d)", path, err); return -1; }
    snprintf(path, sizeof path, "%s/en2-num.ttf", g_assets_dir);
    err = FT_New_Face(g_ft, path, 0, &g_face_num);
    if (err != 0) { hlog("cannot load %s (FT error %d)", path, err); return -1; }
    snprintf(path, sizeof path, "%s/bg_%s_%s.bgra", g_assets_dir,
             g_theme_en ? "green" : "orange", g_lang_en ? "en" : "zh");
    if (access(path, R_OK) != 0) {
        snprintf(path, sizeof path, "%s/bg_%s.bgra", g_assets_dir, g_lang_en ? "en" : "zh");
        if (access(path, R_OK) != 0) snprintf(path, sizeof path, "%s/bg.bgra", g_assets_dir);
    }
    FILE* f = fopen(path, "rb");
    if (!f) { hlog("cannot open %s", path); return -1; }
    g_bg = (uint32_t*)malloc((size_t)HUD_W * HUD_H * 4);
    if (!g_bg) { fclose(f); return -1; }
    size_t got = fread(g_bg, 1, (size_t)HUD_W * HUD_H * 4, f);
    fclose(f);
    if (got != (size_t)HUD_W * HUD_H * 4) { hlog("short background %s", path); return -1; }
    return 0;
}

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void load_lang_config(void) {
    char path[1024];
    char buf[32];
    snprintf(path, sizeof path, "%s/lang", g_assets_dir);
    FILE* f = fopen(path, "r");
    if (!f) return;
    if (fgets(buf, sizeof buf, f)) {
        char* p = buf;
        while (*p == ' ' || *p == '\t') ++p;
        if (strncmp(p, "en", 2) == 0) g_lang_en = 1;
        else if (strncmp(p, "zh", 2) == 0) g_lang_en = 0;
    }
    fclose(f);
}

/* Persistent settings written by the HMI plugin:
 *   theme=orange|green
 *   lang=zh|en
 * Returns -1 when a key is absent. */
static void read_settings_file(int* theme, int* lang) {
    *theme = -1;
    *lang = -1;
    FILE* f = fopen(g_settings_path, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "theme=", 6) == 0) {
            if (strstr(line, "green")) *theme = 1;
            else if (strstr(line, "orange")) *theme = 0;
        } else if (strncmp(line, "lang=", 5) == 0) {
            if (strstr(line, "en")) *lang = 1;
            else if (strstr(line, "zh")) *lang = 0;
        }
    }
    fclose(f);
}

/* clock_gettime is in librt on eglibc 2.15: link -lrt; host has it in libc. */

int main(int argc, char** argv) {
    printf("En2Info HUD starting\n");
    fflush(stdout);
    const char* dump_path = NULL;
    const char* state_path = EN2_STATE_PATH;
    uint32_t surface_id = SURFACE_ID, layer_id = LAYER_ID;
    int duration = 0;
    int lang_choice = -1;
    int theme_choice = -1;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--demo")) g_demo = 1;
        else if (!strcmp(argv[i], "--assets") && i + 1 < argc) snprintf(g_assets_dir, sizeof g_assets_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) state_path = argv[++i];
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump_path = argv[++i];
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc) duration = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--surface") && i + 1 < argc) surface_id = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--layer") && i + 1 < argc) layer_id = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--lang") && i + 1 < argc) {
            const char* l = argv[++i];
            if (!strcmp(l, "en")) lang_choice = 1;
            else if (!strcmp(l, "zh")) lang_choice = 0;
            else { hlog("unknown language %s", l); return 2; }
        }
        else if (!strcmp(argv[i], "--theme") && i + 1 < argc) {
            const char* t = argv[++i];
            if (!strcmp(t, "green")) theme_choice = 1;
            else if (!strcmp(t, "orange")) theme_choice = 0;
            else { hlog("unknown theme %s", t); return 2; }
        }
        else if (!strcmp(argv[i], "--settings") && i + 1 < argc) g_settings_path = argv[++i];
        else if (!strcmp(argv[i], "--no-vmost")) g_use_vmost = 0;
        else { hlog("unknown argument %s", argv[i]); return 2; }
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    setenv("XDG_RUNTIME_DIR", "/run/system/0", 0);
    setenv("WAYLAND_DISPLAY", "wayland-0", 0);

    int settings_theme = -1, settings_lang = -1;
    read_settings_file(&settings_theme, &settings_lang);
    if (lang_choice >= 0) {
        g_lang_en = lang_choice;
    } else {
        const char* e = getenv("EN2_LANG");
        if (e && *e) {
            if (strncmp(e, "en", 2) == 0) g_lang_en = 1;
            else if (strncmp(e, "zh", 2) == 0) g_lang_en = 0;
        } else if (settings_lang >= 0) {
            g_lang_en = settings_lang;
        } else {
            load_lang_config();
        }
    }
    if (theme_choice >= 0) g_theme_en = theme_choice;
    else if (settings_theme >= 0) g_theme_en = settings_theme;
    else g_theme_en = 0;
    set_theme(g_theme_en);
    hlog("theme=%s lang=%s", g_theme_en ? "green" : "orange", g_lang_en ? "en" : "zh");

    if (load_assets() < 0) return 1;
    state_try_map(state_path);

    if (g_demo) {
        fill_demo_state(&g_snap);
        demo_maxima(&g_max);
        have_state = 1;
    }

    if (dump_path) {
        if (!g_demo) {
            have_state = state_snapshot(&g_snap);
            if (have_state) maxima_from_state(&g_max, &g_snap);
        }
        uint32_t* fb = (uint32_t*)malloc((size_t)HUD_W * HUD_H * 4);
        if (!fb) return 1;
        draw_frame(fb, have_state, &g_snap);
        FILE* f = fopen(dump_path, "wb");
        if (!f) { hlog("cannot write %s", dump_path); free(fb); return 1; }
        fwrite(fb, 1, (size_t)HUD_W * HUD_H * 4, f);
        fclose(f);
        free(fb);
        printf("wrote %s\n", dump_path);
        return 0;
    }

    int lockfd = -1;
    if (!g_demo) {
        lockfd = open("/tmp/en2info.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0666);
        if (lockfd >= 0 && flock(lockfd, LOCK_EX | LOCK_NB) != 0) {
            hlog("another HUD is running");
            return 1;
        }
        FILE* pf = fopen("/tmp/en2info.pid", "w");
        if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }
    }
    unlink("/tmp/en2info.stop");

    struct Wl wl;
    uint32_t* pixels = NULL;
    if (wl_setup(&wl, surface_id, &pixels) < 0) {
        hlog("Wayland setup failed: %s", wl.errmsg);
        return 1;
    }
    if (!g_demo) {
        if (!have_state) {
            have_state = state_snapshot(&g_snap);
            if (have_state) maxima_from_state(&g_max, &g_snap);
        }
    }
    int idx = choose_buffer(&wl, 1000);
    if (idx < 0) { hlog("no free buffer"); return 1; }
    uint32_t* fb = pixels + (size_t)HUD_W * HUD_H * (size_t)idx;
    draw_frame(fb, have_state, &g_snap);
    if (wl_present(&wl, idx) < 0) { hlog("present failed"); return 1; }
    if (ilm_wait_surface(surface_id, &wl, 5000) < 0) { hlog("surface did not appear"); return 1; }
    if (ilm_attach_fullscreen(surface_id, layer_id) < 0) { hlog("LayerManager attach failed"); return 1; }
    if (g_use_vmost) en2_vmost_start();
    printf("HUD active surface=0x%x layer=0x%x\n", surface_id, layer_id);
    fflush(stdout);

    long start = now_ms();
    long next_frame = start;
    int volume_peek = 0;
    int volume_peek_mode = 0; /* 1 = surface dimmed, 2 = surface hidden */
    long volume_peek_until = 0;
    while (!g_stop) {
        long now_peek = now_ms();
        if (en2_vmost_take_volume_key()) {
            if (!volume_peek) {
                if (ilm_set_surface_opacity(surface_id, 0.25) == 0) {
                    volume_peek = 1;
                    volume_peek_mode = 1;
                } else if (ilm_simple(" set surface 0x%x visibility 0 2>&1", surface_id) == 0) {
                    volume_peek = 1;
                    volume_peek_mode = 2;
                } else {
                    hlog("cannot dim HUD for the native volume bar");
                }
            }
            if (volume_peek) volume_peek_until = now_peek + 2500;
        }
        if (volume_peek && now_peek >= volume_peek_until) {
            if (volume_peek_mode == 1) (void)ilm_set_surface_opacity(surface_id, 1.0);
            else if (volume_peek_mode == 2) (void)ilm_simple(" set surface 0x%x visibility 1 2>&1", surface_id);
            volume_peek = 0;
            volume_peek_mode = 0;
            volume_peek_until = 0;
        }
        if (duration > 0 && now_ms() - start >= (long)duration * 1000L) break;
        if (access("/tmp/en2info.stop", F_OK) == 0) break;
        if (en2_vmost_take_option()) {
            hlog("OPTIONS pressed; leaving the HUD so the HMI option menu can be used");
            break;
        }
        if (!g_demo) {
            if (!have_state) state_try_map(state_path);
            if (have_state) {
                En2State snap;
                if (state_snapshot(&snap)) { g_snap = snap; maxima_from_state(&g_max, &g_snap); have_state = 1; }
            }
        }
        int bi = choose_buffer(&wl, 5000);
        if (bi < 0) { if (wl.error) break; continue; }
        uint32_t* fbuf = pixels + (size_t)HUD_W * HUD_H * (size_t)bi;
        draw_frame(fbuf, have_state, &g_snap);
        if (wl_present(&wl, bi) < 0) break;
        next_frame += 200;
        long now = now_ms();
        if (next_frame < now - 400) next_frame = now;
        long remain = next_frame - now;
        if (remain > 0) {
            while (remain > 0 && !g_stop) {
                int step = remain > 20 ? 20 : (int)remain;
                if (wl_dispatch(&wl, step) < 0) { g_stop = 1; break; }
                remain -= step;
            }
        }
    }
    if (volume_peek) {
        if (volume_peek_mode == 1) (void)ilm_set_surface_opacity(surface_id, 1.0);
        else if (volume_peek_mode == 2) (void)ilm_simple(" set surface 0x%x visibility 1 2>&1", surface_id);
        volume_peek = 0;
        volume_peek_mode = 0;
    }
    ilm_detach(surface_id, layer_id);
    printf("HUD exit\n");
    fflush(stdout);
    if (!g_demo) {
        unlink("/tmp/en2info.pid");
        unlink("/tmp/en2info.stop");
        if (lockfd >= 0) close(lockfd);
    }
    // release resources (process exits anyway)
    if (g_face_cn) FT_Done_Face(g_face_cn);
    if (g_face_num) FT_Done_Face(g_face_num);
    if (g_ft) FT_Done_FreeType(g_ft);
    if (g_bg) free(g_bg);
    if (wl.fd >= 0) close(wl.fd);
    return 0;
}
