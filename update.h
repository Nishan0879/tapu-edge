// Looks for a new version on GitHub. Installs it only after the user clicks.
// release/latest.txt has two lines: the version, and the SHA-256 of Tapu-Edge-Setup.exe.
#pragma once
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <atomic>
#include <string>
#include <cstdio>
#include "version.h"
#ifndef EDGE_FEED
#define EDGE_FEED "/Nishan0879/tapu-edge/main/release/"
#endif
#define WIDE2(s) L##s
#define WIDE(s) WIDE2(s)

enum UpState { UP_NONE, UP_CHECK, UP_FOUND, UP_LOAD, UP_INSTALL, UP_NEWEST, UP_NONET, UP_FAILED };
struct Update {
  std::atomic<int> state{UP_NONE}, percent{0}; std::atomic<bool> busy{false};
  std::string next, hash;            // written by the thread only while busy
  HWND wnd = nullptr; UINT msg = 0; bool asked = false;
  void say(int s, int p = 0) { state = s; percent = p; PostMessageW(wnd, msg, s, p); }

  static bool parse(const std::string& v, int out[3]) { int n = 0; return v.size() < 20 && sscanf(v.c_str(), "%d.%d.%d%n", &out[0], &out[1], &out[2], &n) == 3 && n == (int)v.size() && out[0] >= 0 && out[1] >= 0 && out[2] >= 0; }
  static bool newer(const std::string& a, const std::string& b) { int x[3], y[3]; if (!parse(a, x) || !parse(b, y)) return false; for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i]; return false; }
  static bool readFeed(const std::string& t, std::string& ver, std::string& sha) {
    size_t i = 0; auto word = [&] { while (i < t.size() && (unsigned char)t[i] <= 32) i++; size_t a = i; while (i < t.size() && (unsigned char)t[i] > 32) i++; return t.substr(a, i - a); };
    ver = word(); sha = word(); int v[3]; if (!parse(ver, v) || sha.size() != 64) return false;
    for (char& c : sha) { if (c >= 'A' && c <= 'F') c += 32; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false; }
    return true;
  }
  static std::string sha256(const std::string& d) {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_HASH_HANDLE h = nullptr; BYTE r[32]; std::string s;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return s;
    if (BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0) >= 0) { if (BCryptHashData(h, (PUCHAR)d.data(), (ULONG)d.size(), 0) >= 0 && BCryptFinishHash(h, r, 32, 0) >= 0) for (BYTE b : r) { char c[3]; snprintf(c, 3, "%02x", b); s += c; } BCryptDestroyHash(h); }
    BCryptCloseAlgorithmProvider(a, 0); return s;
  }
  // https only: WinHTTP does not follow a redirect from https to http
  bool get(const std::string& path, size_t most, std::string& out, bool show) {
    bool ok = false; out.clear(); std::wstring p(path.begin(), path.end());
    HINTERNET s = WinHttpOpen(L"Tapu Edge " WIDE(EDGE_VER), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); if (!s) return false;
    WinHttpSetTimeouts(s, 15000, 15000, 15000, 30000);
    HINTERNET c = WinHttpConnect(s, L"raw.githubusercontent.com", 443, 0), r = c ? WinHttpOpenRequest(c, L"GET", p.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
      DWORD code = 0, n = 4, len = 0, ln = 4; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr); if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &len, &ln, nullptr)) len = 0;
      if (code == 200) { static char buf[65536]; int last = -1; for (;;) { DWORD got = 0; if (!WinHttpReadData(r, buf, sizeof buf, &got)) break; if (!got) { ok = !len || out.size() == len; break; } out.append(buf, got); if (out.size() > most) break; int pc = len ? int(out.size() * 100ull / len) : 0; if (show && pc != last) say(UP_LOAD, last = pc); } }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
  }
  void check() {
    std::string t, v, h; if (!get(EDGE_FEED "latest.txt", 4096, t, false) || !readFeed(t, v, h)) { say(asked ? UP_NONET : UP_NONE); return; }
    if (newer(v, EDGE_VER)) { next = v; hash = h; say(UP_FOUND); } else say(asked ? UP_NEWEST : UP_NONE);
  }
  void install() {
    say(UP_LOAD, 0); std::string d; if (!get(EDGE_FEED "Tapu-Edge-Setup.exe?v=" + next, 60u << 20, d, true) || sha256(d) != hash) { say(UP_FAILED); return; }
    wchar_t dir[MAX_PATH + 1], file[MAX_PATH + 60]; if (!GetTempPathW(MAX_PATH, dir)) { say(UP_FAILED); return; }
    swprintf(file, MAX_PATH + 60, L"%lsTapu-Edge-Setup-%lu-%llu.exe", dir, GetCurrentProcessId(), GetTickCount64());
    HANDLE f = CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) { say(UP_FAILED); return; }
    DWORD w = 0; bool ok = WriteFile(f, d.data(), (DWORD)d.size(), &w, nullptr) && w == d.size(); CloseHandle(f);
    std::wstring cmd = L"\"" + std::wstring(file) + L"\" /S /UPDATE"; STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    if (!ok || !CreateProcessW(file, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dir, &si, &pi)) { DeleteFileW(file); say(UP_FAILED); return; }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); say(UP_INSTALL);       // the installer closes this program and starts the new one
  }
  void start(bool inst, bool byUser) {
    if (busy.exchange(true)) return;
    asked = byUser; say(inst ? UP_LOAD : UP_CHECK);
    HANDLE t = CreateThread(nullptr, 0, inst ? [](void* u) -> DWORD { ((Update*)u)->install(); ((Update*)u)->busy = false; return 0; } : [](void* u) -> DWORD { ((Update*)u)->check(); ((Update*)u)->busy = false; return 0; }, this, 0, nullptr);
    if (t) CloseHandle(t); else { busy = false; say(UP_FAILED); }
  }
  std::wstring text() {
    std::wstring n(next.begin(), next.end());
    switch (state) { case UP_CHECK: return L"Checking"; case UP_FOUND: return L"Update to " + n; case UP_LOAD: return L"Downloading " + std::to_wstring((int)percent) + L"%"; case UP_INSTALL: return L"Installing"; case UP_NEWEST: return L"You have the newest version"; case UP_NONET: return L"No answer. Try again"; case UP_FAILED: return L"It did not work. Try again"; }
    return L"Look for a new version";
  }
};
