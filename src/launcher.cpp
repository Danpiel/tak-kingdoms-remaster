// TAK Remaster launcher: the game's own main menu. Three doors choose how the game runs, the round button opens the settings.
// Everything it decides is written to takremaster.ini; glide3x.dll reads it when the game starts.
// The pictures are made by the installer from the player's own copy of the game: takremaster\launcher (builder/launcher_art.py).
#define UNICODE
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <stdio.h>
#include <math.h>
#include <string>
#include <vector>
using namespace Gdiplus;
typedef std::wstring W;
static bool g_ru;      // Russian for everyone who has it in Windows, else English; [Launcher] Language=ru or en decides otherwise
static const wchar_t *T(const wchar_t *ru, const wchar_t *en) { return g_ru ? ru : en; }

// ---------------------------------------------------------------- takremaster.ini: only the values change, the rest of the file stays as it was
static W g_dir; static std::string g_ini;
static std::string trim(const std::string &s) { size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
static bool same(const std::string &a, const char *b) { return !_stricmp(a.c_str(), b); }
static bool readFile(const W &p, std::string &o) {
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = GetFileSize(f, 0), r = 0; o.assign(n, 0); BOOL k = n == 0 || ReadFile(f, &o[0], n, &r, 0); CloseHandle(f); return k && r == n;
}
static bool writeFile(const W &p, const std::string &s) {      // written next to it first: an interrupted write must not lose the settings
    W t = p + L".new"; HANDLE f = CreateFileW(t.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; BOOL k = WriteFile(f, s.data(), (DWORD)s.size(), &n, 0); CloseHandle(f); if (!k || n != s.size() || !MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(t.c_str()); return false; } return true;
}
static std::vector<std::string> lines(const std::string &s) { std::vector<std::string> v; size_t a = 0; while (a < s.size()) { size_t b = s.find('\n', a); if (b == std::string::npos) b = s.size(); std::string l = s.substr(a, b - a); while (!l.empty() && l.back() == '\r') l.pop_back(); v.push_back(l); a = b + 1; } return v; }
static bool section(const std::string &l, std::string &o) { std::string t = trim(l); if (t.empty() || t[0] != '[') return false; size_t e = t.find(']'); o = t.substr(1, e == std::string::npos ? e : e - 1); return true; }
static bool pairOf(const std::string &l, std::string &k, std::string &v) { std::string t = trim(l); size_t e = t.find('='); if (t.empty() || t[0] == ';' || e == std::string::npos) return false; k = trim(t.substr(0, e)); v = trim(t.substr(e + 1)); return true; }
static std::string iniGet(const char *sec, const char *key, const char *def) {
    std::string s, k, v; for (auto &l : lines(g_ini)) { if (section(l, s)) continue; if (same(s, sec) && pairOf(l, k, v) && same(k, key)) return v.empty() ? def : v; } return def;
}
static void iniSet(const char *sec, const char *key, const std::string &val) {
    auto L = lines(g_ini); std::string s, k, v; int end = -1; bool done = false; while (!L.empty() && trim(L.back()).empty()) L.pop_back();
    for (size_t i = 0; i < L.size() && !done; i++) { if (section(L[i], s)) { if (same(s, sec)) end = (int)i + 1; continue; } if (!same(s, sec)) continue; if (!trim(L[i]).empty()) end = (int)i + 1; if (pairOf(L[i], k, v) && same(k, key)) { L[i] = std::string(key) + "=" + val; done = true; } }
    if (!done && end >= 0) L.insert(L.begin() + end, std::string(key) + "=" + val);
    else if (!done) { if (!L.empty()) L.push_back(""); L.push_back(std::string("[") + sec + "]"); L.push_back(std::string(key) + "=" + val); }
    g_ini.clear(); for (auto &l : L) g_ini += l + "\n";
}
static W iniPath() { return g_dir + L"takremaster.ini"; }

// ---------------------------------------------------------------- pictures: files four times larger than the 640x480 menu
static float g_s = 2; static int g_w, g_h;
struct Pic { const wchar_t *name; Bitmap *full, *now; bool asked; };
static Pic g_pic[] = { { L"MENU" }, { L"WINDOW" }, { L"FIGURE0" }, { L"FIGURE1" }, { L"FIGURE2" }, { L"GLOW0" }, { L"GLOW1" }, { L"GLOW2" }, { L"EXIT1" }, { L"EXIT2" }, { L"OPTIONS1" }, { L"OPTIONS2" }, { L"OK1" }, { L"OK2" }, { L"CANCEL1" }, { L"CANCEL2" }, { L"DEFAULT1" }, { L"DEFAULT2" },
    { L"TAB0_1" }, { L"TAB0_2" }, { L"TAB1_1" }, { L"TAB1_2" }, { L"KNOB0" }, { L"KNOB1" }, { L"LEFT0" }, { L"LEFT1" }, { L"LEFT2" }, { L"RIGHT0" }, { L"RIGHT1" }, { L"RIGHT2" }, { L"PLATE0" }, { L"PLATE1" }, { L"PLATE2" } };
enum { I_MENU, I_WINDOW, I_FIGURE, I_GLOW = 5, I_EXIT = 8, I_OPTIONS = 10, I_OK = 12, I_CANCEL = 14, I_DEFAULT = 16, I_TAB = 18, I_KNOB = 22, I_LEFT = 24, I_RIGHT = 27, I_PLATE = 30, I_N = 33 };
static Bitmap *load(const wchar_t *name) {
    std::string d; W f = g_dir + L"takremaster\\launcher\\"; for (const wchar_t *c = name; *c; c++) f += (wchar_t)towlower(*c); if (!readFile(f + L".png", d) && !readFile(f + L".jpg", d)) return 0;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, d.size()); if (!g) return 0; memcpy(GlobalLock(g), d.data(), d.size()); GlobalUnlock(g); IStream *s = 0; if (FAILED(CreateStreamOnHGlobal(g, TRUE, &s))) return 0;
    Bitmap *b = new Bitmap(s); s->Release(); if (b->GetLastStatus() == Ok) return b; delete b; return 0;
}
// w x h of the 640x480 menu; the enlarged copy is kept
static void pic(Graphics &g, int i, float x, float y, float w, float h, float alpha = 1) {
    Pic &p = g_pic[i]; if (!p.asked) { p.asked = true; p.full = load(p.name); } if (alpha <= 0) return; int pw = max(1, (int)lroundf(w * g_s)), ph = max(1, (int)lroundf(h * g_s));
    if (!p.full) {      // no picture: plain shapes, everything can still be used
        bool board = i == I_MENU || i == I_WINDOW, frame = i >= I_GLOW && i < I_GLOW + 3; if (!board && !frame && i < I_KNOB && !(i >= I_FIGURE && i < I_FIGURE + 3)) return;
        RectF r(x * g_s, y * g_s, w * g_s, h * g_s); SolidBrush k(board ? Color(255, i == I_MENU ? 58 : 40, i == I_MENU ? 48 : 32, i == I_MENU ? 38 : 24) : Color((BYTE)(alpha * 70), 255, 196, 64)); if (frame) { Pen q(Color((BYTE)(alpha * 255), 255, 196, 64), 2 * g_s); g.DrawRectangle(&q, r); } else g.FillRectangle(&k, r); return;
    }
    if (!p.now || (int)p.now->GetWidth() != pw || (int)p.now->GetHeight() != ph) {
        delete p.now; p.now = new Bitmap(pw, ph, PixelFormat32bppPARGB); Graphics q(p.now); q.SetInterpolationMode(InterpolationModeHighQualityBicubic); q.SetPixelOffsetMode(PixelOffsetModeHalf); q.SetCompositingMode(CompositingModeSourceCopy);
        ImageAttributes a; a.SetWrapMode(WrapModeTileFlipXY); q.DrawImage(p.full, Rect(0, 0, pw, ph), 0, 0, p.full->GetWidth(), p.full->GetHeight(), UnitPixel, &a);
    }
    int X = (int)lroundf(x * g_s), Y = (int)lroundf(y * g_s); if (alpha >= 1) { g.DrawImage(p.now, X, Y, pw, ph); return; }
    ColorMatrix m = { { { 1, 0, 0, 0, 0 }, { 0, 1, 0, 0, 0 }, { 0, 0, 1, 0, 0 }, { 0, 0, 0, alpha, 0 }, { 0, 0, 0, 0, 1 } } }; ImageAttributes a; a.SetColorMatrix(&m); g.DrawImage(p.now, Rect(X, Y, pw, ph), 0, 0, pw, ph, UnitPixel, &a);
}
static FontFamily *g_font;
static FontFamily *font() { if (!g_font) for (auto n : { L"Palatino Linotype", L"Constantia", L"Georgia", L"Times New Roman" }) { g_font = new FontFamily(n); if (g_font->IsAvailable()) break; delete g_font; g_font = 0; } return g_font; }
enum { C_GOLD, C_LIGHT, C_DIM, C_INK, C_INKDIM, C_RED, C_GLOW };
enum { LEFT, MIDDLE, RIGHT };
static void text(Graphics &g, const W &t, float x, float y, float w, float h, float size, int colour, int align = MIDDLE, bool bold = true, bool wrap = false) {
    if (t.empty()) return; StringFormat f(StringFormat::GenericTypographic()); f.SetAlignment(align == LEFT ? StringAlignmentNear : align == MIDDLE ? StringAlignmentCenter : StringAlignmentFar); f.SetLineAlignment(StringAlignmentCenter);
    if (!wrap) f.SetFormatFlags(f.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsNoClip); FontFamily *ff = font(); if (!ff) return;
    float px = size * g_s; GraphicsPath p; RectF b; p.AddString(t.c_str(), -1, ff, bold ? FontStyleBold : FontStyleRegular, px, RectF(x * g_s, y * g_s, w * g_s, h * g_s), &f); p.GetBounds(&b);
    if (!wrap && b.Width > w * g_s) { Matrix m; float k = w * g_s / b.Width, cy = (y + h / 2) * g_s, cx = align == LEFT ? x * g_s : align == MIDDLE ? (x + w / 2) * g_s : (x + w) * g_s; m.Translate(cx, cy); m.Scale(k, k); m.Translate(-cx, -cy); p.Transform(&m); p.GetBounds(&b); }      // too long: a little smaller
    bool ink = colour == C_INK || colour == C_INKDIM;
    if (!ink) { Matrix m; m.Translate(0.8f * g_s, 0.9f * g_s); GraphicsPath *q = p.Clone(); q->Transform(&m); SolidBrush k(Color(170, 0, 0, 0)); g.FillPath(&k, q); delete q; Pen o(Color(150, 0, 0, 0), 1.1f * g_s); o.SetLineJoin(LineJoinRound); g.DrawPath(&o, &p); }
    if (colour == C_GOLD || colour == C_GLOW) { LinearGradientBrush k(PointF(0, b.Y - 1), PointF(0, b.Y + b.Height + 1), colour == C_GOLD ? Color(255, 255, 232, 150) : Color(255, 255, 250, 215), colour == C_GOLD ? Color(255, 206, 142, 30) : Color(255, 255, 196, 64)); g.FillPath(&k, &p); return; }
    SolidBrush k(colour == C_LIGHT ? Color(255, 240, 234, 220) : colour == C_DIM ? Color(255, 158, 150, 134) : colour == C_INK ? Color(255, 66, 26, 8) : colour == C_INKDIM ? Color(255, 134, 92, 44) : Color(255, 255, 140, 110)); g.FillPath(&k, &p);
}

// ---------------------------------------------------------------- settings
struct Value { std::string v; W name; };
struct Row { const wchar_t *label; const char *sec, *key, *def; const wchar_t *help; bool onoff; std::vector<Value> vals; int sel; };
static std::vector<Row> g_rows; static int g_tab; static const int TAB_ROWS[2][6] = { { 0, 1, 2, 3, 4, 11 }, { 5, 6, 7, 8, 9, 10 } };
static int g_scrW, g_scrH;
static void makeRows() {
    std::vector<Value> scales, onoff = { { "1", T(L"включено", L"on") }, { "0", T(L"выключено", L"off") } }; for (const char *k : { "1", "1.25", "1.5", "1.75", "2", "2.5", "3", "3.5", "4" }) scales.push_back({ k, W(L"×") + W(k, k + strlen(k)) });
    auto with = [&](const wchar_t *a) { auto v = scales; v.insert(v.begin(), Value{ "auto", a }); return v; };
    wchar_t r[80]; swprintf(r, 80, T(L"экран: %d × %d", L"screen: %d × %d"), g_scrW, g_scrH);
    g_rows = {
        { T(L"Разрешение", L"Resolution"), "Display", "Width", "auto", T(L"Размер картинки. Если он больше монитора, картинка будет уменьшена до экрана.", L"Size of the picture. If it is larger than the monitor, it is shrunk to the screen."), false, { { "auto", r }, { "1280x720", L"1280 × 720" }, { "1600x900", L"1600 × 900" }, { "1920x1080", L"1920 × 1080" }, { "2560x1440", L"2560 × 1440" }, { "3440x1440", L"3440 × 1440" }, { "3840x2160", L"3840 × 2160 (4K)" } } },
        { T(L"Масштаб интерфейса", L"Interface scale"), "Interface", "Scale", "auto", T(L"Панели, кнопки, шрифты, меню и курсор.", L"Panels, buttons, letters, menus and the pointer."), false, with(T(L"авто", L"auto")) },
        { T(L"Масштаб поля боя", L"Battlefield scale"), "World", "Scale", "auto", T(L"Меньше масштаб: видно больше карты. Больше: всё крупнее.", L"Smaller: more of the map is seen. Larger: everything is bigger."), false, with(T(L"как у интерфейса", L"same as interface")) },
        { T(L"Вывод", L"Output"), "Display", "Api", "d3d11", T(L"Если один способ не работает, попробуйте другой.", L"If one does not work, try the other."), false, { { "d3d11", L"Direct3D 11" }, { "vulkan", L"Vulkan (DXVK)" } } },
        { T(L"Вертикальная синхронизация", L"Vertical sync"), "Display", "VSync", "1", T(L"Убирает разрывы картинки. Без неё кадров больше.", L"No tearing. Without it there are more frames."), true, onoff },
        { T(L"Земля 4x", L"Ground 4x"), "Textures", "Terrain", "1", T(L"Поверхность карты в 4 раза подробнее.", L"The ground of the map with 4 times the detail."), true, onoff },
        { T(L"Интерфейс и предметы 4x", L"Interface and objects 4x"), "Textures", "Sprites", "1", T(L"Панели, шрифты, деревья, камни и постройки карты.", L"Panels, letters, trees, rocks and buildings of the map."), true, onoff },
        { T(L"Текстуры отрядов 4x", L"Unit textures 4x"), "Textures", "Units", "1", T(L"Рисунок на отрядах и зданиях до 4 раз подробнее.", L"The surface of units and buildings with up to 4 times the detail."), true, onoff },
        { T(L"Эффекты 4x", L"Effects 4x"), "Textures", "Effects", "1", T(L"Огонь, дым, взрывы и заклинания.", L"Fire, smoke, explosions and spells."), true, onoff },
        { T(L"Подробность отрядов", L"Unit detail"), "World", "UnitDetail", "auto", T(L"×8 чётче всего, но нагружает процессор. Мало кадров: поставьте ×4 или ×2.", L"×8 is the sharpest but needs a fast processor. Few frames: choose ×4 or ×2."), false, { { "auto", T(L"авто", L"auto") }, { "1", L"×1" }, { "2", L"×2" }, { "4", L"×4" }, { "8", L"×8" } } },
        { T(L"Сглаживание", L"Smoothing"), "Textures", "Smooth", "1", T(L"Мягкие края при увеличении. Без него видны крупные точки.", L"Soft edges when enlarged. Without it you see large pixels."), true, onoff },
        { T(L"Плавное движение", L"Smooth motion"), "World", "SmoothMotion", "1", T(L"Шаги и ход отрядов без рывков. Повороты остаются как в игре.", L"Units walk without jerks. They turn as in the original game."), true, onoff } };
}
static void loadRows(bool defaults = false) {
    makeRows();
    for (auto &r : g_rows) {
        std::string v = defaults ? r.def : iniGet(r.sec, r.key, r.def); if (!defaults && &r == &g_rows[0]) { std::string h = iniGet("Display", "Height", "auto"); v = atoi(v.c_str()) > 0 && atoi(h.c_str()) > 0 ? std::to_string(atoi(v.c_str())) + "x" + std::to_string(atoi(h.c_str())) : "auto"; }
        r.sel = -1; for (size_t i = 0; i < r.vals.size(); i++) if (same(r.vals[i].v, v.c_str())) r.sel = (int)i;
        if (r.sel < 0) { r.sel = (int)r.vals.size(); r.vals.push_back({ v, W(v.begin(), v.end()) }); }      // written by hand: kept as it is
    }
}
static void storeRows() {
    for (auto &r : g_rows) {
        const std::string &v = r.vals[r.sel].v; if (&r != &g_rows[0]) { iniSet(r.sec, r.key, v); continue; }
        size_t x = v.find('x'); iniSet("Display", "Width", x == std::string::npos ? "auto" : v.substr(0, x)); iniSet("Display", "Height", x == std::string::npos ? "auto" : v.substr(x + 1));
    }
}
static W viewInfo() {      // the same arithmetic as in glide3x.dll
    const std::string &r = g_rows[0].vals[g_rows[0].sel].v; size_t x = r.find('x'); double sw = x == std::string::npos ? g_scrW : atof(r.c_str()), sh = x == std::string::npos ? g_scrH : atof(r.c_str() + x + 1);
    auto num = [](std::string v) { for (char &c : v) if (c == ',') c = '.'; return atof(v.c_str()); };
    double u = num(g_rows[1].vals[g_rows[1].sel].v), w = num(g_rows[2].vals[g_rows[2].sel].v); if (u <= 0) u = max(1., sh / 720); u = max(.5, min(u, min(sh / 480, sw / 640))); if (w <= 0) w = u; w = max(.5, min(w, min((sh - 48 * u) / 432, (sw - 128 * u) / 512)));
    wchar_t b[160]; swprintf(b, 160, T(L"Интерфейс ×%.4g, поле боя ×%.4g. Видно %.0f × %.0f точек карты, в исходной игре 512 × 432.", L"Interface ×%.4g, battlefield ×%.4g. You see %.0f × %.0f points of the map, the original game shows 512 × 432."), floor(u * 100 + .5) / 100, floor(w * 100 + .5) / 100, (sw - 128 * u) / w, (sh - 48 * u) / w); if (g_ru) for (wchar_t *c = b; *c; c++) if (*c == '.' && c[1] >= '0' && c[1] <= '9') *c = ','; return b;
}

// ---------------------------------------------------------------- what is on the screen
enum { H_NONE, H_DOOR, H_PLAY = 4, H_EXIT, H_SET, H_TAB, H_OK = 9, H_CANCEL, H_DEF, H_UPDATE, H_ROW = 20, H_LESS = 40, H_MORE = 60 };
static const char *const MODES[3] = { "original", "classic", "remaster" };
static const wchar_t *name(int i) { return i == 0 ? T(L"Исходная игра", L"Original game") : i == 1 ? T(L"Оригинальные текстуры", L"Original graphics") : T(L"Ремастер", L"Remaster"); }
static const wchar_t *about(int i) {
    return i == 0 ? T(L"Всё как до установки: без новых текстур, масштаба и исправлений", L"As before the installation: no new textures, no scale, no fixes") : i == 1 ? T(L"Графика как в исходной игре, но высокое разрешение, масштаб и исправления", L"The look of the original game with high resolution, scale and fixes")
        : T(L"Текстуры 4x, чёткие отряды и эффекты, масштаб и исправления", L"4x textures, sharp units and effects, scale and fixes");
}
static const float DOOR[3][4] = { { 49, 210, 143, 182 }, { 243, 202, 156, 202 }, { 448, 209, 143, 182 } };
static const float PLATE_Y = 377, PLATE_W = 164, PLATE_H = 28;
static const float WX = 77, WY = 62;                             // the settings window
static const float RX = 95, RY = 121, RW = 297, RH = 21;         // its rows
static const float VX = 250, VW = 142;                           // the value with its arrows
static bool g_settings; static int g_mode = 2, g_hot, g_down; static float g_fade[3], g_lit; static W g_note;
static HWND g_wnd; static bool g_quit;
static W g_newer; static const float UPD[4] = { 420, 24, 164, 28 };      // a newer version and its button
static bool in(float x, float y, float a, float b, float w, float h) { return x >= a && y >= b && x < a + w && y < b + h; }
static bool dead(int row) { return g_mode == 1 && row >= 5 && row <= 10; }      // has no meaning with the original pictures
static int hit(float x, float y) {
    if (!g_settings) {
        for (int i = 0; i < 3; i++) if (in(x, y, DOOR[i][0], DOOR[i][1], DOOR[i][2], DOOR[i][3]) || in(x, y, DOOR[i][0] + DOOR[i][2] / 2 - PLATE_W / 2, PLATE_Y, PLATE_W, PLATE_H)) return H_DOOR + i;
        if (!g_newer.empty() && in(x, y, UPD[0], UPD[1], UPD[2], UPD[3])) return H_UPDATE;
        return in(x, y, 172, 438, 298, 34) ? H_PLAY : in(x, y, 68, 407, 49, 62) ? H_EXIT : in(x, y, 524, 406, 67, 64) ? H_SET : H_NONE;
    }
    x -= WX; y -= WY; if (in(x, y, 28, 41, 216, 66)) return H_TAB; if (in(x, y, 254, 41, 204, 66)) return H_TAB + 1;
    if (in(x, y, 405, 281, 49, 62)) return H_OK; if (in(x, y, 44, 281, 49, 62)) return H_CANCEL; if (in(x, y, 213, 248, 61, 45)) return H_DEF;
    if (in(x, y, RX, RY, RW, RH * 6)) { int r = TAB_ROWS[g_tab][min(5, (int)((y - RY) / RH))]; if (r < 0) return H_NONE; if (!g_rows[r].onoff && x >= VX) return x < VX + VW / 2 ? H_LESS + r : H_MORE + r; return H_ROW + r; }
    return H_NONE;
}
static void draw(Graphics &g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeBilinear); auto st = [&](int h) { return g_hot != h ? 0 : g_down == h ? 1 : 2; };
    pic(g, I_MENU, 0, 0, 640, 480); text(g, T(L"Р Е М А С Т Е Р", L"R E M A S T E R"), 330, 166, 190, 20, 12.5f, C_GOLD);
    if (!g_settings) { if (st(H_EXIT)) pic(g, I_EXIT + st(H_EXIT) - 1, 68, 407, 49, 62); if (st(H_SET)) pic(g, I_OPTIONS + st(H_SET) - 1, 524, 406, 67, 64); }
    for (int i = 0; i < 3; i++) {
        const float *d = DOOR[i]; if (i == g_mode) pic(g, I_GLOW + i, d[0] - 24, d[1] - 24, d[2] + 48, d[3] + 48, g_fade[i]);
        pic(g, I_FIGURE + i, d[0], d[1], d[2], d[3], g_fade[i]);
    }
    for (int i = 0; i < 3; i++) { float x = DOOR[i][0] + DOOR[i][2] / 2 - PLATE_W / 2; bool on = i == g_mode, hot = g_hot == H_DOOR + i && !g_settings; pic(g, I_PLATE + (on ? 1 : hot ? 2 : 0), x, PLATE_Y, PLATE_W, PLATE_H);
        SolidBrush k(Color(on ? 165 : hot ? 80 : 125, 0, 0, 0)); g.FillRectangle(&k, (x + 13) * g_s, (PLATE_Y + 2.5f) * g_s, (PLATE_W - 26) * g_s, (PLATE_H - 5) * g_s); text(g, name(i), x + 16, PLATE_Y, PLATE_W - 32, PLATE_H, 11.5f, on ? C_GOLD : C_LIGHT); }
    if (!g_newer.empty()) { bool hot = g_hot == H_UPDATE; pic(g, I_PLATE + (hot ? 2 : 1), UPD[0], UPD[1], UPD[2], UPD[3]); SolidBrush k(Color(hot ? 110 : 165, 0, 0, 0)); g.FillRectangle(&k, (UPD[0] + 13) * g_s, (UPD[1] + 2.5f) * g_s, (UPD[2] - 26) * g_s, (UPD[3] - 5) * g_s);
        text(g, T(L"Обновить до ", L"Update to ") + g_newer, UPD[0] + 16, UPD[1], UPD[2] - 32, UPD[3], 11.5f, hot ? C_GLOW : C_GOLD); }
    int shown = g_hot >= H_DOOR && g_hot < H_DOOR + 3 && !g_settings ? g_hot - H_DOOR : g_mode;
    text(g, g_note.empty() ? about(shown) : g_note, 124, 406, 394, 16, 10.5f, g_note.empty() ? C_LIGHT : C_RED);
    text(g, T(L"И Г Р А Т Ь", L"P L A Y"), 172, 438, 298, 34, 19 + g_lit, g_lit > .5f ? C_GLOW : C_GOLD);
    if (!g_settings) return;
    SolidBrush dim(Color(150, 0, 0, 0)); g.FillRectangle(&dim, 0, 0, g_w, g_h); pic(g, I_WINDOW, WX, WY, 486, 344); Matrix keep; g.GetTransform(&keep); g.TranslateTransform((float)lroundf(WX * g_s), (float)lroundf(WY * g_s));
    pic(g, I_TAB + g_tab * 2, g_tab ? 254 : 177, g_tab ? 42 : 41, 67, 64); if (st(H_TAB + !g_tab)) pic(g, I_TAB + !g_tab * 2 + (st(H_TAB + !g_tab) == 1 ? 0 : 1), g_tab ? 177 : 254, g_tab ? 41 : 42, 67, 64);
    text(g, T(L"Экран и масштаб", L"Screen and scale"), 32, 62, 138, 22, 13.5f, g_tab == 0 ? C_INK : C_INKDIM, RIGHT); text(g, T(L"Качество", L"Quality"), 328, 62, 120, 22, 13.5f, g_tab == 1 ? C_INK : C_INKDIM, LEFT);
    if (st(H_OK)) pic(g, I_OK + st(H_OK) - 1, 405, 281, 49, 62); if (st(H_CANCEL)) pic(g, I_CANCEL + st(H_CANCEL) - 1, 44, 281, 49, 62); if (st(H_DEF)) pic(g, I_DEFAULT + st(H_DEF) - 1, 213, 246, 61, 47);
    W help; for (int n = 0; n < 6; n++) {
        int i = TAB_ROWS[g_tab][n]; if (i < 0) continue; Row &r = g_rows[i]; float y = RY + n * RH; bool hot = g_hot == H_ROW + i || g_hot == H_LESS + i || g_hot == H_MORE + i, off = dead(i) || g_mode == 0;
        if (hot) { SolidBrush k(Color(34, 255, 210, 110)); g.FillRectangle(&k, (RX - 3) * g_s, y * g_s, (RW + 6) * g_s, RH * g_s); help = dead(i) ? T(L"Выбрана исходная графика: этот переключатель сейчас не действует.", L"The original graphics are chosen: this switch has no effect now.") : r.help; }
        text(g, r.label, RX, y, 152, RH, 10.5f, off ? C_DIM : C_LIGHT, LEFT); const W &v = r.vals[r.sel].name;
        if (r.onoff) { bool on = r.vals[r.sel].v != "0"; pic(g, I_KNOB + on, VX + 22, y + 3, 16.5f, 15, off ? .45f : 1); text(g, v, VX + 44, y, 90, RH, 10.5f, off ? C_DIM : on ? C_GOLD : C_LIGHT, LEFT); continue; }
        int a = g_hot == H_LESS + i ? (g_down == g_hot ? 1 : 2) : 0, b = g_hot == H_MORE + i ? (g_down == g_hot ? 1 : 2) : 0;
        pic(g, I_LEFT + a, VX, y + 2.5f, 13.5f, 16); pic(g, I_RIGHT + b, VX + VW - 13.5f, y + 2.5f, 13.5f, 16); text(g, v, VX + 15, y, VW - 30, RH, 10.5f, off ? C_DIM : C_GOLD);
    }
    if (help.empty()) help = g_hot == H_OK ? T(L"Сохранить", L"Save") : g_hot == H_CANCEL ? T(L"Вернуться без сохранения", L"Back without saving") : g_hot == H_DEF ? T(L"Вернуть значения по умолчанию", L"Back to the default values") : g_mode == 0 ? T(L"Выбрана исходная игра: настройки начнут действовать в двух других режимах.", L"The original game is chosen: the settings work in the two other modes.") : g_tab == 0 ? viewInfo() : W(T(L"Действует после перезапуска игры.", L"Takes effect when the game is started again."));
    text(g, g_note.empty() ? help : g_note, 129, 309, 227, 32, 9.2f, g_note.empty() ? C_LIGHT : C_RED, MIDDLE, false, true); g.SetTransform(&keep);
}
static bool settle(float dt) {      // moves the fades on, true while something still moves
    bool m = false; auto to = [&](float &v, float t, float k) { if (fabsf(v - t) < .01f) { v = t; return; } v += (v < t ? 1 : -1) * min(fabsf(t - v), dt * k); m = true; };
    for (int i = 0; i < 3; i++) to(g_fade[i], i == g_mode ? 1.f : g_hot == H_DOOR + i && !g_settings ? .6f : 0.f, 5); to(g_lit, g_hot == H_PLAY && !g_settings ? 1.f : 0.f, 8); return m;
}

// ---------------------------------------------------------------- actions
static bool saveIni() { std::string now; if ((readFile(iniPath(), now) && now == g_ini) || writeFile(iniPath(), g_ini)) return true; g_note = T(L"Не удалось записать takremaster.ini", L"takremaster.ini could not be written"); return false; }
static void choose(int m) { g_note.clear(); if (m == g_mode) return; g_mode = m; iniSet("Mode", "Game", MODES[m]); saveIni(); }
static bool running() {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e = { sizeof e }; bool r = false;
    for (BOOL k = Process32FirstW(s, &e); k; k = Process32NextW(s, &e)) if (!_wcsicmp(e.szExeFile, L"Kingdoms.exe") || !_wcsicmp(e.szExeFile, L"KINGDOMS.icd") || !_wcsicmp(e.szExeFile, L"ironplague.icd")) r = true;
    CloseHandle(s); return r;
}
// The library needs Glide to be chosen in the game's settings. The original game gets back the choice that was there before the set was installed.
static int wantedRenderer() {
    if (g_mode != 0) return 4; std::string j; if (!readFile(g_dir + L"takremaster\\installed.json", j)) return -1; size_t a = j.find("\"renderer\""); if (a == std::string::npos) return -1; a = j.find(':', a); if (a == std::string::npos) return -1;
    for (a++; a < j.size() && isspace((u_char)j[a]); a++) {} return j.compare(a, 4, "null") == 0 ? -2 : a < j.size() && isdigit((u_char)j[a]) ? atoi(j.c_str() + a) : -1;      // -2: nothing was chosen before the installation, -1: not known
}
static void play() {
    wchar_t t[8]; bool dry = GetEnvironmentVariableW(L"TAKR_DRY", t, 8) > 0; g_note.clear(); W exe = g_dir + L"Kingdoms.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) { g_note = T(L"Рядом нет Kingdoms.exe: лаунчер должен лежать в папке игры", L"No Kingdoms.exe here: the launcher belongs into the folder of the game"); return; }
    if (g_mode != 0 && GetFileAttributesW((g_dir + L"glide3x.dll").c_str()) == INVALID_FILE_ATTRIBUTES) { g_note = T(L"Нет glide3x.dll: установите ремастер ещё раз", L"glide3x.dll is missing: install the remaster again"); return; }
    if (!dry && running()) { g_note = T(L"Игра уже запущена", L"The game is running already"); return; }
    iniSet("Mode", "Game", MODES[g_mode]); if (!saveIni()) return; int r = wantedRenderer();
    if (dry) { char b[64]; snprintf(b, sizeof b, "start mode %s renderer %d\n", MODES[g_mode], r); writeFile(g_dir + L"dry.txt", b); g_quit = true; return; }
    if (r >= 0) { HKEY k; if (!RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Cavedog Entertainment\\Kingdoms\\RendererOptions", 0, 0, 0, KEY_READ | KEY_WRITE, 0, &k, 0)) { DWORD v = (DWORD)-1, n = 4; if (RegQueryValueExW(k, L"RendererType", 0, 0, (BYTE *)&v, &n) || v != (DWORD)r) { v = r; RegSetValueExW(k, L"RendererType", 0, REG_DWORD, (BYTE *)&v, 4); } RegCloseKey(k); } }
    if (r == -2) RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\Cavedog Entertainment\\Kingdoms\\RendererOptions", L"RendererType");
    STARTUPINFOW s = { sizeof s }; PROCESS_INFORMATION p = {}; W c = L"\"" + exe + L"\""; if (!CreateProcessW(exe.c_str(), &c[0], 0, 0, FALSE, 0, 0, g_dir.c_str(), &s, &p)) { wchar_t m[90]; swprintf(m, 90, T(L"Игра не запустилась, ошибка %lu", L"The game did not start, error %lu"), GetLastError()); g_note = m; return; }
    AllowSetForegroundWindow(p.dwProcessId); CloseHandle(p.hThread); CloseHandle(p.hProcess); g_quit = true;
}
// ---------------------------------------------------------------- new versions: GitHub is only asked for the number of the latest release. takremaster\Uninstall.exe shows what is new and does the update
static const wchar_t *const SITE = L"https://github.com/Danpiel/tak-kingdoms-remaster";
static ULONGLONG numberOf(const W &v) { unsigned a = 0, b = 0, c = 0; wchar_t rest; return swscanf(v.c_str(), L"%u.%u.%u%c", &a, &b, &c, &rest) == 3 ? (ULONGLONG)a << 48 | (ULONGLONG)b << 32 | (ULONGLONG)c << 16 : 0; }
static ULONGLONG ownNumber() {      // from the resource with the version
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(1), RT_VERSION); const BYTE *p = r ? (const BYTE *)LockResource(LoadResource(0, r)) : 0; for (DWORD i = 0, n = r ? SizeofResource(0, r) : 0; p && i + sizeof(VS_FIXEDFILEINFO) <= n; i += 4) { auto f = (const VS_FIXEDFILEINFO *)(p + i); if (f->dwSignature == 0xFEEF04BD) return (ULONGLONG)f->dwFileVersionMS << 32 | (f->dwFileVersionLS & 0xFFFF0000); } return ~0ull;
}
static W newerVersion() {      // empty without one, and without internet too
    wchar_t other[300], host[200] = L"", path[300] = L"", to[600] = L""; DWORD n = GetEnvironmentVariableW(L"TAKR_UPDATES", other, 300); W u = W(n > 0 && n < 300 ? other : SITE) + L"/releases/latest";
    URL_COMPONENTS c = { sizeof c }; c.lpszHostName = host; c.dwHostNameLength = 200; c.lpszUrlPath = path; c.dwUrlPathLength = 300; if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) return L"";
    HINTERNET s = WinHttpOpen(L"TAK-Remaster", 4, 0, 0, 0), l = 0, q = 0; if (!s) s = WinHttpOpen(L"TAK-Remaster", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0); if (!s) return L"";      // 4: the proxy of Windows, since 8.1
    DWORD tls = 0x800, stay = WINHTTP_DISABLE_REDIRECTS, size = sizeof to; WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, 4); WinHttpSetTimeouts(s, 10000, 10000, 10000, 10000); W v;
    if ((l = WinHttpConnect(s, host, c.nPort, 0)) && (q = WinHttpOpenRequest(l, L"HEAD", path, 0, 0, 0, c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) && WinHttpSetOption(q, WINHTTP_OPTION_DISABLE_FEATURE, &stay, 4) && WinHttpSendRequest(q, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(q, 0) && WinHttpQueryHeaders(q, WINHTTP_QUERY_LOCATION, 0, to, &size, 0)) {
        W t = to; size_t a = t.rfind(L"/tag/v"); if (a != W::npos) v = t.substr(a + 6); }      // the address leads to the release with its number: .../releases/tag/v1.2.3
    if (q) WinHttpCloseHandle(q); if (l) WinHttpCloseHandle(l); WinHttpCloseHandle(s); return numberOf(v) > ownNumber() ? v : L"";
}
static bool wantsUpdates() { return !same(iniGet("Launcher", "Updates", "1"), "0"); }
static DWORD WINAPI lookForUpdate(void *w) { W v = newerVersion(); if (!v.empty()) PostMessageW((HWND)w, WM_APP, 0, (LPARAM)new W(v)); return 0; }
static void startUpdate() {
    g_note.clear(); W dir = g_dir.substr(0, g_dir.size() - 1), exe = g_dir + L"takremaster\\Uninstall.exe", c = L"\"" + exe + L"\" --update \"" + dir + L"\""; STARTUPINFOW s = { sizeof s }; PROCESS_INFORMATION p = {};
    if (CreateProcessW(exe.c_str(), &c[0], 0, 0, FALSE, 0, 0, dir.c_str(), &s, &p)) { AllowSetForegroundWindow(ASFW_ANY); CloseHandle(p.hThread); CloseHandle(p.hProcess); return; }
    if ((INT_PTR)ShellExecuteW(0, L"open", (W(SITE) + L"/releases/latest").c_str(), 0, 0, SW_SHOWNORMAL) <= 32) g_note = T(L"Не удалось открыть обновление", L"The update could not be opened");
}
static void change(int r, int by) { Row &q = g_rows[r]; int n = (int)q.vals.size(); q.sel = q.onoff ? (q.sel + 1) % n : max(0, min(n - 1, q.sel + by)); g_note.clear(); }
static void openSettings() { g_note.clear(); loadRows(); g_settings = true; g_hot = 0; }
static void closeSettings(bool save) { std::string old = g_ini; if (save) { storeRows(); if (!saveIni()) { g_ini = old; return; } } g_note.clear(); g_settings = false; g_hot = 0; }
static void press(int h) {
    if (h >= H_DOOR && h < H_DOOR + 3) choose(h - H_DOOR); else if (h == H_PLAY) play(); else if (h == H_UPDATE) startUpdate(); else if (h == H_EXIT) g_quit = true; else if (h == H_SET) openSettings();
    else if (h == H_TAB || h == H_TAB + 1) g_tab = h - H_TAB; else if (h == H_OK || h == H_CANCEL) closeSettings(h == H_OK); else if (h == H_DEF) { loadRows(true); g_note.clear(); }
    else if (h >= H_MORE) change(h - H_MORE, 1); else if (h >= H_LESS) change(h - H_LESS, -1); else if (h >= H_ROW && g_rows[h - H_ROW].onoff) change(h - H_ROW, 1);
}
static void key(int k) {
    if (g_settings) { if (k == VK_ESCAPE) closeSettings(false); else if (k == VK_RETURN) closeSettings(true); else if (k == VK_TAB) { g_tab = !g_tab; g_hot = 0; }
        else if (k == VK_UP || k == VK_DOWN) { const int *t = TAB_ROWS[g_tab]; int n = t[5] < 0 ? 5 : 6, at = -1; for (int i = 0; i < n; i++) if (g_hot >= H_ROW && g_hot % 20 == t[i]) at = i; at = at < 0 ? (k == VK_DOWN ? 0 : n - 1) : (at + (k == VK_DOWN ? 1 : n - 1)) % n; g_hot = H_ROW + t[at]; }
        else if ((k == VK_LEFT || k == VK_RIGHT || k == VK_SPACE) && g_hot >= H_ROW) change(g_hot % 20, k == VK_LEFT ? -1 : 1); return; }
    if (k == VK_ESCAPE) g_quit = true; else if (k == VK_RETURN) play(); else if (k == VK_LEFT) choose(max(0, g_mode - 1)); else if (k == VK_RIGHT) choose(min(2, g_mode + 1)); else if (k == VK_F2) openSettings();
}

// ---------------------------------------------------------------- the window
static Bitmap *g_back;
static void refresh() { if (g_wnd) { InvalidateRect(g_wnd, 0, FALSE); SetTimer(g_wnd, 1, 15, 0); if (g_quit) DestroyWindow(g_wnd); } }
static void move(float x, float y) { int h = hit(x, y); if (h != g_hot) { g_hot = h; refresh(); } }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM l) {
    float x = GET_X_LPARAM(l) / g_s, y = GET_Y_LPARAM(l) / g_s;
    switch (m) {
    case WM_NCHITTEST: { POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(w, &p); return g_down || hit(p.x / g_s, p.y / g_s) ? HTCLIENT : HTCAPTION; }      // the window is moved by any place without a button
    case WM_MOUSEMOVE: { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, w }; TrackMouseEvent(&t); move(x, y); return 0; }
    case WM_MOUSELEAVE: case WM_NCMOUSEMOVE: if (!g_down && g_hot) { g_hot = 0; refresh(); } return 0;
    case WM_LBUTTONDOWN: move(x, y); g_down = g_hot; SetCapture(w); refresh(); return 0;
    case WM_LBUTTONUP: { int d = g_down; g_down = 0; ReleaseCapture(); move(x, y); if (d && d == g_hot) press(d); refresh(); return 0; }
    case WM_LBUTTONDBLCLK: move(x, y); if (g_hot >= H_DOOR && g_hot < H_DOOR + 3) { choose(g_hot - H_DOOR); play(); } else { g_down = g_hot; SetCapture(w); } refresh(); return 0;
    case WM_NCLBUTTONDBLCLK: return 0;
    case WM_CAPTURECHANGED: if (g_down) { g_down = 0; refresh(); } return 0;
    case WM_MOUSEWHEEL: if (g_settings && g_hot >= H_ROW && !g_rows[g_hot % 20].onoff) { change(g_hot % 20, GET_WHEEL_DELTA_WPARAM(a) > 0 ? 1 : -1); refresh(); } return 0;
    case WM_KEYDOWN: key((int)a); refresh(); return 0;
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursorW(0, g_hot ? IDC_HAND : IDC_ARROW)); return TRUE; } break;
    case WM_TIMER: { static DWORD last; DWORD n = GetTickCount(); float dt = min(50u, (UINT)(n - last)) / 1000.f; last = n; if (!settle(max(dt, .015f))) KillTimer(w, 1); InvalidateRect(w, 0, FALSE); return 0; }
    case WM_APP: { W *v = (W *)l; g_newer = *v; delete v; refresh(); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(w, &p); if (!g_back) g_back = new Bitmap(g_w, g_h, PixelFormat32bppPARGB); { Graphics g(g_back); draw(g); } Graphics o(d); o.SetCompositingMode(CompositingModeSourceCopy); o.DrawImage(g_back, 0, 0, g_w, g_h); EndPaint(w, &p); return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, a, l);
}
// Checks without a window: takr --do "click 120 300; key 13; shot a.png"; every step goes through the same functions as the mouse.
static void shot(const W &p) {
    while (settle(.05f)) {} Bitmap b(g_w, g_h, PixelFormat32bppPARGB); { Graphics g(&b); draw(g); }
    UINT n = 0, z = 0; GetImageEncodersSize(&n, &z); std::vector<BYTE> m(z); ImageCodecInfo *c = (ImageCodecInfo *)m.data(); GetImageEncoders(n, z, c); for (UINT i = 0; i < n; i++) if (!wcscmp(c[i].MimeType, L"image/png")) b.Save(p.c_str(), &c[i].Clsid, 0);
}
static void script(const wchar_t *s) {
    W t = s; size_t a = 0; while (a < t.size() && !g_quit) {
        size_t b = t.find(L';', a); if (b == W::npos) b = t.size(); W c = t.substr(a, b - a); a = b + 1; while (!c.empty() && c[0] == ' ') c.erase(0, 1); float x = 0, y = 0;
        if (swscanf(c.c_str(), L"click %f %f", &x, &y) == 2) { g_hot = hit(x, y); press(g_hot); g_hot = hit(x, y); } else if (swscanf(c.c_str(), L"move %f %f", &x, &y) == 2) g_hot = hit(x, y); else if (swscanf(c.c_str(), L"hold %f %f", &x, &y) == 2) g_down = g_hot = hit(x, y);
        else if (swscanf(c.c_str(), L"key %f", &x) == 1) key((int)x); else if (swscanf(c.c_str(), L"scale %f", &x) == 1) { g_s = x; g_w = (int)lroundf(640 * g_s); g_h = (int)lroundf(480 * g_s); } else if (c.compare(0, 5, L"shot ") == 0) shot(c.substr(5));
    }
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    wchar_t p[MAX_PATH * 2]; GetModuleFileNameW(0, p, MAX_PATH * 2); g_dir = p; g_dir.resize(g_dir.rfind(L'\\') + 1); int n = 0; wchar_t **v = CommandLineToArgvW(GetCommandLineW(), &n); const wchar_t *steps = n > 2 && !wcscmp(v[1], L"--do") ? v[2] : 0;
    typedef BOOL(WINAPI * Aware)(HANDLE); if (auto f = (Aware)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4); else SetProcessDPIAware();
    if (!steps) { CreateMutexW(0, FALSE, L"TAK Remaster launcher"); if (GetLastError() == ERROR_ALREADY_EXISTS) { HWND o = FindWindowW(L"TakRemasterLauncher", 0); if (o) { ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; } }
    ULONG_PTR tok; GdiplusStartupInput gi; if (GdiplusStartup(&tok, &gi, 0) != Ok) return 1;
    readFile(iniPath(), g_ini); if (g_ini.compare(0, 3, "\xEF\xBB\xBF") == 0) g_ini.erase(0, 3); std::string m = iniGet("Mode", "Game", "remaster"); for (int i = 0; i < 3; i++) if (same(m, MODES[i])) g_mode = i;
    std::string lang = iniGet("Launcher", "Language", "auto"); HKL kl[32]; int nk = GetKeyboardLayoutList(32, kl); g_ru = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN || PRIMARYLANGID(GetUserDefaultLangID()) == LANG_RUSSIAN; for (int i = 0; i < nk; i++) if (PRIMARYLANGID(LOWORD((UINT_PTR)kl[i])) == LANG_RUSSIAN) g_ru = true; if (same(lang, "ru")) g_ru = true; else if (same(lang, "en")) g_ru = false;
    g_scrW = GetSystemMetrics(SM_CXSCREEN); g_scrH = GetSystemMetrics(SM_CYSCREEN); RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0); g_s = min((wa.bottom - wa.top) * .8f / 480, (wa.right - wa.left) * .8f / 640); g_s = max(1.f, min(g_s, 4.f)); g_w = (int)lroundf(640 * g_s); g_h = (int)lroundf(480 * g_s); loadRows();
    while (settle(.05f)) {}
    if (steps) { if (wantsUpdates() && GetEnvironmentVariableW(L"TAKR_UPDATES", 0, 0)) g_newer = newerVersion(); script(steps); return 0; }
    auto icon = [&](int cx, int cy) { HANDLE h = LoadImageW(0, (g_dir + L"takremaster\\launcher\\launcher.ico").c_str(), IMAGE_ICON, cx, cy, LR_LOADFROMFILE); return (HICON)(h ? h : LoadImageW(inst, L"LAUNCHER", IMAGE_ICON, cx, cy, 0)); };
    WNDCLASSEXW c = { sizeof c, CS_DBLCLKS, proc, 0, 0, inst, icon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)), 0, 0, 0, L"TakRemasterLauncher", icon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)) }; RegisterClassExW(&c);
    g_wnd = CreateWindowExW(WS_EX_APPWINDOW, c.lpszClassName, L"TAK Remaster", WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, wa.left + (wa.right - wa.left - g_w) / 2, wa.top + (wa.bottom - wa.top - g_h) / 2, g_w, g_h, 0, 0, inst, 0); if (!g_wnd) return 1;
    if (wantsUpdates()) { HANDLE t = CreateThread(0, 0, lookForUpdate, g_wnd, 0, 0); if (t) CloseHandle(t); }
    ShowWindow(g_wnd, SW_SHOW); SetForegroundWindow(g_wnd); MSG q; while (GetMessageW(&q, 0, 0, 0) > 0) { TranslateMessage(&q); DispatchMessageW(&q); } return 0;
}
