/*
 * pinyin9 原生 Win32 演示测试程序（C11 + GDI）。
 *
 * 功能：输入框、九键键盘、候选列表、补齐/纠错/预测类别标识、
 *       上下文/用户学习控制，以及 --self-test 自动交互回归。
 * 构建：CMake 目标 pinyin9_gui（仅 Windows / UCRT64）。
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
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "pinyin9.h"

#define UI_W 1080
#define UI_H 760
#define UI_MAX_CANDS 8
#define UI_QUERY_LIMIT 24
#define UI_CLASS_NAME L"Pinyin9UiDemoWindow"
#define UI_TIMER_SELFTEST 1

#define COL_BG RGB(244, 246, 250)
#define COL_CARD RGB(255, 255, 255)
#define COL_TEXT RGB(23, 32, 51)
#define COL_MUTED RGB(100, 112, 133)
#define COL_BORDER RGB(226, 232, 241)
#define COL_ACCENT RGB(47, 107, 255)
#define COL_ACCENT_DARK RGB(29, 78, 216)
#define COL_ACCENT_SOFT RGB(234, 242, 255)
#define COL_INPUT RGB(247, 249, 252)
#define COL_INPUT_BORDER RGB(218, 226, 238)
#define COL_ROW RGB(248, 250, 253)
#define COL_ROW_BORDER RGB(232, 238, 246)
#define COL_TIP RGB(247, 249, 252)

typedef struct UiCandidate {
    wchar_t text[PY9_TEXT_CAP];
    wchar_t pinyin[PY9_PINYIN_CAP];
    wchar_t digits[PY9_DIGITS_CAP];
    pinyin9_candidate_kind_t kind;
    int correction_distance;
} UiCandidate;

typedef enum UiHitType {
    HIT_NONE = 0,
    HIT_KEY,
    HIT_CANDIDATE,
    HIT_HEADER_ACTION,
    HIT_CLEAR_TEXT,
    HIT_CLEAR_CODE
} UiHitType;

typedef struct UiHit {
    UiHitType type;
    int index;
} UiHit;

typedef struct UiApp {
    pinyin9_t *engine;
    HWND hwnd;
    HWND edit;
    int dpi;
    pinyin9_query_options_t options;
    pinyin9_stats_t stats;
    char code[PY9_MAX_INPUT_DIGITS * 2 + 2];
    wchar_t code_display[160];
    UiCandidate cands[UI_MAX_CANDS];
    int cand_count;
    int total_count;
    double query_ms;
    wchar_t context_word[PY9_TEXT_CAP];
    wchar_t notice[512];

    HFONT f_brand, f_title, f_subtitle, f_section, f_button, f_cand, f_cand_sub, f_pill;
    HFONT f_code, f_key_digit, f_key_sub, f_key_func, f_tip_title, f_tip, f_status, f_notice;
    HFONT f_edit;
    HBRUSH edit_brush;

    RECT key_rects[12];
    RECT cand_rects[UI_MAX_CANDS];
    RECT header_rects[2];
    RECT clear_text_rect;
    RECT clear_code_rect;

    UiHit hover;
    int mouse_tracking;

    int self_test;
    int self_test_done;
    int exit_code;
    wchar_t self_test_log[1024];
    int screenshot;
    wchar_t screenshot_path[1024];
} UiApp;

static const wchar_t *const KEY_LABELS[12] = {
    L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"退格", L"0", L"上屏"
};
static const wchar_t *const KEY_SUBLABELS[12] = {
    L"分隔", L"ABC", L"DEF", L"GHI", L"JKL", L"MNO", L"PQRS", L"TUV", L"WXYZ",
    L"删编码", L"分隔", L"首选提交"
};
static const char KEY_CODES[12] = {
    '1', '2', '3', '4', '5', '6', '7', '8', '9', 'B', '0', 'E'
};

static void ui_copy_w(wchar_t *dst, size_t cap, const wchar_t *src) {
    if (cap == 0u) return;
    wcsncpy(dst, src, cap - 1u);
    dst[cap - 1u] = L'\0';
}

static BOOL ui_utf8_to_wide(const char *src, wchar_t *dst, int cap) {
    int needed;
    if (cap <= 0) return FALSE;
    needed = MultiByteToWideChar(CP_UTF8, 0u, src, -1, NULL, 0);
    if (needed <= 0 || needed > cap) {
        dst[0] = L'\0';
        return FALSE;
    }
    MultiByteToWideChar(CP_UTF8, 0u, src, -1, dst, cap);
    dst[cap - 1] = L'\0';
    return TRUE;
}

static BOOL ui_wide_to_utf8(const wchar_t *src, char *dst, int cap) {
    int needed = WideCharToMultiByte(CP_UTF8, 0u, src, -1, NULL, 0, NULL, NULL);
    if (needed <= 0 || needed > cap) {
        if (cap > 0) dst[0] = '\0';
        return FALSE;
    }
    WideCharToMultiByte(CP_UTF8, 0u, src, -1, dst, cap, NULL, NULL);
    dst[cap - 1] = '\0';
    return TRUE;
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

static void ui_focus_edit(UiApp *app) {
    if (!app->self_test && app->edit != NULL) SetFocus(app->edit);
}

static HFONT ui_make_font(int height, int weight, const wchar_t *face) {
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

static void ui_create_fonts(UiApp *app) {
    const wchar_t *yahei = L"Microsoft YaHei UI";
    const wchar_t *segoe = L"Segoe UI";
    app->f_brand = ui_make_font(-30, 700, segoe);
    app->f_title = ui_make_font(-33, 700, segoe);
    app->f_subtitle = ui_make_font(-13, 400, yahei);
    app->f_section = ui_make_font(-17, 700, yahei);
    app->f_button = ui_make_font(-13, 500, yahei);
    app->f_cand = ui_make_font(-19, 600, yahei);
    app->f_cand_sub = ui_make_font(-12, 400, yahei);
    app->f_pill = ui_make_font(-12, 600, yahei);
    app->f_code = ui_make_font(-25, 700, L"Consolas");
    app->f_key_digit = ui_make_font(-34, 700, segoe);
    app->f_key_sub = ui_make_font(-12, 500, yahei);
    app->f_key_func = ui_make_font(-18, 600, yahei);
    app->f_tip_title = ui_make_font(-13, 600, yahei);
    app->f_tip = ui_make_font(-12, 400, yahei);
    app->f_status = ui_make_font(-12, 400, yahei);
    app->f_notice = ui_make_font(-12, 500, yahei);
    app->f_edit = ui_make_font(-MulDiv(18, app->dpi, 96), 400, yahei);
}

static void ui_destroy_fonts(UiApp *app) {
    HFONT fonts[] = {
        app->f_brand, app->f_title, app->f_subtitle, app->f_section, app->f_button,
        app->f_cand, app->f_cand_sub, app->f_pill, app->f_code, app->f_key_digit,
        app->f_key_sub, app->f_key_func, app->f_tip_title, app->f_tip,
        app->f_status, app->f_notice, app->f_edit
    };
    size_t i;
    for (i = 0; i < sizeof(fonts) / sizeof(fonts[0]); ++i) {
        if (fonts[i] != NULL) DeleteObject(fonts[i]);
    }
    memset(&app->f_brand, 0, sizeof(app->f_brand));
    app->f_title = app->f_subtitle = app->f_section = app->f_button = NULL;
    app->f_cand = app->f_cand_sub = app->f_pill = app->f_code = NULL;
    app->f_key_digit = app->f_key_sub = app->f_key_func = app->f_tip_title = NULL;
    app->f_tip = app->f_status = app->f_notice = app->f_edit = NULL;
}

static void ui_init_layout(UiApp *app) {
    int i;
    for (i = 0; i < 12; ++i) {
        int col = i % 3;
        int row = i / 3;
        app->key_rects[i].left = 724 + col * 106;
        app->key_rects[i].top = 148 + row * 102;
        app->key_rects[i].right = app->key_rects[i].left + 96;
        app->key_rects[i].bottom = app->key_rects[i].top + 92;
    }
    for (i = 0; i < UI_MAX_CANDS; ++i) {
        app->cand_rects[i].left = 48;
        app->cand_rects[i].top = 344 + i * 42;
        app->cand_rects[i].right = 656;
        app->cand_rects[i].bottom = app->cand_rects[i].top + 38;
    }
    app->header_rects[0].left = 824; app->header_rects[0].top = 25;
    app->header_rects[0].right = 930; app->header_rects[0].bottom = 61;
    app->header_rects[1].left = 940; app->header_rects[1].top = 25;
    app->header_rects[1].right = 1052; app->header_rects[1].bottom = 61;
    app->clear_text_rect.left = 580; app->clear_text_rect.top = 110;
    app->clear_text_rect.right = 656; app->clear_text_rect.bottom = 138;
    app->clear_code_rect.left = 560; app->clear_code_rect.top = 256;
    app->clear_code_rect.right = 642; app->clear_code_rect.bottom = 284;
    app->hover.type = HIT_NONE;
    app->hover.index = -1;
}

static void ui_update_edit_rect(UiApp *app) {
    RECT cr;
    int x, y, w, h;
    if (app->edit == NULL) return;
    GetClientRect(app->hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    x = ui_scale(64, cr.right, UI_W);
    y = ui_scale(168, cr.bottom, UI_H);
    w = ui_scale(576, cr.right, UI_W);
    h = ui_scale(42, cr.bottom, UI_H);
    MoveWindow(app->edit, x, y, w, h, TRUE);
}

static UiHit ui_hit_test(UiApp *app, int x, int y) {
    UiHit hit = {HIT_NONE, -1};
    int i;
    for (i = 0; i < 12; ++i) {
        RECT r = app->key_rects[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            hit.type = HIT_KEY; hit.index = i; return hit;
        }
    }
    for (i = 0; i < app->cand_count; ++i) {
        RECT r = app->cand_rects[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            hit.type = HIT_CANDIDATE; hit.index = i; return hit;
        }
    }
    for (i = 0; i < 2; ++i) {
        RECT r = app->header_rects[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            hit.type = HIT_HEADER_ACTION; hit.index = i; return hit;
        }
    }
    if (x >= app->clear_text_rect.left && x < app->clear_text_rect.right &&
        y >= app->clear_text_rect.top && y < app->clear_text_rect.bottom) {
        hit.type = HIT_CLEAR_TEXT; return hit;
    }
    if (x >= app->clear_code_rect.left && x < app->clear_code_rect.right &&
        y >= app->clear_code_rect.top && y < app->clear_code_rect.bottom) {
        hit.type = HIT_CLEAR_CODE; return hit;
    }
    return hit;
}

static void ui_format_code_display(UiApp *app) {
    wchar_t full[192];
    size_t n = strlen(app->code);
    size_t i;
    if (n == 0u) {
        wcscpy(app->code_display, L"—");
        return;
    }
    if (n > sizeof(full) / sizeof(full[0]) - 1u) n = sizeof(full) / sizeof(full[0]) - 1u;
    for (i = 0; i < n; ++i) full[i] = (wchar_t)(unsigned char)app->code[i];
    full[n] = L'\0';
    if (n > 26u) {
        app->code_display[0] = (wchar_t)0x2026;
        ui_copy_w(app->code_display + 1, sizeof(app->code_display) / sizeof(app->code_display[0]) - 1u, full + (n - 24u));
    } else {
        ui_copy_w(app->code_display, sizeof(app->code_display) / sizeof(app->code_display[0]), full);
    }
}

static void ui_refresh_stats(UiApp *app) {
    pinyin9_get_stats(app->engine, &app->stats);
}

static void ui_refresh_query(UiApp *app) {
    pinyin9_candidates_t out = {NULL, 0u, 0u};
    pinyin9_error_t err;
    LARGE_INTEGER freq, t0, t1;
    int i;
    int take;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    err = pinyin9_query(app->engine, app->code, &app->options, &out);
    QueryPerformanceCounter(&t1);
    app->query_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    app->cand_count = 0;
    app->total_count = 0;
    if (err != PY9_OK) {
        ui_set_notice(app, L"查询失败，错误码 %d", (int)err);
        pinyin9_candidates_free(&out);
        ui_format_code_display(app);
        return;
    }
    app->total_count = (int)out.count;
    take = out.count < (size_t)UI_MAX_CANDS ? (int)out.count : UI_MAX_CANDS;
    for (i = 0; i < take; ++i) {
        UiCandidate *dst = &app->cands[i];
        memset(dst, 0, sizeof(*dst));
        ui_utf8_to_wide(out.items[i].text, dst->text, PY9_TEXT_CAP);
        ui_utf8_to_wide(out.items[i].pinyin, dst->pinyin, PY9_PINYIN_CAP);
        ui_utf8_to_wide(out.items[i].digits, dst->digits, PY9_DIGITS_CAP);
        dst->kind = out.items[i].kind;
        dst->correction_distance = out.items[i].correction_distance;
    }
    app->cand_count = take;
    pinyin9_candidates_free(&out);
    ui_format_code_display(app);
}

static int ui_digit_count(const UiApp *app) {
    size_t i;
    int count = 0;
    for (i = 0; app->code[i] != '\0'; ++i) {
        if (app->code[i] >= '2' && app->code[i] <= '9') ++count;
    }
    return count;
}

static void ui_clear_code(UiApp *app) {
    if (app->code[0] == '\0') {
        ui_set_notice(app, L"当前没有编码可清空");
    } else {
        app->code[0] = '\0';
        ui_refresh_query(app);
        ui_set_notice(app, L"已清空编码，保留输入框文本");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_append_digit(UiApp *app, char digit) {
    size_t len = strlen(app->code);
    if (digit < '2' || digit > '9') return;
    if (ui_digit_count(app) >= PY9_MAX_INPUT_DIGITS) {
        ui_set_notice(app, L"编码最多 64 位，请先上屏或清空编码");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (len + 1u >= sizeof(app->code)) return;
    app->code[len] = digit;
    app->code[len + 1u] = '\0';
    ui_refresh_query(app);
    ui_set_notice(app, L"已按 %c · 候选已刷新", (wchar_t)digit);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_append_separator(UiApp *app) {
    size_t len = strlen(app->code);
    if (len == 0u || app->code[len - 1u] == '\'') {
        ui_set_notice(app, L"1 / 0 是分隔键：先输入 2–9，且分隔不会连续添加");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (len + 1u >= sizeof(app->code)) return;
    app->code[len] = '\'';
    app->code[len + 1u] = '\0';
    ui_refresh_query(app);
    ui_set_notice(app, L"已插入分隔符（仅用于分段显示，不改变匹配）");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_clear_text(UiApp *app) {
    SetWindowTextW(app->edit, L"");
    ui_focus_edit(app);
    ui_set_notice(app, L"已清空输入框文本（上下文与用户学习保留）");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_edit_backspace(UiApp *app) {
    DWORD start = 0u, end = 0u;
    SendMessageW(app->edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    if (start == end) {
        if (start == 0u) {
            ui_set_notice(app, L"编码与输入框都为空，没有可删除的内容");
            InvalidateRect(app->hwnd, NULL, FALSE);
            return;
        }
        --start;
    }
    SendMessageW(app->edit, EM_SETSEL, (WPARAM)start, (LPARAM)end);
    SendMessageW(app->edit, EM_REPLACESEL, TRUE, (LPARAM)L"");
    ui_focus_edit(app);
    ui_set_notice(app, L"已删除输入框中的文本");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_backspace(UiApp *app) {
    size_t len = strlen(app->code);
    if (len > 0u) {
        app->code[len - 1u] = '\0';
        ui_refresh_query(app);
        ui_set_notice(app, L"已删除编码末位");
        InvalidateRect(app->hwnd, NULL, FALSE);
    } else {
        ui_edit_backspace(app);
    }
}

static void ui_reset_context(UiApp *app) {
    pinyin9_reset_context(app->engine);
    app->context_word[0] = L'\0';
    ui_refresh_stats(app);
    ui_refresh_query(app);
    ui_set_notice(app, L"已重置上下文（保留用户学习）");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_clear_learning(UiApp *app) {
    pinyin9_clear_user_model(app->engine);
    app->context_word[0] = L'\0';
    ui_refresh_stats(app);
    ui_refresh_query(app);
    ui_set_notice(app, L"已清空用户学习与上下文，回到冷启动");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_select_candidate(UiApp *app, int index) {
    wchar_t chosen[PY9_TEXT_CAP];
    char utf8[PY9_TEXT_CAP * 4];
    pinyin9_error_t err;
    if (index < 0 || index >= app->cand_count) return;
    ui_copy_w(chosen, PY9_TEXT_CAP, app->cands[index].text);
    if (!ui_wide_to_utf8(chosen, utf8, (int)sizeof(utf8))) {
        ui_set_notice(app, L"候选文本过大，无法上屏");
        return;
    }
    err = pinyin9_commit(app->engine, utf8);
    if (err != PY9_OK) {
        ui_set_notice(app, L"上屏失败，错误码 %d", (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    SendMessageW(app->edit, EM_REPLACESEL, TRUE, (LPARAM)chosen);
    SendMessageW(app->edit, EM_SCROLLCARET, 0, 0);
    ui_copy_w(app->context_word, PY9_TEXT_CAP, chosen);
    app->code[0] = '\0';
    ui_refresh_stats(app);
    ui_refresh_query(app);
    ui_set_notice(app, L"已上屏：%ls · 下一词预测已更新", chosen);
    ui_focus_edit(app);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_commit_first(UiApp *app) {
    if (app->cand_count > 0) {
        ui_select_candidate(app, 0);
    } else {
        ui_set_notice(app, L"当前没有候选可上屏");
        InvalidateRect(app->hwnd, NULL, FALSE);
    }
}

static void ui_press_key(UiApp *app, int index) {
    char action;
    if (index < 0 || index >= 12) return;
    action = KEY_CODES[index];
    if (action >= '2' && action <= '9') {
        ui_append_digit(app, action);
    } else if (action == '1' || action == '0') {
        ui_append_separator(app);
    } else if (action == 'B') {
        ui_backspace(app);
    } else if (action == 'E') {
        ui_commit_first(app);
    }
}

static int ui_key_index_for_digit(char digit) {
    if (digit == '0') return 10;
    if (digit >= '1' && digit <= '9') return digit - '1';
    return -1;
}

static void ui_handle_header_action(UiApp *app, int index) {
    if (index == 0) ui_reset_context(app);
    else if (index == 1) ui_clear_learning(app);
}

/* ---------- GDI 绘制 ---------- */

static void ui_round_rect(HDC dc, const RECT *r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_brush;
    HGDIOBJ old_pen;
    if (brush == NULL || pen == NULL) {
        if (brush != NULL) DeleteObject(brush);
        if (pen != NULL) DeleteObject(pen);
        return;
    }
    old_brush = SelectObject(dc, brush);
    old_pen = SelectObject(dc, pen);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, radius * 2, radius * 2);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(brush);
    DeleteObject(pen);
}

static void ui_text(HDC dc, HFONT font, COLORREF color, int x, int y, int w, int h,
                    const wchar_t *text, UINT flags) {
    RECT r;
    HGDIOBJ old_font;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

static const wchar_t *ui_kind_label(pinyin9_candidate_kind_t kind) {
    switch (kind) {
    case PY9_CAND_EXACT: return L"精确";
    case PY9_CAND_COMPLETION: return L"智能补齐";
    case PY9_CAND_FUZZY: return L"纠错";
    case PY9_CAND_PREDICTION: return L"下一词预测";
    default: return L"未知";
    }
}

static void ui_kind_colors(pinyin9_candidate_kind_t kind, COLORREF *bg, COLORREF *fg) {
    switch (kind) {
    case PY9_CAND_COMPLETION: *bg = RGB(232, 241, 255); *fg = RGB(29, 78, 216); break;
    case PY9_CAND_FUZZY: *bg = RGB(232, 247, 239); *fg = RGB(4, 120, 87); break;
    case PY9_CAND_PREDICTION: *bg = RGB(241, 235, 255); *fg = RGB(109, 40, 217); break;
    case PY9_CAND_EXACT:
    default: *bg = RGB(236, 241, 247); *fg = RGB(82, 98, 122); break;
    }
}

static void ui_draw_header(HDC dc, UiApp *app) {
    RECT badge = {28, 24, 76, 68};
    wchar_t subtitle[256];
    int i;
    static const wchar_t *labels[2] = {L"重置上下文", L"清空学习"};
    ui_round_rect(dc, &badge, 14, COL_ACCENT, COL_ACCENT);
    ui_text(dc, app->f_brand, RGB(255, 255, 255), 28, 24, 48, 44, L"9",
            DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_title, COL_TEXT, 88, 15, 360, 42, L"pinyin9",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    swprintf(subtitle, sizeof(subtitle) / sizeof(subtitle[0]),
             L"九宫格拼音输入引擎 · 演示测试 · %d 个词条", (int)app->stats.entries);
    ui_text(dc, app->f_subtitle, COL_MUTED, 90, 55, 700, 22, subtitle,
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    for (i = 0; i < 2; ++i) {
        RECT r = app->header_rects[i];
        int hovered = (app->hover.type == HIT_HEADER_ACTION && app->hover.index == i);
        ui_round_rect(dc, &r, 10, hovered ? COL_ACCENT_SOFT : COL_CARD,
                      hovered ? RGB(143, 178, 255) : RGB(214, 224, 238));
        ui_text(dc, app->f_button, hovered ? COL_ACCENT_DARK : RGB(66, 82, 107),
                r.left, r.top, r.right - r.left, r.bottom - r.top, labels[i],
                DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
}

static void ui_draw_input_and_candidates(HDC dc, UiApp *app) {
    RECT card = {24, 94, 680, 700};
    RECT input_panel = {48, 146, 656, 234};
    RECT encoding_strip = {48, 246, 656, 296};
    wchar_t note[256];
    int i;
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);

    ui_text(dc, app->f_section, COL_TEXT, 48, 110, 90, 28, L"输入框",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 128, 114, 420, 22,
            L"可直接键入文字，也可点击右侧九键与候选上屏",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    {
        RECT r = app->clear_text_rect;
        int hovered = app->hover.type == HIT_CLEAR_TEXT;
        ui_round_rect(dc, &r, 9, hovered ? COL_ACCENT_SOFT : COL_CARD,
                      hovered ? RGB(143, 178, 255) : RGB(220, 228, 240));
        ui_text(dc, app->f_button, hovered ? COL_ACCENT_DARK : RGB(66, 82, 107),
                r.left, r.top, r.right - r.left, r.bottom - r.top, L"清空文本",
                DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    ui_round_rect(dc, &input_panel, 12, COL_INPUT,
                  GetFocus() == app->edit ? RGB(143, 178, 255) : COL_INPUT_BORDER);

    ui_round_rect(dc, &encoding_strip, 12, RGB(238, 244, 255), RGB(238, 244, 255));
    ui_text(dc, app->f_tip, RGB(82, 98, 122), 62, 256, 76, 26, L"当前编码",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_code, COL_ACCENT_DARK, 138, 250, 410, 38, app->code_display,
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    {
        RECT r = app->clear_code_rect;
        int hovered = app->hover.type == HIT_CLEAR_CODE;
        ui_round_rect(dc, &r, 9, hovered ? RGB(220, 232, 255) : RGB(255, 255, 255),
                      RGB(190, 207, 245));
        ui_text(dc, app->f_button, COL_ACCENT_DARK, r.left, r.top, r.right - r.left,
                r.bottom - r.top, L"清空编码", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    if (app->code[0] == '\0') {
        ui_text(dc, app->f_section, COL_TEXT, 48, 310, 150, 26, L"下一词推荐",
                DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        ui_copy_w(note, sizeof(note) / sizeof(note[0]), L"点击候选即可上屏，随后预测会随上下文更新");
    } else {
        ui_text(dc, app->f_section, COL_TEXT, 48, 310, 120, 26, L"候选词",
                DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        if (app->total_count == 0) {
            ui_copy_w(note, sizeof(note) / sizeof(note[0]), L"未找到候选，试试退格减短编码或清空编码");
        } else {
            swprintf(note, sizeof(note) / sizeof(note[0]),
                     L"共 %d 个，显示前 %d 个 · 本次查询 %.1f ms",
                     app->total_count, app->cand_count, app->query_ms);
        }
    }
    ui_text(dc, app->f_tip, COL_MUTED, 240, 313, 416, 22, note,
            DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);

    if (app->cand_count == 0) {
        ui_text(dc, app->f_tip, COL_MUTED, 48, 344, 608, 332,
                L"暂无候选\n试试清空编码，或按退格减短输入",
                DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }
    for (i = 0; i < app->cand_count; ++i) {
        RECT row = app->cand_rects[i];
        RECT index_badge = {row.left + 10, row.top + 8, row.left + 32, row.top + 30};
        RECT pill = {row.left + 492, row.top + 7, row.left + 596, row.top + 31};
        UiCandidate *cand = &app->cands[i];
        wchar_t sub[900];
        wchar_t number[16];
        COLORREF pill_bg, pill_fg;
        int hovered = (app->hover.type == HIT_CANDIDATE && app->hover.index == i);
        ui_round_rect(dc, &row, 10, hovered ? RGB(236, 244, 255) : COL_ROW,
                      hovered ? RGB(157, 187, 255) : COL_ROW_BORDER);
        ui_round_rect(dc, &index_badge, 7, COL_ACCENT_SOFT, RGB(223, 233, 255));
        swprintf(number, sizeof(number) / sizeof(number[0]), L"%d", i + 1);
        ui_text(dc, app->f_pill, COL_ACCENT_DARK, index_badge.left, index_badge.top,
                index_badge.right - index_badge.left, index_badge.bottom - index_badge.top,
                number, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_cand, COL_TEXT, row.left + 40, row.top + 2, 440, 22,
                cand->text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        swprintf(sub, sizeof(sub) / sizeof(sub[0]), L"%ls  ·  %ls", cand->pinyin, cand->digits);
        ui_text(dc, app->f_cand_sub, COL_MUTED, row.left + 40, row.top + 21, 440, 15,
                sub, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        ui_kind_colors(cand->kind, &pill_bg, &pill_fg);
        ui_round_rect(dc, &pill, 12, pill_bg, pill_bg);
        ui_text(dc, app->f_pill, pill_fg, pill.left, pill.top, pill.right - pill.left,
                pill.bottom - pill.top, ui_kind_label(cand->kind),
                DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
}

static void ui_draw_keypad(HDC dc, UiApp *app) {
    RECT card = {700, 94, 1056, 700};
    RECT tips = {724, 564, 1032, 680};
    static const wchar_t *tip_lines[4] = {
        L"2–9 输入编码，1 / 0 仅作分隔",
        L"退格先删编码，编码为空时删文本",
        L"上屏首选提交第 1 个候选",
        L"点击候选直接上屏，预测随之更新"
    };
    int i;
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_section, COL_TEXT, 724, 110, 120, 28, L"九键输入",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 846, 114, 186, 22, L"2–9 输入 · 1/0 分隔",
            DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    for (i = 0; i < 12; ++i) {
        RECT r = app->key_rects[i];
        int primary = (i >= 1 && i <= 8);
        int hovered = (app->hover.type == HIT_KEY && app->hover.index == i);
        COLORREF fill = primary ? COL_CARD : RGB(242, 245, 250);
        COLORREF border = primary ? RGB(215, 225, 239) : RGB(222, 230, 240);
        COLORREF main_color = primary ? COL_TEXT : RGB(66, 82, 107);
        if (hovered) {
            fill = primary ? RGB(234, 242, 255) : RGB(231, 238, 249);
            border = primary ? RGB(143, 178, 255) : RGB(180, 197, 221);
        }
        ui_round_rect(dc, &r, 14, fill, border);
        if (i <= 8 || i == 10) {
            ui_text(dc, app->f_key_digit, main_color, r.left + 14, r.top + 7, r.right - r.left - 24,
                    44, KEY_LABELS[i], DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            ui_text(dc, app->f_key_sub, COL_MUTED, r.left + 15, r.top + 53, r.right - r.left - 24,
                    26, KEY_SUBLABELS[i], DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        } else {
            ui_text(dc, app->f_key_func, main_color, r.left + 4, r.top + 18, r.right - r.left - 8,
                    28, KEY_LABELS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            ui_text(dc, app->f_key_sub, COL_MUTED, r.left + 4, r.top + 48, r.right - r.left - 8,
                    24, KEY_SUBLABELS[i], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        }
    }
    ui_round_rect(dc, &tips, 12, COL_TIP, RGB(231, 237, 246));
    ui_text(dc, app->f_tip_title, COL_TEXT, 740, 570, 276, 22, L"使用提示",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    for (i = 0; i < 4; ++i) {
        ui_text(dc, app->f_tip, RGB(104, 117, 138), 740, 592 + i * 20, 276, 18,
                tip_lines[i], DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }
}

static void ui_draw_status(HDC dc, UiApp *app) {
    wchar_t context[400];
    swprintf(context, sizeof(context) / sizeof(context[0]),
             L"上下文：%ls  |  用户词 %d · 二元 %d",
             app->context_word[0] != L'\0' ? app->context_word : L"无",
             (int)app->stats.user_words, (int)app->stats.user_bigrams);
    ui_text(dc, app->f_notice, RGB(82, 98, 122), 28, 716, 570, 24, app->notice,
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_status, RGB(104, 117, 138), 606, 716, 446, 24, context,
            DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
}

static void ui_paint(UiApp *app, HDC target, int width, int height) {
    HDC mem = CreateCompatibleDC(target);
    /* 统一在 1080x760 逻辑画布上绘制，再按客户区尺寸整体缩放，
     * 这样在 125%/150% 等 DPI 下自定义绘制区域与原生 EDIT 仍严格对齐。 */
    HBITMAP bitmap = CreateCompatibleBitmap(target, UI_W, UI_H);
    HGDIOBJ old_bitmap;
    HBRUSH background;
    RECT full = {0, 0, UI_W, UI_H};
    int saved_stretch_mode;
    if (mem == NULL || bitmap == NULL) {
        if (mem != NULL) DeleteDC(mem);
        if (bitmap != NULL) DeleteObject(bitmap);
        return;
    }
    old_bitmap = SelectObject(mem, bitmap);
    background = CreateSolidBrush(COL_BG);
    FillRect(mem, &full, background);
    DeleteObject(background);
    ui_draw_header(mem, app);
    ui_draw_input_and_candidates(mem, app);
    ui_draw_keypad(mem, app);
    ui_draw_status(mem, app);
    saved_stretch_mode = SetStretchBltMode(target, HALFTONE);
    SetBrushOrgEx(target, 0, 0, NULL);
    StretchBlt(target, 0, 0, width, height, mem, 0, 0, UI_W, UI_H, SRCCOPY);
    SetStretchBltMode(target, saved_stretch_mode);
    SelectObject(mem, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(mem);
}

/* ---------- 输入框键盘子类化：Enter 提交首选、Esc 清空编码 ---------- */

static LRESULT CALLBACK ui_edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                              UINT_PTR subclass_id, DWORD_PTR ref_data) {
    UiApp *app = (UiApp *)ref_data;
    (void)subclass_id;
    if (msg == WM_KEYDOWN && app != NULL) {
        if (wParam == VK_RETURN) {
            ui_commit_first(app);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            ui_clear_code(app);
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

/* ---------- 自测：通过真实 WM_LBUTTONDOWN / WM_LBUTTONUP 命中测试驱动界面 ---------- */

static void ui_click_logical(UiApp *app, RECT r) {
    RECT cr;
    int cx = (r.left + r.right) / 2;
    int cy = (r.top + r.bottom) / 2;
    int px, py;
    LPARAM pos;
    GetClientRect(app->hwnd, &cr);
    px = ui_scale(cx, cr.right, UI_W);
    py = ui_scale(cy, cr.bottom, UI_H);
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    if (px >= cr.right) px = cr.right - 1;
    if (py >= cr.bottom) py = cr.bottom - 1;
    pos = MAKELPARAM(px, py);
    SendMessageW(app->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
    SendMessageW(app->hwnd, WM_LBUTTONUP, 0u, pos);
}

static void ui_click_key(UiApp *app, char digit_or_action) {
    int index;
    if (digit_or_action == 'B') index = 9;
    else if (digit_or_action == 'E') index = 11;
    else index = ui_key_index_for_digit(digit_or_action);
    if (index >= 0) ui_click_logical(app, app->key_rects[index]);
}

static void ui_selftest_run(UiApp *app) {
    FILE *fp = NULL;
    wchar_t buf[512];
    int checks = 0;
    int failures = 0;
    KillTimer(app->hwnd, UI_TIMER_SELFTEST);
    if (app->self_test_log[0] != L'\0') fp = _wfopen(app->self_test_log, L"w");
    if (fp == NULL) {
        app->exit_code = 1;
        app->self_test_done = 1;
        PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u);
        return;
    }
#define ST_CHECK(condition, label) do { \
    ++checks; \
    if (condition) { fprintf(fp, "PASS %s\n", label); } \
    else { ++failures; fprintf(fp, "FAIL %s\n", label); } \
} while (0)
    fprintf(fp, "pinyin9 GUI self-test (WM_LBUTTONDOWN hit-testing + engine)\n");
    GetClassNameW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"Edit") == 0, "input box is a native EDIT control");
    ST_CHECK(IsWindow(app->edit) && GetParent(app->edit) == app->hwnd, "EDIT control is a child of the main window");

    ui_click_key(app, '6'); ui_click_key(app, '4'); ui_click_key(app, '4');
    ui_click_key(app, '2'); ui_click_key(app, '6');
    ST_CHECK(strcmp(app->code, "64426") == 0, "nine-key clicks 64426 build code 64426");
    ST_CHECK(app->cand_count > 0 && wcscmp(app->cands[0].text, L"你好") == 0 &&
             app->cands[0].kind == PY9_CAND_EXACT, "64426 leads with exact 你好");
    ST_CHECK(app->cand_count > 1 && app->cands[1].kind == PY9_CAND_COMPLETION,
             "64426 also exposes a labelled completion candidate");

    ui_click_logical(app, app->cand_rects[0]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好") == 0, "clicking candidate row inserts 你好 into EDIT");
    ST_CHECK(app->code[0] == '\0', "candidate commit clears the code strip");
    ST_CHECK(app->cand_count > 0 && app->cands[0].kind == PY9_CAND_PREDICTION &&
             wcscmp(app->cands[0].text, L"吗") == 0, "after 你好, top prediction is 吗");
    ST_CHECK(wcscmp(app->context_word, L"你好") == 0, "context label tracks committed word");

    ui_click_key(app, '6'); ui_click_key(app, '2');
    ST_CHECK(strcmp(app->code, "62") == 0, "nine-key clicks 62 build code 62");
    ST_CHECK(app->cand_count > 0 && wcscmp(app->cands[0].text, L"吗") == 0 &&
             app->cands[0].kind == PY9_CAND_EXACT, "context boosts 吗 to first for 62");
    ST_CHECK(app->cand_count > 1 && wcscmp(app->cands[1].text, L"那") == 0,
             "exact alternative 那 remains available");
    ui_click_logical(app, app->cand_rects[0]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好吗") == 0, "second candidate commit appends 吗 to 你好");
    ST_CHECK(app->stats.user_words >= 2u && app->stats.user_bigrams >= 1u,
             "user model records words and a bigram");

    ui_click_key(app, '9'); ui_click_key(app, '4'); ui_click_key(app, '6'); ui_click_key(app, '6');
    ST_CHECK(strcmp(app->code, "9466") == 0, "nine-key clicks 9466 build code 9466");
    ST_CHECK(app->cand_count > 1 && wcscmp(app->cands[0].text, L"中") == 0 &&
             app->cands[0].kind == PY9_CAND_COMPLETION && wcscmp(app->cands[0].digits, L"94664") == 0,
             "9466 smart-completes 中 with target digits 94664");
    ST_CHECK(wcscmp(app->cands[1].text, L"中国") == 0 && app->cands[1].kind == PY9_CAND_COMPLETION,
             "9466 also smart-completes the whole word 中国");

    ui_click_key(app, 'B'); ui_click_key(app, 'B');
    ST_CHECK(strcmp(app->code, "94") == 0, "backspace removes two code digits");
    ui_click_key(app, '1');
    ST_CHECK(strcmp(app->code, "94'") == 0, "separator key 1 inserts apostrophe");
    ui_click_key(app, '0');
    ST_CHECK(strcmp(app->code, "94'") == 0, "separator keys do not stack duplicate apostrophes");
    ui_click_logical(app, app->clear_code_rect);
    ST_CHECK(app->code[0] == '\0' && app->cand_count > 0 &&
             app->cands[0].kind == PY9_CAND_PREDICTION, "clear-code returns to next-word predictions");

    ui_click_key(app, 'B');
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好") == 0, "backspace with empty code deletes the last input character");

    ui_click_logical(app, app->header_rects[0]);
    ST_CHECK(app->context_word[0] == L'\0' && app->stats.user_words >= 2u,
             "reset context keeps learned user words");
    ST_CHECK(app->cand_count > 0 && app->cands[0].kind == PY9_CAND_PREDICTION &&
             wcscmp(app->cands[0].text, L"你好") == 0, "after reset, predictions fall back to user/starter words");

    ui_click_logical(app, app->header_rects[1]);
    ST_CHECK(app->stats.user_words == 0u && app->stats.user_bigrams == 0u &&
             app->context_word[0] == L'\0', "clear-learning resets user words, bigrams and context");
    ST_CHECK(app->cand_count > 0 && app->cands[0].kind == PY9_CAND_PREDICTION &&
             wcscmp(app->cands[0].text, L"你好") == 0, "cold-start prediction is restored after clear-learning");

    SetWindowTextW(app->edit, L"手动输入测试");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"手动输入测试") == 0, "EDIT accepts direct text input");

    fprintf(fp, "\nSUMMARY checks=%d failures=%d\n", checks, failures);
    fclose(fp);
    app->self_test_done = 1;
    app->exit_code = failures == 0 ? 0 : 1;
    PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u);
#undef ST_CHECK
}

/* 生成文档预览：模拟“用户已上屏你好，随后继续输入 9466”的状态。 */
static int ui_prepare_showcase(UiApp *app) {
    static const wchar_t *seed = L"你好";
    char utf8[PY9_TEXT_CAP * 4];
    pinyin9_error_t err;
    if (!ui_wide_to_utf8(seed, utf8, (int)sizeof(utf8))) return -1;
    err = pinyin9_commit(app->engine, utf8);
    if (err != PY9_OK) return -1;
    SetWindowTextW(app->edit, seed);
    SendMessageW(app->edit, EM_SETSEL, 2, 2);
    ui_copy_w(app->context_word, PY9_TEXT_CAP, seed);
    strcpy(app->code, "9466");
    ui_refresh_stats(app);
    ui_refresh_query(app);
    ui_set_notice(app, L"示例：已上屏“你好”，继续输入 9466 查看智能补齐");
    return 0;
}

/* 离屏生成文档预览：不截取桌面，只把本程序自己的逻辑画布写成 24 位 BMP。 */
static int ui_save_preview_bmp(UiApp *app, const wchar_t *path) {
    const int w = UI_W;
    const int h = UI_H;
    int stride;
    size_t pixel_size;
    HDC screen = NULL;
    HDC mem = NULL;
    HBITMAP bmp = NULL;
    HGDIOBJ old_bmp = NULL;
    BITMAPINFO bmi;
    unsigned char *pixels = NULL;
    FILE *fp = NULL;
    BITMAPFILEHEADER bf;
    HFONT edit_font = NULL;
    wchar_t input[512];
    int ok = -1;
    input[0] = L'\0';
    screen = GetDC(NULL);
    mem = CreateCompatibleDC(screen);
    bmp = CreateCompatibleBitmap(screen, w, h);
    if (screen == NULL || mem == NULL || bmp == NULL) goto cleanup;
    old_bmp = SelectObject(mem, bmp);
    ui_paint(app, mem, w, h);
    GetWindowTextW(app->edit, input, (int)(sizeof(input) / sizeof(input[0])));
    edit_font = ui_make_font(-18, 400, L"Microsoft YaHei UI");
    if (edit_font != NULL) {
        if (input[0] != L'\0') {
            ui_text(mem, edit_font, COL_TEXT, 66, 168, 572, 42, input,
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        } else {
            ui_text(mem, edit_font, RGB(128, 139, 157), 66, 168, 572, 42,
                    L"在这里直接输入文字，或点击右侧九键开始演示…",
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        }
        DeleteObject(edit_font);
    }
    SelectObject(mem, old_bmp);
    old_bmp = NULL;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;
    stride = ((w * 3) + 3) & ~3;
    pixel_size = (size_t)stride * (size_t)h;
    pixels = (unsigned char *)malloc(pixel_size);
    if (pixels == NULL) goto cleanup;
    if (GetDIBits(screen, bmp, 0u, (UINT)h, pixels, &bmi, DIB_RGB_COLORS) == 0) goto cleanup;
    memset(&bf, 0, sizeof(bf));
    bf.bfType = 0x4D42u;
    bf.bfOffBits = (DWORD)(sizeof(bf) + sizeof(BITMAPINFOHEADER));
    bf.bfSize = bf.bfOffBits + (DWORD)pixel_size;
    fp = _wfopen(path, L"wb");
    if (fp == NULL) goto cleanup;
    if (fwrite(&bf, sizeof(bf), 1u, fp) != 1u) goto cleanup;
    if (fwrite(&bmi.bmiHeader, sizeof(BITMAPINFOHEADER), 1u, fp) != 1u) goto cleanup;
    if (fwrite(pixels, 1u, pixel_size, fp) != pixel_size) goto cleanup;
    ok = 0;
cleanup:
    if (fp != NULL) fclose(fp);
    free(pixels);
    if (old_bmp != NULL) SelectObject(mem, old_bmp);
    if (bmp != NULL) DeleteObject(bmp);
    if (mem != NULL) DeleteDC(mem);
    if (screen != NULL) ReleaseDC(NULL, screen);
    return ok;
}

/* ---------- 窗口过程与入口 ---------- */

static LRESULT CALLBACK ui_window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    UiApp *app = (UiApp *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
        app = (UiApp *)cs->lpCreateParams;
        app->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
        return TRUE;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT cr;
        if (app != NULL) {
            GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0 && app->engine != NULL) {
                ui_paint(app, dc, cr.right, cr.bottom);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {
        RECT cr;
        HDC dc = (HDC)wParam;
        if (app != NULL && dc != NULL) {
            GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0 && app->engine != NULL) {
                ui_paint(app, dc, cr.right, cr.bottom);
            }
        }
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if (app != NULL && (HWND)lParam == app->edit) {
            HDC dc = (HDC)wParam;
            SetTextColor(dc, COL_TEXT);
            SetBkColor(dc, COL_INPUT);
            return (LRESULT)app->edit_brush;
        }
        break;
    case WM_SIZE:
        if (app != NULL) {
            ui_update_edit_rect(app);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (app != NULL) {
            RECT cr;
            int px = (int)(short)LOWORD(lParam);
            int py = (int)(short)HIWORD(lParam);
            UiHit hit;
            GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) {
                hit = ui_hit_test(app, px * UI_W / cr.right, py * UI_H / cr.bottom);
                if (hit.type != app->hover.type || hit.index != app->hover.index) {
                    app->hover = hit;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            if (!app->mouse_tracking) {
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                tme.dwHoverTime = 0;
                TrackMouseEvent(&tme);
                app->mouse_tracking = 1;
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (app != NULL) {
            app->mouse_tracking = 0;
            app->hover.type = HIT_NONE;
            app->hover.index = -1;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (app != NULL && LOWORD(lParam) == HTCLIENT) {
            POINT p;
            RECT cr;
            UiHit hit = {HIT_NONE, -1};
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) {
                hit = ui_hit_test(app, p.x * UI_W / cr.right, p.y * UI_H / cr.bottom);
            }
            if (hit.type != HIT_NONE) {
                SetCursor(LoadCursorW(NULL, IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_LBUTTONDOWN:
        if (app != NULL) {
            RECT cr;
            int px = (int)(short)LOWORD(lParam);
            int py = (int)(short)HIWORD(lParam);
            UiHit hit;
            GetClientRect(hwnd, &cr);
            if (app->edit != NULL && !app->self_test) SetFocus(hwnd);
            if (cr.right <= 0 || cr.bottom <= 0) return 0;
            hit = ui_hit_test(app, px * UI_W / cr.right, py * UI_H / cr.bottom);
            switch (hit.type) {
            case HIT_KEY: ui_press_key(app, hit.index); break;
            case HIT_CANDIDATE: ui_select_candidate(app, hit.index); break;
            case HIT_HEADER_ACTION: ui_handle_header_action(app, hit.index); break;
            case HIT_CLEAR_TEXT: ui_clear_text(app); break;
            case HIT_CLEAR_CODE: ui_clear_code(app); break;
            default: break;
            }
        }
        return 0;
    case WM_LBUTTONUP:
        return 0;
    case WM_KEYDOWN:
        if (app != NULL) {
            if (wParam >= '0' && wParam <= '9') {
                char digit = (char)wParam;
                if (digit == '0' || digit == '1') ui_append_separator(app);
                else ui_append_digit(app, digit);
                return 0;
            }
            if (wParam >= VK_NUMPAD0 && wParam <= VK_NUMPAD9) {
                int num = (int)(wParam - VK_NUMPAD0);
                if (num == 0 || num == 1) ui_append_separator(app);
                else ui_append_digit(app, (char)('0' + num));
                return 0;
            }
            if (wParam == VK_BACK) { ui_backspace(app); return 0; }
            if (wParam == VK_RETURN) { ui_commit_first(app); return 0; }
            if (wParam == VK_ESCAPE) { ui_clear_code(app); return 0; }
        }
        break;
    case WM_TIMER:
        if (app != NULL && wParam == UI_TIMER_SELFTEST && app->self_test && !app->self_test_done) {
            ui_selftest_run(app);
            return 0;
        }
        break;
    case WM_DESTROY:
        if (app != NULL) {
            KillTimer(hwnd, UI_TIMER_SELFTEST);
            if (app->edit != NULL) {
                RemoveWindowSubclass(app->edit, ui_edit_subclass_proc, 1);
            }
            PostQuitMessage(app->exit_code);
        } else {
            PostQuitMessage(0);
        }
        return 0;
    case WM_NCDESTROY:
        if (app != NULL) {
            ui_destroy_fonts(app);
            if (app->edit_brush != NULL) { DeleteObject(app->edit_brush); app->edit_brush = NULL; }
            if (app->engine != NULL) { pinyin9_destroy(app->engine); app->engine = NULL; }
            app->edit = NULL;
            app->hwnd = NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static int ui_init(UiApp *app) {
    ui_init_layout(app);
    ui_create_fonts(app);
    app->edit_brush = CreateSolidBrush(COL_INPUT);
    app->edit = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_NOHIDESEL,
                                0, 0, 10, 10, app->hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (app->edit == NULL || app->edit_brush == NULL) return -1;
    SendMessageW(app->edit, WM_SETFONT, (WPARAM)app->f_edit, TRUE);
    SendMessageW(app->edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(0, 0));
    SendMessageW(app->edit, EM_SETLIMITTEXT, 4096u, 0);
    SendMessageW(app->edit, EM_SETCUEBANNER, TRUE,
                 (LPARAM)L"在这里直接输入文字，或点击右侧九键开始演示…");
    SetWindowSubclass(app->edit, ui_edit_subclass_proc, 1u, (DWORD_PTR)app);
    ui_update_edit_rect(app);
    ui_refresh_stats(app);
    ui_refresh_query(app);
    ui_set_notice(app, L"就绪：点击九键 2–9，或直接在上方输入文字");
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    UiApp app;
    WNDCLASSEXW wc;
    HWND hwnd;
    HDC screen_dc;
    int dpi;
    RECT wr;
    RECT wa;
    DWORD style;
    int i;
    int argc = 0;
    LPWSTR *argv = NULL;
    MSG msg;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;
    memset(&app, 0, sizeof(app));
    app.hover.type = HIT_NONE;
    app.hover.index = -1;
    app.exit_code = 0;

    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL) {
        for (i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--self-test") == 0) {
                if (i + 1 < argc) {
                    app.self_test = 1;
                    ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), argv[i + 1]);
                    ++i;
                }
            } else if (wcscmp(argv[i], L"--screenshot") == 0) {
                if (i + 1 < argc) {
                    app.screenshot = 1;
                    ui_copy_w(app.screenshot_path, sizeof(app.screenshot_path) / sizeof(app.screenshot_path[0]), argv[i + 1]);
                    ++i;
                }
            }
        }
        LocalFree(argv);
    }
    if (app.self_test && app.self_test_log[0] == L'\0') {
        ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), L"gui_selftest.log");
    }

    SetProcessDPIAware();
    screen_dc = GetDC(NULL);
    dpi = screen_dc != NULL ? GetDeviceCaps(screen_dc, LOGPIXELSX) : 96;
    if (screen_dc != NULL) ReleaseDC(NULL, screen_dc);
    if (dpi < 96) dpi = 96;
    app.dpi = dpi;
    app.engine = pinyin9_create();
    if (app.engine == NULL) {
        MessageBoxW(NULL, L"无法创建 pinyin9 引擎。", L"pinyin9", MB_ICONERROR | MB_OK);
        return 1;
    }
    pinyin9_query_options_init(&app.options);
    app.options.max_candidates = UI_QUERY_LIMIT;

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ui_window_proc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hIconSm = LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = UI_CLASS_NAME;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        pinyin9_destroy(app.engine);
        MessageBoxW(NULL, L"无法注册窗口类。", L"pinyin9", MB_ICONERROR | MB_OK);
        return 1;
    }

    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    wr.left = 0; wr.top = 0;
    wr.right = MulDiv(UI_W, dpi, 96);
    wr.bottom = MulDiv(UI_H, dpi, 96);
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    hwnd = CreateWindowExW(0, UI_CLASS_NAME, L"pinyin9 · 九宫格拼音输入演示测试", style,
                           CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                           NULL, NULL, hInstance, &app);
    if (hwnd == NULL) {
        pinyin9_destroy(app.engine);
        MessageBoxW(NULL, L"无法创建窗口。", L"pinyin9", MB_ICONERROR | MB_OK);
        return 1;
    }
    if (ui_init(&app) != 0) {
        MessageBoxW(hwnd, L"界面资源初始化失败。", L"pinyin9", MB_ICONERROR | MB_OK);
        DestroyWindow(hwnd);
        return 1;
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0u, &wa, 0u);
    SetWindowPos(hwnd, NULL,
                 wa.left + ((wa.right - wa.left) - (wr.right - wr.left)) / 2,
                 wa.top + ((wa.bottom - wa.top) - (wr.bottom - wr.top)) / 2,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (app.screenshot) {
        int saved;
        if (ui_prepare_showcase(&app) != 0) {
            DestroyWindow(hwnd);
            return 1;
        }
        saved = ui_save_preview_bmp(&app, app.screenshot_path);
        DestroyWindow(hwnd);
        return saved == 0 ? 0 : 1;
    }
    ShowWindow(hwnd, app.self_test ? SW_HIDE : SW_SHOW);
    UpdateWindow(hwnd);
    if (app.self_test) {
        SetTimer(hwnd, UI_TIMER_SELFTEST, 120u, NULL);
    } else {
        ui_focus_edit(&app);
    }

    while (GetMessageW(&msg, NULL, 0u, 0u) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return app.exit_code;
}
