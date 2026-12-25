/*
 * softkbd — 虚拟软键盘输入窗口（统一集成四种输入方式 + 文字转语音朗读）。
 *
 * 功能：九宫格 T9（pinyin9）、26 键全键盘（t26）、手写单字（hwr）、离线语音（asr）
 *       四种方式共用同一文本输入框；Windows SAPI 5 语音合成（tts）负责朗读文本。
 *       支持 --self-test 自动交互回归、--screenshot 离屏预览（可配 --mode t9|t26|hwr|asr）。
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "pinyin9.h"
#include "t26.h"
#include "hwr.h"
#include "asr.h"
#include "asr_mic.h"
#include "tts.h"

#define UI_W 1200
#define UI_H 880
#define UI_CLASS_NAME L"SoftKbdUnifiedWindow"
#define UI_TIMER_SELFTEST 1
#define UI_TIMER_ASR_REC 2
#define UI_TIMER_TTS 3
#define UI_ASR_RECORD_MS 50
#define UI_ASR_LEVELS 48
#define UI_MAX_CANDS 8
#define UI_HWR_MARGIN_X 46
#define UI_HWR_MARGIN_Y 32
#define UI_ASR_SAMPLE_COUNT 3
#define UI_HWR_SAMPLE_COUNT 4

#ifndef ASR_DEFAULT_AUDIO_DIR
#define ASR_DEFAULT_AUDIO_DIR "audio"
#endif

/* palette */
#define COL_BG RGB(240, 243, 250)
#define COL_CARD RGB(255, 255, 255)
#define COL_TEXT RGB(23, 31, 45)
#define COL_MUTED RGB(97, 108, 128)
#define COL_BORDER RGB(223, 229, 240)
#define COL_ACCENT RGB(79, 70, 229)
#define COL_ACCENT_DARK RGB(67, 56, 202)
#define COL_ACCENT_SOFT RGB(236, 237, 255)
#define COL_ACCENT_LIGHT RGB(165, 180, 252)
#define COL_TEAL RGB(13, 148, 136)
#define COL_TEAL_DARK RGB(15, 118, 110)
#define COL_TEAL_SOFT RGB(224, 245, 241)
#define COL_RECORD RGB(219, 68, 55)
#define COL_RECORD_DARK RGB(185, 48, 38)
#define COL_RECORD_SOFT RGB(255, 230, 226)
#define COL_INPUT RGB(248, 250, 253)
#define COL_INPUT_BORDER RGB(219, 227, 240)
#define COL_ROW RGB(248, 250, 253)
#define COL_ROW_BORDER RGB(232, 238, 246)
#define COL_KEY RGB(247, 249, 253)
#define COL_KEY_BORDER RGB(217, 225, 240)
#define COL_KEY_HOVER RGB(234, 237, 255)
#define COL_KEY_DOWN RGB(221, 226, 255)
#define COL_DISABLED RGB(237, 241, 246)
#define COL_PAD_GUIDE RGB(230, 235, 245)
#define COL_PAD_INK RGB(31, 52, 98)
#define UI_SAMPLE_CHARS L"中国你好"
#define UI_ASR_SAMPLE_FILES { L"asr_demo.wav", L"weather.wav", L"offline.wav" }

typedef enum UiMode { MODE_T9 = 0, MODE_T26, MODE_HWR, MODE_ASR } UiMode;

typedef enum UiHitType {
    HIT_NONE = 0,
    HIT_TAB_T9, HIT_TAB_T26, HIT_TAB_HWR, HIT_TAB_ASR,
    HIT_TTS_SPEAK, HIT_TTS_STOP, HIT_CLEAR_TEXT,
    HIT_T9_KEY, HIT_T9_CAND, HIT_T9_ACTION,
    HIT_T26_KEY, HIT_T26_CAND, HIT_T26_ACTION,
    HIT_HWR_PAD, HIT_HWR_CAND, HIT_HWR_UNDO, HIT_HWR_CLEAR, HIT_HWR_RECOG, HIT_HWR_SAMPLE,
    HIT_ASR_MIC, HIT_ASR_RECORD, HIT_ASR_SAMPLE, HIT_ASR_RECOG, HIT_ASR_COMMIT
} UiHitType;

typedef struct UiHit { UiHitType type; int index; } UiHit;

typedef struct UiCandidate {
    char text[256];
    char sub[512];
    char tag[32];
} UiCandidate;

typedef struct UiApp {
    HWND hwnd, edit;
    int dpi;
    UiMode mode;
    UiHit hover;
    int mouse_tracking;
    wchar_t notice[512];

    /* text to speech */
    tts_engine_t *tts;
    int tts_available;
    wchar_t tts_voice[160];
    ULONGLONG tts_queued_until;
    int tts_was_active;

    /* pinyin9 (T9) */
    pinyin9_t *pinyin9;
    char t9_code[PY9_MAX_INPUT_DIGITS * 2 + 4];
    UiCandidate t9_cands[UI_MAX_CANDS];
    int t9_count;

    /* t26 (QWERTY) */
    t26_engine_t *t26;
    char t26_code[80];
    UiCandidate t26_cands[UI_MAX_CANDS];
    int t26_count;

    /* handwriting */
    hwr_engine_t *hwr;
    hwr_point_t hwr_pts[HWR_MAX_STROKES][HWR_MAX_STROKE_POINTS];
    int hwr_counts[HWR_MAX_STROKES];
    int hwr_strokes;
    int hwr_drawing;
    int hwr_sample_index;
    hwr_candidate_t hwr_cands[UI_MAX_CANDS];
    int hwr_count;
    double hwr_ms;

    /* speech recognition */
    asr_engine_t *asr;
    int asr_recording;
    asr_mic_t *asr_mic;
    float asr_levels[UI_ASR_LEVELS];
    float *asr_samples;
    size_t asr_sample_count;
    int asr_has_samples;
    wchar_t asr_source[160];
    wchar_t asr_text[1536];
    int asr_has_result;
    int asr_busy;
    double asr_audio_s, asr_infer_s, asr_wall_s;
    int asr_lang, asr_segments;
    int asr_sample_index;

    /* layout rectangles */
    RECT text_panel_rect, clear_text_rect, tts_speak_rect, tts_stop_rect, tab_rects[4];
    RECT t9_code_rect, t9_key_rects[12], t9_cand_rects[UI_MAX_CANDS], t9_action_rects[3];
    RECT t26_code_rect, t26_cand_rects[UI_MAX_CANDS], t26_action_rects[3], qwerty_rects[128], t26_back_rect;
    RECT hwr_pad_rect, hwr_undo_rect, hwr_clear_rect, hwr_recog_rect, hwr_sample_rect, hwr_cand_rects[UI_MAX_CANDS];
    RECT asr_mic_rect, asr_wave_rect, asr_record_rect, asr_sample_rect, asr_recog_rect, asr_result_rect, asr_commit_rect;

    HFONT f_brand, f_title, f_subtitle, f_section, f_button, f_button_big, f_tip, f_tip_bold, f_notice, f_status;
    HFONT f_key_big, f_key_sub, f_key_letter, f_key_func, f_code, f_cand, f_cand_sub, f_cand_tag;
    HFONT f_result, f_result_hint, f_meta, f_edit;
    HBRUSH edit_brush;

    int self_test, self_test_done, exit_code;
    wchar_t self_test_log[1024];
    int screenshot;
    wchar_t screenshot_path[1024];
    int screenshot_mode;
} UiApp;

static const char KEY_CODES[12] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', 'B', '0', 'E' };
static const wchar_t *const T9_KEY_LABELS[12] = { L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"退格", L"0", L"上屏" };
static const wchar_t *const T9_KEY_SUBS[12] = { L"分隔", L"ABC", L"DEF", L"GHI", L"JKL", L"MNO", L"PQRS", L"TUV", L"WXYZ", L"删除末位", L"分隔", L"提交首选" };
static const wchar_t *const HWR_SAMPLES[UI_HWR_SAMPLE_COUNT] = { L"中", L"国", L"你", L"好" };
static const wchar_t *const ASR_SAMPLE_FILES[UI_ASR_SAMPLE_COUNT] = UI_ASR_SAMPLE_FILES;

/* ---------- generic helpers ---------- */

static void ui_copy_w(wchar_t *dst, size_t cap, const wchar_t *src) {
    if (cap == 0u) return;
    wcsncpy(dst, src, cap - 1u);
    dst[cap - 1u] = L'\0';
}

static BOOL ui_utf8_to_wide(const char *src, wchar_t *dst, int cap) {
    int needed;
    if (cap <= 0 || src == NULL) return FALSE;
    needed = MultiByteToWideChar(CP_UTF8, 0u, src, -1, NULL, 0);
    if (needed <= 0 || needed > cap) { dst[0] = L'\0'; return FALSE; }
    MultiByteToWideChar(CP_UTF8, 0u, src, -1, dst, cap);
    dst[cap - 1] = L'\0';
    return TRUE;
}

static int ui_wide_to_utf8(const wchar_t *src, char *dst, int cap) {
    int needed;
    if (cap <= 0 || src == NULL) return 0;
    needed = WideCharToMultiByte(CP_UTF8, 0u, src, -1, NULL, 0, NULL, NULL);
    if (needed <= 0 || needed > cap) { dst[0] = '\0'; return 0; }
    WideCharToMultiByte(CP_UTF8, 0u, src, -1, dst, cap, NULL, NULL);
    dst[cap - 1] = '\0';
    return needed - 1;
}

static int ui_scale(int logical, int pixels, int logical_total) {
    return (int)(((long long)logical * pixels + logical_total / 2) / logical_total);
}

static void ui_set_notice(UiApp *app, const wchar_t *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vswprintf(app->notice, sizeof(app->notice) / sizeof(app->notice[0]), fmt, args);
    va_end(args);
    app->notice[sizeof(app->notice) / sizeof(app->notice[0]) - 1u] = L'\0';
}

static void ui_set_rect(RECT *r, int left, int top, int right, int bottom) {
    r->left = left; r->top = top; r->right = right; r->bottom = bottom;
}

static int ui_in_rect(const RECT *r, int x, int y) {
    return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

static HFONT ui_make_font(int height, int weight, const wchar_t *face) {
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

static void ui_create_fonts(UiApp *app) {
    const wchar_t *yh = L"Microsoft YaHei UI";
    const wchar_t *sg = L"Segoe UI";
    app->f_brand = ui_make_font(-25, 700, yh);
    app->f_title = ui_make_font(-27, 700, yh);
    app->f_subtitle = ui_make_font(-13, 400, yh);
    app->f_section = ui_make_font(-16, 700, yh);
    app->f_button = ui_make_font(-13, 600, yh);
    app->f_button_big = ui_make_font(-14, 700, yh);
    app->f_tip = ui_make_font(-12, 400, yh);
    app->f_tip_bold = ui_make_font(-12, 700, yh);
    app->f_notice = ui_make_font(-12, 500, yh);
    app->f_status = ui_make_font(-14, 600, yh);
    app->f_key_big = ui_make_font(-33, 700, sg);
    app->f_key_sub = ui_make_font(-11, 600, sg);
    app->f_key_letter = ui_make_font(-23, 700, sg);
    app->f_key_func = ui_make_font(-15, 600, yh);
    app->f_code = ui_make_font(-27, 700, L"Consolas");
    app->f_cand = ui_make_font(-22, 700, yh);
    app->f_cand_sub = ui_make_font(-12, 400, yh);
    app->f_cand_tag = ui_make_font(-11, 600, yh);
    app->f_result = ui_make_font(-26, 500, yh);
    app->f_result_hint = ui_make_font(-14, 400, yh);
    app->f_meta = ui_make_font(-12, 400, yh);
    app->f_edit = ui_make_font(-MulDiv(21, app->dpi, 96), 400, yh);
}

static void ui_destroy_fonts(UiApp *app) {
    HFONT fonts[] = { app->f_brand, app->f_title, app->f_subtitle, app->f_section, app->f_button, app->f_button_big,
                      app->f_tip, app->f_tip_bold, app->f_notice, app->f_status, app->f_key_big, app->f_key_sub,
                      app->f_key_letter, app->f_key_func, app->f_code, app->f_cand, app->f_cand_sub, app->f_cand_tag,
                      app->f_result, app->f_result_hint, app->f_meta, app->f_edit };
    size_t i;
    for (i = 0; i < sizeof(fonts) / sizeof(fonts[0]); ++i) if (fonts[i] != NULL) DeleteObject(fonts[i]);
    memset(&app->f_brand, 0, sizeof(app->f_brand));
    app->f_title = app->f_subtitle = app->f_section = app->f_button = app->f_button_big = NULL;
    app->f_tip = app->f_tip_bold = app->f_notice = app->f_status = app->f_key_big = app->f_key_sub = NULL;
    app->f_key_letter = app->f_key_func = app->f_code = app->f_cand = app->f_cand_sub = app->f_cand_tag = NULL;
    app->f_result = app->f_result_hint = app->f_meta = app->f_edit = NULL;
}

static void ui_init_layout(UiApp *app) {
    int i, row, col;
    ui_set_rect(&app->text_panel_rect, 24, 78, 1176, 190);
    ui_set_rect(&app->clear_text_rect, 806, 22, 930, 60);
    ui_set_rect(&app->tts_speak_rect, 940, 22, 1058, 60);
    ui_set_rect(&app->tts_stop_rect, 1068, 22, 1172, 60);
    ui_set_rect(&app->tab_rects[0], 24, 200, 196, 242);
    ui_set_rect(&app->tab_rects[1], 204, 200, 376, 242);
    ui_set_rect(&app->tab_rects[2], 384, 200, 556, 242);
    ui_set_rect(&app->tab_rects[3], 564, 200, 736, 242);
    /* T9 */
    ui_set_rect(&app->t9_code_rect, 48, 276, 636, 336);
    for (i = 0; i < UI_MAX_CANDS; ++i) ui_set_rect(&app->t9_cand_rects[i], 48, 348 + i * 51, 636, 348 + i * 51 + 46);
    ui_set_rect(&app->t9_action_rects[0], 48, 772, 188, 814);
    ui_set_rect(&app->t9_action_rects[1], 198, 772, 330, 814);
    ui_set_rect(&app->t9_action_rects[2], 340, 772, 472, 814);
    for (i = 0; i < 12; ++i) {
        row = i / 3; col = i % 3;
        ui_set_rect(&app->t9_key_rects[i], 664 + col * 167, 282 + row * 134, 664 + col * 167 + 154, 282 + row * 134 + 120);
    }
    /* T26 */
    ui_set_rect(&app->t26_code_rect, 48, 276, 648, 336);
    for (i = 0; i < UI_MAX_CANDS; ++i) ui_set_rect(&app->t26_cand_rects[i], 48, 348 + i * 51, 648, 348 + i * 51 + 46);
    ui_set_rect(&app->t26_action_rects[0], 48, 772, 188, 814);
    ui_set_rect(&app->t26_action_rects[1], 198, 772, 330, 814);
    ui_set_rect(&app->t26_action_rects[2], 340, 772, 472, 814);
    memset(app->qwerty_rects, 0, sizeof(app->qwerty_rects));
    {
        const wchar_t *r1 = L"qwertyuiop", *r2 = L"asdfghjkl", *r3 = L"zxcvbnm'";
        for (i = 0; i < 10; ++i) ui_set_rect(&app->qwerty_rects[(int)r1[i]], 668 + i * 49, 282, 668 + i * 49 + 41, 370);
        for (i = 0; i < 9; ++i) ui_set_rect(&app->qwerty_rects[(int)r2[i]], 675 + i * 52, 384, 675 + i * 52 + 44, 472);
        for (i = 0; i < 8; ++i) ui_set_rect(&app->qwerty_rects[(int)r3[i]], 688 + i * 57, 486, 688 + i * 57 + 48, 574);
    }
    ui_set_rect(&app->t26_back_rect, 688, 592, 840, 680);
    /* HWR */
    ui_set_rect(&app->hwr_pad_rect, 48, 280, 620, 728);
    for (i = 0; i < UI_MAX_CANDS; ++i) ui_set_rect(&app->hwr_cand_rects[i], 648, 280 + i * 51, 1152, 280 + i * 51 + 46);
    ui_set_rect(&app->hwr_undo_rect, 48, 744, 178, 790);
    ui_set_rect(&app->hwr_clear_rect, 188, 744, 318, 790);
    ui_set_rect(&app->hwr_recog_rect, 328, 744, 458, 790);
    ui_set_rect(&app->hwr_sample_rect, 468, 744, 608, 790);
    /* ASR */
    ui_set_rect(&app->asr_mic_rect, 254, 372, 414, 532);
    ui_set_rect(&app->asr_wave_rect, 64, 632, 604, 712);
    ui_set_rect(&app->asr_record_rect, 48, 734, 200, 780);
    ui_set_rect(&app->asr_sample_rect, 212, 734, 342, 780);
    ui_set_rect(&app->asr_recog_rect, 354, 734, 484, 780);
    ui_set_rect(&app->asr_result_rect, 648, 280, 1152, 640);
    ui_set_rect(&app->asr_commit_rect, 648, 696, 872, 744);
}

static void ui_update_edit_rect(UiApp *app) {
    RECT cr;
    int x, y, w, h;
    if (app->edit == NULL) return;
    GetClientRect(app->hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    x = ui_scale(40, cr.right, UI_W);
    y = ui_scale(110, cr.bottom, UI_H);
    w = ui_scale(1120, cr.right, UI_W);
    h = ui_scale(68, cr.bottom, UI_H);
    MoveWindow(app->edit, x, y, w, h, TRUE);
}

/* ---------- GDI helpers ---------- */

static void ui_round_rect(HDC dc, const RECT *r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_brush, old_pen;
    if (brush == NULL || pen == NULL) { if (brush != NULL) DeleteObject(brush); if (pen != NULL) DeleteObject(pen); return; }
    old_brush = SelectObject(dc, brush); old_pen = SelectObject(dc, pen);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, radius * 2, radius * 2);
    SelectObject(dc, old_brush); SelectObject(dc, old_pen);
    DeleteObject(brush); DeleteObject(pen);
}

static void ui_fill_round(HDC dc, const RECT *r, int radius, COLORREF fill) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ old_brush, old_pen;
    if (brush == NULL || pen == NULL) { if (brush != NULL) DeleteObject(brush); if (pen != NULL) DeleteObject(pen); return; }
    old_brush = SelectObject(dc, brush); old_pen = SelectObject(dc, pen);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, radius * 2, radius * 2);
    SelectObject(dc, old_brush); SelectObject(dc, old_pen);
    DeleteObject(brush); DeleteObject(pen);
}

static void ui_text(HDC dc, HFONT font, COLORREF color, int x, int y, int w, int h, const wchar_t *text, UINT flags) {
    RECT r; HGDIOBJ old_font;
    if (font == NULL) return;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

/* kind: 0 = white secondary, 1 = accent primary, 2 = teal primary, 3 = red primary */
static void ui_button(HDC dc, UiApp *app, const RECT *r, const wchar_t *label, int hovered, int enabled, int kind) {
    COLORREF fill, border, fg;
    if (!enabled) {
        fill = COL_DISABLED; border = RGB(226, 234, 244); fg = RGB(156, 168, 184);
    } else if (kind == 1) {
        fill = hovered ? COL_ACCENT_DARK : COL_ACCENT; border = fill; fg = RGB(255, 255, 255);
    } else if (kind == 2) {
        fill = hovered ? COL_TEAL_DARK : COL_TEAL; border = fill; fg = RGB(255, 255, 255);
    } else if (kind == 3) {
        fill = hovered ? COL_RECORD_DARK : COL_RECORD; border = fill; fg = RGB(255, 255, 255);
    } else {
        fill = hovered ? COL_ACCENT_SOFT : COL_CARD;
        border = hovered ? RGB(143, 154, 247) : RGB(213, 222, 238);
        fg = hovered ? COL_ACCENT_DARK : RGB(58, 72, 96);
    }
    ui_round_rect(dc, r, 10, fill, border);
    ui_text(dc, app->f_button, fg, r->left, r->top, r->right - r->left, r->bottom - r->top, label,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
}

static void ui_draw_mic_icon(HDC dc, int cx, int cy, COLORREF color, int recording) {
    if (recording) {
        RECT stop = { cx - 20, cy - 20, cx + 20, cy + 20 };
        ui_fill_round(dc, &stop, 6, RGB(255, 255, 255));
        return;
    }
    {
        HBRUSH brush = CreateSolidBrush(color);
        HPEN pen = CreatePen(PS_SOLID, 1, color);
        HGDIOBJ old_brush, old_pen;
        if (brush == NULL || pen == NULL) { if (brush != NULL) DeleteObject(brush); if (pen != NULL) DeleteObject(pen); return; }
        old_brush = SelectObject(dc, brush); old_pen = SelectObject(dc, pen);
        RoundRect(dc, cx - 16, cy - 52, cx + 16, cy + 6, 32, 32);
        SelectObject(dc, old_brush); SelectObject(dc, old_pen);
        DeleteObject(brush); DeleteObject(pen);
    }
    {
        HPEN arc_pen = CreatePen(PS_SOLID, 5, color);
        HGDIOBJ old_pen = SelectObject(dc, arc_pen);
        POINT pts[25];
        int i;
        for (i = 0; i <= 24; ++i) {
            double a = (20.0 + (double)i * (140.0 / 24.0)) * 3.14159265358979323846 / 180.0;
            pts[i].x = cx + (int)(34.0 * cos(a));
            pts[i].y = cy - 6 + (int)(34.0 * sin(a));
        }
        Polyline(dc, pts, 25);
        MoveToEx(dc, cx, cy + 27, NULL);
        LineTo(dc, cx, cy + 42);
        MoveToEx(dc, cx - 17, cy + 43, NULL);
        LineTo(dc, cx + 17, cy + 43);
        SelectObject(dc, old_pen);
        DeleteObject(arc_pen);
    }
}

static const wchar_t *ui_kind_label(int kind) {
    switch (kind) {
    case 0: return L"精确";
    case 1: return L"补齐";
    case 2: return L"纠错";
    case 3: return L"预测";
    default: return L"候选";
    }
}

/* ---------- text EDIT helpers ---------- */

static void ui_edit_append_w(UiApp *app, const wchar_t *text) {
    int len;
    if (text == NULL || text[0] == L'\0') return;
    len = GetWindowTextLengthW(app->edit);
    SendMessageW(app->edit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(app->edit, EM_REPLACESEL, FALSE, (LPARAM)text);
}

static void ui_edit_append_utf8(UiApp *app, const char *utf8) {
    wchar_t wide[512];
    if (ui_utf8_to_wide(utf8, wide, (int)(sizeof(wide) / sizeof(wide[0])))) ui_edit_append_w(app, wide);
}

static char *ui_edit_get_utf8(UiApp *app) {
    int len = GetWindowTextLengthW(app->edit);
    wchar_t *wide;
    char *utf8;
    int needed;
    if (len < 0) len = 0;
    wide = (wchar_t *)malloc(((size_t)len + 1u) * sizeof(wchar_t));
    if (wide == NULL) return NULL;
    GetWindowTextW(app->edit, wide, len + 1);
    needed = WideCharToMultiByte(CP_UTF8, 0u, wide, -1, NULL, 0, NULL, NULL);
    if (needed <= 0) { free(wide); return NULL; }
    utf8 = (char *)malloc((size_t)needed);
    if (utf8 != NULL) WideCharToMultiByte(CP_UTF8, 0u, wide, -1, utf8, needed, NULL, NULL);
    free(wide);
    return utf8;
}

static int ui_edit_is_empty(UiApp *app) {
    int len = GetWindowTextLengthW(app->edit);
    wchar_t *buf;
    int i, empty = 1;
    if (len <= 0) return 1;
    buf = (wchar_t *)malloc(((size_t)len + 1u) * sizeof(wchar_t));
    if (buf == NULL) return 0;
    GetWindowTextW(app->edit, buf, len + 1);
    for (i = 0; i < len; ++i) {
        if (buf[i] != L' ' && buf[i] != L'\t' && buf[i] != L'\r' && buf[i] != L'\n') { empty = 0; break; }
    }
    free(buf);
    return empty;
}

static void ui_focus_edit(UiApp *app) {
    if (!app->self_test && app->edit != NULL && !app->asr_recording && !app->asr_busy) SetFocus(app->edit);
}

/* ---------- text to speech actions ---------- */

static int ui_tts_active(const UiApp *app) {
    if (app->tts == NULL) return 0;
    if (GetTickCount64() < app->tts_queued_until) return 1;
    return tts_is_speaking(app->tts);
}

static void ui_tts_poll(UiApp *app) {
    int active = ui_tts_active(app);
    if (!active && app->tts_was_active) {
        app->tts_was_active = 0;
        KillTimer(app->hwnd, UI_TIMER_TTS);
        ui_set_notice(app, L"朗读完成");
        InvalidateRect(app->hwnd, NULL, FALSE);
    } else if (active && !app->tts_was_active) {
        app->tts_was_active = 1;
        InvalidateRect(app->hwnd, NULL, FALSE);
    }
}

static void ui_tts_speak_text(UiApp *app) {
    char *utf8;
    char *p;
    int only_space = 1;
    tts_error_t err;
    if (app->tts == NULL) { ui_set_notice(app, L"TTS 不可用：未找到 Windows SAPI 语音合成引擎"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    if (ui_edit_is_empty(app)) {
        ui_set_notice(app, L"文本为空：请先输入文字，再点击“朗读文本”");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    utf8 = ui_edit_get_utf8(app);
    if (utf8 == NULL) { ui_set_notice(app, L"无法读取输入文本（内存不足或编码错误）"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    for (p = utf8; *p != '\0'; ++p) {
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') { only_space = 0; break; }
    }
    if (only_space) {
        free(utf8);
        ui_set_notice(app, L"文本为空：请先输入文字，再点击“朗读文本”");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    err = tts_speak(app->tts, utf8, (uint32_t)TTS_SPEAK_ASYNC);
    free(utf8);
    if (err != TTS_OK) {
        wchar_t werr[128];
        ui_utf8_to_wide(tts_strerror(err), werr, (int)(sizeof(werr) / sizeof(werr[0])));
        ui_set_notice(app, L"朗读失败：%ls (%d)", werr, (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->tts_queued_until = GetTickCount64() + 900u;
    app->tts_was_active = 1;
    SetTimer(app->hwnd, UI_TIMER_TTS, 100u, NULL);
    ui_set_notice(app, L"正在朗读文本 · 语音：%ls", app->tts_voice);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_tts_stop_user(UiApp *app) {
    if (app->tts == NULL) { ui_set_notice(app, L"TTS 不可用"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    tts_stop(app->tts);
    app->tts_queued_until = 0u;
    app->tts_was_active = 0;
    KillTimer(app->hwnd, UI_TIMER_TTS);
    ui_set_notice(app, L"已停止朗读");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_clear_all_text(UiApp *app) {
    if (app->tts != NULL && ui_tts_active(app)) {
        tts_stop(app->tts);
    }
    app->tts_queued_until = 0u;
    app->tts_was_active = 0;
    KillTimer(app->hwnd, UI_TIMER_TTS);
    SetWindowTextW(app->edit, L"");
    ui_set_notice(app, L"已清空文本输入区（各输入方式的中间状态保留）");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- pinyin9 / T9 mode ---------- */

static void ui_t9_refresh(UiApp *app) {
    pinyin9_query_options_t opt;
    pinyin9_candidates_t out;
    pinyin9_error_t err;
    size_t i;
    memset(&out, 0, sizeof(out));
    app->t9_count = 0;
    pinyin9_query_options_init(&opt);
    opt.max_candidates = UI_MAX_CANDS;
    err = pinyin9_query(app->pinyin9, app->t9_code, &opt, &out);
    if (err == PY9_OK) {
        for (i = 0; i < out.count && i < (size_t)UI_MAX_CANDS; ++i) {
            UiCandidate *dst = &app->t9_cands[app->t9_count++];
            memset(dst, 0, sizeof(*dst));
            snprintf(dst->text, sizeof(dst->text), "%s", out.items[i].text);
            snprintf(dst->sub, sizeof(dst->sub), "%s", out.items[i].pinyin);
            ui_wide_to_utf8(ui_kind_label((int)out.items[i].kind), dst->tag, (int)sizeof(dst->tag));
        }
    }
    pinyin9_candidates_free(&out);
}

static void ui_t9_action(UiApp *app, int action) {
    if (action == 0) {
        if (app->t9_count <= 0) { ui_set_notice(app, L"九宫格没有候选可上屏，请先按 2–9 输入"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
        {
            const char *chosen = app->t9_cands[0].text;
            if (pinyin9_commit(app->pinyin9, chosen) == PY9_OK) {
                wchar_t wtext[256];
                ui_edit_append_utf8(app, chosen);
                ui_utf8_to_wide(chosen, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
                app->t9_code[0] = '\0';
                ui_t9_refresh(app);
                ui_set_notice(app, L"九宫格已上屏：%ls（编码已清空，候选为下一词预测）", wtext);
            }
        }
    } else if (action == 1) {
        app->t9_code[0] = '\0';
        ui_t9_refresh(app);
        ui_set_notice(app, L"已清空九宫格编码");
    } else if (action == 2) {
        pinyin9_reset_context(app->pinyin9);
        ui_t9_refresh(app);
        ui_set_notice(app, L"已重置九宫格上下文（保留用户词频学习）");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_t9_key(UiApp *app, int index) {
    char c, digit;
    size_t len, i;
    int count = 0;
    if (index < 0 || index >= 12) return;
    c = KEY_CODES[index];
    len = strlen(app->t9_code);
    if (c == 'E') { ui_t9_action(app, 0); return; }
    if (c == 'B') {
        if (len > 0u) { app->t9_code[len - 1u] = '\0'; ui_t9_refresh(app); ui_set_notice(app, L"已删除九宫格编码末位"); }
        else ui_set_notice(app, L"九宫格编码为空");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (c == '1' || c == '0') {
        if (len == 0u || app->t9_code[len - 1u] == '\'') { ui_set_notice(app, L"1 / 0 是分隔键：请先输入 2–9 的数字，分隔符不会连续添加"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
        if (len + 1u >= sizeof(app->t9_code)) return;
        app->t9_code[len] = '\'';
        app->t9_code[len + 1u] = '\0';
        ui_t9_refresh(app);
        ui_set_notice(app, L"已插入分隔符（仅用于分段显示）");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    digit = c;
    if (digit < '2' || digit > '9') return;
    for (i = 0u; i < len; ++i) if (app->t9_code[i] >= '2' && app->t9_code[i] <= '9') ++count;
    if (count >= PY9_MAX_INPUT_DIGITS) { ui_set_notice(app, L"九宫格编码最多 %d 位，请先上屏或清空编码", PY9_MAX_INPUT_DIGITS); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    if (len + 1u >= sizeof(app->t9_code)) return;
    app->t9_code[len] = digit;
    app->t9_code[len + 1u] = '\0';
    ui_t9_refresh(app);
    ui_set_notice(app, L"九宫格：已按 %c · %d 个候选", (wchar_t)digit, app->t9_count);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_t9_candidate(UiApp *app, int index) {
    wchar_t wtext[256];
    if (index < 0 || index >= app->t9_count) return;
    if (pinyin9_commit(app->pinyin9, app->t9_cands[index].text) != PY9_OK) return;
    ui_utf8_to_wide(app->t9_cands[index].text, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
    ui_edit_append_utf8(app, app->t9_cands[index].text);
    app->t9_code[0] = '\0';
    ui_t9_refresh(app);
    ui_set_notice(app, L"九宫格已上屏：%ls（编码已清空，候选为下一词预测）", wtext);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- t26 / QWERTY mode ---------- */

static void ui_t26_refresh(UiApp *app) {
    t26_query_options_t opt;
    t26_candidates_t out;
    t26_error_t err;
    size_t i;
    memset(&out, 0, sizeof(out));
    app->t26_count = 0;
    t26_query_options_init(&opt);
    opt.max_candidates = UI_MAX_CANDS;
    err = t26_query(app->t26, app->t26_code, &opt, &out);
    if (err == T26_OK) {
        for (i = 0; i < out.count && i < (size_t)UI_MAX_CANDS; ++i) {
            UiCandidate *dst = &app->t26_cands[app->t26_count++];
            memset(dst, 0, sizeof(*dst));
            snprintf(dst->text, sizeof(dst->text), "%s", out.items[i].text);
            snprintf(dst->sub, sizeof(dst->sub), "%s", out.items[i].pinyin);
            ui_wide_to_utf8(ui_kind_label((int)out.items[i].kind), dst->tag, (int)sizeof(dst->tag));
        }
    }
    t26_candidates_free(&out);
}

static void ui_t26_action(UiApp *app, int action) {
    if (action == 0) {
        if (app->t26_count <= 0) { ui_set_notice(app, L"26 键没有候选可上屏，请先输入字母"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
        {
            const char *chosen = app->t26_cands[0].text;
            wchar_t wtext[256];
            if (t26_commit(app->t26, chosen) == T26_OK) {
                ui_edit_append_utf8(app, chosen);
                ui_utf8_to_wide(chosen, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
                app->t26_code[0] = '\0';
                ui_t26_refresh(app);
                ui_set_notice(app, L"26 键已上屏：%ls（编码已清空，候选为下一词预测）", wtext);
            }
        }
    } else if (action == 1) {
        app->t26_code[0] = '\0';
        ui_t26_refresh(app);
        ui_set_notice(app, L"已清空 26 键编码");
    } else if (action == 2) {
        t26_reset_context(app->t26);
        ui_t26_refresh(app);
        ui_set_notice(app, L"已重置 26 键上下文（保留用户词频学习）");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_t26_key(UiApp *app, int ch) {
    size_t len = strlen(app->t26_code);
    if (ch == '\'') {
        if (len == 0u || app->t26_code[len - 1u] == '\'') { ui_set_notice(app, L"分隔键 '：请先输入字母，且不会连续添加"); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    } else if (!(ch >= 'a' && ch <= 'z')) {
        return;
    }
    if (len >= (size_t)T26_MAX_INPUT_LETTERS) { ui_set_notice(app, L"26 键编码最多 %d 个字母，请先上屏或清空编码", T26_MAX_INPUT_LETTERS); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    if (len + 2u >= sizeof(app->t26_code)) return;
    app->t26_code[len] = (char)ch;
    app->t26_code[len + 1u] = '\0';
    ui_t26_refresh(app);
    ui_set_notice(app, L"26 键：编码 %ls · %d 个候选", (ch == '\'' ? L"（已分隔）" : L""), app->t26_count);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_t26_backspace(UiApp *app) {
    size_t len = strlen(app->t26_code);
    if (len > 0u) {
        app->t26_code[len - 1u] = '\0';
        ui_t26_refresh(app);
        ui_set_notice(app, L"已删除 26 键编码末位");
    } else {
        ui_set_notice(app, L"26 键编码为空");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_t26_candidate(UiApp *app, int index) {
    wchar_t wtext[256];
    if (index < 0 || index >= app->t26_count) return;
    if (t26_commit(app->t26, app->t26_cands[index].text) != T26_OK) return;
    ui_utf8_to_wide(app->t26_cands[index].text, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
    ui_edit_append_utf8(app, app->t26_cands[index].text);
    app->t26_code[0] = '\0';
    ui_t26_refresh(app);
    ui_set_notice(app, L"26 键已上屏：%ls（编码已清空，候选为下一词预测）", wtext);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- handwriting mode ---------- */

static void ui_hwr_refresh(UiApp *app) {
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    hwr_candidates_t out;
    hwr_error_t err;
    int i;
    LARGE_INTEGER freq, t0, t1;
    app->hwr_count = 0;
    app->hwr_ms = 0.0;
    if (app->hwr_strokes <= 0) return;
    for (i = 0; i < app->hwr_strokes; ++i) {
        strokes[i].points = app->hwr_pts[i];
        strokes[i].point_count = (size_t)app->hwr_counts[i];
    }
    memset(&out, 0, sizeof(out));
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    err = hwr_recognize(app->hwr, strokes, (size_t)app->hwr_strokes, NULL, &out);
    QueryPerformanceCounter(&t1);
    app->hwr_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    if (err == HWR_OK) {
        size_t take = out.count < (size_t)UI_MAX_CANDS ? out.count : (size_t)UI_MAX_CANDS;
        size_t k;
        for (k = 0; k < take; ++k) app->hwr_cands[app->hwr_count++] = out.items[k];
    }
    hwr_candidates_free(&out);
}

static void ui_hwr_clear(UiApp *app) {
    app->hwr_strokes = 0;
    app->hwr_drawing = 0;
    app->hwr_count = 0;
    app->hwr_ms = 0.0;
    ui_set_notice(app, L"已清空手写区");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_undo(UiApp *app) {
    if (app->hwr_strokes > 0) {
        --app->hwr_strokes;
        app->hwr_counts[app->hwr_strokes] = 0;
        ui_hwr_refresh(app);
        if (app->hwr_count > 0) ui_set_notice(app, L"已撤销一笔 · 已写 %d 笔 · 首选：%ls", app->hwr_strokes, app->hwr_cands[0].text);
        else ui_set_notice(app, L"已撤销一笔 · 已写 %d 笔", app->hwr_strokes);
    } else {
        ui_set_notice(app, L"手写区为空，没有可撤销的笔画");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_sample(UiApp *app) {
    const wchar_t *ch = HWR_SAMPLES[app->hwr_sample_index % UI_HWR_SAMPLE_COUNT];
    char utf8[8];
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    size_t sc = 0u, s, j;
    int pad_w = app->hwr_pad_rect.right - app->hwr_pad_rect.left;
    int pad_h = app->hwr_pad_rect.bottom - app->hwr_pad_rect.top;
    app->hwr_sample_index = (app->hwr_sample_index + 1) % (int)UI_HWR_SAMPLE_COUNT;
    if (!ui_wide_to_utf8(ch, utf8, (int)sizeof(utf8))) return;
    if (hwr_template_strokes(app->hwr, utf8, pts, (size_t)HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) return;
    if (sc > (size_t)HWR_MAX_STROKES) sc = (size_t)HWR_MAX_STROKES;
    for (s = 0u; s < sc; ++s) {
        app->hwr_counts[s] = HWR_RESAMPLE_POINTS;
        for (j = 0u; j < (size_t)HWR_RESAMPLE_POINTS; ++j) {
            app->hwr_pts[s][j].x = (float)(app->hwr_pad_rect.left + UI_HWR_MARGIN_X + (double)pts[s * HWR_RESAMPLE_POINTS + j].x * (double)(pad_w - 2 * UI_HWR_MARGIN_X));
            app->hwr_pts[s][j].y = (float)(app->hwr_pad_rect.top + UI_HWR_MARGIN_Y + (double)pts[s * HWR_RESAMPLE_POINTS + j].y * (double)(pad_h - 2 * UI_HWR_MARGIN_Y));
        }
    }
    app->hwr_strokes = (int)sc;
    app->hwr_drawing = 0;
    ui_hwr_refresh(app);
    if (app->hwr_count > 0) ui_set_notice(app, L"示例：已载入“%ls”的模板笔迹（%d 笔），首选“%ls” · %.2f ms", ch, app->hwr_strokes, app->hwr_cands[0].text, app->hwr_ms);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_begin(UiApp *app, int x, int y) {
    if (app->hwr_drawing) return;
    if (app->hwr_strokes >= HWR_MAX_STROKES) { ui_set_notice(app, L"最多支持 %d 笔，请先上屏或清空手写区", HWR_MAX_STROKES); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    app->hwr_drawing = 1;
    app->hwr_counts[app->hwr_strokes] = 1;
    app->hwr_pts[app->hwr_strokes][0].x = (float)x;
    app->hwr_pts[app->hwr_strokes][0].y = (float)y;
    SetCapture(app->hwnd);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_extend(UiApp *app, int x, int y) {
    hwr_point_t *pts;
    int *count;
    float dx, dy;
    if (!app->hwr_drawing || app->hwr_strokes >= HWR_MAX_STROKES) return;
    pts = app->hwr_pts[app->hwr_strokes];
    count = &app->hwr_counts[app->hwr_strokes];
    if (*count <= 0 || *count >= HWR_MAX_STROKE_POINTS) return;
    dx = (float)x - pts[*count - 1].x;
    dy = (float)y - pts[*count - 1].y;
    if (dx * dx + dy * dy < 4.0f) return;
    pts[*count].x = (float)x;
    pts[*count].y = (float)y;
    ++(*count);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_finish(UiApp *app, int release_capture) {
    if (!app->hwr_drawing) return;
    app->hwr_drawing = 0;
    if (release_capture && GetCapture() == app->hwnd) ReleaseCapture();
    if (app->hwr_strokes < HWR_MAX_STROKES && app->hwr_counts[app->hwr_strokes] > 0) {
        ++app->hwr_strokes;
        ui_hwr_refresh(app);
        if (app->hwr_count > 0) ui_set_notice(app, L"手写：已写 %d 笔 · 首选：%ls（%.2f ms）", app->hwr_strokes, app->hwr_cands[0].text, app->hwr_ms);
        else ui_set_notice(app, L"手写：已写 %d 笔 · 暂无候选", app->hwr_strokes);
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_hwr_candidate(UiApp *app, int index) {
    wchar_t wtext[64];
    if (index < 0 || index >= app->hwr_count) return;
    ui_utf8_to_wide(app->hwr_cands[index].text, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
    ui_edit_append_utf8(app, app->hwr_cands[index].text);
    app->hwr_strokes = 0;
    app->hwr_drawing = 0;
    app->hwr_count = 0;
    ui_set_notice(app, L"手写已上屏：%ls（手写区已清空，可继续写下一个字）", wtext);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- speech recognition mode ---------- */

static const wchar_t *ui_language_label(int id) {
    if (id == 1) return L"zh";
    if (id == 0) return L"en";
    if (id < 0) return L"未判定";
    return L"其他";
}

static void ui_asr_compute_envelope(UiApp *app) {
    size_t i;
    for (i = 0; i < UI_ASR_LEVELS; ++i) {
        size_t begin = (i * app->asr_sample_count) / UI_ASR_LEVELS;
        size_t end = ((i + 1u) * app->asr_sample_count) / UI_ASR_LEVELS;
        size_t j;
        double sum = 0.0, rms, level;
        if (end <= begin) end = begin + 1u;
        if (end > app->asr_sample_count) end = app->asr_sample_count;
        for (j = begin; j < end; ++j) { double s = (double)app->asr_samples[j]; sum += s * s; }
        rms = sqrt(sum / (double)(end - begin));
        level = sqrt(rms) * 2.2;
        if (level < 0.05) level = 0.05;
        if (level > 1.0) level = 1.0;
        app->asr_levels[i] = (float)level;
    }
}

static void ui_asr_recognize_current(UiApp *app) {
    asr_result_t result;
    asr_error_t err;
    LARGE_INTEGER freq, t0, t1;
    double wall;
    if (!app->asr_has_samples || app->asr_samples == NULL || app->asr_sample_count == 0u) {
        ui_set_notice(app, L"还没有可识别的音频：请先录音（语音页麦克风）或点击“示例语音”");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (app->asr_sample_count < (size_t)ASR_MIN_SAMPLES) {
        ui_set_notice(app, L"录音太短（至少 0.1 秒），请重试");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->asr_busy = 1;
    ui_set_notice(app, L"正在识别，请稍候…");
    InvalidateRect(app->hwnd, NULL, FALSE);
    UpdateWindow(app->hwnd);
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    err = asr_recognize_pcm(app->asr, app->asr_samples, app->asr_sample_count, NULL, &result);
    QueryPerformanceCounter(&t1);
    wall = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
    app->asr_busy = 0;
    if (err != ASR_OK) {
        wchar_t werr[128];
        app->asr_has_result = 0;
        app->asr_text[0] = L'\0';
        ui_utf8_to_wide(asr_strerror(err), werr, (int)(sizeof(werr) / sizeof(werr[0])));
        ui_set_notice(app, L"语音识别失败：%ls (%d)", werr, (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->asr_audio_s = result.audio_seconds;
    app->asr_infer_s = result.inference_seconds;
    app->asr_wall_s = wall;
    app->asr_lang = result.language_id;
    app->asr_segments = (int)result.segment_count;
    if (result.text != NULL && result.text[0] != '\0') {
        ui_utf8_to_wide(result.text, app->asr_text, (int)(sizeof(app->asr_text) / sizeof(app->asr_text[0])));
        app->asr_has_result = 1;
        ui_set_notice(app, L"语音识别完成 · %ls · 推理 %.2f s", app->asr_source, result.inference_seconds);
    } else {
        app->asr_has_result = 0;
        app->asr_text[0] = L'\0';
        ui_set_notice(app, L"未检测到有效语音 · %ls（请靠近麦克风重试或换一段示例）", app->asr_source);
    }
    asr_result_free(&result);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_asr_stop_recording(UiApp *app) {
    float *samples = NULL;
    size_t count = 0u;
    asr_error_t err;
    if (!app->asr_recording || app->asr_mic == NULL) return;
    KillTimer(app->hwnd, UI_TIMER_ASR_REC);
    err = asr_mic_stop(app->asr_mic, &samples, &count);
    app->asr_mic = NULL;
    app->asr_recording = 0;
    if (err != ASR_OK) {
        asr_samples_free(samples);
        ui_set_notice(app, L"停止录音失败：错误码 %d", (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    free(app->asr_samples);
    app->asr_samples = samples;
    app->asr_sample_count = count;
    app->asr_has_samples = (samples != NULL && count > 0u) ? 1 : 0;
    ui_copy_w(app->asr_source, sizeof(app->asr_source) / sizeof(app->asr_source[0]), L"麦克风录音");
    if (count == 0u) {
        ui_set_notice(app, L"没有录到声音：请检查麦克风权限或靠近麦克风重试");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    ui_asr_compute_envelope(app);
    ui_asr_recognize_current(app);
}

static void ui_asr_toggle_recording(UiApp *app) {
    char errbuf[256];
    asr_error_t err;
    if (app->asr_busy) return;
    if (app->asr_recording) { ui_asr_stop_recording(app); return; }
    errbuf[0] = '\0';
    err = asr_mic_start(&app->asr_mic, ASR_MIC_DEFAULT_MAX_SECONDS, errbuf, sizeof(errbuf));
    if (err != ASR_OK || app->asr_mic == NULL) {
        wchar_t wmsg[256];
        if (errbuf[0] == '\0') snprintf(errbuf, sizeof(errbuf), "%s", asr_strerror(err));
        ui_utf8_to_wide(errbuf, wmsg, (int)(sizeof(wmsg) / sizeof(wmsg[0])));
        app->asr_mic = NULL;
        app->asr_recording = 0;
        ui_set_notice(app, L"无法开始录音：%ls", wmsg);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->asr_recording = 1;
    memset(app->asr_levels, 0, sizeof(app->asr_levels));
    ui_set_notice(app, L"正在录音：请对着麦克风说话，再次点击麦克风（或按 Enter）停止并识别");
    SetTimer(app->hwnd, UI_TIMER_ASR_REC, UI_ASR_RECORD_MS, NULL);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_asr_cancel_recording(UiApp *app) {
    if (!app->asr_recording) return;
    KillTimer(app->hwnd, UI_TIMER_ASR_REC);
    asr_mic_cancel(app->asr_mic);
    app->asr_mic = NULL;
    app->asr_recording = 0;
    if (app->asr_has_samples) ui_asr_compute_envelope(app);
    ui_set_notice(app, L"已取消本次录音");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_asr_commit_result(UiApp *app) {
    char utf8[2048];
    if (!app->asr_has_result || app->asr_text[0] == L'\0') {
        ui_set_notice(app, L"还没有可上屏的语音识别结果");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (!ui_wide_to_utf8(app->asr_text, utf8, (int)sizeof(utf8))) return;
    ui_edit_append_w(app, app->asr_text);
    ui_set_notice(app, L"语音识别结果已上屏：%ls", app->asr_text);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* shared audio asset lookup (same search order as asr_gui) */
static wchar_t *ui_join_w(const wchar_t *dir, const wchar_t *name) {
    size_t dl = wcslen(dir), nl = wcslen(name), sep, total, i;
    wchar_t *out;
    sep = (dl > 0u && dir[dl - 1u] != L'\\' && dir[dl - 1u] != L'/') ? 1u : 0u;
    total = dl + sep + nl + 1u;
    out = (wchar_t *)malloc(total * sizeof(wchar_t));
    if (out == NULL) return NULL;
    for (i = 0u; i < dl; ++i) out[i] = dir[i];
    if (sep != 0u) out[dl] = L'\\';
    for (i = 0u; i < nl; ++i) out[dl + sep + i] = name[i];
    out[dl + sep + nl] = L'\0';
    return out;
}

static wchar_t *ui_exe_dir_w(void) {
    size_t cap = 512u;
    for (;;) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        DWORD n;
        size_t cut;
        if (buf == NULL) return NULL;
        n = GetModuleFileNameW(NULL, buf, (DWORD)cap);
        if (n == 0u) { free(buf); return NULL; }
        if ((size_t)n + 1u >= cap) { free(buf); cap *= 2u; continue; }
        cut = (size_t)n;
        while (cut > 0u && buf[cut - 1u] != L'\\' && buf[cut - 1u] != L'/') --cut;
        buf[cut] = L'\0';
        return buf;
    }
}

static char *ui_find_audio(const wchar_t *name) {
    wchar_t *exe_dir = ui_exe_dir_w();
    wchar_t cwd[1024];
    wchar_t default_dir[1024];
    static const wchar_t *const rel_dirs[] = { L"audio", L"..\\..\\audio", L"..\\..\\..\\audio" };
    size_t i;
    char *result = NULL;
    cwd[0] = L'\0'; default_dir[0] = L'\0';
    if (exe_dir != NULL) {
        for (i = 0u; i < sizeof(rel_dirs) / sizeof(rel_dirs[0]) && result == NULL; ++i) {
            wchar_t *dir = ui_join_w(exe_dir, rel_dirs[i]);
            if (dir != NULL) {
                wchar_t *path = ui_join_w(dir, name);
                if (path != NULL) {
                    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
                        int need = WideCharToMultiByte(CP_UTF8, 0u, path, -1, NULL, 0, NULL, NULL);
                        if (need > 0) {
                            result = (char *)malloc((size_t)need);
                            if (result != NULL) WideCharToMultiByte(CP_UTF8, 0u, path, -1, result, need, NULL, NULL);
                        }
                    }
                    free(path);
                }
                free(dir);
            }
        }
    }
    free(exe_dir);
    if (result == NULL && GetCurrentDirectoryW((DWORD)(sizeof(cwd) / sizeof(cwd[0])), cwd) > 0u) {
        wchar_t *dir = ui_join_w(cwd, L"audio");
        if (dir != NULL) {
            wchar_t *full = ui_join_w(dir, name);
            if (full != NULL && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES) {
                int need = WideCharToMultiByte(CP_UTF8, 0u, full, -1, NULL, 0, NULL, NULL);
                if (need > 0) {
                    result = (char *)malloc((size_t)need);
                    if (result != NULL) WideCharToMultiByte(CP_UTF8, 0u, full, -1, result, need, NULL, NULL);
                }
            }
            free(full);
            free(dir);
        }
    }
    if (result == NULL) {
        MultiByteToWideChar(CP_UTF8, 0u, ASR_DEFAULT_AUDIO_DIR, -1, default_dir, (int)(sizeof(default_dir) / sizeof(default_dir[0])));
        if (default_dir[0] != L'\0') {
            wchar_t *full = ui_join_w(default_dir, name);
            if (full != NULL) {
                if (GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES) {
                    int need = WideCharToMultiByte(CP_UTF8, 0u, full, -1, NULL, 0, NULL, NULL);
                    if (need > 0) {
                        result = (char *)malloc((size_t)need);
                        if (result != NULL) WideCharToMultiByte(CP_UTF8, 0u, full, -1, result, need, NULL, NULL);
                    }
                }
                free(full);
            }
        }
    }
    return result;
}

static void ui_asr_load_sample(UiApp *app) {
    const wchar_t *name = ASR_SAMPLE_FILES[app->asr_sample_index % UI_ASR_SAMPLE_COUNT];
    char *path;
    asr_wav_t wav;
    asr_error_t err;
    if (app->asr_busy || app->asr_recording) return;
    app->asr_sample_index = (app->asr_sample_index + 1) % UI_ASR_SAMPLE_COUNT;
    path = ui_find_audio(name);
    if (path == NULL) { ui_set_notice(app, L"找不到示例音频 audio\\%ls", name); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    err = asr_wav_load_file(path, &wav);
    free(path);
    if (err != ASR_OK) { ui_set_notice(app, L"读取示例音频失败（%d）：audio\\%ls", (int)err, name); InvalidateRect(app->hwnd, NULL, FALSE); return; }
    free(app->asr_samples);
    app->asr_samples = wav.samples;
    app->asr_sample_count = wav.sample_count;
    app->asr_has_samples = 1;
    wav.samples = NULL;
    asr_wav_free(&wav);
    ui_copy_w(app->asr_source, sizeof(app->asr_source) / sizeof(app->asr_source[0]), L"示例语音 ");
    {
        size_t used = wcslen(app->asr_source);
        _snwprintf(app->asr_source + used, (sizeof(app->asr_source) / sizeof(app->asr_source[0])) - used, L"%ls", name);
        app->asr_source[(sizeof(app->asr_source) / sizeof(app->asr_source[0])) - 1u] = L'\0';
    }
    ui_asr_compute_envelope(app);
    ui_asr_recognize_current(app);
}

/* ---------- mode switch ---------- */

static void ui_set_mode(UiApp *app, UiMode mode) {
    if (app->mode == mode) return;
    if (app->asr_recording) ui_asr_cancel_recording(app);
    if (app->hwr_drawing) {
        app->hwr_drawing = 0;
        if (GetCapture() == app->hwnd) ReleaseCapture();
    }
    app->mode = mode;
    app->hover.type = HIT_NONE; app->hover.index = -1;
    switch (mode) {
    case MODE_T9: ui_set_notice(app, L"已切换到九宫格 T9：按 2–9 输入拼音数字串"); break;
    case MODE_T26: ui_set_notice(app, L"已切换到 26 键全键盘：支持全拼、简拼、混拼、' 分隔、补齐与纠错"); break;
    case MODE_HWR: ui_set_notice(app, L"已切换到离线手写：在画布逐笔书写，抬笔自动识别"); break;
    case MODE_ASR: ui_set_notice(app, L"已切换到离线语音：点击麦克风说话，或点击“示例语音”"); break;
    default: break;
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- hit test ---------- */

static UiHit ui_hit_test(UiApp *app, int x, int y) {
    UiHit hit = { HIT_NONE, -1 };
    int i;
    if (ui_in_rect(&app->clear_text_rect, x, y)) { hit.type = HIT_CLEAR_TEXT; return hit; }
    if (ui_in_rect(&app->tts_speak_rect, x, y)) { hit.type = HIT_TTS_SPEAK; return hit; }
    if (ui_in_rect(&app->tts_stop_rect, x, y)) { hit.type = HIT_TTS_STOP; return hit; }
    for (i = 0; i < 4; ++i) {
        if (ui_in_rect(&app->tab_rects[i], x, y)) {
            hit.type = (UiHitType)(HIT_TAB_T9 + i);
            return hit;
        }
    }
    if (app->mode == MODE_T9) {
        for (i = 0; i < 12; ++i) if (ui_in_rect(&app->t9_key_rects[i], x, y)) { hit.type = HIT_T9_KEY; hit.index = i; return hit; }
        for (i = 0; i < 3; ++i) if (ui_in_rect(&app->t9_action_rects[i], x, y)) { hit.type = HIT_T9_ACTION; hit.index = i; return hit; }
        for (i = 0; i < app->t9_count; ++i) if (ui_in_rect(&app->t9_cand_rects[i], x, y)) { hit.type = HIT_T9_CAND; hit.index = i; return hit; }
    } else if (app->mode == MODE_T26) {
        for (i = 0; i < 3; ++i) if (ui_in_rect(&app->t26_action_rects[i], x, y)) { hit.type = HIT_T26_ACTION; hit.index = i; return hit; }
        for (i = 0; i < app->t26_count; ++i) if (ui_in_rect(&app->t26_cand_rects[i], x, y)) { hit.type = HIT_T26_CAND; hit.index = i; return hit; }
        for (i = 'a'; i <= 'z'; ++i) if (ui_in_rect(&app->qwerty_rects[i], x, y)) { hit.type = HIT_T26_KEY; hit.index = i; return hit; }
        if (ui_in_rect(&app->qwerty_rects[(int)'\''], x, y)) { hit.type = HIT_T26_KEY; hit.index = '\''; return hit; }
        if (ui_in_rect(&app->t26_back_rect, x, y)) { hit.type = HIT_T26_ACTION; hit.index = 3; return hit; }
    } else if (app->mode == MODE_HWR) {
        if (ui_in_rect(&app->hwr_pad_rect, x, y)) { hit.type = HIT_HWR_PAD; return hit; }
        if (ui_in_rect(&app->hwr_undo_rect, x, y)) { hit.type = HIT_HWR_UNDO; return hit; }
        if (ui_in_rect(&app->hwr_clear_rect, x, y)) { hit.type = HIT_HWR_CLEAR; return hit; }
        if (ui_in_rect(&app->hwr_recog_rect, x, y)) { hit.type = HIT_HWR_RECOG; return hit; }
        if (ui_in_rect(&app->hwr_sample_rect, x, y)) { hit.type = HIT_HWR_SAMPLE; return hit; }
        for (i = 0; i < app->hwr_count; ++i) if (ui_in_rect(&app->hwr_cand_rects[i], x, y)) { hit.type = HIT_HWR_CAND; hit.index = i; return hit; }
    } else if (app->mode == MODE_ASR) {
        if (ui_in_rect(&app->asr_mic_rect, x, y)) { hit.type = HIT_ASR_MIC; return hit; }
        if (ui_in_rect(&app->asr_record_rect, x, y)) { hit.type = HIT_ASR_RECORD; return hit; }
        if (ui_in_rect(&app->asr_sample_rect, x, y)) { hit.type = HIT_ASR_SAMPLE; return hit; }
        if (ui_in_rect(&app->asr_recog_rect, x, y)) { hit.type = HIT_ASR_RECOG; return hit; }
        if (ui_in_rect(&app->asr_commit_rect, x, y)) { hit.type = HIT_ASR_COMMIT; return hit; }
    }
    return hit;
}

static void ui_handle_hit(UiApp *app, UiHit hit) {
    switch (hit.type) {
    case HIT_TAB_T9: ui_set_mode(app, MODE_T9); break;
    case HIT_TAB_T26: ui_set_mode(app, MODE_T26); break;
    case HIT_TAB_HWR: ui_set_mode(app, MODE_HWR); break;
    case HIT_TAB_ASR: ui_set_mode(app, MODE_ASR); break;
    case HIT_TTS_SPEAK: ui_tts_speak_text(app); break;
    case HIT_TTS_STOP: ui_tts_stop_user(app); break;
    case HIT_CLEAR_TEXT: ui_clear_all_text(app); break;
    case HIT_T9_KEY: ui_t9_key(app, hit.index); break;
    case HIT_T9_CAND: ui_t9_candidate(app, hit.index); break;
    case HIT_T9_ACTION: ui_t9_action(app, hit.index); break;
    case HIT_T26_KEY: ui_t26_key(app, hit.index); break;
    case HIT_T26_CAND: ui_t26_candidate(app, hit.index); break;
    case HIT_T26_ACTION:
        if (hit.index == 3) ui_t26_backspace(app);
        else ui_t26_action(app, hit.index);
        break;
    case HIT_HWR_PAD: break;
    case HIT_HWR_CAND: ui_hwr_candidate(app, hit.index); break;
    case HIT_HWR_UNDO: ui_hwr_undo(app); break;
    case HIT_HWR_CLEAR: ui_hwr_clear(app); break;
    case HIT_HWR_RECOG:
        ui_hwr_refresh(app);
        if (app->hwr_count > 0) ui_set_notice(app, L"重新识别：已写 %d 笔 · 首选 %ls（%.2f ms）", app->hwr_strokes, app->hwr_cands[0].text, app->hwr_ms);
        else ui_set_notice(app, L"重新识别：暂无候选");
        InvalidateRect(app->hwnd, NULL, FALSE);
        break;
    case HIT_HWR_SAMPLE: ui_hwr_sample(app); break;
    case HIT_ASR_MIC: ui_asr_toggle_recording(app); break;
    case HIT_ASR_RECORD: ui_asr_toggle_recording(app); break;
    case HIT_ASR_SAMPLE: if (!app->asr_busy && !app->asr_recording) ui_asr_load_sample(app); break;
    case HIT_ASR_RECOG: if (!app->asr_busy && !app->asr_recording) ui_asr_recognize_current(app); break;
    case HIT_ASR_COMMIT: if (!app->asr_busy && !app->asr_recording) ui_asr_commit_result(app); break;
    default: break;
    }
}

/* ---------- painting ---------- */

static void ui_draw_header(HDC dc, UiApp *app) {
    RECT badge = { 28, 20, 76, 64 };
    int tts_on = ui_tts_active(app);
    ui_fill_round(dc, &badge, 14, COL_ACCENT);
    ui_text(dc, app->f_brand, RGB(255, 255, 255), 28, 20, 48, 44, L"键", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_title, COL_TEXT, 88, 10, 560, 40, L"softkbd · 虚拟软键盘", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_subtitle, COL_MUTED, 90, 47, 700, 20,
            L"九宫格 · 26 键 · 手写 · 语音 四合一离线输入 · Windows SAPI 文字朗读", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_button(dc, app, &app->clear_text_rect, L"清空文本", app->hover.type == HIT_CLEAR_TEXT, 1, 0);
    ui_button(dc, app, &app->tts_speak_rect, L"朗读文本", app->hover.type == HIT_TTS_SPEAK, app->tts != NULL, 2);
    ui_button(dc, app, &app->tts_stop_rect, L"停止朗读", app->hover.type == HIT_TTS_STOP, app->tts != NULL, tts_on ? 3 : 0);
}

static void ui_draw_text_panel(HDC dc, UiApp *app) {
    ui_round_rect(dc, &app->text_panel_rect, 16, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_tip_bold, COL_ACCENT_DARK, 40, 84, 120, 20, L"文本输入区", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 160, 84, 1000, 20,
            L"四种方式输入的文本都会上屏到这里，可直接编辑；点击右上角“朗读文本”让 SAPI 读出内容", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void ui_draw_tabs(HDC dc, UiApp *app) {
    static const wchar_t *const labels[4] = { L"九宫格 T9", L"26 键全键盘", L"手写输入", L"语音输入" };
    int i, tts_on = ui_tts_active(app);
    for (i = 0; i < 4; ++i) {
        int active = (int)app->mode == i;
        int hovered = app->hover.type == (UiHitType)(HIT_TAB_T9 + i);
        COLORREF fill, border, fg;
        if (active) { fill = COL_ACCENT; border = COL_ACCENT; fg = RGB(255, 255, 255); }
        else if (hovered) { fill = COL_ACCENT_SOFT; border = RGB(143, 154, 247); fg = COL_ACCENT_DARK; }
        else { fill = COL_CARD; border = RGB(214, 222, 238); fg = RGB(58, 72, 96); }
        ui_round_rect(dc, &app->tab_rects[i], 12, fill, border);
        ui_text(dc, app->f_button_big, fg, app->tab_rects[i].left, app->tab_rects[i].top, app->tab_rects[i].right - app->tab_rects[i].left, app->tab_rects[i].bottom - app->tab_rects[i].top, labels[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    if (app->tts == NULL) {
        ui_text(dc, app->f_tip, COL_RECORD_DARK, 760, 204, 412, 36, L"TTS 不可用：未找到 Windows SAPI 语音", DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    } else if (tts_on) {
        wchar_t line[256];
        swprintf(line, sizeof(line) / sizeof(line[0]), L"● 正在朗读… · %ls", app->tts_voice);
        ui_text(dc, app->f_tip_bold, COL_TEAL_DARK, 756, 204, 416, 36, line, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    } else {
        wchar_t line[256];
        swprintf(line, sizeof(line) / sizeof(line[0]), L"朗读就绪 · %ls", app->tts_voice);
        ui_text(dc, app->f_tip, COL_MUTED, 756, 204, 416, 36, line, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    }
}

static void ui_draw_code_panel(HDC dc, UiApp *app, const RECT *r, const wchar_t *label, const char *code, const wchar_t *placeholder, int cand_count) {
    wchar_t wcode[160], meta[64];
    int i;
    ui_round_rect(dc, r, 12, RGB(246, 247, 255), RGB(214, 220, 250));
    ui_text(dc, app->f_tip_bold, COL_ACCENT_DARK, r->left + 16, r->top + 6, 220, 18, label, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    swprintf(meta, sizeof(meta) / sizeof(meta[0]), L"%d 个候选", cand_count);
    ui_text(dc, app->f_tip, COL_MUTED, r->right - 116, r->top + 6, 100, 18, meta, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    if (code[0] == '\0') {
        ui_text(dc, app->f_result_hint, RGB(138, 148, 170), r->left + 18, r->top + 27, r->right - r->left - 36, 26, placeholder, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        return;
    }
    for (i = 0; code[i] != '\0' && i < (int)(sizeof(wcode) / sizeof(wcode[0])) - 1; ++i) wcode[i] = (wchar_t)(unsigned char)code[i];
    wcode[i] = L'\0';
    ui_text(dc, app->f_code, COL_ACCENT_DARK, r->left + 18, r->top + 22, r->right - r->left - 36, 36, wcode, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void ui_draw_candidate_row(HDC dc, UiApp *app, const RECT *row, int rank, const UiCandidate *c, int hovered) {
    wchar_t wtext[256], wsub[256], wtag[64], wrank[16];
    RECT badge = { row->left + 10, row->top + 8, row->left + 40, row->top + 38 };
    RECT pill = { row->right - 78, row->top + 11, row->right - 12, row->top + 35 };
    int is_pred = (strstr(c->tag, "预测") != NULL) || (strstr(c->tag, "部分") != NULL);
    ui_round_rect(dc, row, 10, hovered ? RGB(236, 242, 255) : COL_ROW, hovered ? RGB(143, 160, 247) : COL_ROW_BORDER);
    ui_round_rect(dc, &badge, 7, COL_ACCENT_SOFT, RGB(222, 228, 255));
    swprintf(wrank, sizeof(wrank) / sizeof(wrank[0]), L"%d", rank);
    ui_text(dc, app->f_cand_tag, COL_ACCENT_DARK, badge.left, badge.top, badge.right - badge.left, badge.bottom - badge.top, wrank, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_utf8_to_wide(c->text, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
    ui_text(dc, app->f_cand, COL_TEXT, row->left + 50, row->top + 1, 230, 44, wtext, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    if (c->sub[0] != '\0') {
        ui_utf8_to_wide(c->sub, wsub, (int)(sizeof(wsub) / sizeof(wsub[0])));
        ui_text(dc, app->f_cand_sub, COL_MUTED, row->left + 282, row->top + 22, row->right - row->left - 282 - 90, 20, wsub, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }
    ui_utf8_to_wide(c->tag, wtag, (int)(sizeof(wtag) / sizeof(wtag[0])));
    ui_fill_round(dc, &pill, 12, is_pred ? COL_TEAL_SOFT : COL_ACCENT_SOFT);
    ui_text(dc, app->f_cand_tag, is_pred ? COL_TEAL_DARK : COL_ACCENT_DARK, pill.left, pill.top, pill.right - pill.left, pill.bottom - pill.top, wtag, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

static void ui_draw_t9(HDC dc, UiApp *app) {
    int i;
    ui_draw_code_panel(dc, app, &app->t9_code_rect, L"九宫格编码（2–9）", app->t9_code, L"点击右侧数字键输入拼音数字，例如 9466", app->t9_count);
    if (app->t9_count == 0) {
        ui_text(dc, app->f_tip, COL_MUTED, 60, 420, 560, 24, L"没有候选：按 2–9 开始输入；1 / 0 可插入分隔符", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    for (i = 0; i < app->t9_count; ++i) {
        ui_draw_candidate_row(dc, app, &app->t9_cand_rects[i], i + 1, &app->t9_cands[i], app->hover.type == HIT_T9_CAND && app->hover.index == i);
    }
    ui_button(dc, app, &app->t9_action_rects[0], L"上屏首选", app->hover.type == HIT_T9_ACTION && app->hover.index == 0, app->t9_count > 0, 1);
    ui_button(dc, app, &app->t9_action_rects[1], L"清空编码", app->hover.type == HIT_T9_ACTION && app->hover.index == 1, app->t9_code[0] != '\0', 0);
    ui_button(dc, app, &app->t9_action_rects[2], L"重置上下文", app->hover.type == HIT_T9_ACTION && app->hover.index == 2, 1, 0);
    for (i = 0; i < 12; ++i) {
        RECT *r = &app->t9_key_rects[i];
        int hovered = app->hover.type == HIT_T9_KEY && app->hover.index == i;
        if (i == 11) {
            ui_button(dc, app, r, T9_KEY_LABELS[i], hovered, app->t9_count > 0, 1);
            ui_text(dc, app->f_key_sub, RGB(224, 228, 255), r->left, r->top + 82, r->right - r->left, 20, T9_KEY_SUBS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        } else if (i == 9) {
            ui_round_rect(dc, r, 14, hovered ? COL_KEY_HOVER : COL_KEY, hovered ? COL_ACCENT_LIGHT : COL_KEY_BORDER);
            ui_text(dc, app->f_key_func, COL_TEXT, r->left, r->top + 34, r->right - r->left, 28, T9_KEY_LABELS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            ui_text(dc, app->f_key_sub, COL_MUTED, r->left, r->top + 64, r->right - r->left, 20, T9_KEY_SUBS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        } else {
            ui_round_rect(dc, r, 14, hovered ? COL_KEY_HOVER : COL_KEY, hovered ? COL_ACCENT_LIGHT : COL_KEY_BORDER);
            ui_text(dc, app->f_key_big, COL_TEXT, r->left, r->top + 14, r->right - r->left, 50, T9_KEY_LABELS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            ui_text(dc, app->f_key_sub, COL_MUTED, r->left, r->top + 70, r->right - r->left, 22, T9_KEY_SUBS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        }
    }
    ui_text(dc, app->f_tip, COL_MUTED, 664, 822, 488, 20, L"数字键 2–9 输入 · 1/0 分隔 · 退格删末位 · 上屏后自动预测下一词", DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
}

static void ui_draw_qwerty_key(HDC dc, UiApp *app, const RECT *r, wchar_t ch, int hovered) {
    ui_round_rect(dc, r, 10, hovered ? COL_KEY_HOVER : COL_KEY, hovered ? COL_ACCENT_LIGHT : COL_KEY_BORDER);
    if (ch == L'\'') {
        ui_text(dc, app->f_key_letter, COL_TEXT, r->left, r->top + 8, r->right - r->left, 36, L"'", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_key_sub, COL_MUTED, r->left, r->top + 48, r->right - r->left, 20, L"分隔", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    } else {
        wchar_t upper[2] = { (wchar_t)towupper(ch), L'\0' };
        ui_text(dc, app->f_key_letter, COL_TEXT, r->left, r->top, r->right - r->left, r->bottom - r->top, upper, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
}

static void ui_draw_t26(HDC dc, UiApp *app) {
    int i;
    RECT tip_panel = { 668, 704, 1152, 826 };
    ui_draw_code_panel(dc, app, &app->t26_code_rect, L"26 键编码（全拼 / 简拼 / 混拼）", app->t26_code, L"点击右侧字母键输入，例如 zhongguo / zg / zhongg", app->t26_count);
    if (app->t26_count == 0) {
        ui_text(dc, app->f_tip, COL_MUTED, 60, 420, 570, 24, L"没有候选：按字母开始输入；' 用于分隔音节（如 xi'an）", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    for (i = 0; i < app->t26_count; ++i) {
        ui_draw_candidate_row(dc, app, &app->t26_cand_rects[i], i + 1, &app->t26_cands[i], app->hover.type == HIT_T26_CAND && app->hover.index == i);
    }
    ui_button(dc, app, &app->t26_action_rects[0], L"上屏首选", app->hover.type == HIT_T26_ACTION && app->hover.index == 0, app->t26_count > 0, 1);
    ui_button(dc, app, &app->t26_action_rects[1], L"清空编码", app->hover.type == HIT_T26_ACTION && app->hover.index == 1, app->t26_code[0] != '\0', 0);
    ui_button(dc, app, &app->t26_action_rects[2], L"重置上下文", app->hover.type == HIT_T26_ACTION && app->hover.index == 2, 1, 0);
    for (i = 'a'; i <= 'z'; ++i) {
        if (app->qwerty_rects[i].right > app->qwerty_rects[i].left) {
            ui_draw_qwerty_key(dc, app, &app->qwerty_rects[i], (wchar_t)i, app->hover.type == HIT_T26_KEY && app->hover.index == i);
        }
    }
    ui_draw_qwerty_key(dc, app, &app->qwerty_rects[(int)'\''], L'\'', app->hover.type == HIT_T26_KEY && app->hover.index == '\'');
    ui_button(dc, app, &app->t26_back_rect, L"退格", app->hover.type == HIT_T26_ACTION && app->hover.index == 3, app->t26_code[0] != '\0', 0);
    {
        RECT commit_key = { 854, 592, 1104, 680 };
        ui_button(dc, app, &commit_key, L"上屏首选", app->hover.type == HIT_T26_ACTION && app->hover.index == 0, app->t26_count > 0, 1);
    }
    ui_round_rect(dc, &tip_panel, 12, COL_ACCENT_SOFT, RGB(221, 227, 252));
    ui_text(dc, app->f_tip_bold, COL_ACCENT_DARK, tip_panel.left + 16, tip_panel.top + 12, 440, 20, L"26 键示例", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, RGB(67, 76, 120), tip_panel.left + 16, tip_panel.top + 38, 450, 22, L"全拼 zhongguo → 中国 · 简拼 zg → 中国 · 混拼 zhongg → 中国", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_tip, RGB(67, 76, 120), tip_panel.left + 16, tip_panel.top + 64, 450, 22, L"音节边界 xi'an → 西安 · 前缀补齐 zhonggu → 中国", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_tip, RGB(67, 76, 120), tip_panel.left + 16, tip_panel.top + 90, 450, 22, L"纠错 zhonhguo → 中国 · 上屏“你好”后输入 ma → 吗", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void ui_draw_hwr_strokes(HDC dc, const hwr_point_t *pts, int count) {
    int i;
    POINT poly[HWR_MAX_STROKE_POINTS];
    LOGBRUSH lb;
    HPEN pen;
    HGDIOBJ old_pen;
    if (count <= 0) return;
    for (i = 0; i < count && i < HWR_MAX_STROKE_POINTS; ++i) { poly[i].x = (int)pts[i].x; poly[i].y = (int)pts[i].y; }
    lb.lbStyle = BS_SOLID; lb.lbColor = COL_PAD_INK; lb.lbHatch = 0;
    pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, 7, &lb, 0, NULL);
    if (pen == NULL) return;
    old_pen = SelectObject(dc, pen);
    if (count == 1) {
        MoveToEx(dc, poly[0].x, poly[0].y, NULL);
        LineTo(dc, poly[0].x + 1, poly[0].y);
    } else {
        Polyline(dc, poly, count);
    }
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

static void ui_draw_hwr(HDC dc, UiApp *app) {
    RECT *pad = &app->hwr_pad_rect;
    int mid_x = (pad->left + pad->right) / 2, mid_y = (pad->top + pad->bottom) / 2;
    int i;
    wchar_t meta[128];
    ui_round_rect(dc, pad, 14, COL_CARD, RGB(214, 224, 242));
    {
        HPEN guide = CreatePen(PS_DOT, 1, COL_PAD_GUIDE);
        HGDIOBJ old_pen = SelectObject(dc, guide);
        MoveToEx(dc, mid_x, pad->top + 10, NULL); LineTo(dc, mid_x, pad->bottom - 10);
        MoveToEx(dc, pad->left + 10, mid_y, NULL); LineTo(dc, pad->right - 10, mid_y);
        SelectObject(dc, old_pen); DeleteObject(guide);
    }
    if (app->hwr_strokes == 0 && !app->hwr_drawing) {
        ui_text(dc, app->f_result_hint, RGB(146, 158, 182), pad->left, mid_y - 50, pad->right - pad->left, 28, L"在这里逐笔书写汉字", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, RGB(160, 172, 194), pad->left, mid_y - 16, pad->right - pad->left, 22, L"不要求标准笔顺 · 抬笔自动识别 · 可随时撤销或清空", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    for (i = 0; i < app->hwr_strokes; ++i) ui_draw_hwr_strokes(dc, app->hwr_pts[i], app->hwr_counts[i]);
    if (app->hwr_drawing && app->hwr_strokes < HWR_MAX_STROKES) ui_draw_hwr_strokes(dc, app->hwr_pts[app->hwr_strokes], app->hwr_counts[app->hwr_strokes]);

    if (app->hwr_count == 0) {
        ui_text(dc, app->f_result_hint, COL_MUTED, 648, 300, 504, 26, L"手写候选会显示在这里", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, COL_MUTED, 648, 332, 504, 22, L"每写一笔自动识别；点击候选即可上屏到文本输入区", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    for (i = 0; i < app->hwr_count; ++i) {
        UiCandidate c;
        memset(&c, 0, sizeof(c));
        snprintf(c.text, sizeof(c.text), "%s", app->hwr_cands[i].text);
        snprintf(c.sub, sizeof(c.sub), "置信度 %.1f%%", app->hwr_cands[i].score * 100.0);
        snprintf(c.tag, sizeof(c.tag), "%s", app->hwr_cands[i].complete ? "完整" : (app->hwr_cands[i].stroke_count > 0 ? "部分" : "无模板"));
        ui_draw_candidate_row(dc, app, &app->hwr_cand_rects[i], i + 1, &c, app->hover.type == HIT_HWR_CAND && app->hover.index == i);
    }
    if (app->hwr_strokes > 0) swprintf(meta, sizeof(meta) / sizeof(meta[0]), L"已写 %d 笔 · 识别 %.2f ms · 按模型置信度排序", app->hwr_strokes, app->hwr_ms);
    else ui_copy_w(meta, sizeof(meta) / sizeof(meta[0]), L"等待书写：也可以点击“示例笔迹”载入模板");
    ui_text(dc, app->f_tip, COL_MUTED, 648, 694, 504, 24, meta, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_button(dc, app, &app->hwr_undo_rect, L"撤销一笔", app->hover.type == HIT_HWR_UNDO, app->hwr_strokes > 0 && !app->hwr_drawing, 0);
    ui_button(dc, app, &app->hwr_clear_rect, L"清空手写", app->hover.type == HIT_HWR_CLEAR, app->hwr_strokes > 0 || app->hwr_drawing || app->hwr_count > 0, 0);
    ui_button(dc, app, &app->hwr_recog_rect, L"重新识别", app->hover.type == HIT_HWR_RECOG, app->hwr_strokes > 0, 0);
    ui_button(dc, app, &app->hwr_sample_rect, L"示例笔迹", app->hover.type == HIT_HWR_SAMPLE, !app->hwr_drawing, 0);
    ui_text(dc, app->f_tip, COL_MUTED, 648, 748, 504, 22, L"点击候选上屏；不要求标准笔顺；“示例笔迹”在中 / 国 / 你 / 好之间切换", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void ui_draw_asr_wave(HDC dc, UiApp *app, const RECT *r) {
    int i, mid = (r->top + r->bottom) / 2;
    COLORREF bar_color = app->asr_recording ? COL_RECORD : (app->asr_has_samples ? COL_TEAL : RGB(190, 214, 210));
    int start_x = r->left + ((r->right - r->left) - (UI_ASR_LEVELS * 11 - 5)) / 2;
    int usable = r->bottom - r->top - 24;
    ui_fill_round(dc, r, 14, app->asr_recording ? RGB(255, 246, 244) : RGB(243, 250, 248));
    for (i = 0; i < UI_ASR_LEVELS; ++i) {
        float level;
        int h, top;
        RECT bar;
        if (app->asr_has_samples || app->asr_recording) level = app->asr_levels[i];
        else level = (float)(0.10 + 0.06 * (1.0 + sin((double)i * 0.55)));
        if (level < 0.04f) level = 0.04f;
        if (level > 1.0f) level = 1.0f;
        h = 6 + (int)(level * (float)usable);
        top = mid - h / 2;
        bar.left = start_x + i * 11; bar.right = bar.left + 6; bar.top = top; bar.bottom = top + h;
        ui_fill_round(dc, &bar, 3, bar_color);
    }
}

static void ui_draw_asr(HDC dc, UiApp *app) {
    int cx = (app->asr_mic_rect.left + app->asr_mic_rect.right) / 2;
    int cy = (app->asr_mic_rect.top + app->asr_mic_rect.bottom) / 2;
    int hover_mic = app->hover.type == HIT_ASR_MIC || app->hover.type == HIT_ASR_RECORD;
    RECT outer = { cx - 92, cy - 92, cx + 92, cy + 92 };
    RECT ring = { cx - 82, cy - 82, cx + 82, cy + 82 };
    COLORREF mic_fill = COL_TEAL;
    wchar_t status[256], sub[256], meta[256];

    if (app->asr_busy) { mic_fill = RGB(154, 172, 170); ui_fill_round(dc, &outer, 92, RGB(238, 244, 243)); }
    else if (app->asr_recording) { mic_fill = COL_RECORD; ui_fill_round(dc, &outer, 92, COL_RECORD_SOFT); }
    else if (hover_mic) ui_fill_round(dc, &outer, 92, COL_TEAL_SOFT);
    else ui_fill_round(dc, &outer, 92, RGB(238, 249, 247));
    ui_fill_round(dc, &ring, 82, mic_fill);
    if (!app->asr_recording && !app->asr_busy && hover_mic) ui_fill_round(dc, &ring, 82, COL_TEAL_DARK);
    ui_draw_mic_icon(dc, cx, cy, RGB(255, 255, 255), app->asr_recording);

    if (app->asr_busy) {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"正在识别，请稍候…");
        ui_copy_w(sub, sizeof(sub) / sizeof(sub[0]), L"Whisper small 正在本地推理，通常需要 2–4 秒");
    } else if (app->asr_recording) {
        unsigned ms = app->asr_mic != NULL ? asr_mic_elapsed_ms(app->asr_mic) : 0u;
        swprintf(status, sizeof(status) / sizeof(status[0]), L"正在聆听…  %02u:%02u", ms / 60000u, (ms / 1000u) % 60u);
        ui_copy_w(sub, sizeof(sub) / sizeof(sub[0]), L"再次点击麦克风或按 Enter 停止并识别（Esc 取消）");
    } else if (app->asr_has_result) {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"识别完成");
        swprintf(sub, sizeof(sub) / sizeof(sub[0]), L"本地推理 %.2f 秒 · 点击右侧“上屏到输入框”写入文本", app->asr_infer_s);
    } else {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"点击麦克风开始说话");
        ui_copy_w(sub, sizeof(sub) / sizeof(sub[0]), L"没有麦克风？点击“示例语音”体验离线识别");
    }
    ui_text(dc, app->f_status, COL_TEXT, 48, 552, 572, 28, status, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_tip, COL_MUTED, 48, 584, 572, 22, sub, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);

    ui_draw_asr_wave(dc, app, &app->asr_wave_rect);
    {
        int record_enabled = !app->asr_busy;
        const wchar_t *record_label = app->asr_recording ? L"停止并识别" : (app->asr_busy ? L"识别中…" : L"开始录音");
        ui_button(dc, app, &app->asr_record_rect, record_label, app->hover.type == HIT_ASR_RECORD, record_enabled, app->asr_recording ? 3 : 2);
        ui_button(dc, app, &app->asr_sample_rect, L"示例语音", app->hover.type == HIT_ASR_SAMPLE, !app->asr_busy && !app->asr_recording, 0);
        ui_button(dc, app, &app->asr_recog_rect, L"重新识别", app->hover.type == HIT_ASR_RECOG, app->asr_has_samples && !app->asr_busy && !app->asr_recording, 0);
    }
    ui_text(dc, app->f_tip, COL_MUTED, 48, 790, 572, 22, L"录音最长 60 秒 · 示例语音依次为：你好欢迎 / 今天天气 / 离线语音", DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);

    ui_round_rect(dc, &app->asr_result_rect, 14, RGB(250, 252, 252), RGB(226, 237, 234));
    if (app->asr_busy) {
        ui_text(dc, app->f_result_hint, COL_MUTED, 672, 420, 456, 30, L"正在识别，请稍候…", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, COL_MUTED, 672, 456, 456, 24, L"首次模型推理约 2–4 秒", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    } else if (app->asr_has_result) {
        ui_text(dc, app->f_result, COL_TEXT, 674, 306, 452, 310, app->asr_text, DT_WORDBREAK | DT_EDITCONTROL | DT_LEFT | DT_TOP);
    } else {
        ui_text(dc, app->f_result_hint, COL_MUTED, 672, 420, 456, 28, L"说一句话，识别结果会显示在这里", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, COL_MUTED, 672, 456, 456, 24, L"也可以点击左侧“示例语音”体验", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    if (app->asr_has_result && !app->asr_busy) {
        swprintf(meta, sizeof(meta) / sizeof(meta[0]), L"音频 %.2f s · 推理 %.2f s · 语言 %ls · %d 片段", app->asr_audio_s, app->asr_infer_s, ui_language_label(app->asr_lang), app->asr_segments);
        ui_text(dc, app->f_meta, COL_MUTED, 648, 650, 504, 22, meta, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    } else if (app->asr_busy) {
        ui_text(dc, app->f_meta, COL_MUTED, 648, 650, 504, 22, L"正在等待 whisper.cpp 返回结果…", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    } else {
        ui_text(dc, app->f_meta, COL_MUTED, 648, 650, 504, 22, L"识别结果确认后，点击“上屏到输入框”追加到文本输入区", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }
    ui_button(dc, app, &app->asr_commit_rect, L"上屏到输入框", app->hover.type == HIT_ASR_COMMIT, app->asr_has_result && !app->asr_busy && !app->asr_recording, 2);
    ui_text(dc, app->f_tip, COL_MUTED, 886, 696, 266, 48, L"把识别结果追加到\n上方文本输入区", DT_WORDBREAK);
}

static void ui_draw_status(HDC dc, UiApp *app) {
    ui_text(dc, app->f_notice, RGB(66, 84, 106), 28, 858, 850, 20, app->notice, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_tip, RGB(110, 124, 145), 888, 858, 284, 20, L"四引擎离线输入 · SAPI 朗读 · 16 kHz 语音", DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
}

static void ui_paint(UiApp *app, HDC target, int width, int height) {
    HDC mem = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, UI_W, UI_H);
    HGDIOBJ old_bitmap; HBRUSH background; RECT full = { 0, 0, UI_W, UI_H }; int saved_mode;
    RECT card = { 24, 254, 1176, 854 };
    if (mem == NULL || bitmap == NULL) { if (mem != NULL) DeleteDC(mem); if (bitmap != NULL) DeleteObject(bitmap); return; }
    old_bitmap = SelectObject(mem, bitmap);
    background = CreateSolidBrush(COL_BG); FillRect(mem, &full, background); DeleteObject(background);
    ui_round_rect(mem, &card, 18, COL_CARD, COL_BORDER);
    ui_draw_header(mem, app); ui_draw_text_panel(mem, app); ui_draw_tabs(mem, app);
    switch (app->mode) {
    case MODE_T9: ui_draw_t9(mem, app); break;
    case MODE_T26: ui_draw_t26(mem, app); break;
    case MODE_HWR: ui_draw_hwr(mem, app); break;
    case MODE_ASR: ui_draw_asr(mem, app); break;
    default: break;
    }
    ui_draw_status(mem, app);
    saved_mode = SetStretchBltMode(target, HALFTONE); SetBrushOrgEx(target, 0, 0, NULL);
    StretchBlt(target, 0, 0, width, height, mem, 0, 0, UI_W, UI_H, SRCCOPY);
    SetStretchBltMode(target, saved_mode);
    SelectObject(mem, old_bitmap); DeleteObject(bitmap); DeleteDC(mem);
}

/* ---------- self-test ---------- */

static void ui_click_logical(UiApp *app, RECT r) {
    RECT cr; int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, px, py; LPARAM pos;
    GetClientRect(app->hwnd, &cr);
    px = ui_scale(cx, cr.right, UI_W); py = ui_scale(cy, cr.bottom, UI_H);
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    if (px >= cr.right) px = cr.right - 1;
    if (py >= cr.bottom) py = cr.bottom - 1;
    pos = MAKELPARAM(px, py);
    SendMessageW(app->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
    SendMessageW(app->hwnd, WM_LBUTTONUP, 0u, pos);
}

static void ui_draw_template_via_mouse(UiApp *app, const char *utf8_char) {
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    size_t sc = 0u, s, j;
    RECT cr; int pad_w = app->hwr_pad_rect.right - app->hwr_pad_rect.left;
    int pad_h = app->hwr_pad_rect.bottom - app->hwr_pad_rect.top;
    GetClientRect(app->hwnd, &cr);
    if (hwr_template_strokes(app->hwr, utf8_char, pts, (size_t)HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) return;
    for (s = 0u; s < sc; ++s) {
        for (j = 0u; j < (size_t)HWR_RESAMPLE_POINTS; ++j) {
            int lx = app->hwr_pad_rect.left + UI_HWR_MARGIN_X + (int)((double)pts[s * HWR_RESAMPLE_POINTS + j].x * (double)(pad_w - 2 * UI_HWR_MARGIN_X));
            int ly = app->hwr_pad_rect.top + UI_HWR_MARGIN_Y + (int)((double)pts[s * HWR_RESAMPLE_POINTS + j].y * (double)(pad_h - 2 * UI_HWR_MARGIN_Y));
            LPARAM pos = MAKELPARAM(ui_scale(lx, cr.right, UI_W), ui_scale(ly, cr.bottom, UI_H));
            if (j == 0u) SendMessageW(app->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
            else SendMessageW(app->hwnd, WM_MOUSEMOVE, MK_LBUTTON, pos);
            if (j == (size_t)HWR_RESAMPLE_POINTS - 1u) SendMessageW(app->hwnd, WM_LBUTTONUP, 0u, pos);
        }
    }
}

static int ui_wends_with(const wchar_t *text, const wchar_t *suffix) {
    size_t lt = wcslen(text), ls = wcslen(suffix);
    if (ls > lt) return 0;
    return wcscmp(text + (lt - ls), suffix) == 0;
}

static int ui_t26_find_candidate(const UiApp *app, const char *text) {
    int i;
    for (i = 0; i < app->t26_count; ++i) if (strcmp(app->t26_cands[i].text, text) == 0) return i;
    return -1;
}

static void ui_selftest_run(UiApp *app) {
    FILE *fp = NULL;
    wchar_t buf[4096], expect[4096];
    int checks = 0, failures = 0, i;
    char first[256], second[256];
    KillTimer(app->hwnd, UI_TIMER_SELFTEST);
    if (app->self_test_log[0] != L'\0') fp = _wfopen(app->self_test_log, L"w");
    if (fp == NULL) { app->exit_code = 1; app->self_test_done = 1; PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u); return; }
#define ST_CHECK(condition, label) do { ++checks; if (condition) fprintf(fp, "PASS %s\n", label); else { ++failures; fprintf(fp, "FAIL %s\n", label); } } while (0)

    fprintf(fp, "softkbd self-test (button messages across T9 / T26 / handwriting / voice / SAPI speech)\n");
    GetClassNameW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"Edit") == 0, "shared input box is a native EDIT control");
    ST_CHECK(IsWindow(app->edit) && GetParent(app->edit) == app->hwnd, "EDIT control is a child of the main window");
    ST_CHECK((GetWindowLongW(app->edit, GWL_STYLE) & ES_MULTILINE) != 0, "shared EDIT is multiline");
    ST_CHECK(app->pinyin9 != NULL && app->t26 != NULL && app->hwr != NULL && app->asr != NULL, "all four input engines are initialized");
    ST_CHECK(app->tts != NULL, "SAPI text-to-speech engine is initialized");
    ST_CHECK(app->mode == MODE_T9, "window starts in T9 mode");

    /* --- T9 --- */
    {
        static const int keys_9466[4] = { 8, 3, 5, 5 };
        for (i = 0; i < 4; ++i) ui_click_logical(app, app->t9_key_rects[keys_9466[i]]);
        ST_CHECK(strcmp(app->t9_code, "9466") == 0, "T9 keypad clicks 9-4-6-6 build code 9466");
        ST_CHECK(app->t9_count > 0 && strcmp(app->t9_cands[0].text, "中") == 0, "T9 9466 leads with 中 (completion candidate 中国 present)");
        ST_CHECK(app->t9_count > 1 && strcmp(app->t9_cands[1].text, "中国") == 0, "T9 9466 second candidate is 中国");
        snprintf(first, sizeof(first), "%s", app->t9_cands[0].text);
        ui_click_logical(app, app->t9_cand_rects[0]);
        GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
        ui_utf8_to_wide(first, expect, (int)(sizeof(expect) / sizeof(expect[0])));
        ST_CHECK(wcscmp(buf, expect) == 0, "clicking T9 candidate 中 appends it to the shared EDIT");
        ST_CHECK(app->t9_code[0] == '\0' && app->t9_count > 0, "T9 commit clears code and refreshes prediction candidates");
    }
    {
        static const int keys_64427[5] = { 5, 3, 3, 1, 6 };
        wchar_t wfirst[256], wsecond[256];
        for (i = 0; i < 5; ++i) ui_click_logical(app, app->t9_key_rects[keys_64427[i]]);
        ST_CHECK(strcmp(app->t9_code, "64427") == 0, "T9 keypad clicks 6-4-4-2-7 build code 64427");
        ST_CHECK(app->t9_count > 0 && strcmp(app->t9_cands[0].text, "你好") == 0, "T9 64427 fuzzy-correction path leads with 你好");
        snprintf(second, sizeof(second), "%s", app->t9_cands[0].text);
        ui_click_logical(app, app->t9_action_rects[0]);
        GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
        ui_utf8_to_wide(first, wfirst, (int)(sizeof(wfirst) / sizeof(wfirst[0])));
        ui_utf8_to_wide(second, wsecond, (int)(sizeof(wsecond) / sizeof(wsecond[0])));
        _snwprintf(expect, sizeof(expect) / sizeof(expect[0]), L"%ls%ls", wfirst, wsecond);
        ST_CHECK(wcscmp(buf, expect) == 0, "T9 commit-first button appends 你好 after the previous candidate text");
        ST_CHECK(app->t9_code[0] == '\0', "T9 commit-first clears code");
    }

    /* --- T26 --- */
    ui_click_logical(app, app->tab_rects[1]);
    ST_CHECK(app->mode == MODE_T26, "clicking the 26-key tab switches to T26 mode");
    ui_click_logical(app, app->qwerty_rects[(int)'z']);
    ui_click_logical(app, app->qwerty_rects[(int)'g']);
    ST_CHECK(strcmp(app->t26_code, "zg") == 0, "QWERTY z then g builds code zg");
    i = ui_t26_find_candidate(app, "中国");
    ST_CHECK(i >= 0, "T26 abbreviation zg offers 中国");
    if (i >= 0) ui_click_logical(app, app->t26_cand_rects[i]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(ui_wends_with(buf, L"中国") && app->t26_code[0] == '\0', "clicking T26 candidate 中国 appends it and clears code");
    {
        static const int xi_an[5] = { 'x', 'i', '\'', 'a', 'n' };
        for (i = 0; i < 5; ++i) ui_click_logical(app, app->qwerty_rects[xi_an[i]]);
        ST_CHECK(strcmp(app->t26_code, "xi'an") == 0, "QWERTY with apostrophe builds xi'an");
        i = ui_t26_find_candidate(app, "西安");
        ST_CHECK(i >= 0, "T26 syllable boundary xi'an offers 西安");
        if (i >= 0) ui_click_logical(app, app->t26_cand_rects[i]);
        GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
        ST_CHECK(ui_wends_with(buf, L"西安") && app->t26_code[0] == '\0', "clicking T26 candidate 西安 appends it and clears code");
    }

    /* --- handwriting --- */
    ui_click_logical(app, app->tab_rects[2]);
    ST_CHECK(app->mode == MODE_HWR, "clicking the handwriting tab switches to HWR mode");
    ui_draw_template_via_mouse(app, "中");
    ST_CHECK(app->hwr_strokes == 4, "mouse drawing via WM_LBUTTONDOWN/MOUSEMOVE/LBUTTONUP records 4 strokes for 中");
    ST_CHECK(app->hwr_count > 0 && strcmp(app->hwr_cands[0].text, "中") == 0, "handwriting 中 leads with candidate 中");
    ui_click_logical(app, app->hwr_cand_rects[0]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(ui_wends_with(buf, L"中") && app->hwr_strokes == 0 && app->hwr_count == 0, "clicking handwriting candidate appends 中 and clears the pad");
    ui_click_logical(app, app->hwr_sample_rect);
    ST_CHECK(app->hwr_strokes == 4 && app->hwr_count > 0 && strcmp(app->hwr_cands[0].text, "中") == 0, "handwriting sample button loads 中 template (4 strokes) and recognizes it");
    ui_click_logical(app, app->hwr_undo_rect);
    ST_CHECK(app->hwr_strokes == 3 && app->hwr_count > 0, "handwriting undo removes one stroke and re-recognizes");
    ui_click_logical(app, app->hwr_clear_rect);
    ST_CHECK(app->hwr_strokes == 0 && app->hwr_count == 0, "handwriting clear empties the pad and candidates");
    ui_click_logical(app, app->hwr_sample_rect);
    ST_CHECK(app->hwr_strokes == 8 && app->hwr_count > 0 && strcmp(app->hwr_cands[0].text, "国") == 0, "second handwriting sample loads 国 (8 strokes) and recognizes it");
    ui_click_logical(app, app->hwr_recog_rect);
    ST_CHECK(app->hwr_count > 0 && strcmp(app->hwr_cands[0].text, "国") == 0, "handwriting recognize-again button keeps 国 as top candidate");

    /* --- voice --- */
    ui_click_logical(app, app->tab_rects[3]);
    ST_CHECK(app->mode == MODE_ASR && !app->asr_recording && !app->asr_has_result, "clicking the voice tab switches to ASR mode (idle, no result)");
    ui_click_logical(app, app->asr_sample_rect);
    ST_CHECK(app->asr_has_result && wcscmp(app->asr_text, L"你好，欢迎使用语音输入。") == 0, "voice sample button recognizes asr_demo.wav as 你好，欢迎使用语音输入。");
    ST_CHECK(fabs(app->asr_audio_s - 3.45) < 0.1 && app->asr_infer_s > 0.0 && app->asr_lang == 1, "voice result reports ~3.45 s audio, positive inference time, language zh");
    GetWindowTextW(app->edit, expect, (int)(sizeof(expect) / sizeof(expect[0])));
    ui_click_logical(app, app->asr_commit_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcslen(buf) == wcslen(expect) + wcslen(app->asr_text) && ui_wends_with(buf, app->asr_text), "voice commit button appends recognized text into the shared EDIT");
    wcscpy(expect, buf);
    ui_click_logical(app, app->asr_recog_rect);
    ST_CHECK(app->asr_has_result && wcscmp(app->asr_text, L"你好，欢迎使用语音输入。") == 0, "voice recognize-again button reruns recognition on the current audio");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, expect) == 0, "voice recognize-again does not modify the shared EDIT");

    /* --- text to speech (SAPI) --- */
    if (app->tts != NULL) {
        tts_info_t info;
        ST_CHECK(tts_get_info(app->tts, &info) == TTS_OK && info.voice_name[0] != '\0' &&
                 (strstr(info.voice_name, "Huihui") != NULL || strstr(info.voice_name, "Chinese") != NULL || strstr(info.voice_name, "中文") != NULL),
                 "TTS selects an installed Chinese SAPI voice");
        {
            const char *wavpath = "softkbd_tts_selftest.wav";
            char hdr[12];
            long wsize = 0;
            FILE *wf;
            remove(wavpath);
            ST_CHECK(tts_save_wav(app->tts, "你好，欢迎使用语音输入。", wavpath) == TTS_OK, "TTS synthesizes text to WAV without playing it");
            memset(hdr, 0, sizeof(hdr));
            wf = fopen(wavpath, "rb");
            if (wf != NULL) { fseek(wf, 0, SEEK_END); wsize = ftell(wf); fseek(wf, 0, SEEK_SET); if (fread(hdr, 1u, 12u, wf) != 12u) wsize = 0; fclose(wf); }
            ST_CHECK(wsize > 40000 && memcmp(hdr, "RIFF", 4u) == 0 && memcmp(hdr + 8u, "WAVE", 4u) == 0, "TTS WAV export is a non-trivial RIFF/WAVE file");
            remove(wavpath);
        }
        tts_set_volume(app->tts, 0);
        ui_click_logical(app, app->tts_speak_rect);
        ST_CHECK(app->tts_queued_until > GetTickCount64() || tts_is_speaking(app->tts), "read-text button starts asynchronous SAPI speech (test muted)");
        {
            int saw = 0;
            for (i = 0; i < 80 && !saw; ++i) { if (tts_is_speaking(app->tts)) saw = 1; else Sleep(50); }
            ST_CHECK(saw == 1, "SAPI reports speaking state after clicking read-text");
        }
        ST_CHECK(ui_tts_active(app) == 1, "status shows active reading while speech plays");
        ui_click_logical(app, app->tts_stop_rect);
        for (i = 0; i < 40 && (tts_is_speaking(app->tts) || ui_tts_active(app)); ++i) Sleep(25);
        ST_CHECK(tts_is_speaking(app->tts) == 0 && ui_tts_active(app) == 0, "stop-reading button stops speech and clears active state");
        tts_set_volume(app->tts, 100);
    }
    ui_click_logical(app, app->clear_text_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(buf[0] == L'\0', "clear-text button empties the shared EDIT");
    if (app->tts != NULL) {
        ui_click_logical(app, app->tts_speak_rect);
        ST_CHECK(ui_tts_active(app) == 0, "read-text with an empty EDIT does not start speech");
    }
    SetWindowTextW(app->edit, L"手动输入测试");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"手动输入测试") == 0, "shared EDIT accepts direct text input");

    fprintf(fp, "\nSUMMARY checks=%d failures=%d\n", checks, failures);
    fclose(fp);
    app->self_test_done = 1; app->exit_code = failures == 0 ? 0 : 1;
    PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u);
#undef ST_CHECK
}

/* ---------- showcase & offscreen preview ---------- */

static int ui_prepare_showcase(UiApp *app, int which) {
    app->hover.type = HIT_NONE;
    if (which == 1) {
        app->mode = MODE_T26;
        SetWindowTextW(app->edit, L"中国");
        snprintf(app->t26_code, sizeof(app->t26_code), "zg");
        ui_t26_refresh(app);
        if (app->t26_count <= 0) return -1;
        ui_set_notice(app, L"26 键全键盘：输入 zg → 中国 / 这个 / 最高…；上屏“你好”后输入 ma 可预测“吗”");
    } else if (which == 2) {
        app->mode = MODE_HWR;
        SetWindowTextW(app->edit, L"手写与语音，让输入更自然。");
        app->hwr_sample_index = 0;
        ui_hwr_sample(app);
        if (app->hwr_count <= 0) return -1;
        ui_set_notice(app, L"手写输入：逐笔书写、抬笔自动识别（PP-OCRv6 small，不要求笔顺）");
    } else if (which == 3) {
        app->mode = MODE_ASR;
        SetWindowTextW(app->edit, L"");
        app->asr_sample_index = 0;
        ui_asr_load_sample(app);
        if (!app->asr_has_result) return -1;
        ui_edit_append_w(app, app->asr_text);
        ui_set_notice(app, L"语音输入：whisper.cpp + Whisper small q5_1 本地识别 audio\\asr_demo.wav，结果已上屏");
    } else {
        app->mode = MODE_T9;
        SetWindowTextW(app->edit, L"你好，欢迎使用语音输入。");
        snprintf(app->t9_code, sizeof(app->t9_code), "9466");
        ui_t9_refresh(app);
        if (app->t9_count <= 0 || app->t9_count < 2) return -1;
        ui_set_notice(app, L"虚拟软键盘：九宫格 / 26 键 / 手写 / 语音四合一；右上角“朗读文本”调用 Windows SAPI 朗读当前文本");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
    return 0;
}

static int ui_save_preview_bmp(UiApp *app, const wchar_t *path) {
    const int w = UI_W, h = UI_H;
    int stride; size_t pixel_size; HDC screen = NULL, mem = NULL; HBITMAP bmp = NULL; HGDIOBJ old_bmp = NULL;
    BITMAPINFO bmi; unsigned char *pixels = NULL; FILE *fp = NULL; BITMAPFILEHEADER bf;
    HFONT edit_font = NULL; wchar_t *input = NULL; int ok = -1;
    input = (wchar_t *)calloc(4096u, sizeof(wchar_t));
    if (input == NULL) return -1;
    screen = GetDC(NULL); mem = CreateCompatibleDC(screen); bmp = CreateCompatibleBitmap(screen, w, h);
    if (screen == NULL || mem == NULL || bmp == NULL) goto cleanup;
    old_bmp = SelectObject(mem, bmp);
    ui_paint(app, mem, w, h);
    GetWindowTextW(app->edit, input, 4096);
    edit_font = ui_make_font(-22, 400, L"Microsoft YaHei UI");
    if (edit_font != NULL) {
        if (input[0] != L'\0') ui_text(mem, edit_font, COL_TEXT, 48, 113, 1104, 62, input, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        else ui_text(mem, edit_font, RGB(136, 148, 168), 48, 113, 1104, 62, L"在这里显示输入的文字，也可以直接编辑…", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        DeleteObject(edit_font);
    }
    SelectObject(mem, old_bmp); old_bmp = NULL;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 24; bmi.bmiHeader.biCompression = BI_RGB;
    stride = ((w * 3) + 3) & ~3; pixel_size = (size_t)stride * (size_t)h;
    pixels = (unsigned char *)malloc(pixel_size); if (pixels == NULL) goto cleanup;
    if (GetDIBits(screen, bmp, 0u, (UINT)h, pixels, &bmi, DIB_RGB_COLORS) == 0) goto cleanup;
    memset(&bf, 0, sizeof(bf)); bf.bfType = 0x4D42u; bf.bfOffBits = (DWORD)(sizeof(bf) + sizeof(BITMAPINFOHEADER)); bf.bfSize = bf.bfOffBits + (DWORD)pixel_size;
    fp = _wfopen(path, L"wb"); if (fp == NULL) goto cleanup;
    if (fwrite(&bf, sizeof(bf), 1u, fp) != 1u) goto cleanup;
    if (fwrite(&bmi.bmiHeader, sizeof(BITMAPINFOHEADER), 1u, fp) != 1u) goto cleanup;
    if (fwrite(pixels, 1u, pixel_size, fp) != pixel_size) goto cleanup;
    ok = 0;
cleanup:
    if (fp != NULL) fclose(fp);
    free(pixels);
    free(input);
    if (old_bmp != NULL) SelectObject(mem, old_bmp);
    if (bmp != NULL) DeleteObject(bmp);
    if (mem != NULL) DeleteDC(mem);
    if (screen != NULL) ReleaseDC(NULL, screen);
    return ok;
}

/* ---------- window procedure / lifecycle ---------- */

static void ui_destroy_engines(UiApp *app) {
    if (app->pinyin9 != NULL) { pinyin9_destroy(app->pinyin9); app->pinyin9 = NULL; }
    if (app->t26 != NULL) { t26_destroy(app->t26); app->t26 = NULL; }
    if (app->hwr != NULL) { hwr_destroy(app->hwr); app->hwr = NULL; }
    if (app->asr != NULL) { asr_destroy(app->asr); app->asr = NULL; }
    if (app->tts != NULL) { tts_destroy(app->tts); app->tts = NULL; }
}

static LRESULT CALLBACK ui_window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    UiApp *app = (UiApp *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
        app = (UiApp *)cs->lpCreateParams; app->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
        return TRUE;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); RECT cr;
        if (app != NULL && app->f_title != NULL) { GetClientRect(hwnd, &cr); if (cr.right > 0 && cr.bottom > 0) ui_paint(app, dc, cr.right, cr.bottom); }
        EndPaint(hwnd, &ps); return 0;
    }
    case WM_PRINTCLIENT: {
        RECT cr; HDC dc = (HDC)wParam;
        if (app != NULL && dc != NULL && app->f_title != NULL) { GetClientRect(hwnd, &cr); if (cr.right > 0 && cr.bottom > 0) ui_paint(app, dc, cr.right, cr.bottom); }
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if (app != NULL && (HWND)lParam == app->edit) { HDC dc = (HDC)wParam; SetTextColor(dc, COL_TEXT); SetBkColor(dc, COL_INPUT); return (LRESULT)app->edit_brush; }
        break;
    case WM_SIZE:
        if (app != NULL) { ui_update_edit_rect(app); InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_MOUSEMOVE:
        if (app != NULL) {
            RECT cr; int px = (int)(short)LOWORD(lParam), py = (int)(short)HIWORD(lParam); UiHit hit;
            GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) {
                int lx = px * UI_W / cr.right, ly = py * UI_H / cr.bottom;
                if (app->mode == MODE_HWR && app->hwr_drawing) { ui_hwr_extend(app, lx, ly); return 0; }
                hit = ui_hit_test(app, lx, ly);
                if (hit.type != app->hover.type || hit.index != app->hover.index) { app->hover = hit; InvalidateRect(hwnd, NULL, FALSE); }
            }
            if (!app->mouse_tracking) { TRACKMOUSEEVENT tme; tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd; tme.dwHoverTime = 0; TrackMouseEvent(&tme); app->mouse_tracking = 1; }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (app != NULL) { app->mouse_tracking = 0; app->hover.type = HIT_NONE; app->hover.index = -1; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_SETCURSOR:
        if (app != NULL && LOWORD(lParam) == HTCLIENT) {
            POINT p; RECT cr; UiHit hit = { HIT_NONE, -1 }; GetCursorPos(&p); ScreenToClient(hwnd, &p); GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) hit = ui_hit_test(app, p.x * UI_W / cr.right, p.y * UI_H / cr.bottom);
            if (hit.type == HIT_HWR_PAD) { SetCursor(LoadCursorW(NULL, IDC_CROSS)); return TRUE; }
            if (hit.type != HIT_NONE) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN:
        if (app != NULL) {
            RECT cr; int px = (int)(short)LOWORD(lParam), py = (int)(short)HIWORD(lParam), lx, ly; UiHit hit;
            GetClientRect(hwnd, &cr);
            if (app->edit != NULL && !app->self_test) SetFocus(hwnd);
            if (cr.right <= 0 || cr.bottom <= 0) return 0;
            lx = px * UI_W / cr.right; ly = py * UI_H / cr.bottom;
            if (app->mode == MODE_HWR && ui_in_rect(&app->hwr_pad_rect, lx, ly)) { ui_hwr_begin(app, lx, ly); return 0; }
            hit = ui_hit_test(app, lx, ly);
            ui_handle_hit(app, hit);
        }
        return 0;
    case WM_LBUTTONUP:
        if (app != NULL && app->mode == MODE_HWR && app->hwr_drawing) ui_hwr_finish(app, 1);
        return 0;
    case WM_CAPTURECHANGED:
        if (app != NULL && app->hwr_drawing) ui_hwr_finish(app, 0);
        return 0;
    case WM_KEYDOWN:
        if (app != NULL) {
            if (app->asr_recording) {
                if (wParam == VK_RETURN || wParam == VK_SPACE) { ui_asr_stop_recording(app); return 0; }
                if (wParam == VK_ESCAPE) { ui_asr_cancel_recording(app); return 0; }
            } else if (wParam == VK_ESCAPE && ui_tts_active(app)) {
                ui_tts_stop_user(app);
                return 0;
            }
        }
        break;
    case WM_TIMER:
        if (app != NULL && wParam == UI_TIMER_SELFTEST && app->self_test && !app->self_test_done) { ui_selftest_run(app); return 0; }
        if (app != NULL && wParam == UI_TIMER_ASR_REC && app->asr_recording && app->asr_mic != NULL) {
            unsigned ms = asr_mic_elapsed_ms(app->asr_mic);
            float level = asr_mic_level(app->asr_mic);
            if (level < 0.03f) level = 0.03f;
            if (ms >= (unsigned)(ASR_MIC_DEFAULT_MAX_SECONDS * 1000)) { ui_asr_stop_recording(app); return 0; }
            memmove(app->asr_levels, app->asr_levels + 1, sizeof(app->asr_levels[0]) * (UI_ASR_LEVELS - 1));
            app->asr_levels[UI_ASR_LEVELS - 1] = level;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (app != NULL && wParam == UI_TIMER_TTS) { ui_tts_poll(app); return 0; }
        break;
    case WM_DESTROY:
        if (app != NULL) {
            KillTimer(hwnd, UI_TIMER_SELFTEST); KillTimer(hwnd, UI_TIMER_ASR_REC); KillTimer(hwnd, UI_TIMER_TTS);
            if (app->tts != NULL) tts_stop(app->tts);
            app->tts_queued_until = 0u; app->tts_was_active = 0;
            if (app->asr_recording) { asr_mic_cancel(app->asr_mic); app->asr_mic = NULL; app->asr_recording = 0; }
            free(app->asr_samples); app->asr_samples = NULL; app->asr_sample_count = 0u;
            PostQuitMessage(app->exit_code);
        } else PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        if (app != NULL) {
            ui_destroy_fonts(app);
            if (app->edit_brush != NULL) { DeleteObject(app->edit_brush); app->edit_brush = NULL; }
            ui_destroy_engines(app);
            app->edit = NULL; app->hwnd = NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static int ui_init(UiApp *app) {
    ui_init_layout(app);
    ui_create_fonts(app);
    app->edit_brush = CreateSolidBrush(COL_INPUT);
    app->edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL, 0, 0, 10, 10, app->hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (app->edit == NULL || app->edit_brush == NULL) return -1;
    SendMessageW(app->edit, WM_SETFONT, (WPARAM)app->f_edit, TRUE);
    SendMessageW(app->edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(0, 0));
    SendMessageW(app->edit, EM_SETLIMITTEXT, 16384u, 0);
    ui_update_edit_rect(app);
    if (app->tts != NULL) {
        tts_info_t info;
        if (tts_get_info(app->tts, &info) == TTS_OK) ui_utf8_to_wide(info.voice_name, app->tts_voice, (int)(sizeof(app->tts_voice) / sizeof(app->tts_voice[0])));
        else ui_copy_w(app->tts_voice, sizeof(app->tts_voice) / sizeof(app->tts_voice[0]), L"Windows SAPI");
        app->tts_available = 1;
    } else {
        ui_copy_w(app->tts_voice, sizeof(app->tts_voice) / sizeof(app->tts_voice[0]), L"不可用");
    }
    ui_t9_refresh(app);
    ui_t26_refresh(app);
    ui_set_notice(app, L"就绪：九宫格 / 26 键 / 手写 / 语音 四合一离线输入；点击右上角“朗读文本”可听 SAPI 朗读");
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    UiApp app; WNDCLASSEXW wc; HWND hwnd; HDC screen_dc; int dpi, i, argc = 0; RECT wr, wa; DWORD style; LPWSTR *argv = NULL; MSG msg;
    (void)hPrevInstance; (void)lpCmdLine; (void)nCmdShow;
    memset(&app, 0, sizeof(app)); app.hover.type = HIT_NONE; app.hover.index = -1; app.exit_code = 0; app.mode = MODE_T9;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL) {
        for (i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--self-test") == 0) { if (i + 1 < argc) { app.self_test = 1; ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), argv[++i]); } }
            else if (wcscmp(argv[i], L"--screenshot") == 0) { if (i + 1 < argc) { app.screenshot = 1; ui_copy_w(app.screenshot_path, sizeof(app.screenshot_path) / sizeof(app.screenshot_path[0]), argv[++i]); } }
            else if (wcscmp(argv[i], L"--mode") == 0 && i + 1 < argc) {
                const wchar_t *m = argv[++i];
                if (wcscmp(m, L"t9") == 0) app.screenshot_mode = 0;
                else if (wcscmp(m, L"t26") == 0) app.screenshot_mode = 1;
                else if (wcscmp(m, L"hwr") == 0) app.screenshot_mode = 2;
                else if (wcscmp(m, L"asr") == 0) app.screenshot_mode = 3;
            }
        }
        LocalFree(argv);
    }
    if (app.self_test && app.self_test_log[0] == L'\0') ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), L"softkbd_selftest.log");
    SetProcessDPIAware();
    screen_dc = GetDC(NULL); dpi = screen_dc != NULL ? GetDeviceCaps(screen_dc, LOGPIXELSX) : 96; if (screen_dc != NULL) ReleaseDC(NULL, screen_dc); if (dpi < 96) dpi = 96; app.dpi = dpi;

    app.pinyin9 = pinyin9_create();
    app.t26 = t26_create();
    app.hwr = hwr_create();
    if (app.pinyin9 == NULL || app.t26 == NULL || app.hwr == NULL) {
        ui_destroy_engines(&app);
        MessageBoxW(NULL, L"无法初始化输入引擎。\n请确认 onnxruntime.dll 与 models\\ppocrv6 模型/字典位于程序目录。", L"softkbd", MB_ICONERROR | MB_OK);
        return 1;
    }
    if (asr_create_ex(NULL, &app.asr) != ASR_OK || app.asr == NULL) {
        ui_destroy_engines(&app);
        MessageBoxW(NULL, L"无法创建语音识别引擎。\n请确认 models\\whisper\\ggml-small-q5_1.bin 位于程序目录。", L"softkbd", MB_ICONERROR | MB_OK);
        return 1;
    }
    if (tts_create_ex(NULL, &app.tts) != TTS_OK) app.tts = NULL; /* TTS unavailable: GUI still works, buttons disabled */

    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.style = CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = ui_window_proc; wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION); wc.hIconSm = LoadIconW(NULL, IDI_APPLICATION); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = UI_CLASS_NAME;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { ui_destroy_engines(&app); MessageBoxW(NULL, L"无法注册窗口类。", L"softkbd", MB_ICONERROR | MB_OK); return 1; }
    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    wr.left = 0; wr.top = 0; wr.right = MulDiv(UI_W, dpi, 96); wr.bottom = MulDiv(UI_H, dpi, 96); AdjustWindowRectEx(&wr, style, FALSE, 0);
    hwnd = CreateWindowExW(0, UI_CLASS_NAME, L"softkbd · 虚拟软键盘（九宫格 / 26 键 / 手写 / 语音 / 朗读）", style, CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top, NULL, NULL, hInstance, &app);
    if (hwnd == NULL) { ui_destroy_engines(&app); MessageBoxW(NULL, L"无法创建窗口。", L"softkbd", MB_ICONERROR | MB_OK); return 1; }
    if (ui_init(&app) != 0) { MessageBoxW(hwnd, L"界面资源初始化失败。", L"softkbd", MB_ICONERROR | MB_OK); DestroyWindow(hwnd); return 1; }
    SystemParametersInfoW(SPI_GETWORKAREA, 0u, &wa, 0u);
    SetWindowPos(hwnd, NULL, wa.left + ((wa.right - wa.left) - (wr.right - wr.left)) / 2, wa.top + ((wa.bottom - wa.top) - (wr.bottom - wr.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (app.screenshot) {
        int saved;
        if (ui_prepare_showcase(&app, app.screenshot_mode) != 0) { DestroyWindow(hwnd); return 1; }
        saved = ui_save_preview_bmp(&app, app.screenshot_path);
        DestroyWindow(hwnd);
        return saved == 0 ? 0 : 1;
    }
    ShowWindow(hwnd, app.self_test ? SW_HIDE : SW_SHOW); UpdateWindow(hwnd);
    if (app.self_test) SetTimer(hwnd, UI_TIMER_SELFTEST, 200u, NULL); else ui_focus_edit(&app);
    while (GetMessageW(&msg, NULL, 0u, 0u) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return app.exit_code;
}
