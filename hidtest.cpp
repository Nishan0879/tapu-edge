// Feeds real precision-touchpad packets through the decoder. Runs in Wine, which has a user-mode HID parser.
#define KINARA_TEST
#include "main.cpp"
struct Coll { ULONG n1, inLen, outLen, featLen, ppLen; void* pp; };
#define F 0x05,0x0D,0x09,0x22,0xA1,0x02,0x15,0x00,0x25,0x01,0x09,0x47,0x09,0x42,0x95,0x02,0x75,0x01,0x81,0x02,0x95,0x01,0x75,0x02,0x25,0x02,0x09,0x51,0x81,0x02,0x75,0x01,0x95,0x04,0x81,0x03,0x05,0x01,0x15,0x00,0x26,0xFF,0x0F,0x75,0x10,0x55,0x0E,0x65,0x13,0x09,0x30,0x35,0x00,0x46,0x90,0x01,0x95,0x01,0x81,0x02,0x46,0x13,0x01,0x09,0x31,0x81,0x02,0xC0
BYTE desc[] = {0x05,0x0D,0x09,0x05,0xA1,0x01,0x85,0x01, F, F, 0x55,0x0C,0x66,0x01,0x10,0x47,0xFF,0xFF,0x00,0x00,0x27,0xFF,0xFF,0x00,0x00,0x75,0x10,0x95,0x01,0x05,0x0D,0x09,0x56,0x81,0x02, 0x09,0x54,0x25,0x7F,0x95,0x01,0x75,0x08,0x81,0x02, 0x05,0x09,0x09,0x01,0x25,0x01,0x75,0x01,0x95,0x01,0x81,0x02,0x95,0x07,0x81,0x03,0xC0};
struct T1 { int tip, conf, id; float mx, my; };
Pad P; int bad; int begins, ends; 
void pk(std::vector<T1> t, int count) { BYTE r[14] = {1}; for (size_t i = 0; i < t.size() && i < 2; i++) { BYTE* q = r + 1 + i * 5; int x = int(t[i].mx / 101.6f * 4095), y = int(t[i].my / 69.85f * 4095); q[0] = BYTE(t[i].conf | t[i].tip << 1 | t[i].id << 2); q[1] = x & 255; q[2] = x >> 8; q[3] = y & 255; q[4] = y >> 8; } r[13] = 0; r[13] = BYTE(count); BYTE full[15]; memcpy(full, r, 11); full[11] = 9; full[12] = 0; full[13] = BYTE(count); full[14] = 0; report(P, full, 15); Sleep(2); }
#define OK(c) do { if (!(c)) { printf("FAIL %d: %s (n=%d state=%d)\n", __LINE__, #c, seenN, gest.state); bad++; } } while (0)
int main() {
  auto lib = LoadLibraryW(L"hidparse.sys"); if (!lib) lib = LoadLibraryExW(L"C:\\windows\\system32\\drivers\\hidparse.sys", nullptr, 0);
  auto get = lib ? (NTSTATUS(WINAPI*)(void*, ULONG, ULONG, void*))GetProcAddress(lib, "HidP_GetCollectionDescription") : nullptr; if (!get) { printf("no parser %lu\n", GetLastError()); return 9; }
#pragma pack(push, 8)
  struct CD { USHORT page, usage; BYTE num, res[15]; USHORT inLen, outLen, featLen, ppLen; void* pp; }; struct DD { CD* c; ULONG n; void* ids; ULONG nids; } d{};
#pragma pack(pop)
  NTSTATUS s = get(desc, sizeof desc, 1, &d); printf("parse %08lx collections %lu usage %x/%x report %d\n", (unsigned long)s, d.n, d.n ? d.c->page : 0, d.n ? d.c->usage : 0, d.n ? d.c->inLen : 0); if (s < 0 || !d.n) return 9;
  P.pp.assign((BYTE*)d.c->pp, (BYTE*)d.c->pp + d.c->ppLen); parsePad(P, nullptr); printf("%ls", details.c_str());
  OK(P.ok && P.fingers.size() == 2 && P.fingers[0].hasConf && fabsf(P.w - 101.6f) < .2f && fabsf(P.h - 69.85f) < .2f); if (bad) return bad;
  set.act[0] = set.act[1] = set.act[2] = set.act[3] = ZOOM; demo = true; wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); applySettings();
  pk({{1, 1, 1, 50, 30}}, 1); OK(seenN == 1 && seen[0].id == 1 && fabsf(seen[0].x - 50) < .1f && fabsf(seen[0].y - 30) < .1f); pk({{0, 1, 1, 50, 30}}, 1); OK(seenN == 0 && gest.state == Gesture::IDLE);
  for (float y = 60; y > 20; y -= 2) pk({{1, 1, 0, 99, y}}, 1); OK(gest.state == Gesture::SLIDE && gest.edge == RIGHT && hold); pk({{0, 1, 0, 99, 20}}, 1); OK(gest.state == Gesture::IDLE && !hold);
  for (float y = 60; y > 20; y -= 2) pk({{1, 0, 0, 99, y}}, 1); OK(seenN == 0 && !hold);                                   // a palm is ignored
  for (float y = 60; y > 20; y -= 2) pk({{1, 1, 0, 99, y}, {1, 1, 1, 80, y}}, 2); OK(seenN == 2 && !hold); pk({{0, 1, 0, 99, 20}, {0, 1, 1, 80, 20}}, 2); OK(gest.state == Gesture::IDLE);
  pk({{1, 1, 0, 10, 10}, {1, 1, 1, 20, 20}}, 3); pk({{1, 1, 2, 30, 30}}, 0); OK(seenN == 3 && seen[2].id == 2); pk({{0, 1, 0, 10, 10}, {0, 1, 1, 20, 20}}, 3); pk({{0, 1, 2, 30, 30}}, 0); OK(seenN == 0 && gest.state == Gesture::IDLE);   // three fingers in two packets
  BYTE other[15] = {5}; unsigned long n = reports; report(P, other, 15); OK(reports == n);
  printf(bad ? "%d failed\n" : "decoder tests pass\n", bad); return bad;
}
