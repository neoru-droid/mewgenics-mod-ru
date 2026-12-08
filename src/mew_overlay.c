#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mew_save.h"
#include "mew_live.h"
#include "mew_overlay.h"
#include "neoru_fullscreen_guard.h"

#define MEW_MOD_VER_W     L"1.0.1"
#define MEW_SITE_URL_RU_W L"https://neoru-droid.github.io/games/mewgenics/?utm_source=overlay&utm_campaign=mewgenics"
#define MEW_SITE_URL_EN_W L"https://neoru-droid.github.io/en/games/mewgenics/?utm_source=overlay&utm_campaign=mewgenics"
#define MEW_BOOSTY_URL_W  L"https://boosty.to/cd_tixo?utm_source=overlay&utm_campaign=mewgenics"

typedef HINSTANCE (WINAPI *FnShellExecuteW)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);

static void open_url_lazy(const wchar_t* url) {
    /* Load shell32 lazily on click to avoid circular version.dll -> shell32.dll -> version.dll loader lock. */
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    if (!sh) return;
    FnShellExecuteW fn = (FnShellExecuteW)(void*)GetProcAddress(sh, "ShellExecuteW");
    if (fn) fn(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}

/* Minimal Flat GDI+ C API bindings (native Windows gdiplus.dll, zero C++ runtime bloat) */
typedef int GpStatus;
typedef uint32_t ARGB;
typedef void GpGraphics;
typedef void GpBrush;
typedef void GpSolidFill;
typedef void GpPen;
typedef void GpPath;

typedef struct {
    float X;
    float Y;
} GpPointF;

typedef struct {
    uint32_t GdiplusVersion;
    void* DebugEventCallback;
    BOOL SuppressBackgroundThread;
    BOOL SuppressExternalCodecs;
} GdiplusStartupInput;

#define ARGB_MAKE(a, r, g, b) (((uint32_t)(a) << 24) | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

GpStatus WINAPI GdiplusStartup(ULONG_PTR* token, const GdiplusStartupInput* input, void* output);
void     WINAPI GdiplusShutdown(ULONG_PTR token);
GpStatus WINAPI GdipCreateFromHDC(HDC hdc, GpGraphics** graphics);
GpStatus WINAPI GdipDeleteGraphics(GpGraphics* graphics);
GpStatus WINAPI GdipSetSmoothingMode(GpGraphics* graphics, int smoothingMode);
GpStatus WINAPI GdipCreateSolidFill(ARGB color, GpSolidFill** brush);
GpStatus WINAPI GdipDeleteBrush(GpBrush* brush);
GpStatus WINAPI GdipCreatePen1(ARGB color, float width, int unit, GpPen** pen);
GpStatus WINAPI GdipSetPenDashStyle(GpPen* pen, int dashStyle);
GpStatus WINAPI GdipSetPenLineJoin(GpPen* pen, int lineJoin);
GpStatus WINAPI GdipDeletePen(GpPen* pen);
GpStatus WINAPI GdipCreatePath(int brushMode, GpPath** path);
GpStatus WINAPI GdipDeletePath(GpPath* path);
GpStatus WINAPI GdipAddPathArc(GpPath* path, float x, float y, float width, float height, float startAngle, float sweepAngle);
GpStatus WINAPI GdipAddPathPolygon(GpPath* path, const GpPointF* points, int count);
GpStatus WINAPI GdipClosePathFigure(GpPath* path);
GpStatus WINAPI GdipFillPath(GpGraphics* graphics, GpBrush* brush, GpPath* path);
GpStatus WINAPI GdipDrawPath(GpGraphics* graphics, GpPen* pen, GpPath* path);
GpStatus WINAPI GdipFillRectangle(GpGraphics* graphics, GpBrush* brush, float x, float y, float w, float h);
GpStatus WINAPI GdipFillEllipse(GpGraphics* graphics, GpBrush* brush, float x, float y, float w, float h);
GpStatus WINAPI GdipDrawEllipse(GpGraphics* graphics, GpPen* pen, float x, float y, float w, float h);
GpStatus WINAPI GdipDrawLine(GpGraphics* graphics, GpPen* pen, float x1, float y1, float x2, float y2);
GpStatus WINAPI GdipFillPolygon(GpGraphics* graphics, GpBrush* brush, const GpPointF* points, int count, int fillMode);
GpStatus WINAPI GdipDrawPolygon(GpGraphics* graphics, GpPen* pen, const GpPointF* points, int count);

#define MAX_BTNS 72

typedef struct {
    RECT rc;
    int id;
    int arg;
} UiBtn;

static MewSaveData g_sd;
static HWND g_hwnd = NULL;
static HWND g_game_hwnd = NULL;
static ULONG_PTR g_gdip_token = 0;
#ifndef MEW_EN_ONLY
#define MEW_EN_ONLY 0
#endif

static int g_open = 0;
static int g_lang_en = MEW_EN_ONLY ? 1 : 0;
static int g_scale_pct = 100;
static int g_tab = 0; /* 0 = Live House, 1 = Battle Chaos, 2 = 3 Vats & Reanimator, 3 = About */
static int g_qa_mode = 0;
static int g_hover_btn = -1;
static int g_dragging = 0;
static POINT g_drag_off = { 0, 0 };
static int g_mom_pick = 0;
static int g_dad_pick = 0;
static int g_dead_pick = 0;
static int g_takeover_on = 0;
static int g_nohud_on = 0;
static int g_weather_idx = 0;
static int g_stray_idx = 0;
static int g_boss_idx = 0;
static int g_mut_idx = 0;
static int g_last_paint_gold = -1;
static int g_last_paint_food = -1;
static wchar_t g_status[200] = L"";
static NeoruFullscreenGuard g_fs_guard;
static UiBtn g_btns[MAX_BTNS];
static int g_btn_count = 0;

static const char* const kSpecialStrays[10] = {
    "Isaac", "Edmund", "Mothman", "Bigfoot", "Nessie",
    "Bunny", "Dog", "Pig", "Slenderman", "Tyler"
};
static const wchar_t* const kSpecialStraysW[10] = {
    L"Isaac", L"Edmund", L"Mothman", L"Bigfoot", L"Nessie",
    L"Bunny", L"Dog", L"Pig", L"Slenderman", L"Tyler"
};
static const char* const kHouseWeather[4] = { "Rain", "Thunderstorm", "Snow", "MeteorShower" };
static const wchar_t* const kHouseWeatherW[4] = { L"RAIN", L"STORM", L"SNOW", L"METEOR" };
static const char* const kHouseBosses[4] = { "guillotina_1", "pyrophina", "zaratana", "terminator_1" };
static const char* const kMutParts[6] = { "head", "body", "ears", "eyes", "legs", "arms" };

/* Hand-drawn Mewgenics Sketchbook Palette (matches real Mewgenics Pause Menu & Vat Tubes) */
static const ARGB C_INK        = ARGB_MAKE(255, 28, 25, 23);    /* #1C1917 */
static const ARGB C_PAPER      = ARGB_MAKE(255, 239, 231, 214); /* #EFE7D6 */
static const ARGB C_CARD       = ARGB_MAKE(255, 248, 242, 228); /* #F8F2E4 */
static const ARGB C_CARD_HOV   = ARGB_MAKE(255, 255, 249, 236);
static const ARGB C_TAPE       = ARGB_MAKE(205, 232, 222, 198);
static const ARGB C_TAPE_LINE  = ARGB_MAKE(135, 92, 82, 68);
static const ARGB C_SHADOW     = ARGB_MAKE(255, 28, 25, 23);
static const ARGB C_DOODLE     = ARGB_MAKE(34, 28, 25, 23);

static const ARGB C_GREEN_BG   = ARGB_MAKE(255, 220, 239, 227); /* #DCEFE3 */
static const ARGB C_GREEN_HOV  = ARGB_MAKE(255, 234, 247, 239);
static const ARGB C_GREEN_INK  = ARGB_MAKE(255, 22, 73, 45);
static const ARGB C_GREEN_FILL = ARGB_MAKE(255, 46, 125, 82);

static const ARGB C_GOLD_BG    = ARGB_MAKE(255, 250, 236, 200); /* #FAECC8 */
static const ARGB C_GOLD_HOV   = ARGB_MAKE(255, 255, 244, 217);
static const ARGB C_GOLD_INK   = ARGB_MAKE(255, 110, 68, 8);
static const ARGB C_GOLD_FILL  = ARGB_MAKE(255, 240, 192, 90);

static const ARGB C_RED_BG     = ARGB_MAKE(255, 248, 222, 219); /* #F8DEDB */
static const ARGB C_RED_HOV    = ARGB_MAKE(255, 253, 233, 230);
static const ARGB C_RED_INK    = ARGB_MAKE(255, 125, 25, 22);
static const ARGB C_RED_FILL   = ARGB_MAKE(255, 184, 50, 46);

static const ARGB C_PURP_BG    = ARGB_MAKE(255, 234, 223, 245); /* #EADFF5 */
static const ARGB C_PURP_HOV   = ARGB_MAKE(255, 243, 236, 250);
static const ARGB C_PURP_INK   = ARGB_MAKE(255, 66, 30, 99);
static const ARGB C_PURP_FILL  = ARGB_MAKE(255, 197, 155, 232);

static const ARGB C_VAT_MINT   = ARGB_MAKE(255, 204, 228, 209);
static const ARGB C_VAT_PINK   = ARGB_MAKE(255, 238, 200, 208);
static const ARGB C_VAT_BLUE   = ARGB_MAKE(255, 196, 220, 238);
static const ARGB C_VAT_DANGER = ARGB_MAKE(255, 240, 186, 180);

static int S(int v) { return (v * g_scale_pct) / 100; }

#if MEW_EN_ONLY
#define T(ru, en) (en)
static void set_status_en(const wchar_t* en) {
    wcsncpy(g_status, en, 199);
    g_status[199] = 0;
}
#define set_status(ru, en) set_status_en(en)
#else
static const wchar_t* T(const wchar_t* ru, const wchar_t* en) {
    return g_lang_en ? en : ru;
}

static void set_status(const wchar_t* ru, const wchar_t* en) {
    wcsncpy(g_status, T(ru, en), 199);
    g_status[199] = 0;
}
#endif

static void add_btn(int x, int y, int w, int h, int id, int arg) {
    if (g_btn_count >= MAX_BTNS) return;
    g_btns[g_btn_count].rc.left = x;
    g_btns[g_btn_count].rc.top = y;
    g_btns[g_btn_count].rc.right = x + w;
    g_btns[g_btn_count].rc.bottom = y + h;
    g_btns[g_btn_count].id = id;
    g_btns[g_btn_count].arg = arg;
    g_btn_count++;
}

static GpPath* make_round_rect(float x, float y, float w, float h, float r) {
    GpPath* p = NULL;
    if (GdipCreatePath(0, &p) != 0 || !p) return NULL;
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d < 1.0f) d = 1.0f;
    GdipAddPathArc(p, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(p, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(p, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(p);
    return p;
}

static void gp_fill_round(GpGraphics* g, float x, float y, float w, float h, float r, ARGB col) {
    GpPath* p = make_round_rect(x, y, w, h, r);
    GpSolidFill* br = NULL;
    if (p && GdipCreateSolidFill(col, &br) == 0 && br) {
        GdipFillPath(g, br, p);
        GdipDeleteBrush(br);
    }
    if (p) GdipDeletePath(p);
}

static void gp_stroke_round(GpGraphics* g, float x, float y, float w, float h, float r, ARGB col, float width) {
    GpPath* p = make_round_rect(x, y, w, h, r);
    GpPen* pen = NULL;
    if (p && GdipCreatePen1(col, width, 2, &pen) == 0 && pen) {
        GdipSetPenLineJoin(pen, 2);
        GdipDrawPath(g, pen, p);
        GdipDeletePen(pen);
    }
    if (p) GdipDeletePath(p);
}

static void gp_fill_circle(GpGraphics* g, float cx, float cy, float r, ARGB col) {
    GpSolidFill* br = NULL;
    if (GdipCreateSolidFill(col, &br) == 0 && br) {
        GdipFillEllipse(g, br, cx - r, cy - r, r * 2.0f, r * 2.0f);
        GdipDeleteBrush(br);
    }
}

static void gp_stroke_circle(GpGraphics* g, float cx, float cy, float r, ARGB col, float w) {
    GpPen* pen = NULL;
    if (GdipCreatePen1(col, w, 2, &pen) == 0 && pen) {
        GdipDrawEllipse(g, pen, cx - r, cy - r, r * 2.0f, r * 2.0f);
        GdipDeletePen(pen);
    }
}

static void gp_line(GpGraphics* g, float x1, float y1, float x2, float y2, ARGB col, float width, int dashed) {
    GpPen* pen = NULL;
    if (GdipCreatePen1(col, width, 2, &pen) == 0 && pen) {
        if (dashed) GdipSetPenDashStyle(pen, 1);
        GdipDrawLine(g, pen, x1, y1, x2, y2);
        GdipDeletePen(pen);
    }
}

static void gp_fill_poly(GpGraphics* g, const GpPointF* pts, int cnt, ARGB fill, ARGB stroke, float sw) {
    if (fill) {
        GpSolidFill* br = NULL;
        if (GdipCreateSolidFill(fill, &br) == 0 && br) {
            GdipFillPolygon(g, br, pts, cnt, 0);
            GdipDeleteBrush(br);
        }
    }
    if (stroke && sw > 0.0f) {
        GpPen* pen = NULL;
        if (GdipCreatePen1(stroke, sw, 2, &pen) == 0 && pen) {
            GdipSetPenLineJoin(pen, 2);
            GdipDrawPolygon(g, pen, pts, cnt);
            GdipDeletePen(pen);
        }
    }
}

/* Masking tape strip tilted gently at corners (Mewgenics Pause Menu aesthetic) */
static void gp_draw_tape(GpGraphics* g, float x, float y, float w, float h, float skew) {
    GpPointF pts[4] = {
        { x, y + skew },
        { x + w, y - skew },
        { x + w - 2.0f, y + h - skew },
        { x - 2.0f, y + h + skew }
    };
    gp_fill_poly(g, pts, 4, C_TAPE, C_TAPE_LINE, 1.4f);
}

/* Hand-drawn Dr. Beanies' iconic round glasses medallion */
static void gp_draw_beanies_glasses(GpGraphics* g, float cx, float cy, float r) {
    gp_fill_circle(g, cx + 2.0f, cy + 2.0f, r, C_GOLD_FILL);
    gp_fill_circle(g, cx, cy, r, C_INK);
    float er = r * 0.34f;
    float dx = r * 0.38f;
    gp_stroke_circle(g, cx - dx, cy, er, C_PAPER, 2.4f);
    gp_stroke_circle(g, cx + dx, cy, er, C_PAPER, 2.4f);
    gp_line(g, cx - dx + er, cy, cx + dx - er, cy, C_PAPER, 2.4f, 0);
    gp_fill_circle(g, cx - dx, cy, r * 0.11f, C_GOLD_FILL);
    gp_fill_circle(g, cx + dx, cy, r * 0.11f, C_GOLD_FILL);
}

/* Hand-drawn cute Mewgenics cat face inside glass vats (with bubbles & optional crown/dead X eyes) */
static void gp_draw_cat_in_vat(GpGraphics* g, float cx, float cy, float sz, int crown, int sad) {
    /* Glass bubbles */
    gp_fill_circle(g, cx - sz * 0.65f, cy - sz * 0.48f, sz * 0.11f, ARGB_MAKE(150, 255, 255, 255));
    gp_stroke_circle(g, cx - sz * 0.65f, cy - sz * 0.48f, sz * 0.11f, C_INK, 1.6f);
    gp_fill_circle(g, cx + sz * 0.68f, cy - sz * 0.25f, sz * 0.14f, ARGB_MAKE(150, 255, 255, 255));
    gp_stroke_circle(g, cx + sz * 0.68f, cy - sz * 0.25f, sz * 0.14f, C_INK, 1.6f);
    gp_fill_circle(g, cx + sz * 0.56f, cy + sz * 0.52f, sz * 0.09f, ARGB_MAKE(150, 255, 255, 255));
    gp_stroke_circle(g, cx + sz * 0.56f, cy + sz * 0.52f, sz * 0.09f, C_INK, 1.6f);

    /* Ears */
    GpPointF earL[3] = {
        { cx - sz * 0.44f, cy - sz * 0.16f },
        { cx - sz * 0.58f, cy - sz * 0.66f },
        { cx - sz * 0.12f, cy - sz * 0.42f }
    };
    GpPointF earR[3] = {
        { cx + sz * 0.44f, cy - sz * 0.16f },
        { cx + sz * 0.58f, cy - sz * 0.66f },
        { cx + sz * 0.12f, cy - sz * 0.42f }
    };
    gp_fill_poly(g, earL, 3, C_CARD, C_INK, 3.0f);
    gp_fill_poly(g, earR, 3, C_CARD, C_INK, 3.0f);

    /* Round head */
    gp_fill_circle(g, cx, cy, sz * 0.52f, C_CARD);
    gp_stroke_circle(g, cx, cy, sz * 0.52f, C_INK, 3.2f);

    /* Eyes */
    float ex = sz * 0.20f;
    float ey = cy - sz * 0.04f;
    if (sad) {
        float d = sz * 0.08f;
        gp_line(g, cx - ex - d, ey - d, cx - ex + d, ey + d, C_RED_INK, 2.4f, 0);
        gp_line(g, cx - ex + d, ey - d, cx - ex - d, ey + d, C_RED_INK, 2.4f, 0);
        gp_line(g, cx + ex - d, ey - d, cx + ex + d, ey + d, C_RED_INK, 2.4f, 0);
        gp_line(g, cx + ex + d, ey - d, cx + ex - d, ey + d, C_RED_INK, 2.4f, 0);
        gp_line(g, cx - sz * 0.14f, cy + sz * 0.20f, cx + sz * 0.14f, cy + sz * 0.20f, C_INK, 2.4f, 0);
    } else {
        gp_fill_circle(g, cx - ex, ey, sz * 0.075f, C_INK);
        gp_fill_circle(g, cx + ex, ey, sz * 0.075f, C_INK);
        /* :3 cat mouth */
        gp_line(g, cx - sz * 0.14f, cy + sz * 0.16f, cx - sz * 0.04f, cy + sz * 0.22f, C_INK, 2.4f, 0);
        gp_line(g, cx - sz * 0.04f, cy + sz * 0.22f, cx, cy + sz * 0.14f, C_INK, 2.4f, 0);
        gp_line(g, cx, cy + sz * 0.14f, cx + sz * 0.04f, cy + sz * 0.22f, C_INK, 2.4f, 0);
        gp_line(g, cx + sz * 0.04f, cy + sz * 0.22f, cx + sz * 0.14f, cy + sz * 0.16f, C_INK, 2.4f, 0);
    }

    if (crown) {
        GpPointF cr[5] = {
            { cx - sz * 0.24f, cy - sz * 0.56f },
            { cx - sz * 0.14f, cy - sz * 0.80f },
            { cx,              cy - sz * 0.62f },
            { cx + sz * 0.14f, cy - sz * 0.80f },
            { cx + sz * 0.24f, cy - sz * 0.56f }
        };
        gp_fill_poly(g, cr, 5, C_GOLD_FILL, C_INK, 2.2f);
    }
}

/* Vector icons for tactile stamps (coin, house, heart, skull, flask, crown, crosshair, lightning) */
static void gp_draw_stamp_icon(GpGraphics* g, int icon, float cx, float cy, float sz) {
    if (icon == 1) { /* Coin */
        gp_fill_circle(g, cx, cy, sz * 0.45f, C_GOLD_FILL);
        gp_stroke_circle(g, cx, cy, sz * 0.45f, C_INK, 2.4f);
        gp_stroke_circle(g, cx, cy, sz * 0.26f, C_GOLD_INK, 1.8f);
    } else if (icon == 2) { /* Drumstick / Food */
        gp_fill_circle(g, cx + sz * 0.12f, cy - sz * 0.10f, sz * 0.30f, ARGB_MAKE(255, 201, 123, 82));
        gp_stroke_circle(g, cx + sz * 0.12f, cy - sz * 0.10f, sz * 0.30f, C_INK, 2.4f);
        gp_line(g, cx - sz * 0.08f, cy + sz * 0.08f, cx - sz * 0.34f, cy + sz * 0.32f, C_INK, 3.0f, 0);
        gp_fill_circle(g, cx - sz * 0.36f, cy + sz * 0.32f, sz * 0.12f, C_CARD);
        gp_stroke_circle(g, cx - sz * 0.36f, cy + sz * 0.32f, sz * 0.12f, C_INK, 1.8f);
    } else if (icon == 3) { /* Loot Box */
        gp_fill_round(g, cx - sz * 0.38f, cy - sz * 0.28f, sz * 0.76f, sz * 0.60f, 4.0f, C_PURP_FILL);
        gp_stroke_round(g, cx - sz * 0.38f, cy - sz * 0.28f, sz * 0.76f, sz * 0.60f, 4.0f, C_INK, 2.4f);
        gp_line(g, cx - sz * 0.38f, cy - sz * 0.02f, cx + sz * 0.38f, cy - sz * 0.02f, C_INK, 2.2f, 0);
        gp_line(g, cx, cy - sz * 0.28f, cx, cy + sz * 0.32f, C_INK, 2.2f, 0);
    } else if (icon == 4) { /* House */
        GpPointF h[5] = {
            { cx - sz * 0.42f, cy - sz * 0.02f },
            { cx,              cy - sz * 0.42f },
            { cx + sz * 0.42f, cy - sz * 0.02f },
            { cx + sz * 0.36f, cy + sz * 0.40f },
            { cx - sz * 0.36f, cy + sz * 0.40f }
        };
        gp_fill_poly(g, h, 5, ARGB_MAKE(255, 130, 201, 158), C_INK, 2.4f);
    } else if (icon == 5) { /* Heart */
        gp_fill_circle(g, cx - sz * 0.18f, cy - sz * 0.12f, sz * 0.22f, ARGB_MAKE(255, 224, 108, 117));
        gp_fill_circle(g, cx + sz * 0.18f, cy - sz * 0.12f, sz * 0.22f, ARGB_MAKE(255, 224, 108, 117));
        GpPointF tri[3] = {
            { cx - sz * 0.38f, cy - sz * 0.04f },
            { cx + sz * 0.38f, cy - sz * 0.04f },
            { cx,              cy + sz * 0.40f }
        };
        gp_fill_poly(g, tri, 3, ARGB_MAKE(255, 224, 108, 117), C_INK, 2.2f);
    } else if (icon == 6) { /* Boss Skull */
        gp_fill_circle(g, cx, cy - sz * 0.06f, sz * 0.36f, C_CARD);
        gp_stroke_circle(g, cx, cy - sz * 0.06f, sz * 0.36f, C_RED_INK, 2.5f);
        gp_fill_circle(g, cx - sz * 0.14f, cy - sz * 0.08f, sz * 0.08f, C_RED_INK);
        gp_fill_circle(g, cx + sz * 0.14f, cy - sz * 0.08f, sz * 0.08f, C_RED_INK);
        gp_line(g, cx - sz * 0.12f, cy + sz * 0.26f, cx - sz * 0.12f, cy + sz * 0.42f, C_RED_INK, 2.2f, 0);
        gp_line(g, cx,              cy + sz * 0.26f, cx,              cy + sz * 0.42f, C_RED_INK, 2.2f, 0);
        gp_line(g, cx + sz * 0.12f, cy + sz * 0.26f, cx + sz * 0.12f, cy + sz * 0.42f, C_RED_INK, 2.2f, 0);
    } else if (icon == 7) { /* Mutation Flask */
        GpPointF fl[5] = {
            { cx - sz * 0.12f, cy - sz * 0.42f },
            { cx + sz * 0.12f, cy - sz * 0.42f },
            { cx + sz * 0.40f, cy + sz * 0.36f },
            { cx - sz * 0.40f, cy + sz * 0.36f },
            { cx - sz * 0.12f, cy - sz * 0.08f }
        };
        gp_fill_poly(g, fl, 5, C_PURP_FILL, C_PURP_INK, 2.5f);
        gp_line(g, cx - sz * 0.24f, cy + sz * 0.12f, cx + sz * 0.24f, cy + sz * 0.12f, C_PURP_INK, 2.2f, 0);
    } else if (icon == 8) { /* Crown (Swagout) */
        GpPointF cr[5] = {
            { cx - sz * 0.40f, cy + sz * 0.28f },
            { cx - sz * 0.34f, cy - sz * 0.24f },
            { cx,              cy + sz * 0.02f },
            { cx + sz * 0.34f, cy - sz * 0.24f },
            { cx + sz * 0.40f, cy + sz * 0.28f }
        };
        gp_fill_poly(g, cr, 5, C_GOLD_FILL, C_INK, 2.5f);
    } else if (icon == 9) { /* Crosshair (Takeover) */
        gp_stroke_circle(g, cx, cy, sz * 0.36f, C_RED_INK, 2.6f);
        gp_fill_circle(g, cx, cy, sz * 0.10f, C_RED_INK);
        gp_line(g, cx, cy - sz * 0.48f, cx, cy - sz * 0.22f, C_RED_INK, 2.4f, 0);
        gp_line(g, cx, cy + sz * 0.22f, cx, cy + sz * 0.48f, C_RED_INK, 2.4f, 0);
        gp_line(g, cx - sz * 0.48f, cy, cx - sz * 0.22f, cy, C_RED_INK, 2.4f, 0);
        gp_line(g, cx + sz * 0.22f, cy, cx + sz * 0.48f, cy, C_RED_INK, 2.4f, 0);
    }
}

static void draw_text_dc(HDC dc, int x, int y, int w, int h, const wchar_t* txt, COLORREF col, HFONT fnt, UINT fmt) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col);
    HGDIOBJ old = SelectObject(dc, fnt);
    RECT r = { x, y, x + w, y + h };
    DrawTextW(dc, txt, -1, &r, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void draw_parent_vat_info(HDC mem, int vx, int vy, int vw, int vh,
                                 const MewCatInfo* cat, int pick, int total,
                                 COLORREF cInk, COLORREF cInkSoft,
                                 HFONT fCard, HFONT fSmall, HFONT fBody) {
    if (!cat) return;
    wchar_t cntBuf[32];
    _snwprintf(cntBuf, 32, L"%d / %d", pick + 1, total);
    draw_text_dc(mem, vx + vw - S(74), vy + S(12), S(60), S(24), cntBuf, cInkSoft, fSmall, DT_RIGHT | DT_VCENTER);
    draw_text_dc(mem, vx + S(58), vy + vh - S(46), vw - S(116), S(32), cat->name, cInk, fCard, DT_CENTER | DT_VCENTER);
    wchar_t st1[96], st2[96];
    _snwprintf(st1, 96, L"STR %d · DEX %d · CON %d · LCK %d",
               cat->base_stats[0], cat->base_stats[1], cat->base_stats[2], cat->base_stats[6]);
    _snwprintf(st2, 96, L"INT %d · SPD %d · CHA %d",
               cat->base_stats[3], cat->base_stats[4], cat->base_stats[5]);
    draw_text_dc(mem, vx + S(14), vy + S(182), vw - S(28), S(20), st1, cInk, fSmall, DT_CENTER | DT_VCENTER);
    draw_text_dc(mem, vx + S(14), vy + S(204), vw - S(28), S(20), st2, cInkSoft, fSmall, DT_CENTER | DT_VCENTER);
    wchar_t abW[64];
    MultiByteToWideChar(CP_UTF8, 0, cat->ability1[0] ? cat->ability1 : cat->cat_class, -1, abW, 64);
    draw_text_dc(mem, vx + S(14), vy + S(230), vw - S(28), S(22), abW, cInk, fBody, DT_CENTER | DT_VCENTER);
}

/* Helper lists for 3 Vats (females in house, males in house, archived/fallen cats) */
static int collect_cats_by_filter(int mode, int* out_idx, int max_out) {
    /* mode 0 = live house females, 1 = live house males, 2 = archive/fallen (!in_house) */
    int n = 0;
    for (int i = 0; i < g_sd.cat_count && n < max_out; i++) {
        const MewCatInfo* c = &g_sd.cats[i];
        if (mode == 0 && c->in_house && c->is_female) out_idx[n++] = i;
        else if (mode == 1 && c->in_house && !c->is_female) out_idx[n++] = i;
        else if (mode == 2 && !c->in_house) out_idx[n++] = i;
    }
    return n;
}

typedef struct {
    int x, y, w, h;
    int theme; /* 0=paper, 1=green, 2=gold, 3=red, 4=purple, 5=tab_on, 6=tab_off, 7=pill_red */
    int icon;  /* 0=none, 1..9=vector icon, 10="999" text medallion */
    int big_card; /* 1=2-line title+sub, 2=medallion card (Battle Chaos) */
    int id, arg;
    wchar_t title[64];
    wchar_t sub[72];
    wchar_t badge[24];
} StampCmd;

static StampCmd g_stamps[MAX_BTNS];
static int g_stamp_count = 0;

static void queue_stamp(int x, int y, int w, int h, int theme, int icon, int big_card,
                        const wchar_t* title, const wchar_t* sub, int id, int arg) {
    if (g_stamp_count >= MAX_BTNS) return;
    StampCmd* c = &g_stamps[g_stamp_count++];
    c->x = x; c->y = y; c->w = w; c->h = h;
    c->theme = theme; c->icon = icon; c->big_card = big_card;
    c->id = id; c->arg = arg;
    wcsncpy(c->title, title ? title : L"", 63); c->title[63] = 0;
    wcsncpy(c->sub, sub ? sub : L"", 71); c->sub[71] = 0;
    c->badge[0] = 0;
    add_btn(x, y, w, h, id, arg);
}

static void set_last_badge(const wchar_t* badge) {
    if (g_stamp_count <= 0 || !badge) return;
    wcsncpy(g_stamps[g_stamp_count - 1].badge, badge, 23);
    g_stamps[g_stamp_count - 1].badge[23] = 0;
}

static void theme_colors(int theme, int hov, ARGB* fill, ARGB* border, ARGB* shadow, COLORREF* tc, COLORREF* sc) {
    *fill = hov ? C_CARD_HOV : C_CARD;
    *border = C_INK;
    *shadow = C_SHADOW;
    *tc = RGB(28, 25, 23);
    *sc = RGB(92, 81, 69);
    if (theme == 1) {
        *fill = hov ? C_GREEN_HOV : C_GREEN_BG; *border = C_GREEN_INK; *shadow = C_GREEN_INK;
        *tc = RGB(22, 73, 45); *sc = RGB(36, 98, 62);
    } else if (theme == 2) {
        *fill = hov ? C_GOLD_HOV : C_GOLD_BG; *border = C_GOLD_INK; *shadow = C_GOLD_INK;
        *tc = RGB(92, 55, 4); *sc = RGB(122, 78, 18);
    } else if (theme == 3) {
        *fill = hov ? C_RED_HOV : C_RED_BG; *border = C_RED_INK; *shadow = C_RED_INK;
        *tc = RGB(125, 25, 22); *sc = RGB(145, 46, 42);
    } else if (theme == 4) {
        *fill = hov ? C_PURP_HOV : C_PURP_BG; *border = C_PURP_INK; *shadow = C_PURP_INK;
        *tc = RGB(66, 30, 99); *sc = RGB(96, 54, 132);
    } else if (theme == 5) {
        *fill = C_INK; *border = C_INK; *shadow = C_GOLD_FILL;
        *tc = RGB(250, 236, 200); *sc = RGB(220, 204, 174);
    } else if (theme == 6) {
        *fill = hov ? C_CARD_HOV : C_CARD; *border = C_INK; *shadow = ARGB_MAKE(0, 0, 0, 0);
        *tc = RGB(28, 25, 23); *sc = RGB(92, 81, 69);
    } else if (theme == 7) {
        *fill = hov ? ARGB_MAKE(255, 206, 56, 50) : C_RED_FILL; *border = C_RED_INK; *shadow = C_RED_INK;
        *tc = RGB(255, 252, 246); *sc = RGB(255, 235, 230);
    }
}

static void paint_ui(HDC hdc, int cw, int ch) {
    g_btn_count = 0;
    g_stamp_count = 0;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HFONT fTitle = CreateFontW(-S(21), 0, 0, 0, FW_HEAVY,  0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Trebuchet MS");
    HFONT fCard  = CreateFontW(-S(15), 0, 0, 0, FW_BOLD,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Trebuchet MS");
    HFONT fHead  = CreateFontW(-S(13), 0, 0, 0, FW_BOLD,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HFONT fBody  = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HFONT fSmall = CreateFontW(-S(11), 0, 0, 0, FW_BOLD,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HFONT fBig99 = CreateFontW(-S(20), 0, 0, 0, FW_HEAVY,  0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Trebuchet MS");

    int pad   = S(20);
    int hdrY  = S(14);
    int hdrH  = S(56);
    int bodyY = hdrY + hdrH + S(14);
    int footH = S(50);
    int bodyH = ch - bodyY - footH - S(10);
    int bodyW = cw - pad * 2;

    int moms[128], dads[128], deads[MEW_MAX_CATS];
    int n_moms  = collect_cats_by_filter(0, moms, 128);
    int n_dads  = collect_cats_by_filter(1, dads, 128);
    int n_deads = collect_cats_by_filter(2, deads, MEW_MAX_CATS);
    if (n_moms > 0) g_mom_pick = ((g_mom_pick % n_moms) + n_moms) % n_moms;
    if (n_dads > 0) g_dad_pick = ((g_dad_pick % n_dads) + n_dads) % n_dads;
    if (n_deads > 0) g_dead_pick = ((g_dead_pick % n_deads) + n_deads) % n_deads;

    int mom_idx = (n_moms > 0) ? moms[g_mom_pick] : -1;
    int dad_idx = (n_dads > 0) ? dads[g_dad_pick] : -1;
    int dead_idx = (n_deads > 0) ? deads[g_dead_pick] : -1;
    int pair_f10 = (mom_idx >= 0 && dad_idx >= 0) ? mew_save_pair_inbreeding_x10(&g_sd, mom_idx, dad_idx) : 0;

    /* ======================================================================
       PASS 1: Hand-drawn GDI+ sheet, masking tape, doodles, glass vats & stamps
       ====================================================================== */
    GpGraphics* g = NULL;
    if (GdipCreateFromHDC(mem, &g) == 0 && g) {
        GdipSetSmoothingMode(g, 4); /* AntiAlias */

        /* Outer thick ink sheet & warm aged parchment */
        gp_fill_round(g, 0, 0, (float)cw, (float)ch, (float)S(16), C_INK);
        gp_fill_round(g, 3.5f, 3.5f, (float)(cw - 7), (float)(ch - 7), (float)S(14), C_PAPER);

        /* Subtle parchment stains & pencil corner cat doodle */
        gp_fill_circle(g, (float)S(160), (float)S(140), (float)S(90), ARGB_MAKE(16, 155, 134, 104));
        gp_fill_circle(g, (float)(cw - S(150)), (float)(ch - S(120)), (float)S(110), ARGB_MAKE(18, 145, 126, 98));
        gp_stroke_circle(g, (float)(cw - S(42)), (float)(ch - S(72)), (float)S(15), C_DOODLE, 2.0f);
        gp_fill_circle(g, (float)(cw - S(47)), (float)(ch - S(74)), 2.2f, C_DOODLE);
        gp_fill_circle(g, (float)(cw - S(37)), (float)(ch - S(74)), 2.2f, C_DOODLE);

        /* Masking tape strips at top & corner */
        gp_draw_tape(g, (float)S(46), 1.0f, (float)S(72), (float)S(14), -2.5f);
        gp_draw_tape(g, (float)(cw - S(148)), 1.0f, (float)S(72), (float)S(14), 2.5f);

        /* Dr. Beanies' round glasses emblem + live green indicator dot */
        gp_draw_beanies_glasses(g, (float)(pad + S(22)), (float)(hdrY + S(26)), (float)S(21));
        gp_fill_circle(g, (float)(pad + S(56)), (float)(hdrY + S(41)), (float)S(4), mew_live_is_ready() ? C_GREEN_FILL : C_GOLD_FILL);

        /* Dashed ink divider under header and above footer */
        gp_line(g, (float)pad, (float)(hdrY + hdrH + S(4)), (float)(cw - pad), (float)(hdrY + hdrH + S(4)),
                ARGB_MAKE(145, 78, 69, 60), 2.2f, 1);
        gp_line(g, (float)pad, (float)(ch - footH - S(4)), (float)(cw - pad), (float)(ch - footH - S(4)),
                ARGB_MAKE(145, 78, 69, 60), 2.2f, 1);

        /* Header tabs (+ RU|EN in bilingual build) + Close */
        const wchar_t* tabNames[3] = {
            T(L"ЖИВОЙ ДОМ", L"LIVE HOUSE"),
            T(L"ХАОС В БОЮ", L"BATTLE CHAOS"),
            T(L"3 КОЛБЫ ПАР", L"3 VAT LAB")
        };
        int tabX = MEW_EN_ONLY ? S(356) : S(320);
        int tabW = S(156);
        int tabH = S(36);
        int tabY = hdrY + S(10);
        for (int i = 0; i < 3; i++) {
            queue_stamp(tabX + i * (tabW + S(10)), tabY, tabW, tabH, (g_tab == i) ? 5 : 6, 0, 0, tabNames[i], L"", 100 + i, i);
        }
#if !MEW_EN_ONLY
        queue_stamp(cw - pad - S(158), tabY, S(36), tabH, (g_tab == 3) ? 5 : 6, 0, 0, L"?", L"", 103, 3);
        queue_stamp(cw - pad - S(114), tabY, S(68), tabH, 6, 0, 0, g_lang_en ? L"EN|RU" : L"RU|EN", L"", 110, 0);
#else
        queue_stamp(cw - pad - S(84), tabY, S(36), tabH, (g_tab == 3) ? 5 : 6, 0, 0, L"?", L"", 103, 3);
#endif
        queue_stamp(cw - pad - S(38), tabY, S(38), tabH, 7, 0, 0, L"X", L"", 111, 0);

        /* ==================== TAB 0: LIVE HOUSE (GLASS CAT VAT + 8 TACTILE STAMPS) ==================== */
        if (g_tab == 0) {
            int vatW = S(296);
            int vatH = bodyH;
            /* Left glass vat tube */
            gp_fill_round(g, (float)(pad + 4), (float)(bodyY + 5), (float)vatW, (float)vatH, (float)S(22), ARGB_MAKE(72, 28, 25, 23));
            gp_fill_round(g, (float)pad, (float)bodyY, (float)vatW, (float)vatH, (float)S(22), C_VAT_MINT);
            gp_fill_round(g, (float)(pad + S(10)), (float)(bodyY + S(10)), (float)S(18), (float)(vatH - S(28)), (float)S(9), ARGB_MAKE(85, 255, 255, 255));
            gp_stroke_round(g, (float)pad, (float)bodyY, (float)vatW, (float)vatH, (float)S(22), C_INK, 3.0f);

            /* Top pill inside vat */
            gp_fill_round(g, (float)(pad + S(32)), (float)(bodyY + S(18)), (float)(vatW - S(64)), (float)S(26), (float)S(13), C_INK);

            /* Cute cat with golden crown floating in vat */
            gp_draw_cat_in_vat(g, (float)(pad + vatW / 2), (float)(bodyY + vatH / 2 - S(42)), (float)S(96), 1, 0);

            /* Secret Special Stray selector (< Isaac / Edmund / Mothman ... >) */
            int pickY = bodyY + vatH - S(126);
            gp_fill_round(g, (float)(pad + S(62)), (float)pickY, (float)(vatW - S(124)), (float)S(32), (float)S(10), C_CARD);
            gp_stroke_round(g, (float)(pad + S(62)), (float)pickY, (float)(vatW - S(124)), (float)S(32), (float)S(10), C_INK, 2.2f);
            queue_stamp(pad + S(16), pickY, S(38), S(32), 0, 0, 0, L"<", L"", 209, -1);
            queue_stamp(pad + vatW - S(54), pickY, S(38), S(32), 0, 0, 0, L">", L"", 209, 1);

            /* Spawn Cat button at bottom of vat */
            queue_stamp(pad + S(16), bodyY + vatH - S(82), vatW - S(32), S(46), 1, 0, 0,
                        T(L"ВЫРАСТИТЬ В ДОМ!", L"SPAWN INTO HOUSE!"), L"", 200, 0);

            /* Right 3x3 tactile ink stamps */
            int gx = pad + vatW + S(18);
            int gw = bodyW - vatW - S(18);
            int gap = S(12);
            int cw3 = (gw - gap * 2) / 3;
            int rh3 = (bodyH - gap * 2) / 3;

            queue_stamp(gx, bodyY, cw3, rh3, 2, 1, 1,
                        T(L"+500 Монет", L"+500 Coins"), T(L"Сразу летят в HUD", L"Instant live coins"), 201, 0);
            set_last_badge(L"+500");
            queue_stamp(gx + cw3 + gap, bodyY, cw3, rh3, 0, 2, 1,
                        T(L"+200 Еды", L"+200 Food"), T(L"Сразу в кладовую", L"Instant house food"), 202, 0);
            set_last_badge(L"+200");
            queue_stamp(gx + (cw3 + gap) * 2, bodyY, cw3, rh3, 4, 3, 1,
                        T(L"Мешок шмота", L"Loot Drop"), T(L"Редкие вещи в рюкзак", L"Random gear & collars"), 203, 0);
            set_last_badge(L"LOOT");

            int r2y = bodyY + rh3 + gap;
            queue_stamp(gx, r2y, cw3, rh3, 1, 4, 1,
                        T(L"Апгрейд дома", L"Upgrade House"), T(L"Все комнаты и этажи", L"Unlock all rooms live"), 204, 0);
            set_last_badge(L"MAX");
            queue_stamp(gx + cw3 + gap, r2y, cw3, rh3, 0, 5, 1,
                        T(L"Дружба NPC", L"Max NPC Favor"), T(L"Все NPC на 100%", L"Max favor with all NPCs"), 205, 0);
            set_last_badge(L"100%");
            queue_stamp(gx + (cw3 + gap) * 2, r2y, cw3, rh3, 3, 6, 1,
                        T(L"Босс на дом!", L"House Boss!"), T(L"Нападение босса сейчас", L"Trigger live boss event"), 206, 0);
            set_last_badge(L"BOSS");

            int r3y = r2y + rh3 + gap;
            queue_stamp(gx, r3y, cw3, rh3, 0, 0, 1,
                        T(L"Погода похода", L"Chapter Weather"), T(L"Дождь, гроза, снег, метеоры", L"Rain, storm, snow, meteor"), 207, 0);
            set_last_badge(kHouseWeatherW[g_weather_idx]);
            queue_stamp(gx + cw3 + gap, r3y, cw3 * 2 + gap, rh3, 2, 0, 1,
                        T(L"Открыть весь контент и классы (Песочница)", L"Unlock All Adventure Content (Sandbox)"),
                        T(L"Мгновенно открывает классы, зоны и прогрессию", L"Unlocks classes, zones & progression live"), 208, 0);
            set_last_badge(T(L"ОТКРЫТЬ ВСЁ", L"UNLOCK ALL"));
        }
        /* ==================== TAB 1: BATTLE CHAOS (4 ROUND MEDALLIONS + 5 STAMPS) ==================== */
        else if (g_tab == 1) {
            int gap = S(14);
            int cw4 = (bodyW - gap * 3) / 4;
            int topH = (bodyH * 64) / 100;

            queue_stamp(pad, bodyY, cw4, topH, 4, 7, 2,
                        T(L"МУТАЦИЯ!", L"MUTATE CAT!"), T(L"Мутирует кота на глазах", L"Live body/trait mutation"), 300, 0);
            set_last_badge(T(L"НАЖАТЬ В БОЮ", L"LIVE IN BATTLE"));
            queue_stamp(pad + cw4 + gap, bodyY, cw4, topH, 2, 8, 2,
                        T(L"SWAG-СЕТ!", L"SWAG OUT!"), T(L"Полный топ-шмот на кота", L"Equip top gear live"), 301, 0);
            set_last_badge(T(L"ТОП-ЭКИП", L"TOP GEAR"));
            queue_stamp(pad + (cw4 + gap) * 2, bodyY, cw4, topH, 3, 9, 2,
                        g_takeover_on ? T(L"ВЕРНУТЬ КОТОВ", L"RELEASE FOES") : T(L"ЗАХВАТ БОССА", L"TAKEOVER FOES"),
                        T(L"Управляй врагами и боссом", L"Control enemies & bosses!"), 302, 0);
            set_last_badge(g_takeover_on ? T(L"АКТИВЕН", L"ACTIVE") : T(L"КОНТРОЛЬ ИИ", L"CONTROL AI"));
            queue_stamp(pad + (cw4 + gap) * 3, bodyY, cw4, topH, 1, 10, 2,
                        T(L"РЕЖИМ 999", L"999 GOD MODE"), T(L"Безумные статы в бою", L"Max 999 stats in combat"), 303, 0);
            set_last_badge(T(L"ВСЕ СТАТЫ 999", L"ALL STATS 999"));

            int row2Y = bodyY + topH + S(16);
            int row2H = S(68);
            int cw5 = (bodyW - gap * 4) / 5;
            queue_stamp(pad, row2Y, cw5, row2H, 4, 0, 1, T(L"ХАОС WTF!", L"CHAOS WTF!"), T(L"Сюрприз Макмиллена", L"Random chaos"), 304, 0);
            queue_stamp(pad + cw5 + gap, row2Y, cw5, row2H, 0, 0, 1, T(L"ВРАГАМ 1 HP", L"ALL 1 HP"), T(L"Добивание в 1 удар", L"One-hit finish"), 305, 0);
            queue_stamp(pad + (cw5 + gap) * 2, row2Y, cw5, row2H, 3, 0, 1, T(L"ЗАЧИСТИТЬ", L"KILL ALL"), T(L"Стереть врагов", L"Clear room now"), 306, 0);
            queue_stamp(pad + (cw5 + gap) * 3, row2Y, cw5, row2H, 1, 0, 1, T(L"ПОБЕДА!", L"INSTANT WIN"), T(L"Выиграть схватку", L"Win battle now"), 307, 0);
            queue_stamp(pad + (cw5 + gap) * 4, row2Y, cw5, row2H, 0, 0, 1, T(L"ФОТО / HUD", L"PHOTO / HUD"), T(L"Скрыть интерфейс", L"Toggle clean HUD"), 308, 0);
        }
        /* ==================== TAB 2: 3 GLOWING VATS + REAL PEDIGREE + REANIMATOR ==================== */
        else if (g_tab == 2) {
            int gap = S(16);
            int vw = (bodyW - gap * 2) / 3;
            int vh = bodyH - S(72);

            /* Vat 1: Mom (Pink) */
            gp_fill_round(g, (float)(pad + 3), (float)(bodyY + 4), (float)vw, (float)vh, (float)S(22), ARGB_MAKE(68, 28, 25, 23));
            gp_fill_round(g, (float)pad, (float)bodyY, (float)vw, (float)vh, (float)S(22), C_VAT_PINK);
            gp_stroke_round(g, (float)pad, (float)bodyY, (float)vw, (float)vh, (float)S(22), C_INK, 3.0f);
            gp_fill_round(g, (float)(pad + S(14)), (float)(bodyY + S(12)), (float)S(88), (float)S(24), (float)S(12), ARGB_MAKE(255, 186, 86, 108));
            gp_draw_cat_in_vat(g, (float)(pad + vw / 2), (float)(bodyY + S(120)), (float)S(84), 0, 0);
            queue_stamp(pad + S(14), bodyY + vh - S(46), S(38), S(32), 0, 0, 0, L"<", L"", 400, -1);
            queue_stamp(pad + vw - S(52), bodyY + vh - S(46), S(38), S(32), 0, 0, 0, L">", L"", 400, 1);

            /* Vat 2: Center Offspring Forecast (Green safe vs Red danger!) */
            int v2x = pad + vw + gap;
            int danger = (pair_f10 > 0);
            gp_fill_round(g, (float)(v2x + 3), (float)(bodyY + 4), (float)vw, (float)vh, (float)S(22), ARGB_MAKE(68, 28, 25, 23));
            gp_fill_round(g, (float)v2x, (float)bodyY, (float)vw, (float)vh, (float)S(22), danger ? C_VAT_DANGER : C_VAT_MINT);
            gp_stroke_round(g, (float)v2x, (float)bodyY, (float)vw, (float)vh, (float)S(22), danger ? C_RED_INK : C_INK, 3.0f);

            /* Stamp badge inside center vat */
            gp_fill_round(g, (float)(v2x + S(18)), (float)(bodyY + S(16)), (float)(vw - S(36)), (float)S(32), (float)S(16), C_CARD);
            gp_stroke_round(g, (float)(v2x + S(18)), (float)(bodyY + S(16)), (float)(vw - S(36)), (float)S(32), (float)S(16), danger ? C_RED_INK : C_GREEN_INK, 2.2f);

            /* 7 forecast mini stat pills inside center vat */
            int cellW = (vw - S(28)) / 7;
            int statY = bodyY + S(104);
            for (int s = 0; s < 7; s++) {
                int sx = v2x + S(14) + s * cellW;
                int hi = (mom_idx >= 0 && dad_idx >= 0)
                    ? (g_sd.cats[mom_idx].base_stats[s] > g_sd.cats[dad_idx].base_stats[s] ? g_sd.cats[mom_idx].base_stats[s] : g_sd.cats[dad_idx].base_stats[s])
                    : 5;
                gp_fill_round(g, (float)sx, (float)statY, (float)(cellW - S(4)), (float)S(50), (float)S(6), hi >= 7 ? C_GOLD_BG : C_CARD);
                gp_stroke_round(g, (float)sx, (float)statY, (float)(cellW - S(4)), (float)S(50), (float)S(6), hi >= 7 ? C_GOLD_INK : C_INK, 1.5f);
            }

            queue_stamp(v2x + S(16), bodyY + vh - S(94), vw - S(32), S(36), 1, 0, 0,
                        T(L"Свести пару на чердаке", L"Move Pair to Attic"), L"", 402, 0);
            queue_stamp(v2x + S(16), bodyY + vh - S(48), vw - S(32), S(34), 2, 0, 0,
                        T(L"Усилить пару (Элита 7+)", L"Boost Pair (Elite 7+)"), L"", 403, 0);

            /* Vat 3: Dad (Blue) */
            int v3x = v2x + vw + gap;
            gp_fill_round(g, (float)(v3x + 3), (float)(bodyY + 4), (float)vw, (float)vh, (float)S(22), ARGB_MAKE(68, 28, 25, 23));
            gp_fill_round(g, (float)v3x, (float)bodyY, (float)vw, (float)vh, (float)S(22), C_VAT_BLUE);
            gp_stroke_round(g, (float)v3x, (float)bodyY, (float)vw, (float)vh, (float)S(22), C_INK, 3.0f);
            gp_fill_round(g, (float)(v3x + S(14)), (float)(bodyY + S(12)), (float)S(88), (float)S(24), (float)S(12), ARGB_MAKE(255, 63, 106, 145));
            gp_draw_cat_in_vat(g, (float)(v3x + vw / 2), (float)(bodyY + S(120)), (float)S(84), 0, 0);
            queue_stamp(v3x + S(14), bodyY + vh - S(46), S(38), S(32), 0, 0, 0, L"<", L"", 401, -1);
            queue_stamp(v3x + vw - S(52), bodyY + vh - S(46), S(38), S(32), 0, 0, 0, L">", L"", 401, 1);

            /* Bottom Reanimator & Clinic Bar */
            int barY = bodyY + vh + S(14);
            int barH = S(54);
            gp_fill_round(g, (float)pad, (float)barY, (float)bodyW, (float)barH, (float)S(12), C_CARD);
            gp_stroke_round(g, (float)pad, (float)barY, (float)bodyW, (float)barH, (float)S(12), C_INK, 2.4f);

            queue_stamp(pad + S(12), barY + S(10), S(32), S(34), 0, 0, 0, L"<", L"", 404, -1);
            queue_stamp(pad + S(292), barY + S(10), S(32), S(34), 0, 0, 0, L">", L"", 404, 1);
            queue_stamp(pad + S(334), barY + S(10), S(200), S(34), 4, 0, 0,
                        T(L"Воскресить в дом!", L"Resurrect to House!"), L"", 405, 0);
            wchar_t cureLbl[48];
            _snwprintf(cureLbl, 48, T(L"Вылечить дом (%d)", L"Cure House (%d)"), g_sd.sick_house_count);
            queue_stamp(pad + bodyW - S(204), barY + S(10), S(192), S(34), 1, 0, 0, cureLbl, L"", 406, 0);
        }
        /* ==================== TAB 3: ABOUT / UPDATES / BOOSTY ==================== */
        else {
            gp_fill_round(g, (float)(pad + 4), (float)(bodyY + 5), (float)bodyW, (float)bodyH, (float)S(18), ARGB_MAKE(68, 28, 25, 23));
            gp_fill_round(g, (float)pad, (float)bodyY, (float)bodyW, (float)bodyH, (float)S(18), C_CARD);
            gp_stroke_round(g, (float)pad, (float)bodyY, (float)bodyW, (float)bodyH, (float)S(18), C_INK, 3.0f);
            gp_draw_beanies_glasses(g, (float)(pad + S(64)), (float)(bodyY + S(68)), (float)S(32));
            gp_line(g, (float)(pad + S(28)), (float)(bodyY + S(124)), (float)(pad + bodyW - S(28)), (float)(bodyY + S(124)),
                    ARGB_MAKE(145, 78, 69, 60), 2.0f, 1);

            int btnGap = S(24);
            int btnW = (bodyW - S(64) - btnGap) / 2;
            int btnH = S(104);
            int btnY = bodyY + bodyH - btnH - S(42);
            queue_stamp(pad + S(32), btnY, btnW, btnH, 1, 4, 1,
                        T(L"Сайт · Обновления", L"Game Page · Updates"),
                        T(L"neoru-droid.github.io/games/mewgenics/", L"neoru-droid.github.io/en/games/mewgenics/"),
                        500, 0);
            set_last_badge(T(L"ОТКРЫТЬ", L"OPEN PAGE"));
            queue_stamp(pad + S(32) + btnW + btnGap, btnY, btnW, btnH, 2, 5, 1,
                        T(L"Boosty · Подписаться", L"Boosty · Follow"),
                        T(L"Новые игры, патчи и добровольная поддержка", L"New releases, patch alerts & voluntary support"),
                        501, 0);
            set_last_badge(L"BOOSTY");
        }

        /* Footer safety buttons */
        int fby = ch - footH + S(8);
        int fbh = S(32);
        queue_stamp(pad, fby, S(132), fbh, 7, 0, 0, T(L"ОТКАТ Alt+0", L"UNDO Alt+0"), L"", 601, 0);
        queue_stamp(pad + S(142), fby, S(124), fbh, 0, 0, 0,
                    mew_save_slot_exists(&g_sd, 1) ? T(L"Бэкап: Готов", L"Backup: OK") : T(L"Бэкап Слот 1", L"Save Backup"),
                    L"", 602, 1);
        queue_stamp(pad + S(276), fby, S(86), fbh, 0, 0, 0, g_scale_pct == 80 ? L"80% -> 100" : L"100% -> 80", L"", 603, 0);

        /* Render all queued tactile stamp shapes + shadows + icons */
        for (int bi = 0; bi < g_stamp_count; bi++) {
            const StampCmd* b = &g_stamps[bi];
            int hov = (bi == g_hover_btn);
            ARGB fill, border, shadow;
            COLORREF tc, sc;
            theme_colors(b->theme, hov, &fill, &border, &shadow, &tc, &sc);
            float rad = (b->theme == 7) ? (float)(b->h / 2) : (float)S(13);
            if (shadow != 0) {
                gp_fill_round(g, (float)(b->x + 3), (float)(b->y + 4), (float)b->w, (float)b->h, rad, shadow);
            }
            gp_fill_round(g, (float)b->x, (float)b->y, (float)b->w, (float)b->h, rad, fill);
            gp_stroke_round(g, (float)b->x, (float)b->y, (float)b->w, (float)b->h, rad, border, 2.5f);

            if (b->big_card == 1 && b->icon > 0) {
                gp_draw_stamp_icon(g, b->icon, (float)(b->x + b->w - S(26)), (float)(b->y + S(26)), (float)S(32));
            } else if (b->big_card == 2) {
                /* Large hand-drawn round medallion inside Battle Chaos cards */
                float mcx = (float)(b->x + b->w / 2);
                float mcy = (float)(b->y + S(82));
                float mr  = (float)S(44);
                ARGB mbg = (b->theme == 4) ? ARGB_MAKE(255, 216, 192, 242)
                         : (b->theme == 2) ? ARGB_MAKE(255, 247, 217, 140)
                         : (b->theme == 3) ? ARGB_MAKE(255, 242, 181, 176)
                                           : ARGB_MAKE(255, 168, 223, 192);
                gp_fill_circle(g, mcx, mcy, mr, mbg);
                gp_stroke_circle(g, mcx, mcy, mr, border, 3.0f);
                if (b->icon >= 1 && b->icon <= 9) {
                    gp_draw_stamp_icon(g, b->icon, mcx, mcy, (float)S(52));
                }
                if (b->badge[0]) {
                    float px = (float)(b->x + S(24));
                    float pw = (float)(b->w - S(48));
                    float py = (float)(b->y + b->h - S(46));
                    float ph = (float)S(28);
                    gp_fill_round(g, px, py, pw, ph, (float)S(14), C_CARD);
                    gp_stroke_round(g, px, py, pw, ph, (float)S(14), border, 2.0f);
                }
            }
        }

        GdipDeleteGraphics(g);
    }

    /* ======================================================================
       PASS 2: Crisp ClearType typography on top of hand-drawn vector surfaces
       ====================================================================== */
    COLORREF cInk     = RGB(28, 25, 23);
    COLORREF cInkSoft = RGB(92, 81, 69);
    COLORREF cPaper   = RGB(239, 231, 214);
    COLORREF cWhite   = RGB(255, 252, 246);
    COLORREF cGreen   = RGB(22, 73, 45);
    COLORREF cRed     = RGB(125, 25, 22);
    COLORREF cGold    = RGB(110, 68, 8);

    /* Header title + live engine badge */
    draw_text_dc(mem, pad + S(52), hdrY + S(2), S(245), S(28),
                 T(L"ЛАБОРАТОРИЯ БИНИ", L"DR. BEANIES' LAB"), cInk, fTitle, DT_LEFT | DT_VCENTER);
    int lg = g_sd.house_gold, lf = g_sd.house_food;
    if (mew_live_get_house_resources(&lg, &lf)) {
        g_last_paint_gold = lg;
        g_last_paint_food = lf;
    }
    wchar_t subHdr[128];
    if (mew_live_is_ready()) {
        _snwprintf(subHdr, 128,
                   T(L"LIVE · День %d · Монеты %d · Еда %d", L"LIVE · Day %d · Gold %d · Food %d"),
                   g_sd.current_day, lg, lf);
    } else {
        _snwprintf(subHdr, 128,
                   T(L"День %d · В доме: %d · Родословная: %d", L"Day %d · House: %d · Pedigree: %d"),
                   g_sd.current_day, g_sd.house_cat_count, g_sd.ped_count);
    }
    draw_text_dc(mem, pad + S(65), hdrY + S(31), S(248), S(20), subHdr, mew_live_is_ready() ? cGreen : cInkSoft, fSmall, DT_LEFT | DT_VCENTER);

    /* Tab-specific inner texts */
    if (g_tab == 0) {
        int vatW = S(296);
        int pickY = bodyY + bodyH - S(126);
        draw_text_dc(mem, pad + S(32), bodyY + S(18), vatW - S(64), S(26),
                     T(L"СЕКРЕТНЫЙ СПАВН", L"SECRET STRAY VAT"), cPaper, fSmall, DT_CENTER | DT_VCENTER);
        draw_text_dc(mem, pad + S(64), pickY, vatW - S(128), S(32),
                     kSpecialStraysW[g_stray_idx], cInk, fCard, DT_CENTER | DT_VCENTER);
        draw_text_dc(mem, pad + S(16), bodyY + bodyH - S(30), vatW - S(32), S(22),
                     T(L"Секретный кот приходит прямо в дом", L"Secret stray arrives at your house"), cGreen, fSmall, DT_CENTER | DT_VCENTER);
    } else if (g_tab == 1) {
        draw_text_dc(mem, pad, bodyY + bodyH - S(26), bodyW, S(22),
                     T(L"Все боевые печати срабатывают МГНОВЕННО в открытом бою (без Alt+F4). Откат Alt+0 хранит твой сейв.",
                       L"All combat stamps trigger INSTANTLY during live battle (no Alt+F4). Alt+0 keeps your save safe."),
                     cInkSoft, fBody, DT_CENTER | DT_VCENTER);
    } else if (g_tab == 2) {
        int gap = S(16);
        int vw = (bodyW - gap * 2) / 3;
        int vh = bodyH - S(72);
        int v2x = pad + vw + gap;
        int v3x = v2x + vw + gap;
        static const wchar_t* sNames[7] = { L"STR", L"DEX", L"CON", L"INT", L"SPD", L"CHA", L"LCK" };

        /* Mom Vat labels */
        draw_text_dc(mem, pad + S(14), bodyY + S(12), S(88), S(24), T(L"САМКА (Ж)", L"FEMALE (F)"), cWhite, fSmall, DT_CENTER | DT_VCENTER);
        if (mom_idx >= 0) {
            draw_parent_vat_info(mem, pad, bodyY, vw, vh, &g_sd.cats[mom_idx], g_mom_pick, n_moms, cInk, cInkSoft, fCard, fSmall, fBody);
        }

        /* Center Vat labels (REAL Wright inbreeding coefficient from files.pedigree!) */
        wchar_t fBadge[64];
        if (pair_f10 > 0) {
            _snwprintf(fBadge, 64, T(L"ИНБРИДИНГ %d.%d%% · ОПАСНО!", L"INBREEDING %d.%d%% · RISK!"), pair_f10 / 10, pair_f10 % 10);
        } else {
            wcscpy(fBadge, T(L"0.0% ИНБРИДИНГ · ЧИСТАЯ!", L"0.0% INBREEDING · CLEAN!"));
        }
        draw_text_dc(mem, v2x + S(20), bodyY + S(16), vw - S(40), S(32), fBadge, pair_f10 > 0 ? cRed : cGreen, fSmall, DT_CENTER | DT_VCENTER);
        draw_text_dc(mem, v2x + S(14), bodyY + S(60), vw - S(28), S(24), T(L"Прогноз котёнка (7 статов)", L"Offspring Forecast (7 Stats)"), cInk, fCard, DT_CENTER | DT_VCENTER);

        int cellW = (vw - S(28)) / 7;
        int statY = bodyY + S(104);
        for (int s = 0; s < 7; s++) {
            int sx = v2x + S(14) + s * cellW;
            int mv = (mom_idx >= 0) ? g_sd.cats[mom_idx].base_stats[s] : 5;
            int dv = (dad_idx >= 0) ? g_sd.cats[dad_idx].base_stats[s] : 5;
            int lo = mv < dv ? mv : dv;
            int hi = mv > dv ? mv : dv;
            draw_text_dc(mem, sx, statY + S(5), cellW - S(4), S(16), sNames[s], cInkSoft, fSmall, DT_CENTER | DT_VCENTER);
            wchar_t rng[16];
            if (lo == hi) _snwprintf(rng, 16, L"%d", hi);
            else _snwprintf(rng, 16, L"%d-%d", lo, hi);
            draw_text_dc(mem, sx, statY + S(24), cellW - S(4), S(20), rng, hi >= 7 ? cGold : cInk, fHead, DT_CENTER | DT_VCENTER);
        }

        wchar_t pedNote[96];
        _snwprintf(pedNote, 96,
                   T(L"Родственных пар в доме сейчас: %d (из %d)", L"Inbred pairs in house now: %d (pedigree: %d)"),
                   g_sd.inbred_house_pairs, g_sd.ped_count);
        draw_text_dc(mem, v2x + S(12), bodyY + S(166), vw - S(24), S(22), pedNote, pair_f10 > 0 ? cRed : cInkSoft, fSmall, DT_CENTER | DT_VCENTER);

        /* Dad Vat labels */
        draw_text_dc(mem, v3x + S(14), bodyY + S(12), S(88), S(24), T(L"САМЕЦ (М)", L"MALE (M)"), cWhite, fSmall, DT_CENTER | DT_VCENTER);
        if (dad_idx >= 0) {
            draw_parent_vat_info(mem, v3x, bodyY, vw, vh, &g_sd.cats[dad_idx], g_dad_pick, n_dads, cInk, cInkSoft, fCard, fSmall, fBody);
        }

        /* Reanimator selected archive cat */
        int barY = bodyY + vh + S(14);
        if (dead_idx >= 0) {
            const MewCatInfo* dc = &g_sd.cats[dead_idx];
            wchar_t clsW[32];
            MultiByteToWideChar(CP_UTF8, 0, dc->cat_class, -1, clsW, 32);
            wchar_t deadLine[96];
            _snwprintf(deadLine, 96, L"#%d %ls (%ls)", dc->key_id, dc->name, clsW);
            draw_text_dc(mem, pad + S(50), barY + S(6), S(236), S(22), deadLine, cInk, fHead, DT_CENTER | DT_VCENTER);
            wchar_t deadSub[64];
            _snwprintf(deadSub, 64, T(L"Архив %d/%d · STR %d DEX %d CON %d", L"Archive %d/%d · STR %d DEX %d CON %d"),
                       g_dead_pick + 1, n_deads, dc->base_stats[0], dc->base_stats[1], dc->base_stats[2]);
            draw_text_dc(mem, pad + S(50), barY + S(28), S(236), S(18), deadSub, cInkSoft, fSmall, DT_CENTER | DT_VCENTER);
        }
    } else {
        draw_text_dc(mem, pad + S(114), bodyY + S(36), bodyW - S(144), S(30),
                     T(L"Живая Лаборатория доктора Бини v" MEW_MOD_VER_W L" · neoru-droid",
                       L"Dr. Beanies' Live Lab v" MEW_MOD_VER_W L" · neoru-droid"),
                     cInk, fTitle, DT_LEFT | DT_VCENTER);
        draw_text_dc(mem, pad + S(114), bodyY + S(70), bodyW - S(144), S(24),
                     T(L"Steam build 25143593 · F1/F2 открыть · ESC закрыть · Alt+0 откатить правки сейва",
                       L"Steam build 25143593 · F1/F2 toggle · ESC close · Alt+0 roll back save edits"),
                     cInkSoft, fHead, DT_LEFT | DT_VCENTER);
        draw_text_dc(mem, pad + S(32), bodyY + S(146), bodyW - S(64), S(26),
                     T(L"Все обновления, видео-демо и фиксы под новые патчи Mewgenics выходят открыто на странице игры.",
                       L"All updates, video demos, and patch fixes for Mewgenics are published openly on the game page."),
                     cInk, fCard, DT_LEFT | DT_VCENTER);
        draw_text_dc(mem, pad + S(32), bodyY + S(182), bodyW - S(64), S(24),
                     T(L"Подпишись на Boosty, чтобы не пропускать фиксы, новые игры и предлагать свои идеи.",
                       L"Follow on Boosty to get notified about patch fixes, new games, and suggest new titles."),
                     cInkSoft, fHead, DT_LEFT | DT_VCENTER);
    }

    /* Render all queued button texts */
    for (int bi = 0; bi < g_stamp_count; bi++) {
        const StampCmd* b = &g_stamps[bi];
        ARGB fill, border, shadow;
        COLORREF tc, sc;
        theme_colors(b->theme, (bi == g_hover_btn), &fill, &border, &shadow, &tc, &sc);
        if (b->big_card == 0) {
            draw_text_dc(mem, b->x + 4, b->y, b->w - 8, b->h, b->title, tc, fHead, DT_CENTER | DT_VCENTER);
        } else if (b->big_card == 1) {
            int tx = b->x + S(14);
            int tw = b->w - (b->icon > 0 ? S(56) : S(24));
            draw_text_dc(mem, tx, b->y + S(12), tw, S(24), b->title, tc, fCard, DT_LEFT | DT_VCENTER);
            if (b->badge[0]) {
                draw_text_dc(mem, tx, b->y + S(44), b->w - S(28), S(36), b->badge, tc, fBig99, DT_LEFT | DT_VCENTER);
            }
            draw_text_dc(mem, tx, b->y + b->h - S(28), b->w - S(24), S(20), b->sub, sc, fBody, DT_LEFT | DT_VCENTER);
        } else if (b->big_card == 2) {
            if (b->icon == 10) {
                draw_text_dc(mem, b->x, b->y + S(62), b->w, S(40), L"999", tc, fBig99, DT_CENTER | DT_VCENTER);
            }
            draw_text_dc(mem, b->x + S(10), b->y + S(142), b->w - S(20), S(28), b->title, tc, fCard, DT_CENTER | DT_VCENTER);
            draw_text_dc(mem, b->x + S(10), b->y + S(172), b->w - S(20), S(22), b->sub, sc, fBody, DT_CENTER | DT_VCENTER);
            if (b->badge[0]) {
                draw_text_dc(mem, b->x + S(24), b->y + b->h - S(46), b->w - S(48), S(28), b->badge, tc, fSmall, DT_CENTER | DT_VCENTER);
            }
        }
    }

    /* Footer live status text */
    int fby = ch - footH + S(8);
    wchar_t footMsg[200];
    if (g_status[0]) wcsncpy(footMsg, g_status, 199);
    else wcscpy(footMsg, T(L"F1/F2 открыть · ESC закрыть · Живые печати работают прямо в открытой игре",
                           L"F1/F2 toggle · ESC close · Live stamps execute immediately in-game"));
    footMsg[199] = 0;
    draw_text_dc(mem, pad + S(374), fby, cw - pad * 2 - S(374), S(32), footMsg, g_status[0] ? cGreen : cInkSoft, fHead, DT_RIGHT | DT_VCENTER);

    BitBlt(hdc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    DeleteObject(fTitle); DeleteObject(fCard); DeleteObject(fHead); DeleteObject(fBody); DeleteObject(fSmall); DeleteObject(fBig99);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

typedef struct {
    DWORD pid;
    HWND skip;
    HWND found;
} GameFindCtx;

static BOOL CALLBACK enum_game_hwnd_cb(HWND w, LPARAM lp) {
    GameFindCtx* ctx = (GameFindCtx*)lp;
    if (w == ctx->skip || !IsWindowVisible(w)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != ctx->pid) return TRUE;
    RECT rc;
    if (GetWindowRect(w, &rc) && (rc.right - rc.left) >= 600 && (rc.bottom - rc.top) >= 400) {
        ctx->found = w;
        return FALSE;
    }
    return TRUE;
}

static HWND find_game_hwnd(void) {
    if (g_game_hwnd && IsWindow(g_game_hwnd) && IsWindowVisible(g_game_hwnd)) return g_game_hwnd;
    GameFindCtx ctx = { GetCurrentProcessId(), g_hwnd, NULL };
    EnumWindows(enum_game_hwnd_cb, (LPARAM)&ctx);
    g_game_hwnd = ctx.found;
    return g_game_hwnd;
}

static void resize_overlay(void) {
    if (!g_hwnd) return;
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = S(1000);
    int h = S(610);
    if (w > sw - 24) w = sw - 24;
    if (h > sh - 36) h = sh - 36;
    UINT flags = g_open ? SWP_SHOWWINDOW : SWP_NOACTIVATE;
    SetWindowPos(g_hwnd, HWND_TOPMOST, (sw - w) / 2, (sh - h) / 2, w, h, flags);
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, S(30), S(30));
    SetWindowRgn(g_hwnd, rgn, TRUE);
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void show_overlay(void) {
    g_open = 1;
    mew_save_reload(&g_sd);
    HWND game = find_game_hwnd();
    if (game) {
        NeoruFsSwitchResult fsRes = NeoruFsEnsureBorderlessWin32(&g_fs_guard, game, NULL, NULL);
        if (fsRes == NEORU_FS_SWITCHED_WIN32 || fsRes == NEORU_FS_SWITCHED_DXGI) {
            set_status(NeoruFsStatusText(0), NeoruFsStatusText(1));
        }
        SetWindowPos(game, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowLongPtrW(g_hwnd, GWLP_HWNDPARENT, (LONG_PTR)game);
    }
    ShowWindow(g_hwnd, SW_SHOW);
    resize_overlay();
    BringWindowToTop(g_hwnd);
    SetForegroundWindow(g_hwnd);
    InvalidateRect(g_hwnd, NULL, TRUE);
    UpdateWindow(g_hwnd);
}

static void hide_overlay(void) {
    g_open = 0;
    ShowWindow(g_hwnd, SW_HIDE);
    HWND game = find_game_hwnd();
    if (game) SetForegroundWindow(game);
}

#if MEW_EN_ONLY
static void fire_live_en(const char* cmd, const wchar_t* en) {
    mew_live_exec(cmd);
    set_status_en(en);
}
#define fire_live(cmd, ru, en) fire_live_en((cmd), (en))
#else
static void fire_live(const char* cmd, const wchar_t* ru, const wchar_t* en) {
    mew_live_exec(cmd);
    set_status(ru, en);
}
#endif

static void handle_btn(int id, int arg) {
    if (id >= 100 && id <= 103) g_tab = arg;
#if !MEW_EN_ONLY
    else if (id == 110) { g_lang_en = !g_lang_en; g_status[0] = 0; }
#endif
    else if (id == 111) { hide_overlay(); }
    else if (id == 500) {
        open_url_lazy(g_lang_en ? MEW_SITE_URL_EN_W : MEW_SITE_URL_RU_W);
        set_status(L"Открыта страница игры в браузере.", L"Opened game page in browser.");
    }
    else if (id == 501) {
        open_url_lazy(MEW_BOOSTY_URL_W);
        set_status(L"Открыт Boosty в браузере.", L"Opened Boosty in browser.");
    }
    /* Tab 0: Live House commands (instant in open game!) */
    else if (id == 209) {
        g_stray_idx = ((g_stray_idx + arg) % 10 + 10) % 10;
    }
    else if (id == 200) {
        char cmd[96];
        wchar_t msg[140];
        snprintf(cmd, sizeof(cmd), "spawn_custom_stray %s", kSpecialStrays[g_stray_idx]);
        _snwprintf(msg, 140, T(L"[spawn_custom_stray] Особый кот %ls упал прямо в дом!",
                               L"[spawn_custom_stray] Special stray %ls spawned in house!"),
                   kSpecialStraysW[g_stray_idx]);
        fire_live(cmd, msg, msg);
    }
    else if (id == 201) {
        mew_live_add_house_gold(500);
        set_status(L"[+500 Монет] Монеты сразу начислены в живой HUD!", L"[+500 Coins] Coins added straight to live HUD!");
    }
    else if (id == 202) {
        mew_live_add_house_food(200);
        set_status(L"[+200 Еды] Еда сразу добавлена в кладовую!", L"[+200 Food] Food added straight to live pantry!");
    }
    else if (id == 203) fire_live("ObtainRandomItems", L"[ObtainRandomItems] Насыпан мешок редкого лута в рюкзак!", L"[ObtainRandomItems] Random gear dropped into inventory!");
    else if (id == 204) fire_live("upgrade_all", L"[upgrade_all] Все комнаты и этажи дома прокачаны!", L"[upgrade_all] All house rooms upgraded live!");
    else if (id == 205) fire_live("max_npc_favor all", L"[max_npc_favor all] Дружба со всеми NPC на 100%!", L"[max_npc_favor all] Max favor unlocked for all NPCs!");
    else if (id == 206) {
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "house_boss_event %s", kHouseBosses[g_boss_idx]);
        g_boss_idx = (g_boss_idx + 1) % 4;
        fire_live(cmd, L"[house_boss_event] Тревога! Запущен босс-раш на дом!", L"[house_boss_event] Boss rush event triggered on house!");
    }
    else if (id == 207) {
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "AddChapterWeather %s", kHouseWeather[g_weather_idx]);
        wchar_t msg[120];
        _snwprintf(msg, 120, T(L"[AddChapterWeather] Погода похода: %ls!",
                               L"[AddChapterWeather] Chapter weather: %ls!"),
                   kHouseWeatherW[g_weather_idx]);
        g_weather_idx = (g_weather_idx + 1) % 4;
        fire_live(cmd, msg, msg);
    }
    else if (id == 208) {
        mew_live_exec("UnlockAllAdventureContent");
        mew_live_exec("TriggerAllProgressionUnlocks");
        set_status(L"[UnlockAll] Открыт весь контент и классы песочницы!", L"[UnlockAll] All adventure content & classes unlocked!");
    }
    /* Tab 1: Battle Chaos commands (instant in live combat!) */
    else if (id == 300) {
        char cmd[48];
        snprintf(cmd, sizeof(cmd), "mutate %s", kMutParts[g_mut_idx]);
        g_mut_idx = (g_mut_idx + 1) % 6;
        fire_live(cmd, L"[mutate] Кот мутировал прямо на поле боя!", L"[mutate] Cat mutated live on battlefield!");
    }
    else if (id == 301) fire_live("swagout", L"[swagout] Кот наряжен в легендарный комплект шмота!", L"[swagout] Cat outfitted with top gear live!");
    else if (id == 302) {
        g_takeover_on = !g_takeover_on;
        if (g_takeover_on) fire_live("takeover", L"[takeover] Захват активен: управляй врагами и боссами!", L"[takeover] Enemy & boss control active!");
        else fire_live("untakeover", L"[untakeover] Управление возвращено котам.", L"[untakeover] Control returned to cats.");
    }
    else if (id == 303) fire_live("999", L"[999] Включён режим 999 статов в бою!", L"[999] God mode 999 stats enabled in battle!");
    else if (id == 304) fire_live("wtf", L"[wtf] Хаос-режим Макмиллена активирован!", L"[wtf] Chaos mode activated live!");
    else if (id == 305) fire_live("1hp", L"[1hp] Всем врагам оставлено по 1 HP!", L"[1hp] All enemies set to 1 HP!");
    else if (id == 306) fire_live("killall", L"[killall] Комната зачищена!", L"[killall] Room cleared live!");
    else if (id == 307) fire_live("win", L"[win] Мгновенная победа в текущей схватке!", L"[win] Instant battle victory!");
    else if (id == 308) {
        g_nohud_on = !g_nohud_on;
        fire_live("nohud", L"[nohud] Чистый фото-режим переключён!", L"[nohud] Clean photo mode toggled!");
    }
    /* Tab 2: 3 Vats (real pedigree) & Reanimator */
    else if (id == 400) { g_mom_pick += arg; }
    else if (id == 401) { g_dad_pick += arg; }
    else if (id == 402) {
        int moms[128], dads[128];
        int nm = collect_cats_by_filter(0, moms, 128);
        int nd = collect_cats_by_filter(1, dads, 128);
        if (nm > 0 && nd > 0) {
            int mi = moms[((g_mom_pick % nm) + nm) % nm];
            int di = dads[((g_dad_pick % nd) + nd) % nd];
            if (mew_save_pair_to_room(&g_sd, mi, di, "Attic"))
                set_status(L"Пара перенесена на чердак (Attic) без помех!", L"Pair moved to Attic for clean breeding!");
        }
    }
    else if (id == 403) {
        int moms[128], dads[128];
        int nm = collect_cats_by_filter(0, moms, 128);
        int nd = collect_cats_by_filter(1, dads, 128);
        if (nm > 0 && nd > 0) {
            int mi = moms[((g_mom_pick % nm) + nm) % nm];
            int di = dads[((g_dad_pick % nd) + nd) % nd];
            mew_save_edit_cat(&g_sd, mi, 1);
            mew_save_edit_cat(&g_sd, di, 1);
            set_status(L"Выбранная пара усилена до Элиты 7+!", L"Selected pair upgraded to Elite 7+!");
        }
    }
    else if (id == 404) { g_dead_pick += arg; }
    else if (id == 405) {
        int deads[MEW_MAX_CATS];
        int nd = collect_cats_by_filter(2, deads, MEW_MAX_CATS);
        if (nd > 0) {
            int di = deads[((g_dead_pick % nd) + nd) % nd];
            if (mew_save_resurrect_cat(&g_sd, di))
                set_status(L"Кот воскрешён из архива и заселён на 1 этаж!", L"Cat resurrected from archive onto Floor 1!");
        }
    }
    else if (id == 406) {
        int n = mew_save_cure_all_house(&g_sd);
        if (n > 0) set_status(L"Все больные коты в доме вылечены!", L"All sick house cats cured!");
        else set_status(L"Все коты в доме уже здоровы.", L"All house cats are already healthy.");
    }
    /* Footer */
    else if (id == 601) {
        if (mew_save_undo_rollback(&g_sd)) set_status(L"Сейв откачен к копии до правок (Alt+0).", L"Save rolled back to pre-edit copy (Alt+0).");
    }
    else if (id == 602) {
        if (mew_save_backup_slot(&g_sd, 1)) set_status(L"Снимок кампании сохранён в Слот 1.", L"Campaign snapshot saved to Slot 1.");
    }
    else if (id == 603) {
        g_scale_pct = (g_scale_pct == 80) ? 100 : 80;
        resize_overlay();
    }
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static void write_qa_state(void) {
    if (!g_qa_mode) return;
    CreateDirectoryA("C:\\QA", NULL);
    FILE* f = fopen("C:\\QA\\mew_state.txt", "wb");
    if (!f) return;
    int moms[128], dads[128];
    int nm = collect_cats_by_filter(0, moms, 128);
    int nd = collect_cats_by_filter(1, dads, 128);
    int pf = (nm > 0 && nd > 0) ? mew_save_pair_inbreeding_x10(&g_sd, moms[((g_mom_pick % nm) + nm) % nm], dads[((g_dad_pick % nd) + nd) % nd]) : 0;
    int lg = -1, lf = -1;
    mew_live_get_house_resources(&lg, &lf);
    fprintf(f,
            "version=1.0.1\nopen=%d\ntab=%d\nlang=%s\nscale=%d\nloaded=%d\nday=%d\n"
            "cats=%d\nhouse_cats=%d\nsick_house=%d\nped_nodes=%d\ninbred_pairs=%d\npair_f10=%d\n"
            "live_ready=%d\nlive_exec=%d\nlive_diag=%s\nlive_gold=%d\nlive_food=%d\nlive_log=%s\n"
            "gold=%d\nfood=%d\nscreen=%dx%d\n",
            g_open, g_tab, g_lang_en ? "en" : "ru", g_scale_pct, g_sd.loaded, g_sd.current_day,
            g_sd.cat_count, g_sd.house_cat_count, g_sd.sick_house_count,
            g_sd.ped_count, g_sd.inbred_house_pairs, pf,
            mew_live_is_ready(), mew_live_exec_count(), mew_live_diag(),
            lg, lf, mew_live_last_log(),
            g_sd.house_gold, g_sd.house_food,
            GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    fclose(f);
}

static void poll_qa_cmd(void) {
    if (!g_qa_mode) return;
    FILE* f = fopen("C:\\QA\\mew_cmd.txt", "rb");
    if (!f) return;
    char buf[512];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    DeleteFileA("C:\\QA\\mew_cmd.txt");
    buf[n] = 0;

    char* line = strtok(buf, "\r\n");
    while (line) {
        if (strcmp(line, "OPEN") == 0) { show_overlay(); }
        else if (strcmp(line, "CLOSE") == 0) { hide_overlay(); }
        else if (strncmp(line, "TAB ", 4) == 0) { g_tab = atoi(line + 4); }
        else if (strncmp(line, "LANG ", 5) == 0) {
#if !MEW_EN_ONLY
            g_lang_en = (line[5] == 'e' || line[5] == 'E');
#endif
            g_status[0] = 0;
        }
        else if (strncmp(line, "SCALE ", 6) == 0) { g_scale_pct = atoi(line + 6); resize_overlay(); }
        else if (strncmp(line, "BTN ", 4) == 0) { handle_btn(atoi(line + 4), 1); }
        else if (strcmp(line, "NEXT_STRAY") == 0) { handle_btn(209, 1); }
        else if (strncmp(line, "LIVE ", 5) == 0) { fire_live(line + 5, L"Живая команда выполнена!", L"Live command executed!"); }
        else if (strcmp(line, "NEXT_MOM") == 0) { handle_btn(400, 1); }
        else if (strcmp(line, "NEXT_DAD") == 0) { handle_btn(401, 1); }
        else if (strcmp(line, "PAIR_ROOM") == 0) { handle_btn(402, 0); }
        else if (strcmp(line, "RESURRECT") == 0) { handle_btn(405, 0); }
        else if (strcmp(line, "CURE_ALL") == 0) { handle_btn(406, 0); }
        else if (strcmp(line, "BACKUP1") == 0) { handle_btn(602, 1); }
        else if (strcmp(line, "PANIC") == 0) { handle_btn(601, 0); }
        line = strtok(NULL, "\r\n");
    }
    InvalidateRect(g_hwnd, NULL, FALSE);
    write_qa_state();
}

static LRESULT CALLBACK overlay_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        paint_ui(dc, rc.right, rc.bottom);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_MOUSEMOVE) {
        int x = (int)(short)LOWORD(lp);
        int y = (int)(short)HIWORD(lp);
        if (g_dragging) {
            POINT pt; GetCursorPos(&pt);
            SetWindowPos(hwnd, HWND_TOPMOST, pt.x - g_drag_off.x, pt.y - g_drag_off.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            return 0;
        }
        int found = -1;
        for (int i = 0; i < g_btn_count; i++) {
            if (x >= g_btns[i].rc.left && x <= g_btns[i].rc.right && y >= g_btns[i].rc.top && y <= g_btns[i].rc.bottom) {
                found = i;
                break;
            }
        }
        if (found != g_hover_btn) {
            g_hover_btn = found;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        int x = (int)(short)LOWORD(lp);
        int y = (int)(short)HIWORD(lp);
        for (int i = 0; i < g_btn_count; i++) {
            if (x >= g_btns[i].rc.left && x <= g_btns[i].rc.right && y >= g_btns[i].rc.top && y <= g_btns[i].rc.bottom) {
                handle_btn(g_btns[i].id, g_btns[i].arg);
                return 0;
            }
        }
        if (y < S(74)) {
            RECT wr; GetWindowRect(hwnd, &wr);
            POINT pt; GetCursorPos(&pt);
            g_drag_off.x = pt.x - wr.left;
            g_drag_off.y = pt.y - wr.top;
            g_dragging = 1;
            SetCapture(hwnd);
        }
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        if (g_dragging) { g_dragging = 0; ReleaseCapture(); }
        return 0;
    }
    if (msg == WM_TIMER) {
        static int f1_prev = 0, esc_prev = 0, alt0_prev = 0, tick_n = 0;
        int f1 = (GetAsyncKeyState(VK_F1) & 0x8000) || (GetAsyncKeyState(VK_F2) & 0x8000);
        if (f1 && !f1_prev) {
            if (!g_open) show_overlay();
            else hide_overlay();
        }
        f1_prev = f1;

        int esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        if (g_open && esc && !esc_prev) { hide_overlay(); }
        esc_prev = esc;

        int alt0 = ((GetAsyncKeyState(VK_MENU) & 0x8000) && (GetAsyncKeyState('0') & 0x8000)) != 0;
        if (alt0 && !alt0_prev) { handle_btn(601, 0); }
        alt0_prev = alt0;

        if (g_open && NeoruFsConsumeResyncTick(&g_fs_guard)) {
            resize_overlay();
            BringWindowToTop(g_hwnd);
        }

        if (g_open && ((++tick_n) & 3) == 0) {
            SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            int cg = -1, cf = -1;
            if (mew_live_get_house_resources(&cg, &cf) && (cg != g_last_paint_gold || cf != g_last_paint_food)) {
                InvalidateRect(g_hwnd, NULL, FALSE);
            }
        }

        poll_qa_cmd();
        write_qa_state();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static DWORD WINAPI overlay_thread(LPVOID unused) {
    (void)unused;
    Sleep(1800);
    GdiplusStartupInput gi = { 1, NULL, FALSE, FALSE };
    GdiplusStartup(&g_gdip_token, &gi, NULL);
    NeoruFsGuardInit(&g_fs_guard);

    mew_live_init();

    char qa_env[16] = {0};
    if (GetEnvironmentVariableA("MEW_LAB_QA", qa_env, sizeof(qa_env)) > 0 && qa_env[0] == '1') {
        g_qa_mode = 1;
    }
    mew_save_init(&g_sd);

    if (!g_qa_mode) {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        if (sw <= 1366 || sh <= 820) g_scale_pct = 80;
        else if (sw >= 3200) g_scale_pct = 125;
    }

    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = overlay_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"MewLiveLabOverlay";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        L"MewLiveLabOverlay", L"Dr. Beanies Live Lab",
        WS_POPUP, 100, 100, 1000, 610,
        NULL, NULL, wc.hInstance, NULL
    );
    if (!g_hwnd) return 0;
    SetLayeredWindowAttributes(g_hwnd, 0, 248, LWA_ALPHA);
    resize_overlay();
    SetTimer(g_hwnd, 1, 60, NULL);
    write_qa_state();

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_gdip_token) GdiplusShutdown(g_gdip_token);
    return 0;
}

void mew_overlay_start(void) {
    HANDLE h = CreateThread(NULL, 0, overlay_thread, NULL, 0, NULL);
    if (h) CloseHandle(h);
}
