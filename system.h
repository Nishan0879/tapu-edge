// Volume, brightness and media. Slow calls run on one worker thread.
#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wbemidl.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <atomic>
#include <string>

template <class T> struct Ptr { T* p = nullptr; ~Ptr() { clear(); } void clear() { if (p) p->Release(); p = nullptr; } T* operator->() const { return p; } T** out() { clear(); return &p; } explicit operator bool() const { return p; } Ptr() {} Ptr(const Ptr&) = delete; Ptr& operator=(const Ptr&) = delete; };

// ---------- volume ----------
struct Volume {
  Ptr<IAudioEndpointVolume> ep;
  bool open() {
    static const GUID C = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}}, I = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}}, V = {0x5CDF2C82, 0x841E, 0x4546, {0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A}};
    ep.clear(); Ptr<IMMDeviceEnumerator> en; Ptr<IMMDevice> d;
    if (FAILED(CoCreateInstance(C, nullptr, CLSCTX_ALL, I, (void**)en.out()))) return false;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, d.out()))) return false;
    return SUCCEEDED(d->Activate(V, CLSCTX_ALL, nullptr, (void**)ep.out()));
  }
  float get() { float v = 0; if (ep) ep->GetMasterVolumeLevelScalar(&v); return v; }
  bool muted() { BOOL m = FALSE; if (ep) ep->GetMute(&m); return m; }
  void set(float v) { if (ep) ep->SetMasterVolumeLevelScalar(v, nullptr); }
  void mute(bool m) { if (ep) ep->SetMute(m, nullptr); }
};

// ---------- brightness: laptop screen (WMI), or an external monitor (DDC/CI) ----------
struct Brightness {
  Ptr<IWbemServices> wmi; bool tried = false, laptop = false; HMONITOR mon = nullptr;
  static BSTR S(const wchar_t* s) { return SysAllocString(s); }
  bool connect() {
    if (tried) return (bool)wmi;
    tried = true;
    static const GUID C = {0x4590f811, 0x1d3a, 0x11d0, {0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}}, I = {0xdc12a687, 0x737f, 0x11cf, {0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24}};
    Ptr<IWbemLocator> loc; if (FAILED(CoCreateInstance(C, nullptr, CLSCTX_INPROC_SERVER, I, (void**)loc.out()))) return false;
    BSTR ns = S(L"ROOT\\WMI"); HRESULT h = loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, wmi.out()); SysFreeString(ns);
    if (FAILED(h)) { wmi.p = nullptr; return false; }
    CoSetProxyBlanket(wmi.p, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    return true;
  }
  bool first(const wchar_t* cls, IWbemClassObject** o) {
    if (!connect()) return false;
    std::wstring q = std::wstring(L"SELECT * FROM ") + cls + L" WHERE Active=TRUE";
    BSTR l = S(L"WQL"), t = S(q.c_str()); Ptr<IEnumWbemClassObject> en;
    HRESULT h = wmi->ExecQuery(l, t, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, en.out()); SysFreeString(l); SysFreeString(t);
    ULONG n = 0; if (FAILED(h) || !en) return false;
    CoSetProxyBlanket(en.p, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    return SUCCEEDED(en->Next(3000, 1, o, &n)) && n == 1;
  }
  template <class F> bool ddc(F f) {
    HMODULE m = LoadLibraryW(L"dxva2.dll"); if (!m || !mon) return false;
    auto cnt = (BOOL(WINAPI*)(HMONITOR, DWORD*))GetProcAddress(m, "GetNumberOfPhysicalMonitorsFromHMONITOR");
    auto get = (BOOL(WINAPI*)(HMONITOR, DWORD, PHYSICAL_MONITOR*))GetProcAddress(m, "GetPhysicalMonitorsFromHMONITOR");
    auto end = (BOOL(WINAPI*)(DWORD, PHYSICAL_MONITOR*))GetProcAddress(m, "DestroyPhysicalMonitors");
    auto rd = (BOOL(WINAPI*)(HANDLE, DWORD*, DWORD*, DWORD*))GetProcAddress(m, "GetMonitorBrightness");
    auto wr = (BOOL(WINAPI*)(HANDLE, DWORD))GetProcAddress(m, "SetMonitorBrightness");
    DWORD n = 0; PHYSICAL_MONITOR pm[4]; if (!cnt || !get || !end || !rd || !wr || !cnt(mon, &n) || !n || n > 4 || !get(mon, n, pm)) return false;
    DWORD lo = 0, cur = 0, hi = 0; bool ok = rd(pm[0].hPhysicalMonitor, &lo, &cur, &hi) && hi > lo && f(pm[0].hPhysicalMonitor, lo, cur, hi, wr);
    end(n, pm); return ok;
  }
  int get() {
    Ptr<IWbemClassObject> o; laptop = false;
    if (first(L"WmiMonitorBrightness", o.out())) { VARIANT v; VariantInit(&v); if (SUCCEEDED(o->Get(L"CurrentBrightness", 0, &v, nullptr, nullptr)) && v.vt == VT_UI1) { laptop = true; return v.bVal; } VariantClear(&v); }
    int r = -1; ddc([&](HANDLE, DWORD lo, DWORD cur, DWORD hi, auto) { r = int((cur - lo) * 100 / (hi - lo)); return true; }); return r;
  }
  bool set(int pct) {
    if (!laptop) return ddc([&](HANDLE h, DWORD lo, DWORD, DWORD hi, auto wr) { return (bool)wr(h, lo + (hi - lo) * pct / 100); });
    Ptr<IWbemClassObject> o, cls, in, args; if (!first(L"WmiMonitorBrightnessMethods", o.out())) return false;
    VARIANT path; VariantInit(&path); if (FAILED(o->Get(L"__PATH", 0, &path, nullptr, nullptr)) || path.vt != VT_BSTR) return false;
    BSTR c = S(L"WmiMonitorBrightnessMethods"), m = S(L"WmiSetBrightness"); bool ok = false;
    if (SUCCEEDED(wmi->GetObject(c, 0, nullptr, cls.out(), nullptr)) && SUCCEEDED(cls->GetMethod(m, 0, in.out(), nullptr)) && in && SUCCEEDED(in->SpawnInstance(0, args.out()))) {
      VARIANT a, b; a.vt = VT_I4; a.lVal = 0; b.vt = VT_UI1; b.bVal = (BYTE)pct;
      args->Put(L"Timeout", 0, &a, 0); args->Put(L"Brightness", 0, &b, 0);
      ok = SUCCEEDED(wmi->ExecMethod(path.bstrVal, m, 0, nullptr, args.p, nullptr, nullptr));
    }
    SysFreeString(c); SysFreeString(m); VariantClear(&path); return ok;
  }
};

// ---------- the player that is active in Windows (Windows.Media.Control) ----------
struct Media {
  typedef IUnknown Obj;                                  // slots 0-2 IUnknown, 3-5 IInspectable, then the interface
  Ptr<Obj> manager, session; bool tried = false;
  template <class... A> static HRESULT call(Obj* o, int slot, A... a) { typedef HRESULT(STDMETHODCALLTYPE * F)(void*, A...); return ((F)(*(void***)o)[slot])(o, a...); }
  static bool wait(Obj* op, int ms = 2500) {
    static const GUID IA = {0x00000036, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
    Ptr<Obj> info; if (!op || FAILED(op->QueryInterface(IA, (void**)info.out()))) return false;
    for (int i = 0; i < ms / 5; i++) { INT32 s = 0; if (FAILED(call(info.p, 7, &s))) return false; if (s) return s == 1; Sleep(5); }
    return false;
  }
  bool connect() {
    if (manager) return true;
    if (tried) return false;
    tried = true;
    HMODULE m = LoadLibraryW(L"combase.dll"); if (!m) return false;
    auto mk = (HRESULT(WINAPI*)(const wchar_t*, UINT32, void**))GetProcAddress(m, "WindowsCreateString");
    auto del = (HRESULT(WINAPI*)(void*))GetProcAddress(m, "WindowsDeleteString");
    auto fac = (HRESULT(WINAPI*)(void*, REFIID, void**))GetProcAddress(m, "RoGetActivationFactory");
    if (!mk || !del || !fac) return false;
    static const GUID ST = {0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}};
    const wchar_t* n = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager"; void* s = nullptr;
    if (FAILED(mk(n, (UINT32)wcslen(n), &s))) return false;
    Ptr<Obj> st, op; HRESULT h = fac(s, ST, (void**)st.out()); del(s);
    if (FAILED(h) || !st || FAILED(call(st.p, 6, op.out())) || !wait(op.p, 5000)) return false;
    return SUCCEEDED(call(op.p, 8, manager.out())) && manager;
  }
  // position and length in seconds
  bool look(double& pos, double& len) {
    if (!connect() || FAILED(call(manager.p, 6, session.out())) || !session) return false;
    Ptr<Obj> tl, pi; INT64 end = 0, p = 0, at = 0; INT32 status = 0;
    if (FAILED(call(session.p, 8, tl.out())) || !tl) return false;
    call(tl.p, 7, &end); call(tl.p, 10, &p); call(tl.p, 11, &at);
    if (SUCCEEDED(call(session.p, 9, pi.out())) && pi) call(pi.p, 7, &status);
    FILETIME ft; GetSystemTimeAsFileTime(&ft); INT64 now = (INT64(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    if (status == 4 && at > 0 && now > at && now - at < 864000000000LL) p += now - at;
    len = end / 1e7; pos = p / 1e7; if (len > 0 && pos > len) pos = len; if (pos < 0) pos = 0;
    return len > 0;
  }
  void seek(double s) { Ptr<Obj> op; if (session) { call(session.p, 24, INT64(s * 1e7), op.out()); wait(op.p, 800); } }
};
