#ifndef UNICODE
#define UNICODE
#endif
#define NOMINMAX
#include "system.h"
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <hidusage.h>
#include <hidpi.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>
#include <cstdio>
#include <vector>
#include <map>
#include "gesture.h"
#include "update.h"
namespace G = Gdiplus;

enum Action { OFF, VOLUME, BRIGHT, MEDIA, TABS, ZOOM, DESKTOPS, ACTIONS };
enum Tap { TAP_OFF, TAP_MUTE, TAP_PLAY, TAP_SHOT, TAP_TAPU, TAP_DESKTOP, TAPS };
const wchar_t* TAP_NAME[] = {L"Off", L"Mute", L"Play or pause", L"Screenshot", L"Open Tapu", L"Show the desktop"};
const wchar_t* ACTION_NAME[] = {L"Off", L"Volume", L"Screen brightness", L"Video and music position", L"Browser tabs", L"Zoom", L"Switch desktops"};
const DWORD COLOR[] = {0xff5c6675, 0xff5fd0c0, 0xffffc24b, 0xffff8b7e, 0xffb9a5f5, 0xffa4d45e, 0xff8ccbee};
const DWORD INK = 0xff0d1420;
enum { WM_TRAY = WM_APP + 1, WM_BRIGHT, WM_MEDIA, WM_SHOWME, WM_NOTAPU, WM_UPDATE };
enum { ID_COMBO = 100, ID_TAP = 106, ID_WIDTH = 110, ID_SPEED, ID_BOTTOM, ID_KEY, ID_ISLAND, ID_LOGIN, ID_COPY, ID_OPEN = 200, ID_PAUSE, ID_QUIT, ID_NEW, ID_AUTO };
enum { T_HUD = 1, T_WATCH, T_DEMO, T_UPDATE };

struct Settings { DWORD act[4] = {BRIGHT, VOLUME, TABS, MEDIA}, width = 9, speed = 100, tap[2] = {TAP_TAPU, TAP_MUTE}, bottom = 0, key = 1, island = 0, look = 1; } set;
bool paused = false, demo = false;
HINSTANCE inst; HWND mainWnd, hudWnd; HANDLE wake; UINT taskbarMsg;
Gesture gest; Volume vol; Update update;
std::atomic<int> wantBright{-1}, wantLook{0}, brightNow{-1}; std::atomic<double> wantSeek{-1}; std::atomic<HMONITOR> slideMon{nullptr};
std::atomic<bool> hold{false}, needKey{true}, keyHeld{false}, keyUsed{false}; bool keyWas = false; std::atomic<ULONGLONG> noClickUntil{0};

double now() { static LARGE_INTEGER f; LARGE_INTEGER c; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }

// ---------- saved settings ----------
const wchar_t *KEY = L"Software\\TapuEdge", *OLD_KEY = L"Software\\Kinara", *RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
struct Item { const wchar_t* n; DWORD* v; DWORD lo, hi; };
std::vector<Item> items() { return {{L"Left", &set.act[LEFT], 0, ACTIONS - 1}, {L"Right", &set.act[RIGHT], 0, ACTIONS - 1}, {L"Top", &set.act[TOP], 0, ACTIONS - 1}, {L"Bottom", &set.act[BOTTOM], 0, ACTIONS - 1}, {L"Width", &set.width, 4, 18}, {L"Speed", &set.speed, 40, 200}, {L"TapLeft", &set.tap[0], 0, TAPS - 1}, {L"TapRight", &set.tap[1], 0, TAPS - 1}, {L"SlidesInIsland", &set.island, 0, 1}, {L"BottomTap", &set.bottom, 0, 1}, {L"NeedKey", &set.key, 0, 1}, {L"LookForUpdates", &set.look, 0, 1}}; }
void applySettings() { needKey = set.key && !paused; gest.cfg.edge = (float)set.width; gest.cfg.corners = (set.tap[0] ? 1 : 0) | (set.tap[1] ? 2 : 0); gest.cfg.bottomTap = set.bottom; gest.cfg.enabled = 0; for (int i = 0; i < 4; i++) if (set.act[i]) gest.cfg.enabled |= 1u << i; }
bool loadSettings() {
  HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, KEY, 0, KEY_READ, &k) && RegOpenKeyExW(HKEY_CURRENT_USER, OLD_KEY, 0, KEY_READ, &k)) return false;   // settings of Kinara, the old name, are used again
  for (auto& i : items()) { DWORD v, n = 4, t; if (!RegQueryValueExW(k, i.n, nullptr, &t, (BYTE*)&v, &n) && t == REG_DWORD && v >= i.lo && v <= i.hi) *i.v = v; }
  RegCloseKey(k); return true;
}
void saveSettings() { applySettings(); HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr)) return; for (auto& i : items()) RegSetValueExW(k, i.n, 0, REG_DWORD, (BYTE*)i.v, 4); RegCloseKey(k); }
bool atLogin() { return !RegGetValueW(HKEY_CURRENT_USER, RUN, L"TapuEdge", RRF_RT_REG_SZ, nullptr, nullptr, nullptr); }
void setLogin(bool on) {
  HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN, 0, KEY_WRITE, &k)) return;
  if (on) { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring s = L"\"" + std::wstring(p) + L"\" --hidden"; RegSetValueExW(k, L"TapuEdge", 0, REG_SZ, (BYTE*)s.c_str(), DWORD(s.size() + 1) * 2); }
  else RegDeleteValueW(k, L"TapuEdge");
  RegCloseKey(k);
}

// ---------- worker ----------
DWORD WINAPI worker(void*) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Brightness br; Media md;
  brightNow = br.get();
  for (;;) {
    WaitForSingleObject(wake, INFINITE);
    int look = wantLook.exchange(0);
    if (look == BRIGHT) { br.mon = slideMon; brightNow = br.get(); PostMessageW(mainWnd, WM_BRIGHT, 0, 0); }
    if (look == MEDIA) { double p = 0, l = 0; bool ok = md.look(p, l); PostMessageW(mainWnd, WM_MEDIA, ok ? WPARAM(p * 1000) : 0, ok ? LPARAM(l * 1000) : 0); }
    for (int b; (b = wantBright.exchange(-1)) >= 0;) { br.set(b); brightNow = b; }
    double s = wantSeek.exchange(-1); if (s >= 0) md.seek(s);
  }
}

// ---------- holds the pointer still during a slide ----------
LRESULT CALLBACK mouseHook(int code, WPARAM w, LPARAM l) {
  static bool ate = false;
  if (code == HC_ACTION && !(((MSLLHOOKSTRUCT*)l)->flags & LLMHF_INJECTED)) {
    if (hold && (w == WM_MOUSEMOVE || w == WM_MOUSEWHEEL || w == WM_MOUSEHWHEEL)) return 1;
    if (w == WM_LBUTTONDOWN && (hold || GetTickCount64() < noClickUntil)) { ate = true; return 1; }
    if (w == WM_LBUTTONUP && ate) { ate = false; return 1; }
  }
  return CallNextHookEx(nullptr, code, w, l);
}
void addKey(std::vector<INPUT>& v, WORD scan, DWORD flags) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = scan; i.ki.dwFlags = KEYEVENTF_SCANCODE | flags; v.push_back(i); }
LRESULT CALLBACK keyHook(int code, WPARAM w, LPARAM l) {
  static Trigger tr; auto k = (KBDLLHOOKSTRUCT*)l;
  if (code != HC_ACTION || (k->flags & LLKHF_INJECTED) || (!needKey && !tr.down)) return CallNextHookEx(nullptr, code, w, l);
  if (keyUsed) tr.used = true;
  bool press = w == WM_KEYDOWN || w == WM_SYSKEYDOWN, ext = k->flags & LLKHF_EXTENDED, isTr = k->scanCode == 0x29 && !ext, mod = false;
  for (int m : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN}) if (GetAsyncKeyState(m) & 0x8000) mod = true;
  bool isMod = (k->vkCode >= VK_LSHIFT && k->vkCode <= VK_RMENU) || k->vkCode == VK_LWIN || k->vkCode == VK_RWIN;
  if (!isTr && isMod) return CallNextHookEx(nullptr, code, w, l);      // Shift while sliding = fine control
  Trigger::Do d = tr.key(isTr, press, mod, now());
  if (isTr && press && tr.down && !keyHeld) keyUsed = false;
  keyHeld = tr.down;
  if (d == Trigger::PASS) return CallNextHookEx(nullptr, code, w, l);
  if (d == Trigger::EAT) return 1;
  std::vector<INPUT> v; addKey(v, 0x29, 0); addKey(v, 0x29, KEYEVENTF_KEYUP); if (d == Trigger::TYPE_FIRST) addKey(v, (WORD)k->scanCode, ext ? KEYEVENTF_EXTENDEDKEY : 0);
  SendInput((UINT)v.size(), v.data(), sizeof(INPUT)); return 1;
}
DWORD WINAPI hookThread(void*) { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); SetWindowsHookExW(WH_MOUSE_LL, mouseHook, inst, 0); SetWindowsHookExW(WH_KEYBOARD_LL, keyHook, inst, 0); MSG m; while (GetMessageW(&m, nullptr, 0, 0)) DispatchMessageW(&m); return 0; }

// ---------- the Tapu island ----------
CRITICAL_SECTION msgLock; std::string msgOut; HANDLE msgWake; std::atomic<bool> islandOk{false}; std::atomic<ULONGLONG> askedAt{0};
void toIsland(const char* act, float level = -1, const std::wstring& text = L"", const std::wstring& sub = L"") {
  auto a = [](const std::wstring& w) { std::string s; for (wchar_t c : w) s += c >= 32 && c < 127 && c != '"' && c != '\\' ? (char)c : ' '; return s; };
  char b[256]; int n = snprintf(b, sizeof b, "{\"act\":\"%s\"", act); if (level >= 0) n += snprintf(b + n, sizeof b - n, ",\"level\":%.3f", level);
  snprintf(b + n, sizeof b - n, ",\"text\":\"%s\",\"sub\":\"%s\"}\n", a(text).c_str(), a(sub).c_str());
  EnterCriticalSection(&msgLock); msgOut = b; LeaveCriticalSection(&msgLock); SetEvent(msgWake);
}
bool viaIsland() { ULONGLONG t = askedAt; return set.island && islandOk && (!t || GetTickCount64() - t < 400); }
DWORD WINAPI islandThread(void*) {
  HANDLE p = INVALID_HANDLE_VALUE;
  for (bool first = true;; first = false) {
    std::string m; WaitForSingleObject(msgWake, first ? 0 : 3000);
    EnterCriticalSection(&msgLock); m.swap(msgOut); LeaveCriticalSection(&msgLock);
    bool open = m.find("\"open\"") != std::string::npos;
    if (p == INVALID_HANDLE_VALUE) p = CreateFileW(L"\\\\.\\pipe\\tapu-island", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
    if (p == INVALID_HANDLE_VALUE) { islandOk = false; if (open) PostMessageW(mainWnd, WM_NOTAPU, 0, 0); continue; }
    if (m.empty()) m = "{\"act\":\"hello\"}\n";
    DWORD n = 0; char r = 0; askedAt = GetTickCount64();
    bool ok = WriteFile(p, m.data(), (DWORD)m.size(), &n, nullptr) && ReadFile(p, &r, 1, &n, nullptr) && n == 1; askedAt = 0;
    if (!ok) { CloseHandle(p); p = INVALID_HANDLE_VALUE; islandOk = false; if (open) PostMessageW(mainWnd, WM_NOTAPU, 0, 0); } else if (!open) islandOk = r == '1';
  }
}

// ---------- the light on the screen edge ----------
struct Hud { Edge edge = RIGHT; Action act = VOLUME; float level = 0; std::wstring text, sub; bool plain = false; int alpha = 0; double until = 0; HMONITOR mon = nullptr; } hud;
UINT dpiOf(HMONITOR m) { static auto f = (HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*))GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor"); UINT x = 96, y; if (f) f(m, 0, &x, &y); return x; }
const wchar_t* fontName() { static const wchar_t* n = nullptr; if (!n) for (auto f : {L"Segoe UI", L"Tahoma", L"Arial", L"DejaVu Sans", L"Liberation Sans"}) if (G::FontFamily(f).IsAvailable()) { n = f; break; } return n ? n : L"Arial"; }
void round(G::GraphicsPath& p, float x, float y, float w, float h, float r) { r = min(r, min(w, h) / 2); float d = r * 2; p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90); p.CloseFigure(); }
void fillRound(G::Graphics& g, DWORD c, float x, float y, float w, float h, float r) { if (w <= 0 || h <= 0) return; G::GraphicsPath p; round(p, x, y, w, h, r); G::SolidBrush b(c); g.FillPath(&b, &p); }
void icon(G::Graphics& g, Action a, float x, float y, float s, DWORD c, bool muted = false) {   // s = size, x/y = top left
  G::SolidBrush b(c); G::Pen p(c, s * .11f); p.SetStartCap(G::LineCapRound); p.SetEndCap(G::LineCapRound);
  auto L = [&](float x1, float y1, float x2, float y2) { g.DrawLine(&p, x + x1 * s, y + y1 * s, x + x2 * s, y + y2 * s); };
  if (a == BRIGHT) { g.FillEllipse(&b, x + s * .3f, y + s * .3f, s * .4f, s * .4f); for (int i = 0; i < 8; i++) { float k = i * .7854f, cx = cosf(k), cy = sinf(k); L(.5f + cx * .34f, .5f + cy * .34f, .5f + cx * .45f, .5f + cy * .45f); } }
  if (a == VOLUME) { G::PointF q[] = {{x + s * .06f, y + s * .36f}, {x + s * .22f, y + s * .36f}, {x + s * .46f, y + s * .14f}, {x + s * .46f, y + s * .86f}, {x + s * .22f, y + s * .64f}, {x + s * .06f, y + s * .64f}}; g.FillPolygon(&b, q, 6); if (muted) { L(.62f, .36f, .92f, .64f); L(.92f, .36f, .62f, .64f); } else { g.DrawArc(&p, x + s * .36f, y + s * .32f, s * .34f, s * .36f, -50, 100); g.DrawArc(&p, x + s * .3f, y + s * .14f, s * .62f, s * .72f, -48, 96); } }
  if (a == MEDIA) { G::PointF q[] = {{x + s * .22f, y + s * .12f}, {x + s * .86f, y + s * .5f}, {x + s * .22f, y + s * .88f}}; g.FillPolygon(&b, q, 3); }
  if (a == TABS) { g.DrawRectangle(&p, x + s * .1f, y + s * .3f, s * .8f, s * .54f); L(.1f, .3f, .1f, .16f); L(.1f, .16f, .46f, .16f); L(.46f, .16f, .46f, .3f); }
  if (a == DESKTOPS) { g.DrawRectangle(&p, x + s * .08f, y + s * .26f, s * .36f, s * .48f); g.FillRectangle(&b, x + s * .56f, y + s * .26f, s * .38f, s * .48f); }
  if (a == ZOOM) { g.DrawEllipse(&p, x + s * .1f, y + s * .1f, s * .56f, s * .56f); L(.6f, .6f, .88f, .88f); L(.27f, .38f, .49f, .38f); L(.38f, .27f, .38f, .49f); }
}
void drawHud() {
  MONITORINFO mi{sizeof mi}; if (!GetMonitorInfoW(hud.mon, &mi)) return;
  float s = dpiOf(hud.mon) / 96.f; RECT m = mi.rcMonitor; int mw = m.right - m.left, mh = m.bottom - m.top;
  bool vertical = hud.edge == LEFT || hud.edge == RIGHT;
  float len = (vertical ? mh * .56f : mw * .56f); int W, H, X, Y; const float thick = 12 * s, pillH = 46 * s, pad = 34 * s;
  if (vertical) { W = int(330 * s); H = int(len + pad * 2); Y = m.top + (mh - H) / 2; X = hud.edge == LEFT ? m.left : m.right - W; }
  else { W = int(len + 240 * s); H = int(84 * s); X = m.left + (mw - W) / 2; Y = hud.edge == TOP ? m.top : m.bottom - H; }
  HDC scr = GetDC(nullptr), dc = CreateCompatibleDC(scr); BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB}; void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); if (!bmp) { DeleteDC(dc); ReleaseDC(nullptr, scr); return; }
  HGDIOBJ old = SelectObject(dc, bmp);
  {
    G::Bitmap img(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits); G::Graphics g(&img); g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.SetTextRenderingHint(G::TextRenderingHintAntiAlias); g.Clear(G::Color(0, 0, 0, 0));
    DWORD c = COLOR[hud.act], track = 0xd00d1420; float lv = max(0.f, min(1.f, hud.level));
    G::FontFamily fam(fontName()); G::Font big(&fam, 21 * s, G::FontStyleBold, G::UnitPixel), small_(&fam, 14 * s, G::FontStyleRegular, G::UnitPixel);
    G::StringFormat sf(G::StringFormat::GenericTypographic()); sf.SetLineAlignment(G::StringAlignmentCenter); sf.SetFormatFlags(sf.GetFormatFlags() | G::StringFormatFlagsMeasureTrailingSpaces);
    G::RectF tb, sb; g.MeasureString(hud.text.c_str(), -1, &big, G::PointF(0, 0), &sf, &tb); if (!hud.sub.empty()) g.MeasureString(hud.sub.c_str(), -1, &small_, G::PointF(0, 0), &sf, &sb);
    float pw = 16 * s + 22 * s + 9 * s + tb.Width + (hud.sub.empty() ? 0 : 8 * s + sb.Width) + 18 * s, px, py;
    if (vertical) {
      float x = hud.edge == LEFT ? -thick : W - thick, y0 = pad, tip = y0 + len * (1 - lv);     // half of the bar is outside, so it is flush with the screen
      if (!hud.plain) { fillRound(g, track, x, y0, thick * 2, len, thick); if (lv > .004f) fillRound(g, c, x, tip, thick * 2, len * lv, thick); }
      px = hud.edge == LEFT ? thick + 10 * s : W - thick - 10 * s - pw; py = max(0.f, min(H - pillH, (hud.plain ? H / 2.f : tip) - pillH / 2));
    } else {
      float y = hud.edge == TOP ? -thick : H - thick, x0 = (W - len) / 2, tip = x0 + len * lv;
      if (!hud.plain) { fillRound(g, track, x0, y, len, thick * 2, thick); if (lv > .004f) fillRound(g, c, x0, y, len * lv, thick * 2, thick); }
      px = max(0.f, min(W - pw, (hud.plain ? W / 2.f : tip) - pw / 2)); py = hud.edge == TOP ? thick + 10 * s : H - thick - 10 * s - pillH;
    }
    fillRound(g, 0xf20d1420, px, py, pw, pillH, 16 * s);
    icon(g, hud.act, px + 16 * s, py + pillH / 2 - 11 * s, 22 * s, c, hud.act == VOLUME && hud.sub == L"muted");
    G::SolidBrush wh(0xffffffff), dim(0xffb9c3cf); g.DrawString(hud.text.c_str(), -1, &big, G::RectF(px + 47 * s, py, tb.Width + 4 * s, pillH), &sf, &wh);
    if (!hud.sub.empty()) g.DrawString(hud.sub.c_str(), -1, &small_, G::RectF(px + 55 * s + tb.Width, py + 1 * s, sb.Width + 4 * s, pillH), &sf, &dim);
  }
  POINT at{X, Y}, zero{0, 0}; SIZE sz{W, H}; BLENDFUNCTION bf{AC_SRC_OVER, 0, (BYTE)hud.alpha, AC_SRC_ALPHA};
  UpdateLayeredWindow(hudWnd, scr, &at, &sz, dc, &zero, 0, &bf, ULW_ALPHA);
  SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); ReleaseDC(nullptr, scr);
}
void showHud(double ms) {
  bool fresh = !hud.alpha; hud.alpha = 255; hud.until = now() + ms; drawHud();
  if (fresh) SetWindowPos(hudWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  SetTimer(mainWnd, T_HUD, 30, nullptr);
}
void hudTick() {
  if (now() < hud.until || gest.state == Gesture::SLIDE) return;
  hud.alpha -= 34; if (hud.alpha <= 0) { hud.alpha = 0; ShowWindow(hudWnd, SW_HIDE); KillTimer(mainWnd, T_HUD); return; }
  BLENDFUNCTION bf{AC_SRC_OVER, 0, (BYTE)hud.alpha, AC_SRC_ALPHA}; UpdateLayeredWindow(hudWnd, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &bf, ULW_ALPHA);
}

// ---------- what a slide does ----------
struct Slide { Action act = OFF; float value = 0, carry = 0, travel = 0; bool ready = false, failed = false; double pos = 0, len = 0; POINT cursor{}; } sl;
std::wstring clock_(double s) { int t = int(s + .5); wchar_t b[32]; if (t >= 3600) swprintf(b, 32, L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); else swprintf(b, 32, L"%d:%02d", t / 60, t % 60); return b; }
void key(WORD vk, bool up) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = vk; i.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0); SendInput(1, &i, sizeof i); }
void chord(std::initializer_list<WORD> k) { for (WORD v : k) key(v, false); for (auto i = k.end(); i != k.begin();) key(*--i, true); }
void paintSlide(double ms = 900) {
  static const char* ACT[] = {"", "volume", "brightness", "media", "tabs", "zoom", "desktops"};
  hud.act = sl.act; hud.sub.clear(); hud.plain = false;
  if (sl.act == VOLUME || sl.act == BRIGHT) {
    if (sl.failed) { hud.text = sl.act == VOLUME ? L"No sound device" : L"No brightness control"; hud.plain = true; }
    else { hud.level = sl.value; hud.text = std::to_wstring(int(sl.value * 100 + .5f)); }
  } else if (sl.act == MEDIA) {
    if (sl.failed) { hud.text = L"Nothing is playing"; hud.plain = true; }
    else { hud.level = sl.len ? float(sl.pos / sl.len) : 0; hud.text = clock_(sl.pos); hud.sub = L"of " + clock_(sl.len); }
  } else { hud.plain = true; hud.text = sl.act == DESKTOPS ? (sl.value < 0 ? L"Desktop on the left" : L"Desktop on the right") : sl.act == TABS ? (sl.value < 0 ? L"Previous tab" : L"Next tab") : (sl.value < 0 ? L"Zoom out" : L"Zoom in"); }
  if (viaIsland()) { toIsland(ACT[sl.act], hud.plain ? -1 : hud.level, hud.text, hud.sub); if (hud.alpha) { hud.alpha = 0; ShowWindow(hudWnd, SW_HIDE); } return; }
  showHud(ms);
}
void begin(Edge e) {
  sl = {}; sl.act = (Action)set.act[e]; GetCursorPos(&sl.cursor); hud.edge = e; hud.mon = MonitorFromPoint(sl.cursor, MONITOR_DEFAULTTOPRIMARY); slideMon = hud.mon; hold = true;
  if (sl.act == VOLUME) { sl.ready = vol.open(); sl.failed = !sl.ready; sl.value = vol.muted() ? 0 : vol.get(); paintSlide(); }
  if (sl.act == BRIGHT || sl.act == MEDIA) { wantLook = sl.act; SetEvent(wake); }
}
void move(float mm) {
  bool vertical = hud.edge == LEFT || hud.edge == RIGHT; float full = (vertical ? gest.h : gest.w) * .85f, d = mm / full * set.speed / 100;
  if (GetAsyncKeyState(VK_SHIFT) & 0x8000) d /= 4;                                            // fine control
  if (sl.act == VOLUME && sl.ready) { sl.value = max(0.f, min(1.f, sl.value + d)); if (sl.value > 0 && vol.muted()) vol.mute(false); vol.set(sl.value); paintSlide(); }
  if (sl.act == BRIGHT) { if (!sl.ready) { sl.carry += d; return; } int was = int(sl.value * 100 + .5f); sl.value = max(0.f, min(1.f, sl.value + d)); int v = int(sl.value * 100 + .5f); if (v != was) { wantBright = v; SetEvent(wake); } paintSlide(); }
  if (sl.act == MEDIA) { if (!sl.ready) { sl.carry += d; return; } sl.pos = max(0., min(sl.len, sl.pos + d * min(sl.len, 1200.))); paintSlide(); }
  if (sl.act == TABS || sl.act == ZOOM || sl.act == DESKTOPS) {
    if (!demo) SetCursorPos(sl.cursor.x, sl.cursor.y);
    sl.travel += mm * set.speed / 100; const float step = sl.act == DESKTOPS ? 22.f : sl.act == TABS ? 10.f : 7.f;
    while (fabsf(sl.travel) >= step) {
      int dir = sl.travel > 0 ? 1 : -1; sl.travel -= dir * step; sl.value = (float)dir;
      if (!demo) { if (sl.act == DESKTOPS) chord({VK_CONTROL, VK_LWIN, WORD(dir < 0 ? VK_LEFT : VK_RIGHT)}); else if (sl.act == TABS) { key(VK_CONTROL, false); if (dir < 0) key(VK_SHIFT, false); key(VK_TAB, false); key(VK_TAB, true); if (dir < 0) key(VK_SHIFT, true); key(VK_CONTROL, true); }
        else { INPUT i{}; i.type = INPUT_MOUSE; i.mi.dwFlags = MOUSEEVENTF_WHEEL; i.mi.mouseData = DWORD(dir * WHEEL_DELTA); key(VK_CONTROL, false); SendInput(1, &i, sizeof i); key(VK_CONTROL, true); } }
      paintSlide();
    }
  }
}
void finish() { hold = false; if (sl.act == MEDIA && sl.ready && !demo) { wantSeek = sl.pos; SetEvent(wake); } if (hud.alpha) hud.until = now() + 700; sl.act = OFF; }
void handle(const Event& e) {
  if (e.kind == EV_BEGIN) begin(e.edge); else if (e.kind == EV_MOVE) move(e.delta); else if (e.kind == EV_END) finish();
  else if (e.kind == EV_CORNER_TAP) {
    int t = set.tap[e.edge == LEFT ? 0 : 1];
    if (t == TAP_TAPU) return toIsland("open");
    if (demo && t != TAP_MUTE) return;
    if (t == TAP_PLAY) { key(VK_MEDIA_PLAY_PAUSE, false); key(VK_MEDIA_PLAY_PAUSE, true); }
    if (t == TAP_SHOT) chord({VK_LWIN, VK_SHIFT, 'S'});
    if (t == TAP_DESKTOP) chord({VK_LWIN, 'D'});
    if (t != TAP_MUTE || !vol.open()) return;
    bool m = !vol.muted(); vol.mute(m); POINT p; GetCursorPos(&p); hud.mon = MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY); hud.edge = RIGHT; hud.act = VOLUME; hud.plain = false; hud.level = m ? 0 : vol.get(); hud.text = m ? L"Sound off" : std::to_wstring(int(vol.get() * 100 + .5f)); hud.sub = m ? L"muted" : L""; if (m) hud.text = L"Off"; if (viaIsland()) toIsland("volume", hud.level, hud.text, hud.sub); else showHud(1100);
  } else if (e.kind == EV_BOTTOM_TAP) { key(VK_MEDIA_PLAY_PAUSE, false); key(VK_MEDIA_PLAY_PAUSE, true); }
}

// ---------- fingers ----------
Contact seen[10]; int seenN = 0; double lastFrame = 0; POINT touchCursor{};
void frame(const Contact* c, int n) {
  double t = now(); lastFrame = t; seenN = min(n, 10); for (int i = 0; i < seenN; i++) seen[i] = c[i];
  if (IsWindowVisible(mainWnd)) { RECT r{0, 0, 10000, 10000}; InvalidateRect(mainWnd, &r, FALSE); }
  bool held = keyHeld, allowed = !paused && (!set.key || held || demo);
  if (set.key && held && !keyWas && gest.state == Gesture::DEAD && n == 1) gest.state = Gesture::IDLE;    // the finger was there before the key: start now
  keyWas = held;
  bool was = gest.state == Gesture::IDLE; if (was && n) GetCursorPos(&touchCursor);
  bool zone = gest.tapZone();
  Event e = gest.frame(c, n, t, allowed);
  if (gest.tapZone() || (zone && gest.state == Gesture::IDLE)) noClickUntil = GetTickCount64() + 330; else if (zone) noClickUntil = 0;
  if (e.kind == EV_BEGIN && !demo) SetCursorPos(touchCursor.x, touchCursor.y);
  if (e.kind != EV_NONE || gest.tapZone()) keyUsed = true;
  handle(e);
}
struct Finger { USHORT link; float x0, x1, y0, y1; bool hasConf; };
struct Pad { std::vector<BYTE> pp; std::vector<Finger> fingers; float w = 105, h = 65; std::vector<Contact> pending; int got = 0, expect = 0; bool ok = false; };
std::map<HANDLE, Pad> pads; int padCount = 0; std::wstring details; unsigned long reports = 0;
float toMm(const HIDP_VALUE_CAPS& v) {
  int e = v.UnitsExp & 15; if (e > 7) e -= 16; float k = powf(10, (float)e), span = float(v.PhysicalMax - v.PhysicalMin);
  if ((v.Units & 15) == 1) return span * k * 10; if ((v.Units & 15) == 3) return span * k * 25.4f; return 0;
}
void parsePad(Pad& p, HANDLE h) {
  auto pp = (PHIDP_PREPARSED_DATA)p.pp.data(); HIDP_CAPS caps; if (HidP_GetCaps(pp, &caps) != HIDP_STATUS_SUCCESS || caps.UsagePage != 0x0D || caps.Usage != 0x05) return;
  USHORT vn = caps.NumberInputValueCaps; std::vector<HIDP_VALUE_CAPS> v(vn ? vn : 1); if (HidP_GetValueCaps(HidP_Input, v.data(), &vn, pp) != HIDP_STATUS_SUCCESS) return;
  std::map<USHORT, Finger> f; std::map<USHORT, int> have; float wmm = 0, hmm = 0;
  for (int i = 0; i < vn; i++) {
    auto& c = v[i]; if (c.UsagePage != 1) continue;
    USHORT lo = c.IsRange ? c.Range.UsageMin : c.NotRange.Usage, hi = c.IsRange ? c.Range.UsageMax : lo;
    LONG a = c.LogicalMin, b = c.LogicalMax; if (b <= a) { a = 0; b = c.BitSize < 31 ? (1L << c.BitSize) - 1 : 0x7fffffff; }
    if (lo <= 0x30 && hi >= 0x30) { f[c.LinkCollection].x0 = (float)a; f[c.LinkCollection].x1 = (float)b; have[c.LinkCollection] |= 1; if (!wmm) wmm = toMm(c); }
    if (lo <= 0x31 && hi >= 0x31) { f[c.LinkCollection].y0 = (float)a; f[c.LinkCollection].y1 = (float)b; have[c.LinkCollection] |= 2; if (!hmm) hmm = toMm(c); }
  }
  std::vector<HIDP_BUTTON_CAPS> bc(caps.NumberInputButtonCaps + 1); USHORT bn = caps.NumberInputButtonCaps; if (bn) HidP_GetButtonCaps(HidP_Input, bc.data(), &bn, pp);
  for (auto& k : f) if (have[k.first] == 3) {
    k.second.link = k.first; k.second.hasConf = false; bool tip = false;
    for (int i = 0; i < bn; i++) if (bc[i].LinkCollection == k.first && bc[i].UsagePage == 0x0D) { USHORT lo = bc[i].IsRange ? bc[i].Range.UsageMin : bc[i].NotRange.Usage, hi = bc[i].IsRange ? bc[i].Range.UsageMax : lo; if (lo <= 0x47 && hi >= 0x47) k.second.hasConf = true; if (lo <= 0x42 && hi >= 0x42) tip = true; }
    if (tip) p.fingers.push_back(k.second);
  }
  if (wmm > 30 && wmm < 300) p.w = wmm;
  if (hmm > 20 && hmm < 200) p.h = hmm;
  p.ok = !p.fingers.empty();
  wchar_t b[400]; UINT nl = 0; GetRawInputDeviceInfoW(h, RIDI_DEVICENAME, nullptr, &nl); std::wstring name(nl + 1, 0); GetRawInputDeviceInfoW(h, RIDI_DEVICENAME, &name[0], &nl);
  swprintf(b, 400, L"pad ok=%d fingers=%d size=%.1fx%.1f mm (reported %.1fx%.1f) report=%d bytes conf=%d x=%.0f..%.0f y=%.0f..%.0f\r\n", p.ok, (int)p.fingers.size(), p.w, p.h, wmm, hmm, caps.InputReportByteLength, p.ok && p.fingers[0].hasConf, p.ok ? p.fingers[0].x0 : 0, p.ok ? p.fingers[0].x1 : 0, p.ok ? p.fingers[0].y0 : 0, p.ok ? p.fingers[0].y1 : 0);
  details += std::wstring(name.c_str()) + L"\r\n" + b;
}
Pad& openPad(HANDLE h) {
  auto it = pads.find(h); if (it != pads.end()) return it->second;
  Pad& p = pads[h]; UINT n = 0; GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, nullptr, &n); if (!n) return p;
  p.pp.resize(n); if (GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, p.pp.data(), &n) != UINT(-1)) parsePad(p, h);
  return p;
}
void report(Pad& p, BYTE* r, ULONG n) {
  auto pp = (PHIDP_PREPARSED_DATA)p.pp.data(); ULONG count = 0;
  if (HidP_GetUsageValue(HidP_Input, 0x0D, 0, 0x54, &count, pp, (PCHAR)r, n) != HIDP_STATUS_SUCCESS) return;     // another kind of report
  reports++;
  // Some touchpads send many fingers in more than one report. Only the first one has the count.
  if (count) { p.expect = (int)count; p.got = 0; p.pending.clear(); }
  else if (p.got >= p.expect) { p.expect = p.got = 0; p.pending.clear(); frame(nullptr, 0); return; }
  for (auto& f : p.fingers) {
    if (p.got >= p.expect) break;
    ULONG id = 0, x = 0, y = 0;
    if (HidP_GetUsageValue(HidP_Input, 0x0D, f.link, 0x51, &id, pp, (PCHAR)r, n) != HIDP_STATUS_SUCCESS || HidP_GetUsageValue(HidP_Input, 1, f.link, 0x30, &x, pp, (PCHAR)r, n) != HIDP_STATUS_SUCCESS || HidP_GetUsageValue(HidP_Input, 1, f.link, 0x31, &y, pp, (PCHAR)r, n) != HIDP_STATUS_SUCCESS) continue;
    USAGE u[16]; ULONG un = 16; bool tip = false, sure = !f.hasConf;
    if (HidP_GetUsages(HidP_Input, 0x0D, f.link, u, &un, pp, (PCHAR)r, n) == HIDP_STATUS_SUCCESS) for (ULONG i = 0; i < un; i++) { if (u[i] == 0x42) tip = true; if (u[i] == 0x47) sure = true; }
    p.got++;
    if (tip && sure) p.pending.push_back({(int)id, (x - f.x0) / (f.x1 - f.x0) * p.w, (y - f.y0) / (f.y1 - f.y0) * p.h});    // not sure = a palm
  }
  if (p.got >= p.expect) { if (gest.state == Gesture::IDLE) { gest.w = p.w; gest.h = p.h; } frame(p.pending.data(), (int)p.pending.size()); }
}
void rawInput(LPARAM l) {
  static std::vector<BYTE> b; UINT n = 0; GetRawInputData((HRAWINPUT)l, RID_INPUT, nullptr, &n, sizeof(RAWINPUTHEADER)); if (!n) return;
  if (b.size() < n) b.resize(n);
  if (GetRawInputData((HRAWINPUT)l, RID_INPUT, b.data(), &n, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
  auto r = (RAWINPUT*)b.data(); if (r->header.dwType != RIM_TYPEHID || demo) return;
  Pad& p = openPad(r->header.hDevice); if (!p.ok) return;
  for (DWORD i = 0; i < r->data.hid.dwCount; i++) report(p, r->data.hid.bRawData + i * r->data.hid.dwSizeHid, r->data.hid.dwSizeHid);
}
void findPads() {
  UINT n = 0; GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST)); std::vector<RAWINPUTDEVICELIST> d(n + 4); n = (UINT)d.size(); UINT g = GetRawInputDeviceList(d.data(), &n, sizeof(RAWINPUTDEVICELIST)); padCount = 0; pads.clear(); details.clear();
  if (g == UINT(-1)) return;
  for (UINT i = 0; i < g; i++) { RID_DEVICE_INFO f{}; f.cbSize = sizeof f; UINT s = sizeof f; if (d[i].dwType == RIM_TYPEHID && GetRawInputDeviceInfoW(d[i].hDevice, RIDI_DEVICEINFO, &f, &s) != UINT(-1) && f.hid.usUsagePage == 0x0D && f.hid.usUsage == 0x05 && openPad(d[i].hDevice).ok) padCount++; }
  for (auto& p : pads) if (p.second.ok) { gest.w = p.second.w; gest.h = p.second.h; }
}

// ---------- settings window: the four choices sit on the four edges ----------
HWND combo[4], tapBox[2], wWidth, wSpeed, box[4], copyBtn, newBtn; HFONT font, fontBig; float S = 1; HBRUSH bg;
const DWORD PAPER = 0xffe3ebef;
int px(float v) { return int(v * S + .5f); }
const float PX = 230, PY = 118, PW = 320, PH = 200, WW = 780, WH = 584;
void layout() {
  auto put = [](HWND h, float x, float y, float w, float hh) { SetWindowPos(h, nullptr, px(x), px(y), px(w), px(hh), SWP_NOZORDER | SWP_NOACTIVATE); };
  put(combo[TOP], PX + 50, PY - 44, 220, 300); put(combo[BOTTOM], PX + 50, PY + PH + 14, 220, 300); put(combo[LEFT], 24, PY + PH / 2 - 15, 192, 300); put(combo[RIGHT], PX + PW + 14, PY + PH / 2 - 15, 192, 300);
  put(tapBox[0], 24, PY + 2, 192, 300); put(tapBox[1], PX + PW + 14, PY + 2, 192, 300);
  put(wWidth, 134, 406, 230, 32); put(wSpeed, 134, 446, 230, 32);
  for (int i = 0; i < 4; i++) put(box[i], 420, 398 + i * 30.f, 336, 26);
  put(copyBtn, WW - 154, WH - 44, 130, 30); put(newBtn, WW - 234, 18, 210, 30);
}
void fonts(HWND w) {
  if (font) DeleteObject(font);
  font = CreateFontW(-px(15), 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  EnumChildWindows(w, [](HWND h, LPARAM) -> BOOL { SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE); return TRUE; }, 0);
}
void paint(HWND w) {
  PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps); RECT rc; GetClientRect(w, &rc); HDC mem = CreateCompatibleDC(dc); HBITMAP bm = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ o = SelectObject(mem, bm);
  {
    G::Graphics g(mem); g.SetSmoothingMode(G::SmoothingModeAntiAlias); g.Clear(G::Color(PAPER)); g.ScaleTransform(S, S); g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
    G::FontFamily fam(fontName()); G::Font h1(&fam, 22, G::FontStyleBold, G::UnitPixel), f(&fam, 15, G::FontStyleRegular, G::UnitPixel); G::SolidBrush ink(INK), soft(0xff44505f);
    auto T = [&](const wchar_t* s, G::Font& ft, float x, float y, float ww, G::Brush& b, bool mid = false) { G::StringFormat sf; if (mid) { sf.SetAlignment(G::StringAlignmentCenter); sf.SetLineAlignment(G::StringAlignmentCenter); } G::RectF r(x, y, ww, 60); g.DrawString(s, -1, &ft, r, &sf, &b); };
    T(paused ? L"Tapu Edge is paused" : set.key ? L"Hold the ` key and slide on a touchpad edge" : L"Slide on an edge of your touchpad", h1, 20, 18, 700, ink);
    // touchpad, drawn with the real edge width
    fillRound(g, INK, PX, PY, PW, PH, 18); float ex = min(60.f, gest.cfg.edge / gest.w * PW), ey = min(60.f, gest.cfg.edge / gest.h * PH), gp = 7;
    auto strip = [&](Edge e, float x, float y, float ww, float hh) { Action a = (Action)set.act[e]; bool on = gest.state == Gesture::SLIDE && gest.edge == e; DWORD c = COLOR[a]; if (a == OFF) c = 0xff2a3442; else if (!on && gest.state == Gesture::SLIDE) c = (c & 0xffffff) | 0x60000000; fillRound(g, c, x, y, ww, hh, 8); if (a) { float s = min(18.f, min(ww, hh) - 2); if (s > 7) icon(g, a, x + ww / 2 - s / 2, y + hh / 2 - s / 2, s, INK); } };
    float x0 = PX + 6, y0 = PY + 6, w0 = PW - 12, h0 = PH - 12; ex = max(8.f, ex - 6); ey = max(8.f, ey - 6);
    strip(TOP, x0 + ex + gp, y0, w0 - 2 * (ex + gp), ey); strip(BOTTOM, x0 + ex + gp, y0 + h0 - ey, w0 - 2 * (ex + gp), ey); strip(LEFT, x0, y0 + ey + gp, ex, h0 - 2 * (ey + gp)); strip(RIGHT, x0 + w0 - ex, y0 + ey + gp, ex, h0 - 2 * (ey + gp));
    fillRound(g, set.tap[1] ? 0xffffffff : 0xff2a3442, x0 + w0 - ex, y0, ex, ey, 7); fillRound(g, set.tap[0] ? 0xffffffff : 0xff2a3442, x0, y0, ex, ey, 7);
    T(L"Double-tap corner", f, 20, PY - 22, 200, soft); T(L"Double-tap corner", f, PX + PW + 10, PY - 22, 200, soft); T(L"Slide", f, 20, PY + PH / 2 - 38, 200, soft); T(L"Slide", f, PX + PW + 10, PY + PH / 2 - 38, 200, soft);
    if (!seenN) { G::SolidBrush t(0xffc8d2dc); T(padCount ? L"Touch your touchpad.\nYour finger shows here." : L"No precision touchpad found", f, PX + 40, PY + PH / 2 - 30, PW - 80, t, true); }
    for (int i = 0; i < seenN; i++) { float cx = PX + seen[i].x / gest.w * PW, cy = PY + seen[i].y / gest.h * PH; G::SolidBrush d1(0x50ffffff), d2(0xffffffff); g.FillEllipse(&d1, cx - 15, cy - 15, 30.f, 30.f); g.FillEllipse(&d2, cx - 8, cy - 8, 16.f, 16.f); }
    T(L"Edge width", f, 24, 408, 110, ink); T(L"Speed", f, 24, 448, 110, ink);
    T(padCount ? L"Hold Shift during a slide for fine control. Close this window and Tapu Edge continues near the clock." : L"Your laptop does not send finger positions to Windows, so Tapu Edge cannot work with this touchpad.", f, 20, WH - 40, 600, soft);
  }
  BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, o); DeleteObject(bm); DeleteDC(mem); EndPaint(w, &ps);
}
void showSettings() { ShowWindow(mainWnd, SW_SHOWNORMAL); SetForegroundWindow(mainWnd); InvalidateRect(mainWnd, nullptr, FALSE); }
void tray(DWORD op) { NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = mainWnd; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_TRAY; n.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED); wcscpy(n.szTip, paused ? L"Tapu Edge, paused" : L"Tapu Edge"); Shell_NotifyIconW(op, &n); }
void balloon(const std::wstring& t) { NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = mainWnd; n.uID = 1; n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_USER; n.hBalloonIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_SHARED); wcscpy(n.szInfoTitle, L"Tapu Edge"); wcsncpy(n.szInfo, t.c_str(), 250); Shell_NotifyIconW(NIM_MODIFY, &n); }
// A copy from the installer updates itself. A copy from the zip file opens the download page.
bool installed() { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring s(p); s = s.substr(0, s.find_last_of(L'\\') + 1) + L"Uninstall.exe"; return GetFileAttributesW(s.c_str()) != INVALID_FILE_ATTRIBUTES; }
void updateClick() { if (update.state != UP_FOUND && !(update.state == UP_FAILED && !update.next.empty())) update.start(false, true); else if (installed()) update.start(true, true); else ShellExecuteW(mainWnd, L"open", L"https://github.com/Nishan0879/tapu-edge#download", nullptr, nullptr, SW_SHOWNORMAL); }
void copyDetails() {
  std::wstring t = L"Tapu Edge " WIDE(EDGE_VER) L"\r\nTouchpads: " + std::to_wstring(padCount) + L"\r\n" + details + L"Reports: " + std::to_wstring(reports) + L"\r\nTapu island: " + (islandOk ? L"yes" : L"no") + L"\r\nTrigger key: " + (set.key ? L"on" : L"off") + L"\r\nBrightness: " + std::to_wstring(brightNow) + L"\r\nSound: " + (vol.open() ? L"yes" : L"no") + L"\r\n";
  if (!OpenClipboard(mainWnd)) return; EmptyClipboard(); HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * 2); memcpy(GlobalLock(m), t.c_str(), (t.size() + 1) * 2); GlobalUnlock(m); SetClipboardData(CF_UNICODETEXT, m); CloseClipboard(); SetWindowTextW(copyBtn, L"Copied");
}

// a slide played by the program itself, to test without a touchpad: --demo right|left|top|bottom|mute
int demoStep = 0; std::wstring demoEdge;
void demoTick() {
  int i = demoStep++; const float W = gest.w, H = gest.h; Contact c{1, 0, 0};
  if (demoEdge == L"mute") { int k = i % 14; c = {1, W - 5, 5}; frame(&c, i < 28 && k < 6 ? 1 : 0); if (i > 60) { KillTimer(mainWnd, T_DEMO); demo = false; } return; }
  float k = min(1.f, i / 45.f); if (demoEdge == L"right") c = {1, W - 3, H - 12 - k * 36}; else if (demoEdge == L"left") c = {1, 3, 12 + k * 26}; else if (demoEdge == L"top") c = {1, 15 + k * 60, 3}; else c = {1, 20 + k * 40, H - 3};
  if (i <= 130) frame(&c, 1); else { frame(nullptr, 0); KillTimer(mainWnd, T_DEMO); demo = false; }
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
  if (m == taskbarMsg && taskbarMsg) { tray(NIM_ADD); return 0; }
  switch (m) {
    case WM_INPUT: rawInput(b); return DefWindowProcW(w, m, a, b);
    case WM_INPUT_DEVICE_CHANGE: findPads(); InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_BRIGHT: if (sl.act == BRIGHT) { int v = brightNow; if (v < 0 && demo) v = 80; sl.failed = v < 0; sl.ready = !sl.failed; sl.value = v / 100.f; float c = sl.carry; sl.carry = 0; if (sl.ready && c) { sl.value = max(0.f, min(1.f, sl.value + c)); wantBright = int(sl.value * 100 + .5f); SetEvent(wake); } paintSlide(); } return 0;
    case WM_MEDIA: if (sl.act == MEDIA) { double p = a / 1000., l = b / 1000.; if (!l && demo) { p = 610; l = 1440; } sl.failed = l <= 0; sl.ready = !sl.failed; sl.len = l; sl.pos = max(0., min(l, p + sl.carry * min(l, 1200.))); paintSlide(); } return 0;
    case WM_TIMER:
      if (a == T_HUD) hudTick();
      if (a == T_DEMO) demoTick();
      if (a == T_UPDATE) { SetTimer(w, T_UPDATE, 12 * 3600000, nullptr); if (set.look && update.state != UP_FOUND) update.start(false, false); }
      if (a == T_WATCH && gest.state != Gesture::IDLE && now() - lastFrame > 1500) { seenN = 0; handle(gest.lift(now())); hold = false; InvalidateRect(w, nullptr, FALSE); }   // no news from the touchpad: let go
      return 0;
    case WM_COMMAND: {
      int id = LOWORD(a), code = HIWORD(a);
      if (id >= ID_COMBO && id < ID_COMBO + 4 && code == CBN_SELCHANGE) { set.act[id - ID_COMBO] = (DWORD)SendMessageW((HWND)b, CB_GETCURSEL, 0, 0); saveSettings(); InvalidateRect(w, nullptr, FALSE); }
      if ((id == ID_TAP || id == ID_TAP + 1) && code == CBN_SELCHANGE) { set.tap[id - ID_TAP] = (DWORD)SendMessageW((HWND)b, CB_GETCURSEL, 0, 0); saveSettings(); InvalidateRect(w, nullptr, FALSE); }
      bool on = b && SendMessageW((HWND)b, BM_GETCHECK, 0, 0) == BST_CHECKED;
      if (id == ID_ISLAND) { set.island = on; saveSettings(); } if (id == ID_NEW) { if ((HWND)b != newBtn) showSettings(); updateClick(); } if (id == ID_AUTO) { set.look = !set.look; saveSettings(); } if (id == ID_BOTTOM) { set.bottom = on; saveSettings(); } if (id == ID_KEY) { set.key = on; saveSettings(); InvalidateRect(w, nullptr, FALSE); } if (id == ID_LOGIN) setLogin(on); if (id == ID_COPY) copyDetails();
      if (id == ID_OPEN) showSettings(); if (id == ID_PAUSE) { paused = !paused; applySettings(); tray(NIM_MODIFY); InvalidateRect(w, nullptr, FALSE); } if (id == ID_QUIT) DestroyWindow(w);
      return 0; }
    case WM_HSCROLL: { DWORD v = (DWORD)SendMessageW((HWND)b, TBM_GETPOS, 0, 0); if ((HWND)b == wWidth) set.width = v; else if ((HWND)b == wSpeed) set.speed = v; saveSettings(); InvalidateRect(w, nullptr, FALSE); return 0; }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkColor((HDC)a, RGB(0xe3, 0xeb, 0xef)); SetTextColor((HDC)a, RGB(0x0d, 0x14, 0x20)); return (LRESULT)bg;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(w); return 0;
    case WM_DPICHANGED: { S = HIWORD(a) / 96.f; RECT* r = (RECT*)b; SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); layout(); fonts(w); InvalidateRect(w, nullptr, FALSE); return 0; }
    case WM_UPDATE: { SetWindowTextW(newBtn, update.text().c_str()); EnableWindow(newBtn, a != UP_CHECK && a != UP_LOAD && a != UP_INSTALL);
      static std::string told; if (a == UP_FOUND && !update.asked && told != update.next) { told = update.next; balloon(L"Version " + std::wstring(told.begin(), told.end()) + L" is ready. Click here to see it."); }
      return 0; }
    case WM_TRAY: if (LOWORD(b) == WM_LBUTTONUP || LOWORD(b) == NIN_BALLOONUSERCLICK) showSettings();
      if (LOWORD(b) == WM_RBUTTONUP) { POINT p; GetCursorPos(&p); HMENU mn = CreatePopupMenu(); AppendMenuW(mn, 0, ID_OPEN, L"Settings"); AppendMenuW(mn, paused ? MF_CHECKED : 0, ID_PAUSE, L"Pause"); AppendMenuW(mn, update.busy ? MF_GRAYED : 0, ID_NEW, update.text().c_str()); AppendMenuW(mn, set.look ? MF_CHECKED : 0, ID_AUTO, L"Tell me about new versions"); AppendMenuW(mn, MF_SEPARATOR, 0, nullptr); AppendMenuW(mn, 0, ID_QUIT, L"Quit Tapu Edge"); SetForegroundWindow(w); TrackPopupMenu(mn, TPM_RIGHTBUTTON, p.x, p.y, 0, w, nullptr); DestroyMenu(mn); }
      return 0;
    case WM_NOTAPU: { POINT p; GetCursorPos(&p); hud.mon = MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY); hud.edge = TOP; hud.act = TABS; hud.plain = true; hud.text = L"Tapu is not open"; hud.sub.clear(); showHud(1500); return 0; }
    case WM_SHOWME: showSettings(); return 0;
    case WM_CLOSE: ShowWindow(w, SW_HIDE); return 0;
    case WM_DESTROY: hold = false; tray(NIM_DELETE); PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(w, m, a, b);
}

#ifndef EDGE_TEST
int WINAPI wWinMain(HINSTANCE h, HINSTANCE, LPWSTR, int) {
  inst = h; int ac; wchar_t** av = CommandLineToArgvW(GetCommandLineW(), &ac); bool hidden = false, fresh = false; for (int i = 1; i < ac; i++) { if (!wcscmp(av[i], L"--hidden")) hidden = true; if (!wcscmp(av[i], L"--updated")) hidden = fresh = true; if (!wcscmp(av[i], L"--demo") && i + 1 < ac) { demo = true; demoEdge = av[i + 1]; } }
  CreateMutexW(nullptr, FALSE, L"TapuEdgeOneCopy"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(L"TapuEdgeMain", nullptr)) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(o, WM_SHOWME, 0, 0); } return 0; }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); INITCOMMONCONTROLSEX ic{sizeof ic, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
  G::GdiplusStartupInput gi; ULONG_PTR gt; G::GdiplusStartup(&gt, &gi, nullptr);
  // Kinara was the old name of this program. Close it and take over its place.
  if (HWND o = FindWindowW(L"KinaraMain", nullptr)) { PostMessageW(o, WM_COMMAND, 202, 0); for (int i = 0; i < 20 && FindWindowW(L"KinaraMain", nullptr); i++) Sleep(100); }
  if (!RegGetValueW(HKEY_CURRENT_USER, RUN, L"Kinara", RRF_RT_REG_SZ, nullptr, nullptr, nullptr)) { setLogin(true); HKEY k; if (!RegOpenKeyExW(HKEY_CURRENT_USER, RUN, 0, KEY_WRITE, &k)) { RegDeleteValueW(k, L"Kinara"); RegCloseKey(k); } }
  bool known = loadSettings(); applySettings(); taskbarMsg = RegisterWindowMessageW(L"TaskbarCreated"); bg = CreateSolidBrush(RGB(0xe3, 0xeb, 0xef));
  WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = h; c.lpszClassName = L"TapuEdgeMain"; c.hCursor = LoadCursorW(nullptr, IDC_ARROW); c.hIcon = LoadIconW(h, MAKEINTRESOURCEW(1)); RegisterClassW(&c);
  WNDCLASSW k{}; k.lpfnWndProc = DefWindowProcW; k.hInstance = h; k.lpszClassName = L"TapuEdgeLight"; RegisterClassW(&k);
  S = dpiOf(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)) / 96.f; DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN; RECT r{0, 0, px(WW), px(WH)}; AdjustWindowRect(&r, st, FALSE);
  int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN), ww = r.right - r.left, wh = r.bottom - r.top;
  hudWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"TapuEdgeLight", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, h, nullptr);
  mainWnd = CreateWindowExW(0, L"TapuEdgeMain", L"Tapu Edge", st, max(0, (sw - ww) / 2), max(0, (sh - wh) / 2), ww, wh, nullptr, nullptr, h, nullptr);
  const wchar_t* side[] = {L"Left edge", L"Right edge", L"Top edge", L"Bottom edge"};
  for (int i = 0; i < 4; i++) { combo[i] = CreateWindowExW(0, L"COMBOBOX", side[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 10, 300, mainWnd, (HMENU)(INT_PTR)(ID_COMBO + i), h, nullptr); for (auto n : ACTION_NAME) SendMessageW(combo[i], CB_ADDSTRING, 0, (LPARAM)n); SendMessageW(combo[i], CB_SETCURSEL, set.act[i], 0); }
  for (int i = 0; i < 2; i++) { tapBox[i] = CreateWindowExW(0, L"COMBOBOX", i ? L"Top right corner" : L"Top left corner", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 10, 300, mainWnd, (HMENU)(INT_PTR)(ID_TAP + i), h, nullptr); for (auto n : TAP_NAME) SendMessageW(tapBox[i], CB_ADDSTRING, 0, (LPARAM)n); SendMessageW(tapBox[i], CB_SETCURSEL, set.tap[i], 0); }
  auto bar = [&](int id, int lo, int hi, DWORD v) { HWND t = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_NOTICKS, 0, 0, 10, 10, mainWnd, (HMENU)(INT_PTR)id, h, nullptr); SendMessageW(t, TBM_SETRANGE, TRUE, MAKELPARAM(lo, hi)); SendMessageW(t, TBM_SETPAGESIZE, 0, max(1, (hi - lo) / 8)); SendMessageW(t, TBM_SETPOS, TRUE, v); return t; };
  wWidth = bar(ID_WIDTH, 4, 18, set.width); wSpeed = bar(ID_SPEED, 40, 200, set.speed);
  const wchar_t* bt[] = {L"Double-tap the bottom edge to play or pause", L"Work only while I hold the ` key (below Esc)", L"Show slides in the Tapu island, not at the edge", L"Start with Windows"}; bool bv[] = {!!set.bottom, !!set.key, !!set.island, atLogin()};
  for (int i = 0; i < 4; i++) { box[i] = CreateWindowExW(0, L"BUTTON", bt[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 10, 10, mainWnd, (HMENU)(INT_PTR)(ID_BOTTOM + i), h, nullptr); SendMessageW(box[i], BM_SETCHECK, bv[i], 0); }
  copyBtn = CreateWindowExW(0, L"BUTTON", L"Copy details", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, mainWnd, (HMENU)(INT_PTR)ID_COPY, h, nullptr);
  newBtn = CreateWindowExW(0, L"BUTTON", L"Look for a new version", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, mainWnd, (HMENU)(INT_PTR)ID_NEW, h, nullptr); update.wnd = mainWnd; update.msg = WM_UPDATE;
  layout(); fonts(mainWnd); findPads();
  RAWINPUTDEVICE rd{0x0D, 0x05, RIDEV_INPUTSINK | RIDEV_DEVNOTIFY, mainWnd}; if (!RegisterRawInputDevices(&rd, 1, sizeof rd)) details += L"Raw input failed: " + std::to_wstring(GetLastError()) + L"\r\n";
  wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); CloseHandle(CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)); InitializeCriticalSection(&msgLock); msgWake = CreateEventW(nullptr, FALSE, FALSE, nullptr); CloseHandle(CreateThread(nullptr, 0, islandThread, nullptr, 0, nullptr)); CloseHandle(CreateThread(nullptr, 0, hookThread, nullptr, 0, nullptr));
  tray(NIM_ADD); SetTimer(mainWnd, T_WATCH, 500, nullptr); if (!demo) SetTimer(mainWnd, T_UPDATE, 20000, nullptr); if (fresh) balloon(L"Now you have version " WIDE(EDGE_VER) L"."); if (!known) saveSettings(); if (!hidden) showSettings(); if (demo) SetTimer(mainWnd, T_DEMO, 16, nullptr);
  MSG m; while (GetMessageW(&m, nullptr, 0, 0)) if (!IsDialogMessageW(mainWnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
  return 0;
}
#endif
