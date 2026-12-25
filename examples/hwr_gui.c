/*
 * hwr 原生 Win32 手写演示程序（C11 + GDI）。
 * 功能：手写画布（鼠标/触控笔轨迹）、逐笔识别候选、候选上屏 EDIT、
 *       撤销/清空/重新识别/示例笔迹、--self-test 自动交互回归、--screenshot 离屏预览。
 * 构建：CMake 目标 hwr_gui（仅 Windows / UCRT64）。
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

#include "hwr.h"

#define UI_W 1160
#define UI_H 780
#define UI_MAX_CANDS 8
#define UI_QUERY_LIMIT 12
#define UI_CLASS_NAME L"HwrUiDemoWindow"
#define UI_TIMER_SELFTEST 1
#define UI_DRAW_MARGIN_X 46
#define UI_DRAW_MARGIN_Y 30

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
#define COL_PAD RGB(255, 255, 255)
#define COL_PAD_GUIDE RGB(232, 237, 246)
#define COL_INK RGB(24, 42, 82)

typedef hwr_point_t PadPoint;
typedef struct PadStroke { PadPoint pts[HWR_MAX_STROKE_POINTS]; int count; } PadStroke;

typedef struct UiCandidate {
    wchar_t text[HWR_TEXT_CAP];
    double score;
    double distance;
    int stroke_count;
    int matched_strokes;
    int complete;
} UiCandidate;

typedef enum UiHitType {
    HIT_NONE = 0, HIT_PAD, HIT_CANDIDATE, HIT_UNDO, HIT_CLEAR_PAD, HIT_RECOGNIZE,
    HIT_SAMPLE, HIT_CLEAR_TEXT
} UiHitType;

typedef struct UiHit { UiHitType type; int index; } UiHit;

typedef struct UiApp {
    hwr_engine_t *engine;
    HWND hwnd, edit;
    int dpi;
    hwr_options_t options;
    hwr_stats_t stats;

    PadStroke strokes[HWR_MAX_STROKES];
    int stroke_count;
    int drawing;
    int sample_index;

    RECT pad_rect, undo_rect, clear_pad_rect, recognize_rect, sample_rect;
    RECT clear_text_rect, cand_rects[UI_MAX_CANDS], edit_panel_rect;

    UiCandidate cands[UI_MAX_CANDS];
    int cand_count, total_count;
    double recognize_ms;
    wchar_t notice[512];

    HFONT f_brand, f_title, f_subtitle, f_section, f_button, f_cand, f_cand_info, f_pill;
    HFONT f_tip, f_tip_bold, f_status, f_notice, f_edit, f_pad_title;
    HBRUSH edit_brush;

    UiHit hover;
    int mouse_tracking;
    int self_test, self_test_done, exit_code;
    wchar_t self_test_log[1024];
    int screenshot;
    wchar_t screenshot_path[1024];
} UiApp;

static const char *const SAMPLE_CHARS[] = {"中", "国", "你", "好"};
#define SAMPLE_COUNT (sizeof(SAMPLE_CHARS) / sizeof(SAMPLE_CHARS[0]))

static void ui_copy_w(wchar_t *dst, size_t cap, const wchar_t *src) {
    if (cap == 0u) return;
    wcsncpy(dst, src, cap - 1u);
    dst[cap - 1u] = L'\0';
}

static BOOL ui_utf8_to_wide(const char *src, wchar_t *dst, int cap) {
    int needed;
    if (cap <= 0) return FALSE;
    needed = MultiByteToWideChar(CP_UTF8, 0u, src, -1, NULL, 0);
    if (needed <= 0 || needed > cap) { dst[0] = L'\0'; return FALSE; }
    MultiByteToWideChar(CP_UTF8, 0u, src, -1, dst, cap);
    dst[cap - 1] = L'\0';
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
    app->f_brand = ui_make_font(-26, 700, yahei);
    app->f_title = ui_make_font(-30, 700, segoe);
    app->f_subtitle = ui_make_font(-13, 400, yahei);
    app->f_section = ui_make_font(-17, 700, yahei);
    app->f_button = ui_make_font(-13, 500, yahei);
    app->f_cand = ui_make_font(-28, 700, yahei);
    app->f_cand_info = ui_make_font(-12, 400, yahei);
    app->f_pill = ui_make_font(-11, 600, yahei);
    app->f_tip = ui_make_font(-12, 400, yahei);
    app->f_tip_bold = ui_make_font(-12, 600, yahei);
    app->f_status = ui_make_font(-12, 400, yahei);
    app->f_notice = ui_make_font(-12, 500, yahei);
    app->f_pad_title = ui_make_font(-26, 500, yahei);
    app->f_edit = ui_make_font(-MulDiv(20, app->dpi, 96), 400, yahei);
}

static void ui_destroy_fonts(UiApp *app) {
    HFONT fonts[] = {app->f_brand, app->f_title, app->f_subtitle, app->f_section, app->f_button,
                     app->f_cand, app->f_cand_info, app->f_pill, app->f_tip, app->f_tip_bold,
                     app->f_status, app->f_notice, app->f_edit, app->f_pad_title};
    size_t i;
    for (i = 0; i < sizeof(fonts) / sizeof(fonts[0]); ++i) if (fonts[i] != NULL) DeleteObject(fonts[i]);
    memset(&app->f_brand, 0, sizeof(app->f_brand));
    app->f_title = app->f_subtitle = app->f_section = app->f_button = app->f_cand = NULL;
    app->f_cand_info = app->f_pill = app->f_tip = app->f_tip_bold = app->f_status = NULL;
    app->f_notice = app->f_edit = app->f_pad_title = NULL;
}

static void ui_set_rect(RECT *r, int left, int top, int right, int bottom) {
    r->left = left; r->top = top; r->right = right; r->bottom = bottom;
}

static void ui_init_layout(UiApp *app) {
    int i;
    ui_set_rect(&app->pad_rect, 48, 146, 652, 636);
    ui_set_rect(&app->undo_rect, 48, 660, 164, 704);
    ui_set_rect(&app->clear_pad_rect, 176, 660, 292, 704);
    ui_set_rect(&app->recognize_rect, 304, 660, 420, 704);
    ui_set_rect(&app->sample_rect, 432, 660, 560, 704);
    ui_set_rect(&app->clear_text_rect, 1004, 25, 1132, 61);
    ui_set_rect(&app->edit_panel_rect, 724, 624, 1112, 684);
    for (i = 0; i < UI_MAX_CANDS; ++i) {
        app->cand_rects[i].left = 724; app->cand_rects[i].top = 150 + i * 54;
        app->cand_rects[i].right = 1112; app->cand_rects[i].bottom = app->cand_rects[i].top + 48;
    }
    app->hover.type = HIT_NONE;
    app->hover.index = -1;
}

static void ui_update_edit_rect(UiApp *app) {
    RECT cr;
    int x, y, w, h;
    if (app->edit == NULL) return;
    GetClientRect(app->hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    x = ui_scale(736, cr.right, UI_W);
    y = ui_scale(633, cr.bottom, UI_H);
    w = ui_scale(364, cr.right, UI_W);
    h = ui_scale(42, cr.bottom, UI_H);
    MoveWindow(app->edit, x, y, w, h, TRUE);
}

static UiHit ui_hit_test(UiApp *app, int x, int y) {
    UiHit hit = {HIT_NONE, -1};
    int i;
    if (x >= app->pad_rect.left && x < app->pad_rect.right && y >= app->pad_rect.top && y < app->pad_rect.bottom) {
        hit.type = HIT_PAD; return hit;
    }
    for (i = 0; i < app->cand_count; ++i) {
        RECT r = app->cand_rects[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) { hit.type = HIT_CANDIDATE; hit.index = i; return hit; }
    }
    if (x >= app->undo_rect.left && x < app->undo_rect.right && y >= app->undo_rect.top && y < app->undo_rect.bottom) { hit.type = HIT_UNDO; return hit; }
    if (x >= app->clear_pad_rect.left && x < app->clear_pad_rect.right && y >= app->clear_pad_rect.top && y < app->clear_pad_rect.bottom) { hit.type = HIT_CLEAR_PAD; return hit; }
    if (x >= app->recognize_rect.left && x < app->recognize_rect.right && y >= app->recognize_rect.top && y < app->recognize_rect.bottom) { hit.type = HIT_RECOGNIZE; return hit; }
    if (x >= app->sample_rect.left && x < app->sample_rect.right && y >= app->sample_rect.top && y < app->sample_rect.bottom) { hit.type = HIT_SAMPLE; return hit; }
    if (x >= app->clear_text_rect.left && x < app->clear_text_rect.right && y >= app->clear_text_rect.top && y < app->clear_text_rect.bottom) { hit.type = HIT_CLEAR_TEXT; return hit; }
    return hit;
}

static void ui_recognize(UiApp *app) {
    hwr_stroke_t strokes[HWR_MAX_STROKES];
    hwr_candidates_t out = {NULL, 0u, 0u};
    hwr_error_t err;
    LARGE_INTEGER freq, t0, t1;
    int i, take;
    size_t s;
    app->cand_count = 0;
    app->total_count = 0;
    app->recognize_ms = 0.0;
    if (app->stroke_count <= 0) return;
    for (s = 0; s < (size_t)app->stroke_count; ++s) {
        strokes[s].points = app->strokes[s].pts;
        strokes[s].point_count = (size_t)app->strokes[s].count;
    }
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    err = hwr_recognize(app->engine, strokes, (size_t)app->stroke_count, &app->options, &out);
    QueryPerformanceCounter(&t1);
    app->recognize_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    if (err != HWR_OK) {
        ui_set_notice(app, L"识别失败，错误码 %d", (int)err);
        hwr_candidates_free(&out);
        return;
    }
    app->total_count = (int)out.count;
    take = out.count < (size_t)UI_MAX_CANDS ? (int)out.count : UI_MAX_CANDS;
    for (i = 0; i < take; ++i) {
        UiCandidate *dst = &app->cands[i];
        memset(dst, 0, sizeof(*dst));
        ui_utf8_to_wide(out.items[i].text, dst->text, HWR_TEXT_CAP);
        dst->score = out.items[i].score;
        dst->distance = out.items[i].distance;
        dst->stroke_count = (int)out.items[i].stroke_count;
        dst->matched_strokes = (int)out.items[i].matched_strokes;
        dst->complete = out.items[i].complete;
    }
    app->cand_count = take;
    hwr_candidates_free(&out);
}

static void ui_clear_pad(UiApp *app) {
    app->stroke_count = 0;
    app->drawing = 0;
    app->cand_count = 0;
    app->total_count = 0;
    app->recognize_ms = 0.0;
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_undo_stroke(UiApp *app) {
    if (app->drawing) return;
    if (app->stroke_count > 0) {
        --app->stroke_count;
        ui_recognize(app);
        ui_set_notice(app, L"已撤销一笔，当前 %d 笔", app->stroke_count);
    } else {
        ui_set_notice(app, L"没有可撤销的笔画");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static int ui_load_template(UiApp *app, const char *utf8_char) {
    hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS];
    size_t sc = 0u, s, j;
    int pad_w = app->pad_rect.right - app->pad_rect.left;
    int pad_h = app->pad_rect.bottom - app->pad_rect.top;
    if (hwr_template_strokes(app->engine, utf8_char, pts, (size_t)HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) return -1;
    if (sc == 0u || sc > HWR_MAX_STROKES) return -1;
    app->drawing = 0;
    app->stroke_count = (int)sc;
    for (s = 0; s < sc; ++s) {
        app->strokes[s].count = HWR_RESAMPLE_POINTS;
        for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
            app->strokes[s].pts[j].x = (float)(app->pad_rect.left + UI_DRAW_MARGIN_X + pts[s * HWR_RESAMPLE_POINTS + j].x * (double)(pad_w - 2 * UI_DRAW_MARGIN_X));
            app->strokes[s].pts[j].y = (float)(app->pad_rect.top + UI_DRAW_MARGIN_Y + pts[s * HWR_RESAMPLE_POINTS + j].y * (double)(pad_h - 2 * UI_DRAW_MARGIN_Y));
        }
    }
    ui_recognize(app);
    return 0;
}

static void ui_load_sample(UiApp *app) {
    const char *ch = SAMPLE_CHARS[app->sample_index % SAMPLE_COUNT];
    wchar_t wide[8];
    app->sample_index = (app->sample_index + 1) % (int)SAMPLE_COUNT;
    ui_utf8_to_wide(ch, wide, 8);
    if (ui_load_template(app, ch) == 0) {
        ui_set_notice(app, L"示例：已载入“%ls”的模板笔迹（%d 笔）", wide, app->stroke_count);
    } else {
        ui_set_notice(app, L"示例笔迹加载失败");
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_clear_text(UiApp *app) {
    SetWindowTextW(app->edit, L"");
    ui_focus_edit(app);
    ui_set_notice(app, L"已清空上屏文本");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_select_candidate(UiApp *app, int index) {
    if (index < 0 || index >= app->cand_count) return;
    SendMessageW(app->edit, EM_REPLACESEL, TRUE, (LPARAM)app->cands[index].text);
    SendMessageW(app->edit, EM_SCROLLCARET, 0, 0);
    ui_set_notice(app, L"已上屏：%ls（置信度 %.1f%%）", app->cands[index].text, app->cands[index].score * 100.0);
    ui_clear_pad(app);
    ui_focus_edit(app);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_commit_first(UiApp *app) {
    if (app->cand_count > 0) ui_select_candidate(app, 0);
    else { ui_set_notice(app, L"当前没有可上屏的候选"); InvalidateRect(app->hwnd, NULL, FALSE); }
}

static void ui_handle_button(UiApp *app, UiHitType type) {
    switch (type) {
    case HIT_UNDO: ui_undo_stroke(app); break;
    case HIT_CLEAR_PAD:
        if (app->stroke_count == 0 && !app->drawing) ui_set_notice(app, L"手写区已经是空的");
        else ui_set_notice(app, L"已清空手写区");
        ui_clear_pad(app); break;
    case HIT_RECOGNIZE:
        if (app->stroke_count == 0) { ui_set_notice(app, L"请先在左侧手写区书写"); InvalidateRect(app->hwnd, NULL, FALSE); }
        else { ui_recognize(app); ui_set_notice(app, L"已重新识别（%d 笔）", app->stroke_count); InvalidateRect(app->hwnd, NULL, FALSE); }
        break;
    case HIT_SAMPLE: ui_load_sample(app); break;
    case HIT_CLEAR_TEXT: ui_clear_text(app); break;
    default: break;
    }
}

static void ui_finish_stroke(UiApp *app, int release_capture) {
    if (!app->drawing) return;
    app->drawing = 0;
    if (release_capture && GetCapture() == app->hwnd) ReleaseCapture();
    if (app->stroke_count < HWR_MAX_STROKES && app->strokes[app->stroke_count].count > 0) {
        ++app->stroke_count;
        ui_recognize(app);
        if (app->cand_count > 0) ui_set_notice(app, L"已写 %d 笔 · 首选：%ls（%.1f%%）", app->stroke_count, app->cands[0].text, app->cands[0].score * 100.0);
        else ui_set_notice(app, L"已写 %d 笔 · 暂无候选", app->stroke_count);
    }
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_begin_stroke(UiApp *app, int x, int y) {
    PadStroke *stroke;
    if (app->stroke_count >= HWR_MAX_STROKES) {
        ui_set_notice(app, L"最多支持 %d 笔，请先上屏或清空", HWR_MAX_STROKES);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->drawing = 1;
    stroke = &app->strokes[app->stroke_count];
    stroke->count = 1;
    stroke->pts[0].x = (float)x; stroke->pts[0].y = (float)y;
    SetCapture(app->hwnd);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_extend_stroke(UiApp *app, int x, int y) {
    PadStroke *stroke;
    float dx, dy;
    if (!app->drawing || app->stroke_count >= HWR_MAX_STROKES) return;
    stroke = &app->strokes[app->stroke_count];
    if (stroke->count <= 0 || stroke->count >= HWR_MAX_STROKE_POINTS) return;
    dx = (float)x - stroke->pts[stroke->count - 1].x;
    dy = (float)y - stroke->pts[stroke->count - 1].y;
    if (dx * dx + dy * dy < 4.0f) return;
    stroke->pts[stroke->count].x = (float)x; stroke->pts[stroke->count].y = (float)y;
    ++stroke->count;
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- GDI 绘制 ---------- */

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

static void ui_text(HDC dc, HFONT font, COLORREF color, int x, int y, int w, int h, const wchar_t *text, UINT flags) {
    RECT r; HGDIOBJ old_font;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

static void ui_draw_button(HDC dc, UiApp *app, const RECT *r, const wchar_t *label, int hovered, int primary) {
    COLORREF fill = primary ? (hovered ? COL_ACCENT_DARK : COL_ACCENT) : (hovered ? COL_ACCENT_SOFT : COL_CARD);
    COLORREF border = primary ? COL_ACCENT : (hovered ? RGB(143, 178, 255) : RGB(220, 228, 240));
    COLORREF fg = primary ? RGB(255, 255, 255) : (hovered ? COL_ACCENT_DARK : RGB(66, 82, 107));
    ui_round_rect(dc, r, 10, fill, border);
    ui_text(dc, app->f_button, fg, r->left, r->top, r->right - r->left, r->bottom - r->top, label,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

static void ui_draw_strokes(HDC dc, const PadStroke *stroke) {
    int i;
    LOGBRUSH lb;
    HPEN pen; HGDIOBJ old_pen;
    POINT pts[HWR_MAX_STROKE_POINTS];
    if (stroke->count <= 0) return;
    lb.lbStyle = BS_SOLID; lb.lbColor = COL_INK; lb.lbHatch = 0;
    pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, 8, &lb, 0, NULL);
    if (pen == NULL) return;
    old_pen = SelectObject(dc, pen);
    for (i = 0; i < stroke->count; ++i) { pts[i].x = (LONG)stroke->pts[i].x; pts[i].y = (LONG)stroke->pts[i].y; }
    if (stroke->count == 1) {
        HBRUSH brush = CreateSolidBrush(COL_INK); HGDIOBJ old_b = SelectObject(dc, brush);
        Ellipse(dc, pts[0].x - 4, pts[0].y - 4, pts[0].x + 5, pts[0].y + 5);
        SelectObject(dc, old_b); DeleteObject(brush);
    } else {
        Polyline(dc, pts, stroke->count);
    }
    SelectObject(dc, old_pen); DeleteObject(pen);
}

static void ui_draw_pad(HDC dc, UiApp *app) {
    int i, x0 = app->pad_rect.left, y0 = app->pad_rect.top, x1 = app->pad_rect.right, y1 = app->pad_rect.bottom;
    int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    HPEN guide; HGDIOBJ old_pen;
    ui_round_rect(dc, &app->pad_rect, 14, COL_PAD, RGB(210, 222, 240));
    guide = CreatePen(PS_DOT, 1, COL_PAD_GUIDE);
    old_pen = SelectObject(dc, guide);
    MoveToEx(dc, cx, y0 + 8, NULL); LineTo(dc, cx, y1 - 8);
    MoveToEx(dc, x0 + 8, cy, NULL); LineTo(dc, x1 - 8, cy);
    SelectObject(dc, old_pen); DeleteObject(guide);
    if (app->stroke_count == 0 && !app->drawing) {
        ui_text(dc, app->f_pad_title, RGB(154, 166, 186), x0, cy - 48, x1 - x0, 44, L"在这里书写汉字",
                DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, RGB(154, 166, 186), x0, cy + 4, x1 - x0, 24, L"按住鼠标（或触控笔）逐笔书写，抬笔后自动识别",
                DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }
    for (i = 0; i < app->stroke_count && i < HWR_MAX_STROKES; ++i) ui_draw_strokes(dc, &app->strokes[i]);
    if (app->drawing && app->stroke_count < HWR_MAX_STROKES) ui_draw_strokes(dc, &app->strokes[app->stroke_count]);
}

static void ui_draw_header(HDC dc, UiApp *app) {
    RECT badge = {28, 24, 76, 68};
    ui_round_rect(dc, &badge, 14, COL_ACCENT, COL_ACCENT);
    ui_text(dc, app->f_brand, RGB(255, 255, 255), 28, 24, 48, 44, L"手", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_title, COL_TEXT, 88, 14, 420, 42, L"hwr · 手写输入", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_subtitle, COL_MUTED, 90, 54, 820, 22,
            L"离线手写单字识别 · PP-OCRv6 模型 · ONNX Runtime 本地推理", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_draw_button(dc, app, &app->clear_text_rect, L"清空文本", app->hover.type == HIT_CLEAR_TEXT, 0);
}

static void ui_draw_left(HDC dc, UiApp *app) {
    RECT card = {24, 94, 676, 724};
    wchar_t status[256];
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_section, COL_TEXT, 48, 108, 120, 28, L"手写区", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 150, 112, 500, 22, L"逐笔书写，不要求标准笔顺；抬笔自动识别，可随时撤销或清空",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_draw_pad(dc, app);
    if (app->stroke_count == 0) ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"已写 0 笔 · 等待书写");
    else swprintf(status, sizeof(status) / sizeof(status[0]), L"已写 %d 笔 · 识别 %.2f ms · 候选 %d 个", app->stroke_count, app->recognize_ms, app->total_count);
    ui_text(dc, app->f_status, RGB(82, 98, 122), 48, 640, 420, 20, status, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 420, 640, 232, 20, L"Enter 上屏首选 · Esc 清空手写", DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    ui_draw_button(dc, app, &app->undo_rect, L"撤销一笔", app->hover.type == HIT_UNDO, 0);
    ui_draw_button(dc, app, &app->clear_pad_rect, L"清空手写", app->hover.type == HIT_CLEAR_PAD, 0);
    ui_draw_button(dc, app, &app->recognize_rect, L"重新识别", app->hover.type == HIT_RECOGNIZE, 0);
    ui_draw_button(dc, app, &app->sample_rect, L"示例笔迹", app->hover.type == HIT_SAMPLE, 0);
}

static void ui_draw_right(HDC dc, UiApp *app) {
    RECT card = {700, 94, 1136, 724};
    wchar_t note[128];
    int i;
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_section, COL_TEXT, 724, 108, 120, 28, L"识别候选", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    if (app->cand_count > 0) {
        swprintf(note, sizeof(note) / sizeof(note[0]), L"显示 %d / %d 个 · 点击上屏", app->cand_count, app->total_count);
        ui_text(dc, app->f_tip, COL_MUTED, 880, 112, 232, 22, note, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    } else {
        ui_text(dc, app->f_tip, COL_MUTED, 880, 112, 232, 22, L"按置信度从高到低", DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    }
    if (app->cand_count == 0) {
        ui_text(dc, app->f_tip, COL_MUTED, 724, 150, 388, 420,
                L"在左侧书写后，这里会按置信度显示候选汉字。\n\n每写一笔都会重新识别，\n可随时撤销一笔或清空重写。",
                DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }
    for (i = 0; i < app->cand_count; ++i) {
        RECT row = app->cand_rects[i];
        RECT badge = {row.left + 12, row.top + 9, row.left + 42, row.top + 39};
        UiCandidate *c = &app->cands[i];
        wchar_t number[8], info[160];
        int hovered = (app->hover.type == HIT_CANDIDATE && app->hover.index == i);
        ui_round_rect(dc, &row, 11, hovered ? RGB(236, 244, 255) : COL_ROW, hovered ? RGB(157, 187, 255) : COL_ROW_BORDER);
        ui_round_rect(dc, &badge, 8, COL_ACCENT_SOFT, RGB(223, 233, 255));
        swprintf(number, sizeof(number) / sizeof(number[0]), L"%d", i + 1);
        ui_text(dc, app->f_pill, COL_ACCENT_DARK, badge.left, badge.top, badge.right - badge.left, badge.bottom - badge.top, number, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_cand, COL_TEXT, row.left + 54, row.top + 2, 70, 44, c->text, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        swprintf(info, sizeof(info) / sizeof(info[0]), L"置信度 %.1f%%", c->score * 100.0);
        ui_text(dc, app->f_cand_info, i == 0 ? COL_TEXT : COL_MUTED, row.left + 128, row.top + 5, 260, 20, info, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        if (c->stroke_count > 0) swprintf(info, sizeof(info) / sizeof(info[0]), L"已写 %d 笔 · 模板 %d 笔", c->matched_strokes, c->stroke_count);
        else swprintf(info, sizeof(info) / sizeof(info[0]), L"已写 %d 笔 · 模板库未收录", c->matched_strokes);
        ui_text(dc, app->f_cand_info, COL_MUTED, row.left + 128, row.top + 24, 260, 18, info, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }
    ui_text(dc, app->f_tip_bold, COL_TEXT, 724, 594, 160, 22, L"已上屏文本"
, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 820, 594, 292, 22, L"点击候选或按 Enter 上屏首选", DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    ui_round_rect(dc, &app->edit_panel_rect, 12, COL_INPUT, RGB(218, 226, 238));
    ui_text(dc, app->f_tip, COL_MUTED, 724, 690, 388, 20, L"每上屏一个字后手写区自动清空，可继续写下一个字", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
}

static void ui_draw_status(HDC dc, UiApp *app) {
    wchar_t right[256];
    swprintf(right, sizeof(right) / sizeof(right[0]), L"模板 %d 字 · %d 笔 · 最多 %d 笔/字",
             (int)app->stats.templates, (int)app->stats.total_strokes, HWR_MAX_STROKES);
    ui_text(dc, app->f_notice, RGB(82, 98, 122), 28, 734, 700, 24, app->notice, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_status, RGB(104, 117, 138), 740, 734, 392, 24, right, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
}

static void ui_paint(UiApp *app, HDC target, int width, int height) {
    HDC mem = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, UI_W, UI_H);
    HGDIOBJ old_bitmap; HBRUSH background; RECT full = {0, 0, UI_W, UI_H}; int saved_mode;
    if (mem == NULL || bitmap == NULL) { if (mem != NULL) DeleteDC(mem); if (bitmap != NULL) DeleteObject(bitmap); return; }
    old_bitmap = SelectObject(mem, bitmap);
    background = CreateSolidBrush(COL_BG); FillRect(mem, &full, background); DeleteObject(background);
    ui_draw_header(mem, app); ui_draw_left(mem, app); ui_draw_right(mem, app); ui_draw_status(mem, app);
    saved_mode = SetStretchBltMode(target, HALFTONE); SetBrushOrgEx(target, 0, 0, NULL);
    StretchBlt(target, 0, 0, width, height, mem, 0, 0, UI_W, UI_H, SRCCOPY);
    SetStretchBltMode(target, saved_mode);
    SelectObject(mem, old_bitmap); DeleteObject(bitmap); DeleteDC(mem);
}

static LRESULT CALLBACK ui_edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref) {
    UiApp *app = (UiApp *)ref; (void)id;
    if (msg == WM_KEYDOWN && app != NULL) {
        if (wParam == VK_RETURN) { ui_commit_first(app); return 0; }
        if (wParam == VK_ESCAPE) { ui_clear_pad(app); ui_set_notice(app, L"已清空手写区"); InvalidateRect(app->hwnd, NULL, FALSE); return 0; }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

/* ---------- 自测：向真实窗口发送鼠标消息，走命中测试与绘制/识别全链路 ---------- */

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
    RECT cr; int pad_w = app->pad_rect.right - app->pad_rect.left, pad_h = app->pad_rect.bottom - app->pad_rect.top;
    GetClientRect(app->hwnd, &cr);
    if (hwr_template_strokes(app->engine, utf8_char, pts, (size_t)HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc) != HWR_OK) return;
    for (s = 0; s < sc; ++s) {
        for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
            int lx = app->pad_rect.left + UI_DRAW_MARGIN_X + (int)(pts[s * HWR_RESAMPLE_POINTS + j].x * (double)(pad_w - 2 * UI_DRAW_MARGIN_X));
            int ly = app->pad_rect.top + UI_DRAW_MARGIN_Y + (int)(pts[s * HWR_RESAMPLE_POINTS + j].y * (double)(pad_h - 2 * UI_DRAW_MARGIN_Y));
            LPARAM pos = MAKELPARAM(ui_scale(lx, cr.right, UI_W), ui_scale(ly, cr.bottom, UI_H));
            if (j == 0u) SendMessageW(app->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
            else SendMessageW(app->hwnd, WM_MOUSEMOVE, MK_LBUTTON, pos);
            if (j == HWR_RESAMPLE_POINTS - 1u) SendMessageW(app->hwnd, WM_LBUTTONUP, 0u, pos);
        }
    }
}

static int ui_candidate_index(UiApp *app, const char *utf8_text) {
    wchar_t wide[HWR_TEXT_CAP]; int i;
    ui_utf8_to_wide(utf8_text, wide, HWR_TEXT_CAP);
    for (i = 0; i < app->cand_count; ++i) if (wcscmp(app->cands[i].text, wide) == 0) return i;
    return -1;
}

static void ui_selftest_run(UiApp *app) {
    FILE *fp = NULL; wchar_t buf[512]; int checks = 0, failures = 0, idx;
    KillTimer(app->hwnd, UI_TIMER_SELFTEST);
    if (app->self_test_log[0] != L'\0') fp = _wfopen(app->self_test_log, L"w");
    if (fp == NULL) { app->exit_code = 1; app->self_test_done = 1; PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u); return; }
#define ST_CHECK(condition, label) do { ++checks; if (condition) fprintf(fp, "PASS %s\n", label); else { ++failures; fprintf(fp, "FAIL %s\n", label); } } while (0)
    fprintf(fp, "hwr GUI self-test (WM_LBUTTONDOWN/MOUSEMOVE/LBUTTONUP strokes + engine)\n");
    GetClassNameW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"Edit") == 0, "input box is a native EDIT control");
    ST_CHECK(IsWindow(app->edit) && GetParent(app->edit) == app->hwnd, "EDIT control is a child of the main window");

    ui_draw_template_via_mouse(app, "中");
    ST_CHECK(app->stroke_count == 4, "mouse drawing of 中 produces 4 strokes");
    ST_CHECK(app->cand_count > 0 && wcscmp(app->cands[0].text, L"中") == 0 && app->cands[0].complete == 1 &&
             app->cands[0].stroke_count == 4, "drawing 中 leads with complete 中 (4/4 strokes)");
    ST_CHECK(app->cands[0].score > 0.9, "exact stroke template scores above 0.9 confidence");
    ui_click_logical(app, app->cand_rects[0]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"中") == 0, "clicking first candidate inserts 中 into EDIT");
    ST_CHECK(app->stroke_count == 0 && app->cand_count == 0, "candidate commit clears pad and candidates");

    ui_draw_template_via_mouse(app, "国");
    ST_CHECK(app->stroke_count == 8, "mouse drawing of 国 produces 8 strokes");
    ST_CHECK(app->cand_count > 0 && wcscmp(app->cands[0].text, L"国") == 0 && app->cands[0].complete == 1,
             "drawing 国 leads with complete 国");
    ui_click_logical(app, app->cand_rects[0]);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"中国") == 0, "second candidate commit appends 国 after 中 in EDIT");

    /* partial strokes: first two strokes of 中 */
    {
        hwr_point_t pts[HWR_MAX_STROKES * HWR_RESAMPLE_POINTS]; size_t sc = 0u, s, j; RECT cr;
        int pad_w = app->pad_rect.right - app->pad_rect.left, pad_h = app->pad_rect.bottom - app->pad_rect.top;
        GetClientRect(app->hwnd, &cr);
        hwr_template_strokes(app->engine, "中", pts, (size_t)HWR_MAX_STROKES * HWR_RESAMPLE_POINTS, &sc);
        for (s = 0; s < 2u; ++s) {
            for (j = 0; j < HWR_RESAMPLE_POINTS; ++j) {
                int lx = app->pad_rect.left + UI_DRAW_MARGIN_X + (int)(pts[s * HWR_RESAMPLE_POINTS + j].x * (double)(pad_w - 2 * UI_DRAW_MARGIN_X));
                int ly = app->pad_rect.top + UI_DRAW_MARGIN_Y + (int)(pts[s * HWR_RESAMPLE_POINTS + j].y * (double)(pad_h - 2 * UI_DRAW_MARGIN_Y));
                LPARAM pos = MAKELPARAM(ui_scale(lx, cr.right, UI_W), ui_scale(ly, cr.bottom, UI_H));
                if (j == 0u) SendMessageW(app->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
                else SendMessageW(app->hwnd, WM_MOUSEMOVE, MK_LBUTTON, pos);
                if (j == HWR_RESAMPLE_POINTS - 1u) SendMessageW(app->hwnd, WM_LBUTTONUP, 0u, pos);
            }
        }
    }
    ST_CHECK(app->stroke_count == 2, "two partial strokes are recorded");
    ST_CHECK(app->cand_count > 0 && app->cands[0].matched_strokes == 2, "partial recognition matches 2 input strokes");
    idx = ui_candidate_index(app, "口");
    ST_CHECK(idx >= 0 && app->cands[0].complete == 0 && app->cands[0].stroke_count == 3 && wcscmp(app->cands[0].text, L"口") == 0,
             "after 2 strokes of 中, partial shape leads with 口 (2 input strokes, 3-stroke template)");
    ui_click_logical(app, app->undo_rect);
    ST_CHECK(app->stroke_count == 1 && app->cand_count > 0, "undo removes one stroke and re-recognizes");
    ui_click_logical(app, app->clear_pad_rect);
    ST_CHECK(app->stroke_count == 0 && app->cand_count == 0, "clear button empties pad and candidates");

    ui_click_logical(app, app->sample_rect);
    ST_CHECK(app->stroke_count == 4 && app->cand_count > 0 && wcscmp(app->cands[0].text, L"中") == 0 && app->cands[0].complete == 1,
             "sample button loads template strokes for 中 and recognizes it");
    ui_click_logical(app, app->clear_pad_rect);
    ui_click_logical(app, app->sample_rect);
    ST_CHECK(app->stroke_count == 8 && app->cand_count > 0 && wcscmp(app->cands[0].text, L"国") == 0,
             "second sample click loads 国 and recognizes it");
    ui_click_logical(app, app->recognize_rect);
    ST_CHECK(app->cand_count > 0 && wcscmp(app->cands[0].text, L"国") == 0, "recognize button re-runs recognition");

    ui_click_logical(app, app->clear_text_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(buf[0] == L'\0', "clear-text button empties EDIT without touching the pad");
    ST_CHECK(app->stroke_count == 8, "clear-text leaves current handwriting intact");

    ui_click_logical(app, app->clear_pad_rect);
    ui_click_logical(app, app->undo_rect);
    ST_CHECK(app->stroke_count == 0, "undo on empty pad is harmless");

    SetWindowTextW(app->edit, L"手动输入测试");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"手动输入测试") == 0, "EDIT accepts direct text input");

    fprintf(fp, "\nSUMMARY checks=%d failures=%d\n", checks, failures);
    fclose(fp);
    app->self_test_done = 1; app->exit_code = failures == 0 ? 0 : 1;
    PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u);
#undef ST_CHECK
}

static int ui_prepare_showcase(UiApp *app) {
    app->sample_index = 0;
    if (ui_load_template(app, "国") != 0) return -1;
    ui_set_notice(app, L"示例：已载入“国”的模板笔迹（8 笔），识别首选“国”");
    return 0;
}

/* 离屏生成文档预览：不截取桌面，只把本程序自己的逻辑画布写成 24 位 BMP。 */
static int ui_save_preview_bmp(UiApp *app, const wchar_t *path) {
    const int w = UI_W, h = UI_H;
    int stride; size_t pixel_size; HDC screen = NULL, mem = NULL; HBITMAP bmp = NULL; HGDIOBJ old_bmp = NULL;
    BITMAPINFO bmi; unsigned char *pixels = NULL; FILE *fp = NULL; BITMAPFILEHEADER bf;
    HFONT edit_font = NULL; wchar_t input[512]; int ok = -1;
    input[0] = L'\0';
    screen = GetDC(NULL); mem = CreateCompatibleDC(screen); bmp = CreateCompatibleBitmap(screen, w, h);
    if (screen == NULL || mem == NULL || bmp == NULL) goto cleanup;
    old_bmp = SelectObject(mem, bmp);
    ui_paint(app, mem, w, h);
    GetWindowTextW(app->edit, input, (int)(sizeof(input) / sizeof(input[0])));
    edit_font = ui_make_font(-20, 400, L"Microsoft YaHei UI");
    if (edit_font != NULL) {
        if (input[0] != L'\0') ui_text(mem, edit_font, COL_TEXT, 740, 633, 356, 42, input, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        else ui_text(mem, edit_font, RGB(128, 139, 157), 740, 633, 356, 42, L"上屏的汉字会显示在这里…", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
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
        app = (UiApp *)cs->lpCreateParams; app->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
        return TRUE;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); RECT cr;
        if (app != NULL) { GetClientRect(hwnd, &cr); if (cr.right > 0 && cr.bottom > 0 && app->engine != NULL) ui_paint(app, dc, cr.right, cr.bottom); }
        EndPaint(hwnd, &ps); return 0;
    }
    case WM_PRINTCLIENT: {
        RECT cr; HDC dc = (HDC)wParam;
        if (app != NULL && dc != NULL) { GetClientRect(hwnd, &cr); if (cr.right > 0 && cr.bottom > 0 && app->engine != NULL) ui_paint(app, dc, cr.right, cr.bottom); }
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
                if (app->drawing) { ui_extend_stroke(app, lx, ly); return 0; }
                hit = ui_hit_test(app, lx, ly);
                if (hit.type != app->hover.type || hit.index != app->hover.index) { app->hover = hit; InvalidateRect(hwnd, NULL, FALSE); }
            }
            if (!app->mouse_tracking) { TRACKMOUSEEVENT tme; tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd; tme.dwHoverTime = 0; TrackMouseEvent(&tme); app->mouse_tracking = 1; }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (app != NULL && !app->drawing) { app->mouse_tracking = 0; app->hover.type = HIT_NONE; app->hover.index = -1; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_SETCURSOR:
        if (app != NULL && LOWORD(lParam) == HTCLIENT) {
            POINT p; RECT cr; UiHit hit = {HIT_NONE, -1}; GetCursorPos(&p); ScreenToClient(hwnd, &p); GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) hit = ui_hit_test(app, p.x * UI_W / cr.right, p.y * UI_H / cr.bottom);
            if (hit.type != HIT_NONE) { SetCursor(LoadCursorW(NULL, hit.type == HIT_PAD ? IDC_CROSS : IDC_HAND)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN:
        if (app != NULL) {
            RECT cr; int px = (int)(short)LOWORD(lParam), py = (int)(short)HIWORD(lParam), lx, ly; UiHit hit;
            GetClientRect(hwnd, &cr);
            if (app->edit != NULL && !app->self_test) SetFocus(hwnd);
            if (cr.right <= 0 || cr.bottom <= 0) return 0;
            lx = px * UI_W / cr.right; ly = py * UI_H / cr.bottom;
            hit = ui_hit_test(app, lx, ly);
            if (hit.type == HIT_PAD) ui_begin_stroke(app, lx, ly);
            else if (hit.type == HIT_CANDIDATE) ui_select_candidate(app, hit.index);
            else ui_handle_button(app, hit.type);
        }
        return 0;
    case WM_LBUTTONUP:
        if (app != NULL) ui_finish_stroke(app, 1);
        return 0;
    case WM_CAPTURECHANGED:
        if (app != NULL && app->drawing) ui_finish_stroke(app, 0);
        return 0;
    case WM_KEYDOWN:
        if (app != NULL) {
            if (wParam == VK_BACK) { ui_undo_stroke(app); return 0; }
            if (wParam == VK_RETURN) { ui_commit_first(app); return 0; }
            if (wParam == VK_ESCAPE) { ui_clear_pad(app); ui_set_notice(app, L"已清空手写区"); InvalidateRect(hwnd, NULL, FALSE); return 0; }
        }
        break;
    case WM_TIMER:
        if (app != NULL && wParam == UI_TIMER_SELFTEST && app->self_test && !app->self_test_done) { ui_selftest_run(app); return 0; }
        break;
    case WM_DESTROY:
        if (app != NULL) { KillTimer(hwnd, UI_TIMER_SELFTEST); if (app->edit != NULL) RemoveWindowSubclass(app->edit, ui_edit_subclass_proc, 1); PostQuitMessage(app->exit_code); }
        else PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        if (app != NULL) { ui_destroy_fonts(app); if (app->edit_brush != NULL) { DeleteObject(app->edit_brush); app->edit_brush = NULL; } if (app->engine != NULL) { hwr_destroy(app->engine); app->engine = NULL; } app->edit = NULL; app->hwnd = NULL; SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static int ui_init(UiApp *app) {
    ui_init_layout(app); ui_create_fonts(app);
    app->edit_brush = CreateSolidBrush(COL_INPUT);
    app->edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_NOHIDESEL, 0, 0, 10, 10, app->hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (app->edit == NULL || app->edit_brush == NULL) return -1;
    SendMessageW(app->edit, WM_SETFONT, (WPARAM)app->f_edit, TRUE);
    SendMessageW(app->edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(0, 0));
    SendMessageW(app->edit, EM_SETLIMITTEXT, 4096u, 0);
    SendMessageW(app->edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"上屏的汉字会显示在这里…");
    SetWindowSubclass(app->edit, ui_edit_subclass_proc, 1u, (DWORD_PTR)app);
    ui_update_edit_rect(app);
    hwr_get_stats(app->engine, &app->stats);
    ui_set_notice(app, L"就绪：在左侧手写区书写汉字，或点击“示例笔迹”");
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    UiApp app; WNDCLASSEXW wc; HWND hwnd; HDC screen_dc; int dpi, i, argc = 0; RECT wr, wa; DWORD style; LPWSTR *argv = NULL; MSG msg;
    (void)hPrevInstance; (void)lpCmdLine; (void)nCmdShow;
    memset(&app, 0, sizeof(app)); app.hover.type = HIT_NONE; app.hover.index = -1; app.exit_code = 0;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL) {
        for (i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--self-test") == 0) { if (i + 1 < argc) { app.self_test = 1; ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), argv[i + 1]); ++i; } }
            else if (wcscmp(argv[i], L"--screenshot") == 0) { if (i + 1 < argc) { app.screenshot = 1; ui_copy_w(app.screenshot_path, sizeof(app.screenshot_path) / sizeof(app.screenshot_path[0]), argv[i + 1]); ++i; } }
        }
        LocalFree(argv);
    }
    if (app.self_test && app.self_test_log[0] == L'\0') ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), L"hwr_gui_selftest.log");
    SetProcessDPIAware();
    screen_dc = GetDC(NULL); dpi = screen_dc != NULL ? GetDeviceCaps(screen_dc, LOGPIXELSX) : 96; if (screen_dc != NULL) ReleaseDC(NULL, screen_dc); if (dpi < 96) dpi = 96; app.dpi = dpi;
    app.engine = hwr_create();
    if (app.engine == NULL) { MessageBoxW(NULL, L"无法创建 hwr 引擎。\n请确认 onnxruntime.dll 与 models\\ppocrv6 模型文件位于程序目录。", L"hwr", MB_ICONERROR | MB_OK); return 1; }
    hwr_options_init(&app.options); app.options.max_candidates = UI_QUERY_LIMIT;
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.style = CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = ui_window_proc; wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION); wc.hIconSm = LoadIconW(NULL, IDI_APPLICATION); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = UI_CLASS_NAME;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { hwr_destroy(app.engine); MessageBoxW(NULL, L"无法注册窗口类。", L"hwr", MB_ICONERROR | MB_OK); return 1; }
    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    wr.left = 0; wr.top = 0; wr.right = MulDiv(UI_W, dpi, 96); wr.bottom = MulDiv(UI_H, dpi, 96); AdjustWindowRectEx(&wr, style, FALSE, 0);
    hwnd = CreateWindowExW(0, UI_CLASS_NAME, L"hwr · 离线手写输入演示测试", style, CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top, NULL, NULL, hInstance, &app);
    if (hwnd == NULL) { hwr_destroy(app.engine); MessageBoxW(NULL, L"无法创建窗口。", L"hwr", MB_ICONERROR | MB_OK); return 1; }
    if (ui_init(&app) != 0) { MessageBoxW(hwnd, L"界面资源初始化失败。", L"hwr", MB_ICONERROR | MB_OK); DestroyWindow(hwnd); return 1; }
    SystemParametersInfoW(SPI_GETWORKAREA, 0u, &wa, 0u);
    SetWindowPos(hwnd, NULL, wa.left + ((wa.right - wa.left) - (wr.right - wr.left)) / 2, wa.top + ((wa.bottom - wa.top) - (wr.bottom - wr.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (app.screenshot) { int saved; if (ui_prepare_showcase(&app) != 0) { DestroyWindow(hwnd); return 1; } saved = ui_save_preview_bmp(&app, app.screenshot_path); DestroyWindow(hwnd); return saved == 0 ? 0 : 1; }
    ShowWindow(hwnd, app.self_test ? SW_HIDE : SW_SHOW); UpdateWindow(hwnd);
    if (app.self_test) SetTimer(hwnd, UI_TIMER_SELFTEST, 120u, NULL); else ui_focus_edit(&app);
    while (GetMessageW(&msg, NULL, 0u, 0u) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return app.exit_code;
}
