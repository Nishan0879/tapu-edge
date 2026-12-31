#include "gesture.h"
#include <cstdio>
#include <vector>
#include <cstdlib>
int bad = 0; double T = 0;
struct R { int begin = 0, end = 0, corner = 0, bottom = 0; float sum = 0; Edge e = NO_EDGE; };
void add(R& r, Event e) { if (e.kind == EV_BEGIN) r.begin++, r.e = e.edge; if (e.kind == EV_END) r.end++; if (e.kind == EV_MOVE) r.sum += e.delta; if (e.kind == EV_CORNER_TAP) r.corner++, r.e = e.edge; if (e.kind == EV_BOTTOM_TAP) r.bottom++; }
R drag(Gesture& g, float x0, float y0, float x1, float y1, int steps = 40, bool ok = true) { R r; for (int i = 0; i <= steps; i++) { Contact c{1, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps}; add(r, g.frame(&c, 1, T += 8, ok)); } add(r, g.frame(nullptr, 0, T += 8)); T += 1000; return r; }
R tap(Gesture& g, float x, float y, int n, int gap = 120) { R r; for (int i = 0; i < n; i++) { Contact c{i, x, y}; for (int k = 0; k < 6; k++) add(r, g.frame(&c, 1, T += 10)); add(r, g.frame(nullptr, 0, T += 10)); T += gap; } T += 1000; return r; }
#define OK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
int main() {
  Gesture g; R r;
  r = drag(g, 102, 60, 102, 10); OK(r.begin == 1 && r.end == 1 && r.e == RIGHT && r.sum > 44 && r.sum < 50);   // up = louder
  r = drag(g, 3, 10, 4, 60); OK(r.e == LEFT && r.sum < -44);
  r = drag(g, 10, 63, 90, 62); OK(r.e == BOTTOM && r.sum > 70);
  r = drag(g, 90, 2, 20, 3); OK(r.e == TOP && r.sum < -60);
  r = drag(g, 50, 30, 104, 32); OK(!r.begin);                        // pointer move that ends at the edge
  r = drag(g, 102, 30, 50, 28); OK(!r.begin);                        // pointer move that starts at the edge and goes inward
  r = drag(g, 102, 40, 70, 10); OK(!r.begin);                        // diagonal
  r = drag(g, 103, 3, 103, 50); OK(r.e == RIGHT);                    // from the corner, down
  r = drag(g, 103, 3, 40, 3); OK(r.e == TOP);                        // from the corner, left
  r = drag(g, 102, 60, 102, 10, 40, false); OK(!r.begin);            // key is not held
  { R q; for (int k = 0; k < 2; k++) { Contact c{1, 100, 5}; add(q, g.frame(&c, 1, T += 8, false)); OK(!g.tapZone()); add(q, g.frame(nullptr, 0, T += 30)); T += 80; } OK(!q.corner); T += 1000; }   // key not held: corner clicks are normal
  { Trigger k; typedef Trigger K;
    OK(k.key(true, true, false, 0) == K::EAT && k.down && k.key(true, false, false, 90) == K::TYPE);                       // tap types
    k.key(true, true, false, 0); OK(k.key(true, true, false, 300) == K::EAT); k.used = true; OK(k.key(true, false, false, 350) == K::EAT);   // used for a slide: types nothing
    k.key(true, true, false, 0); OK(k.key(true, false, false, 900) == K::EAT);                                             // long hold: types nothing
    k.key(true, true, false, 0); OK(k.key(false, true, false, 60) == K::TYPE_FIRST && k.key(true, false, false, 90) == K::PASS);              // fast typing keeps the order
    OK(k.key(true, true, true, 0) == K::PASS && !k.down); OK(k.key(false, true, false, 0) == K::PASS); }                   // Shift, Ctrl or Alt with the key: untouched
  r = tap(g, 100, 5, 2); OK(r.corner == 1 && !r.begin);
  r = tap(g, 5, 5, 2); OK(!r.corner); g.cfg.corners = 3; r = tap(g, 5, 5, 2); OK(r.corner == 1 && r.e == LEFT); r = tap(g, 100, 5, 2); OK(r.corner == 1 && r.e == RIGHT);
  { R q; for (float x : {5.f, 100.f}) { Contact c{1, x, 5}; add(q, g.frame(&c, 1, T += 8)); add(q, g.frame(nullptr, 0, T += 60)); T += 100; } OK(!q.corner); T += 1000; }   // two different corners
  r = tap(g, 100, 5, 1); OK(!r.corner); r = tap(g, 100, 5, 2, 600); OK(!r.corner); r = tap(g, 50, 30, 2); OK(!r.corner);
  r = tap(g, 50, 63, 2); OK(!r.bottom); g.cfg.bottomTap = true; r = tap(g, 50, 63, 2); OK(r.bottom == 1); g.cfg.bottomTap = false;
  g.cfg.enabled = 15 & ~(1 << RIGHT); r = drag(g, 102, 60, 102, 10); OK(!r.begin); g.cfg.enabled = 15;
  { // a second finger stops the slide and it does not start again until both lift
    R q; Contact a[2] = {{1, 102, 60}, {2, 50, 30}}; add(q, g.frame(a, 1, T += 8)); a[0].y = 50; add(q, g.frame(a, 1, T += 8)); OK(q.begin == 1);
    add(q, g.frame(a, 2, T += 8)); OK(q.end == 1); a[0].y = 20; add(q, g.frame(a, 1, T += 8)); add(q, g.frame(a, 0, T += 8)); OK(q.begin == 1 && q.end == 1); T += 1000; }
  { // two-finger scroll that starts at the edge
    R q; Contact a[2] = {{1, 102, 60}, {2, 85, 60}}; for (int i = 0; i < 30; i++) { a[0].y -= 1; a[1].y -= 1; add(q, g.frame(a, 2, T += 8)); } g.frame(a, 0, T += 8); OK(!q.begin); T += 1000; }
  srand(1); // random input must always give matched begin and end
  int open = 0; for (int i = 0; i < 2000000; i++) { Contact c[3]; for (auto& k : c) k = {rand() % 3, float(rand() % 1060) / 10, float(rand() % 660) / 10}; Event e = g.frame(c, rand() % 4, T += 8); if (e.kind == EV_BEGIN) { OK(!open); open = 1; } if (e.kind == EV_END) { OK(open); open = 0; } if (e.kind == EV_MOVE) OK(open); if (bad > 5) break; }
  printf(bad ? "%d failed\n" : "all gesture tests pass\n", bad); return bad;
}
