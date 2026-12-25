/*
 * asr 原生 Win32 语音输入演示程序（C11 + GDI + WinMM waveIn）。
 * 功能：麦克风录音（16 kHz 单声道）、离线语音识别（whisper.cpp + Whisper small q5_1）、
 *       识别结果显示与上屏到 EDIT、示例语音（仓库自带 WAV）、重新识别、
 *       --self-test 自动交互回归、--screenshot 离屏预览。
 * 构建：CMake 目标 asr_gui（仅 Windows / UCRT64）。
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

#include "asr.h"
#include "asr_mic.h"

#define UI_W 1160
#define UI_H 780
#define UI_CLASS_NAME L"AsrUiDemoWindow"
#define UI_TIMER_SELFTEST 1
#define UI_TIMER_RECORD 2
#define UI_RECORD_TIMER_MS 50
#define UI_LEVELS 48
#define UI_SAMPLE_COUNT 3

#ifndef ASR_DEFAULT_AUDIO_DIR
#define ASR_DEFAULT_AUDIO_DIR "audio"
#endif

#define COL_BG RGB(242, 247, 246)
#define COL_CARD RGB(255, 255, 255)
#define COL_TEXT RGB(19, 35, 38)
#define COL_MUTED RGB(94, 114, 117)
#define COL_BORDER RGB(220, 234, 231)
#define COL_ACCENT RGB(13, 148, 136)
#define COL_ACCENT_DARK RGB(15, 118, 110)
#define COL_ACCENT_SOFT RGB(224, 245, 241)
#define COL_ACCENT_LIGHT RGB(153, 214, 205)
#define COL_RECORD RGB(219, 68, 55)
#define COL_RECORD_DARK RGB(185, 48, 38)
#define COL_RECORD_SOFT RGB(255, 230, 226)
#define COL_INPUT RGB(247, 250, 249)
#define COL_INPUT_BORDER RGB(213, 228, 224)
#define COL_DISABLED RGB(235, 241, 240)

typedef enum UiHitType {
    HIT_NONE = 0, HIT_MIC, HIT_RECORD, HIT_SAMPLE, HIT_RECOGNIZE, HIT_COMMIT, HIT_CLEAR_TEXT
} UiHitType;

typedef struct UiHit { UiHitType type; int index; } UiHit;

typedef struct UiApp {
    asr_engine_t *engine;
    HWND hwnd, edit;
    int dpi;
    asr_options_t options;

    RECT mic_rect, wave_rect, record_rect, sample_rect, recognize_rect;
    RECT result_rect, commit_rect, edit_panel_rect, clear_text_rect;

    UiHit hover;
    int mouse_tracking;

    int recording;
    asr_mic_t *mic;
    float levels[UI_LEVELS];
    unsigned anim_phase;

    float *last_samples;
    size_t last_count;
    int has_samples;
    wchar_t last_source[256];

    wchar_t result[1536];
    int has_result;
    int busy;
    int sample_index;
    double last_audio_seconds;
    double last_infer_seconds;
    double last_wall_seconds;
    int last_language_id;
    int last_segments;

    wchar_t notice[512];

    HFONT f_brand, f_title, f_subtitle, f_section, f_button, f_button_big, f_tip, f_tip_bold;
    HFONT f_result, f_result_hint, f_status, f_notice, f_edit, f_meta, f_timer;
    HBRUSH edit_brush;

    int self_test, self_test_done, exit_code;
    wchar_t self_test_log[1024];
    int screenshot;
    wchar_t screenshot_path[1024];
} UiApp;

static const wchar_t *const SAMPLE_FILES[UI_SAMPLE_COUNT] = { L"asr_demo.wav", L"weather.wav", L"offline.wav" };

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
    if (!app->self_test && app->edit != NULL && !app->recording && !app->busy) SetFocus(app->edit);
}

/* ---------- fonts / layout ---------- */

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
    app->f_button_big = ui_make_font(-14, 700, yahei);
    app->f_tip = ui_make_font(-12, 400, yahei);
    app->f_tip_bold = ui_make_font(-12, 600, yahei);
    app->f_result = ui_make_font(-28, 500, yahei);
    app->f_result_hint = ui_make_font(-15, 400, yahei);
    app->f_status = ui_make_font(-15, 500, yahei);
    app->f_notice = ui_make_font(-12, 500, yahei);
    app->f_meta = ui_make_font(-12, 400, yahei);
    app->f_timer = ui_make_font(-22, 600, segoe);
    app->f_edit = ui_make_font(-MulDiv(20, app->dpi, 96), 400, yahei);
}

static void ui_destroy_fonts(UiApp *app) {
    HFONT fonts[] = {app->f_brand, app->f_title, app->f_subtitle, app->f_section, app->f_button, app->f_button_big,
                     app->f_tip, app->f_tip_bold, app->f_result, app->f_result_hint, app->f_status, app->f_notice,
                     app->f_meta, app->f_timer, app->f_edit};
    size_t i;
    for (i = 0; i < sizeof(fonts) / sizeof(fonts[0]); ++i) if (fonts[i] != NULL) DeleteObject(fonts[i]);
    memset(&app->f_brand, 0, sizeof(app->f_brand));
    app->f_title = app->f_subtitle = app->f_section = app->f_button = app->f_button_big = NULL;
    app->f_tip = app->f_tip_bold = app->f_result = app->f_result_hint = app->f_status = NULL;
    app->f_notice = app->f_meta = app->f_timer = app->f_edit = NULL;
}

static void ui_set_rect(RECT *r, int left, int top, int right, int bottom) {
    r->left = left; r->top = top; r->right = right; r->bottom = bottom;
}

static void ui_init_layout(UiApp *app) {
    ui_set_rect(&app->mic_rect, 272, 250, 428, 406);
    ui_set_rect(&app->wave_rect, 76, 512, 624, 610);
    ui_set_rect(&app->record_rect, 48, 654, 190, 698);
    ui_set_rect(&app->sample_rect, 202, 654, 322, 698);
    ui_set_rect(&app->recognize_rect, 334, 654, 474, 698);
    ui_set_rect(&app->clear_text_rect, 1004, 25, 1132, 61);
    ui_set_rect(&app->result_rect, 724, 146, 1112, 498);
    ui_set_rect(&app->commit_rect, 724, 542, 902, 586);
    ui_set_rect(&app->edit_panel_rect, 724, 620, 1112, 680);
}

static void ui_update_edit_rect(UiApp *app) {
    RECT cr;
    int x, y, w, h;
    if (app->edit == NULL) return;
    GetClientRect(app->hwnd, &cr);
    if (cr.right <= 0 || cr.bottom <= 0) return;
    x = ui_scale(736, cr.right, UI_W);
    y = ui_scale(629, cr.bottom, UI_H);
    w = ui_scale(364, cr.right, UI_W);
    h = ui_scale(42, cr.bottom, UI_H);
    MoveWindow(app->edit, x, y, w, h, TRUE);
}

static int ui_in_rect(const RECT *r, int x, int y) {
    return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

static UiHit ui_hit_test(UiApp *app, int x, int y) {
    UiHit hit = {HIT_NONE, -1};
    if (ui_in_rect(&app->mic_rect, x, y)) { hit.type = HIT_MIC; return hit; }
    if (ui_in_rect(&app->record_rect, x, y)) { hit.type = HIT_RECORD; return hit; }
    if (ui_in_rect(&app->sample_rect, x, y)) { hit.type = HIT_SAMPLE; return hit; }
    if (ui_in_rect(&app->recognize_rect, x, y)) { hit.type = HIT_RECOGNIZE; return hit; }
    if (ui_in_rect(&app->commit_rect, x, y)) { hit.type = HIT_COMMIT; return hit; }
    if (ui_in_rect(&app->clear_text_rect, x, y)) { hit.type = HIT_CLEAR_TEXT; return hit; }
    return hit;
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
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

static void ui_draw_button(HDC dc, UiApp *app, const RECT *r, const wchar_t *label, int hovered, int primary, int enabled, COLORREF primary_fill) {
    COLORREF fill, border, fg;
    if (!enabled) {
        fill = COL_DISABLED; border = RGB(224, 234, 232); fg = RGB(155, 170, 169);
    } else if (primary) {
        fill = hovered ? COL_ACCENT_DARK : primary_fill;
        if (primary_fill == COL_RECORD && hovered) fill = COL_RECORD_DARK;
        border = fill; fg = RGB(255, 255, 255);
    } else {
        fill = hovered ? COL_ACCENT_SOFT : COL_CARD;
        border = hovered ? RGB(126, 196, 186) : RGB(214, 229, 225);
        fg = hovered ? COL_ACCENT_DARK : RGB(58, 81, 84);
    }
    ui_round_rect(dc, r, 10, fill, border);
    ui_text(dc, app->f_button, fg, r->left, r->top, r->right - r->left, r->bottom - r->top, label,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

static void ui_draw_mic_icon(HDC dc, int cx, int cy, COLORREF color, int recording) {
    if (recording) {
        RECT stop = {cx - 20, cy - 20, cx + 20, cy + 20};
        ui_fill_round(dc, &stop, 6, RGB(255, 255, 255));
        return;
    }
    {
        HBRUSH brush = CreateSolidBrush(color);
        HPEN pen = CreatePen(PS_SOLID, 1, color);
        HGDIOBJ old_brush, old_pen;
        if (brush == NULL || pen == NULL) { if (brush != NULL) DeleteObject(brush); if (pen != NULL) DeleteObject(pen); return; }
        old_brush = SelectObject(dc, brush); old_pen = SelectObject(dc, pen);
        RoundRect(dc, cx - 16, cy - 50, cx + 16, cy + 8, 32, 32);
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
            pts[i].y = cy - 4 + (int)(34.0 * sin(a));
        }
        Polyline(dc, pts, 25);
        MoveToEx(dc, cx, cy + 29, NULL);
        LineTo(dc, cx, cy + 44);
        MoveToEx(dc, cx - 17, cy + 45, NULL);
        LineTo(dc, cx + 17, cy + 45);
        SelectObject(dc, old_pen);
        DeleteObject(arc_pen);
    }
}

/* ---------- recognition / recording actions ---------- */

static void ui_compute_envelope(UiApp *app) {
    size_t i;
    for (i = 0; i < UI_LEVELS; ++i) {
        size_t begin = (i * app->last_count) / UI_LEVELS;
        size_t end = ((i + 1u) * app->last_count) / UI_LEVELS;
        size_t j;
        double sum = 0.0, rms, level;
        if (end <= begin) end = begin + 1u;
        if (end > app->last_count) end = app->last_count;
        for (j = begin; j < end; ++j) { double s = (double)app->last_samples[j]; sum += s * s; }
        rms = sqrt(sum / (double)(end - begin));
        level = sqrt(rms) * 2.2;
        if (level < 0.05) level = 0.05;
        if (level > 1.0) level = 1.0;
        app->levels[i] = (float)level;
    }
}

static const wchar_t *ui_language_label(int id) {
    if (id == 1) return L"zh";
    if (id == 0) return L"en";
    if (id < 0) return L"未判定";
    return L"其他";
}

static void ui_recognize_current(UiApp *app) {
    asr_result_t result;
    asr_error_t err;
    LARGE_INTEGER freq, t0, t1;
    double wall;
    if (!app->has_samples || app->last_samples == NULL || app->last_count == 0u) {
        ui_set_notice(app, L"还没有可识别的音频：请先录音或点击“示例语音”");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    if (app->last_count < (size_t)ASR_MIN_SAMPLES) {
        ui_set_notice(app, L"录音太短（至少 0.1 秒），请重新录音");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->busy = 1;
    ui_set_notice(app, L"正在本地识别，请稍候…");
    InvalidateRect(app->hwnd, NULL, FALSE);
    UpdateWindow(app->hwnd);
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    err = asr_recognize_pcm(app->engine, app->last_samples, app->last_count, &app->options, &result);
    QueryPerformanceCounter(&t1);
    wall = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
    app->busy = 0;
    if (err != ASR_OK) {
        wchar_t werr[128];
        app->has_result = 0;
        app->result[0] = L'\0';
        ui_utf8_to_wide(asr_strerror(err), werr, (int)(sizeof(werr) / sizeof(werr[0])));
        ui_set_notice(app, L"识别失败：%ls (%d)", werr, (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->last_audio_seconds = result.audio_seconds;
    app->last_infer_seconds = result.inference_seconds;
    app->last_wall_seconds = wall;
    app->last_language_id = result.language_id;
    app->last_segments = (int)result.segment_count;
    if (result.text != NULL && result.text[0] != '\0') {
        ui_utf8_to_wide(result.text, app->result, (int)(sizeof(app->result) / sizeof(app->result[0])));
        app->has_result = 1;
        ui_set_notice(app, L"识别完成 · %ls · 推理 %.2f s", app->last_source, result.inference_seconds);
    } else {
        app->has_result = 0;
        app->result[0] = L'\0';
        ui_set_notice(app, L"未检测到有效语音 · %ls（请靠近麦克风重试）", app->last_source);
    }
    asr_result_free(&result);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_stop_recording(UiApp *app) {
    float *samples = NULL;
    size_t count = 0u;
    asr_error_t err;
    if (!app->recording || app->mic == NULL) return;
    KillTimer(app->hwnd, UI_TIMER_RECORD);
    err = asr_mic_stop(app->mic, &samples, &count);
    app->mic = NULL;
    app->recording = 0;
    if (err != ASR_OK) {
        asr_samples_free(samples);
        ui_set_notice(app, L"停止录音失败：错误码 %d", (int)err);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    free(app->last_samples);
    app->last_samples = samples;
    app->last_count = count;
    app->has_samples = (samples != NULL && count > 0u) ? 1 : 0;
    ui_copy_w(app->last_source, sizeof(app->last_source) / sizeof(app->last_source[0]), L"麦克风录音");
    if (count == 0u) {
        ui_set_notice(app, L"没有录到声音：请检查麦克风权限或靠近麦克风重试");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    ui_compute_envelope(app);
    ui_recognize_current(app);
}

static void ui_toggle_recording(UiApp *app) {
    char errbuf[256];
    asr_error_t err;
    if (app->busy) return;
    if (app->recording) { ui_stop_recording(app); return; }
    errbuf[0] = '\0';
    err = asr_mic_start(&app->mic, ASR_MIC_DEFAULT_MAX_SECONDS, errbuf, sizeof(errbuf));
    if (err != ASR_OK || app->mic == NULL) {
        wchar_t wmsg[256];
        if (errbuf[0] == '\0') snprintf(errbuf, sizeof(errbuf), "%s", asr_strerror(err));
        ui_utf8_to_wide(errbuf, wmsg, (int)(sizeof(wmsg) / sizeof(wmsg[0])));
        app->mic = NULL;
        app->recording = 0;
        ui_set_notice(app, L"无法开始录音：%ls", wmsg);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    app->recording = 1;
    app->anim_phase = 0u;
    memset(app->levels, 0, sizeof(app->levels));
    app->has_samples = (app->last_samples != NULL && app->last_count > 0u) ? 1 : 0;
    ui_set_notice(app, L"正在录音：请对着麦克风说话，再次点击麦克风（或按 Enter）停止并识别");
    SetTimer(app->hwnd, UI_TIMER_RECORD, UI_RECORD_TIMER_MS, NULL);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_cancel_recording(UiApp *app) {
    if (!app->recording) return;
    KillTimer(app->hwnd, UI_TIMER_RECORD);
    asr_mic_cancel(app->mic);
    app->mic = NULL;
    app->recording = 0;
    app->has_samples = (app->last_samples != NULL && app->last_count > 0u) ? 1 : 0;
    if (app->has_samples) ui_compute_envelope(app);
    ui_set_notice(app, L"已取消本次录音");
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_commit_result(UiApp *app) {
    wchar_t current[4096];
    int len;
    if (!app->has_result || app->result[0] == L'\0') {
        ui_set_notice(app, L"还没有可上屏的识别结果");
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    len = GetWindowTextW(app->edit, current, (int)(sizeof(current) / sizeof(current[0])));
    if (len < 0) len = 0;
    SendMessageW(app->edit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(app->edit, EM_REPLACESEL, FALSE, (LPARAM)app->result);
    ui_set_notice(app, L"已上屏：%ls", app->result);
    ui_focus_edit(app);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

static void ui_clear_text(UiApp *app) {
    SetWindowTextW(app->edit, L"");
    ui_set_notice(app, L"已清空已上屏文本（识别结果与音频保留）");
    ui_focus_edit(app);
    InvalidateRect(app->hwnd, NULL, FALSE);
}

/* ---------- audio asset lookup ---------- */

static char *ui_wide_to_utf8_alloc(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0u, w, -1, NULL, 0, NULL, NULL);
    char *s;
    if (n <= 0) return NULL;
    s = (char *)malloc((size_t)n);
    if (s == NULL) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0u, w, -1, s, n, NULL, NULL) <= 0) { free(s); return NULL; }
    return s;
}

static int ui_file_exists_w(const wchar_t *path) {
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0u;
}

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

/* Returns a newly allocated UTF-8 path of audio/<name> (searching exe dir tree, cwd, source tree). */
static char *ui_find_audio(const wchar_t *name) {
    wchar_t *exe_dir = ui_exe_dir_w();
    wchar_t cwd[1024];
    wchar_t default_dir[1024];
    cwd[0] = L'\0'; default_dir[0] = L'\0';
    static const wchar_t *const rel_dirs[] = { L"audio", L"..\\..\\audio", L"..\\..\\..\\audio" };
    size_t i;
    char *result = NULL;
    if (exe_dir != NULL) {
        for (i = 0u; i < sizeof(rel_dirs) / sizeof(rel_dirs[0]) && result == NULL; ++i) {
            wchar_t *dir = ui_join_w(exe_dir, rel_dirs[i]);
            if (dir != NULL) {
                wchar_t *path = ui_join_w(dir, name);
                if (path != NULL) {
                    if (ui_file_exists_w(path)) result = ui_wide_to_utf8_alloc(path);
                    free(path);
                }
                free(dir);
            }
        }
        if (result == NULL) {
            wchar_t *path = ui_join_w(exe_dir, name);
            if (path != NULL) {
                if (ui_file_exists_w(path)) result = ui_wide_to_utf8_alloc(path);
                free(path);
            }
        }
    }
    free(exe_dir);
    if (result == NULL && GetCurrentDirectoryW((DWORD)(sizeof(cwd) / sizeof(cwd[0])), cwd) > 0u) {
        wchar_t *path = ui_join_w(cwd, L"audio");
        wchar_t *dir = path;
        if (dir != NULL) {
            wchar_t *full = ui_join_w(dir, name);
            if (full != NULL) {
                if (ui_file_exists_w(full)) result = ui_wide_to_utf8_alloc(full);
                free(full);
            }
            free(dir);
        }
    }
    if (result == NULL) {
        size_t wlen = 0u;
        MultiByteToWideChar(CP_UTF8, 0u, ASR_DEFAULT_AUDIO_DIR, -1, default_dir, (int)(sizeof(default_dir) / sizeof(default_dir[0])));
        wlen = wcslen(default_dir);
        if (wlen > 0u) {
            wchar_t *full = ui_join_w(default_dir, name);
            if (full != NULL) {
                if (ui_file_exists_w(full)) result = ui_wide_to_utf8_alloc(full);
                free(full);
            }
        }
    }
    return result;
}

static void ui_load_sample(UiApp *app) {
    const wchar_t *name = SAMPLE_FILES[app->sample_index % UI_SAMPLE_COUNT];
    char *path;
    asr_wav_t wav;
    asr_error_t err;
    if (app->busy || app->recording) return;
    app->sample_index = (app->sample_index + 1) % UI_SAMPLE_COUNT;
    path = ui_find_audio(name);
    if (path == NULL) {
        ui_set_notice(app, L"找不到示例音频 audio\\%ls", name);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    err = asr_wav_load_file(path, &wav);
    if (err != ASR_OK) {
        ui_set_notice(app, L"读取示例音频失败（%d）：audio\\%ls", (int)err, name);
        free(path);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
    free(path);
    free(app->last_samples);
    app->last_samples = wav.samples;
    app->last_count = wav.sample_count;
    app->has_samples = 1;
    wav.samples = NULL; /* ownership transferred to app->last_samples */
    asr_wav_free(&wav);
    ui_copy_w(app->last_source, sizeof(app->last_source) / sizeof(app->last_source[0]), L"示例语音 ");
    {
        size_t used = wcslen(app->last_source);
        _snwprintf(app->last_source + used, (sizeof(app->last_source) / sizeof(app->last_source[0])) - used, L"%ls", name);
        app->last_source[(sizeof(app->last_source) / sizeof(app->last_source[0])) - 1u] = L'\0';
    }
    ui_compute_envelope(app);
    ui_recognize_current(app);
}

/* ---------- painting ---------- */

static void ui_draw_wave(HDC dc, UiApp *app, const RECT *r) {
    int i;
    int mid = (r->top + r->bottom) / 2;
    COLORREF bar_color = app->recording ? COL_RECORD : (app->has_samples ? COL_ACCENT : RGB(201, 220, 216));
    int start_x = r->left + ((r->right - r->left) - (UI_LEVELS * 11 - 5)) / 2;
    ui_fill_round(dc, r, 14, app->recording ? RGB(255, 246, 244) : RGB(245, 250, 249));
    for (i = 0; i < UI_LEVELS; ++i) {
        float level;
        int h, top;
        RECT bar;
        if (app->has_samples || app->recording) {
            level = app->levels[i];
        } else {
            level = (float)(0.10 + 0.06 * (1.0 + sin((double)i * 0.55)));
        }
        if (level < 0.04f) level = 0.04f;
        if (level > 1.0f) level = 1.0f;
        h = 6 + (int)(level * (float)(r->bottom - r->top - 28));
        top = mid - h / 2;
        bar.left = start_x + i * 11; bar.right = bar.left + 6; bar.top = top; bar.bottom = top + h;
        ui_fill_round(dc, &bar, 3, bar_color);
    }
}

static void ui_draw_header(HDC dc, UiApp *app) {
    RECT badge = {28, 24, 76, 68};
    ui_fill_round(dc, &badge, 14, COL_ACCENT);
    ui_text(dc, app->f_brand, RGB(255, 255, 255), 28, 24, 48, 44, L"语", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_title, COL_TEXT, 88, 14, 420, 42, L"asr · 语音输入", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_subtitle, COL_MUTED, 90, 54, 840, 22,
            L"离线语音转文字 · Whisper small (q5_1) · whisper.cpp 本地推理", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_draw_button(dc, app, &app->clear_text_rect, L"清空文本", app->hover.type == HIT_CLEAR_TEXT, 0, app->has_result, COL_ACCENT);
}

static void ui_draw_left(HDC dc, UiApp *app) {
    RECT card = {24, 94, 676, 724};
    wchar_t status[256], sub[256];
    int cx = (app->mic_rect.left + app->mic_rect.right) / 2;
    int cy = (app->mic_rect.top + app->mic_rect.bottom) / 2;
    COLORREF mic_fill = COL_ACCENT;
    int hover_mic = app->hover.type == HIT_MIC || app->hover.type == HIT_RECORD;
    RECT outer = {cx - 86, cy - 86, cx + 86, cy + 86};
    RECT ring = {cx - 78, cy - 78, cx + 78, cy + 78};
    RECT inner = {cx - 68, cy - 68, cx + 68, cy + 68};
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_section, COL_TEXT, 48, 108, 120, 28, L"语音输入", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 150, 112, 502, 22, L"点击麦克风开始说话，再次点击停止并本地识别",
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

    if (app->busy) {
        mic_fill = RGB(154, 172, 170);
        ui_fill_round(dc, &outer, 86, RGB(238, 244, 243));
    } else if (app->recording) {
        mic_fill = COL_RECORD;
        ui_fill_round(dc, &outer, 86, COL_RECORD_SOFT);
    } else if (hover_mic) {
        ui_fill_round(dc, &outer, 86, COL_ACCENT_SOFT);
    } else {
        ui_fill_round(dc, &outer, 86, RGB(241, 249, 247));
    }
    ui_fill_round(dc, &ring, 78, app->recording ? COL_RECORD : mic_fill);
    if (!app->recording && !app->busy && hover_mic) ui_fill_round(dc, &ring, 78, COL_ACCENT_DARK);
    if (app->recording) {
        /* draw ring on top of outer soft circle */
        ui_fill_round(dc, &ring, 78, COL_RECORD);
    }
    ui_draw_mic_icon(dc, cx, cy, RGB(255, 255, 255), app->recording);
    (void)inner;

    if (app->busy) {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"正在识别，请稍候…");
        swprintf(sub, sizeof(sub) / sizeof(sub[0]), L"Whisper small 正在本地推理，通常需要 2–4 秒");
    } else if (app->recording) {
        unsigned ms = app->mic != NULL ? asr_mic_elapsed_ms(app->mic) : 0u;
        swprintf(status, sizeof(status) / sizeof(status[0]), L"正在聆听…  %02u:%02u", ms / 60000u, (ms / 1000u) % 60u);
        swprintf(sub, sizeof(sub) / sizeof(sub[0]), L"再次点击麦克风或按 Enter 停止并识别（Esc 取消）");
    } else if (app->has_result) {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"识别完成");
        swprintf(sub, sizeof(sub) / sizeof(sub[0]), L"本地推理 %.2f 秒 · 点击右侧“上屏到输入框”写入文本", app->last_infer_seconds);
    } else {
        ui_copy_w(status, sizeof(status) / sizeof(status[0]), L"点击麦克风开始说话");
        ui_copy_w(sub, sizeof(sub) / sizeof(sub[0]), L"没有麦克风？点击“示例语音”体验离线识别");
    }
    ui_text(dc, app->f_status, COL_TEXT, 48, 432, 604, 26, status, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    ui_text(dc, app->f_tip, COL_MUTED, 48, 464, 604, 22, sub, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);

    ui_draw_wave(dc, app, &app->wave_rect);

    {
        int record_enabled = !app->busy;
        const wchar_t *record_label = app->recording ? L"停止并识别" : (app->busy ? L"识别中…" : L"开始录音");
        COLORREF record_primary = app->recording ? COL_RECORD : COL_ACCENT;
        ui_draw_button(dc, app, &app->record_rect, record_label, app->hover.type == HIT_RECORD, 1, record_enabled, record_primary);
        ui_draw_button(dc, app, &app->sample_rect, L"示例语音", app->hover.type == HIT_SAMPLE, 0, !app->busy && !app->recording, COL_ACCENT);
        ui_draw_button(dc, app, &app->recognize_rect, L"重新识别", app->hover.type == HIT_RECOGNIZE, 0, app->has_samples && !app->busy && !app->recording, COL_ACCENT);
    }
    ui_text(dc, app->f_tip, COL_MUTED, 48, 706, 604, 18, L"示例语音：你好欢迎 / 今天天气 / 离线语音输入（再次点击可切换）", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void ui_draw_right(HDC dc, UiApp *app) {
    RECT card = {700, 94, 1136, 724};
    wchar_t meta[256];
    ui_round_rect(dc, &card, 18, COL_CARD, COL_BORDER);
    ui_text(dc, app->f_section, COL_TEXT, 724, 108, 160, 28, L"识别结果", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 876, 112, 236, 22, L"Whisper small · q5_1 · 本地离线", DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);

    ui_round_rect(dc, &app->result_rect, 14, RGB(250, 252, 252), RGB(226, 237, 234));
    if (app->busy) {
        ui_text(dc, app->f_result_hint, COL_MUTED, 748, 250, 340, 30, L"正在识别，请稍候…", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, COL_MUTED, 748, 288, 340, 24, L"首次模型推理约 2–4 秒", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    } else if (app->has_result) {
        ui_text(dc, app->f_result, COL_TEXT, 750, 172, 336, 300, app->result, DT_WORDBREAK | DT_EDITCONTROL | DT_LEFT | DT_TOP);
    } else {
        ui_text(dc, app->f_result_hint, COL_MUTED, 748, 236, 340, 28, L"说一句话，识别结果会显示在这里", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        ui_text(dc, app->f_tip, COL_MUTED, 748, 274, 340, 24, L"也可以点击左侧“示例语音”体验", DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    if (app->has_result && !app->busy) {
        swprintf(meta, sizeof(meta) / sizeof(meta[0]), L"音频 %.2f s · 推理 %.2f s · 语言 %ls · %d 片段",
                 app->last_audio_seconds, app->last_infer_seconds, ui_language_label(app->last_language_id), app->last_segments);
        ui_text(dc, app->f_meta, COL_MUTED, 724, 508, 388, 22, meta, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    } else if (app->busy) {
        ui_text(dc, app->f_meta, COL_MUTED, 724, 508, 388, 22, L"正在等待 whisper.cpp 返回结果…", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    } else {
        ui_text(dc, app->f_meta, COL_MUTED, 724, 508, 388, 22, L"识别结果可用于核对；确认后点击下方按钮上屏", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    }

    ui_draw_button(dc, app, &app->commit_rect, L"上屏到输入框", app->hover.type == HIT_COMMIT, 1,
                   app->has_result && !app->busy, COL_ACCENT);
    ui_text(dc, app->f_tip, COL_MUTED, 916, 542, 196, 44, L"把识别结果追加到\n下方已上屏文本", DT_RIGHT | DT_VCENTER | DT_WORDBREAK);

    ui_text(dc, app->f_tip_bold, COL_TEXT, 724, 594, 160, 22, L"已上屏文本", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    ui_text(dc, app->f_tip, COL_MUTED, 850, 594, 262, 22, L"可直接编辑；点击上方按钮追加识别结果", DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    ui_round_rect(dc, &app->edit_panel_rect, 12, COL_INPUT, COL_INPUT_BORDER);
    ui_text(dc, app->f_tip, COL_MUTED, 724, 690, 388, 20, L"每段语音识别后点击“上屏到输入框”，可连续输入多段文本", DT_SINGLELINE | DT_VCENTER | DT_LEFT);
}

static void ui_draw_status(HDC dc, UiApp *app) {
    ui_text(dc, app->f_notice, RGB(68, 92, 94), 28, 734, 720, 24, app->notice, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    ui_text(dc, app->f_status, RGB(104, 125, 126), 760, 734, 372, 24, L"模型 ggml-small-q5_1 · 本地 CPU 推理 · 无需联网", DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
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

static void ui_selftest_run(UiApp *app) {
    FILE *fp = NULL; wchar_t buf[2048]; int checks = 0, failures = 0;
    KillTimer(app->hwnd, UI_TIMER_SELFTEST);
    if (app->self_test_log[0] != L'\0') fp = _wfopen(app->self_test_log, L"w");
    if (fp == NULL) { app->exit_code = 1; app->self_test_done = 1; PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u); return; }
#define ST_CHECK(condition, label) do { ++checks; if (condition) fprintf(fp, "PASS %s\n", label); else { ++failures; fprintf(fp, "FAIL %s\n", label); } } while (0)
    fprintf(fp, "asr GUI self-test (button messages + sample WAV -> whisper.cpp -> result -> EDIT)\n");
    GetClassNameW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"Edit") == 0, "input box is a native EDIT control");
    ST_CHECK(IsWindow(app->edit) && GetParent(app->edit) == app->hwnd, "EDIT control is a child of the main window");
    ST_CHECK(app->has_result == 0 && app->recording == 0 && app->busy == 0, "starts idle with no result or recording");

    ui_click_logical(app, app->sample_rect);
    ST_CHECK(app->has_samples == 1 && app->last_count > (size_t)ASR_MIN_SAMPLES, "sample button loads audio/asr_demo.wav samples");
    ST_CHECK(app->has_result == 1 && wcscmp(app->result, L"你好，欢迎使用语音输入。") == 0, "asr_demo.wav is recognized as 你好，欢迎使用语音输入。");
    ST_CHECK(app->last_infer_seconds > 0.0 && fabs(app->last_audio_seconds - 3.45) < 0.1, "result reports audio duration (~3.45 s) and inference time");
    ST_CHECK(app->last_language_id == 1 && app->last_segments >= 1, "language is detected as Chinese (zh) with at least one segment");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(buf[0] == L'\0', "recognizing a sample does not write into EDIT before commit");

    ui_click_logical(app, app->commit_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好，欢迎使用语音输入。") == 0, "commit button appends recognized text into EDIT");
    ST_CHECK(app->has_result == 1, "commit keeps the recognition result on screen");

    ui_click_logical(app, app->sample_rect);
    ST_CHECK(app->has_result == 1 && wcscmp(app->result, L"今天天气很好。") == 0, "second sample (weather.wav) is recognized as 今天天气很好。");
    ui_click_logical(app, app->commit_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好，欢迎使用语音输入。今天天气很好。") == 0, "second commit appends after the previous text in EDIT");

    ui_click_logical(app, app->recognize_rect);
    ST_CHECK(app->has_result == 1 && wcscmp(app->result, L"今天天气很好。") == 0, "recognize button re-runs the current audio with the same result");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"你好，欢迎使用语音输入。今天天气很好。") == 0, "re-recognizing does not modify EDIT");

    ui_click_logical(app, app->clear_text_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(buf[0] == L'\0', "clear-text button empties EDIT");
    ST_CHECK(app->has_result == 1 && wcscmp(app->result, L"今天天气很好。") == 0 && app->has_samples == 1, "clear-text keeps the recognition result and audio");

    ui_click_logical(app, app->sample_rect);
    ST_CHECK(app->has_result == 1 && wcscmp(app->result, L"手写输入和语音输入都是离线的。") == 0, "third sample (offline.wav) is recognized as 手写输入和语音输入都是离线的。");
    ui_click_logical(app, app->commit_rect);
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"手写输入和语音输入都是离线的。") == 0, "result can be committed again after clearing text");

    SetWindowTextW(app->edit, L"手动输入测试");
    GetWindowTextW(app->edit, buf, (int)(sizeof(buf) / sizeof(buf[0])));
    ST_CHECK(wcscmp(buf, L"手动输入测试") == 0, "EDIT accepts direct text input");
    ST_CHECK(app->has_result == 1 && app->recording == 0, "direct EDIT input leaves recognition state intact");

    fprintf(fp, "\nSUMMARY checks=%d failures=%d\n", checks, failures);
    fclose(fp);
    app->self_test_done = 1; app->exit_code = failures == 0 ? 0 : 1;
    PostMessageW(app->hwnd, WM_CLOSE, 0u, 0u);
#undef ST_CHECK
    (void)ui_commit_result; (void)ui_clear_text;
}

static int ui_prepare_showcase(UiApp *app) {
    app->sample_index = 0;
    ui_load_sample(app);
    if (!app->has_result) return -1;
    ui_commit_result(app);
    ui_set_notice(app, L"示例：已识别 audio\\asr_demo.wav（%.2f s），并将结果上屏到输入框", app->last_audio_seconds);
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
        if (input[0] != L'\0') ui_text(mem, edit_font, COL_TEXT, 740, 630, 356, 40, input, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        else ui_text(mem, edit_font, RGB(130, 146, 146), 740, 630, 356, 40, L"上屏的语音文本会显示在这里…", DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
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

/* ---------- window procedure and entry ---------- */

static void ui_handle_hit(UiApp *app, UiHit hit) {
    switch (hit.type) {
    case HIT_MIC:
    case HIT_RECORD:
        ui_toggle_recording(app);
        break;
    case HIT_SAMPLE:
        if (app->busy) break;
        if (app->recording) { ui_set_notice(app, L"正在录音，请先停止录音再切换示例"); InvalidateRect(app->hwnd, NULL, FALSE); break; }
        ui_load_sample(app);
        break;
    case HIT_RECOGNIZE:
        if (app->busy || app->recording) break;
        ui_recognize_current(app);
        break;
    case HIT_COMMIT:
        if (app->busy || app->recording) break;
        ui_commit_result(app);
        break;
    case HIT_CLEAR_TEXT:
        ui_clear_text(app);
        break;
    default:
        break;
    }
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
            POINT p; RECT cr; UiHit hit = {HIT_NONE, -1}; GetCursorPos(&p); ScreenToClient(hwnd, &p); GetClientRect(hwnd, &cr);
            if (cr.right > 0 && cr.bottom > 0) hit = ui_hit_test(app, p.x * UI_W / cr.right, p.y * UI_H / cr.bottom);
            if (hit.type != HIT_NONE) { SetCursor(LoadCursorW(NULL, hit.type == HIT_MIC ? IDC_HAND : IDC_HAND)); return TRUE; }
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
            ui_handle_hit(app, hit);
        }
        return 0;
    case WM_KEYDOWN:
        if (app != NULL) {
            if (app->recording) {
                if (wParam == VK_RETURN || wParam == VK_SPACE) { ui_stop_recording(app); return 0; }
                if (wParam == VK_ESCAPE) { ui_cancel_recording(app); return 0; }
            } else if (!app->busy) {
                if (wParam == VK_SPACE) { ui_toggle_recording(app); return 0; }
                if (wParam == VK_ESCAPE) { ui_clear_text(app); return 0; }
            }
        }
        break;
    case WM_TIMER:
        if (app != NULL && wParam == UI_TIMER_SELFTEST && app->self_test && !app->self_test_done) { ui_selftest_run(app); return 0; }
        if (app != NULL && wParam == UI_TIMER_RECORD && app->recording) {
            if (app->mic != NULL) {
                unsigned ms = asr_mic_elapsed_ms(app->mic);
                float level = asr_mic_level(app->mic);
                if (level < 0.03f) level = 0.03f;
                if (ms >= (unsigned)(ASR_MIC_DEFAULT_MAX_SECONDS * 1000)) {
                    ui_stop_recording(app);
                    return 0;
                }
                memmove(app->levels, app->levels + 1, sizeof(app->levels[0]) * (UI_LEVELS - 1));
                app->levels[UI_LEVELS - 1] = level;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        break;
    case WM_DESTROY:
        if (app != NULL) {
            KillTimer(hwnd, UI_TIMER_SELFTEST); KillTimer(hwnd, UI_TIMER_RECORD);
            if (app->recording) { asr_mic_cancel(app->mic); app->mic = NULL; app->recording = 0; }
            free(app->last_samples); app->last_samples = NULL; app->last_count = 0u;
            PostQuitMessage(app->exit_code);
        } else PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        if (app != NULL) {
            ui_destroy_fonts(app);
            if (app->edit_brush != NULL) { DeleteObject(app->edit_brush); app->edit_brush = NULL; }
            if (app->engine != NULL) { asr_destroy(app->engine); app->engine = NULL; }
            app->edit = NULL; app->hwnd = NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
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
    SendMessageW(app->edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"上屏的语音识别文本会显示在这里…");
    ui_update_edit_rect(app);
    ui_set_notice(app, L"就绪：点击麦克风开始说话，或点击“示例语音”体验离线语音输入");
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    UiApp app; WNDCLASSEXW wc; HWND hwnd; HDC screen_dc; int dpi, i, argc = 0; RECT wr, wa; DWORD style; LPWSTR *argv = NULL; MSG msg;
    (void)hPrevInstance; (void)lpCmdLine; (void)nCmdShow;
    memset(&app, 0, sizeof(app)); app.hover.type = HIT_NONE; app.hover.index = -1; app.exit_code = 0; app.last_language_id = -1;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL) {
        for (i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--self-test") == 0) { if (i + 1 < argc) { app.self_test = 1; ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), argv[i + 1]); ++i; } }
            else if (wcscmp(argv[i], L"--screenshot") == 0) { if (i + 1 < argc) { app.screenshot = 1; ui_copy_w(app.screenshot_path, sizeof(app.screenshot_path) / sizeof(app.screenshot_path[0]), argv[i + 1]); ++i; } }
        }
        LocalFree(argv);
    }
    if (app.self_test && app.self_test_log[0] == L'\0') ui_copy_w(app.self_test_log, sizeof(app.self_test_log) / sizeof(app.self_test_log[0]), L"asr_gui_selftest.log");
    SetProcessDPIAware();
    screen_dc = GetDC(NULL); dpi = screen_dc != NULL ? GetDeviceCaps(screen_dc, LOGPIXELSX) : 96; if (screen_dc != NULL) ReleaseDC(NULL, screen_dc); if (dpi < 96) dpi = 96; app.dpi = dpi;
    app.engine = asr_create();
    if (app.engine == NULL) {
        MessageBoxW(NULL, L"无法创建 asr 引擎。\n请确认 models\\whisper\\ggml-small-q5_1.bin 位于程序目录或源码目录。", L"asr", MB_ICONERROR | MB_OK);
        return 1;
    }
    asr_options_init(&app.options);
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.style = CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = ui_window_proc; wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION); wc.hIconSm = LoadIconW(NULL, IDI_APPLICATION); wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = UI_CLASS_NAME;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { asr_destroy(app.engine); MessageBoxW(NULL, L"无法注册窗口类。", L"asr", MB_ICONERROR | MB_OK); return 1; }
    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    wr.left = 0; wr.top = 0; wr.right = MulDiv(UI_W, dpi, 96); wr.bottom = MulDiv(UI_H, dpi, 96); AdjustWindowRectEx(&wr, style, FALSE, 0);
    hwnd = CreateWindowExW(0, UI_CLASS_NAME, L"asr · 离线语音输入演示测试", style, CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top, NULL, NULL, hInstance, &app);
    if (hwnd == NULL) { asr_destroy(app.engine); MessageBoxW(NULL, L"无法创建窗口。", L"asr", MB_ICONERROR | MB_OK); return 1; }
    if (ui_init(&app) != 0) { MessageBoxW(hwnd, L"界面资源初始化失败。", L"asr", MB_ICONERROR | MB_OK); DestroyWindow(hwnd); return 1; }
    SystemParametersInfoW(SPI_GETWORKAREA, 0u, &wa, 0u);
    SetWindowPos(hwnd, NULL, wa.left + ((wa.right - wa.left) - (wr.right - wr.left)) / 2, wa.top + ((wa.bottom - wa.top) - (wr.bottom - wr.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (app.screenshot) { int saved; if (ui_prepare_showcase(&app) != 0) { DestroyWindow(hwnd); return 1; } saved = ui_save_preview_bmp(&app, app.screenshot_path); DestroyWindow(hwnd); return saved == 0 ? 0 : 1; }
    ShowWindow(hwnd, app.self_test ? SW_HIDE : SW_SHOW); UpdateWindow(hwnd);
    if (app.self_test) SetTimer(hwnd, UI_TIMER_SELFTEST, 150u, NULL); else ui_focus_edit(&app);
    while (GetMessageW(&msg, NULL, 0u, 0u) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return app.exit_code;
}
