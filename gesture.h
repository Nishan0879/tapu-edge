// Finger logic. No Windows calls here, so it can be tested on any computer. Distances are in mm.
#pragma once
#include <cmath>
enum Edge { LEFT, RIGHT, TOP, BOTTOM, NO_EDGE };
enum Kind { EV_NONE, EV_BEGIN, EV_MOVE, EV_END, EV_CORNER_TAP, EV_BOTTOM_TAP };
struct Contact { int id; float x, y; };
struct Event { Kind kind; Edge edge; float delta; };   // delta: up or right is positive
struct GestureConfig { float edge = 9; unsigned enabled = 15, corners = 2; bool bottomTap = false; };   // corners: 1 = top left, 2 = top right

// The trigger key (the ` key, below Esc). A quick tap still types the character. Hold it to use the edges.
struct Trigger {
  bool down = false, used = false; double t0 = 0;
  enum Do { PASS, EAT, TYPE, TYPE_FIRST };     // TYPE: type the character now. TYPE_FIRST: type it, then the other key
  Do key(bool isTrigger, bool press, bool modifier, double t) {
    if (isTrigger) {
      if (press) { if (down) return EAT; if (modifier) return PASS; down = true; used = false; t0 = t; return EAT; }
      if (!down) return PASS;
      down = false; return !used && t - t0 < 400 ? TYPE : EAT;
    }
    if (press && down && !used && !modifier && t - t0 < 400) { down = false; return TYPE_FIRST; }   // fast typing: the next key came before the release
    return PASS;
  }
};

struct Gesture {
  enum State { IDLE, MAYBE, SLIDE, DEAD } state = IDLE;
  GestureConfig cfg; float w = 105, h = 65;
  unsigned mask = 0, inCorner = 0, lastCorner = 0; bool inBottom = false; Edge edge = NO_EDGE;
  int id = 0; float sx = 0, sy = 0, lx = 0, ly = 0, far_ = 0; double t0 = 0, cornerAt = -1e9, bottomAt = -1e9;

  // Hold back clicks while a tap in the mute corner is possible.
  bool tapZone() const { return state == MAYBE && (inCorner || (inBottom && cfg.bottomTap)); }

  Event lift(double t) {
    Event e{EV_NONE, NO_EDGE, 0};
    if (state == SLIDE) e = {EV_END, edge, 0};
    else if (state == MAYBE && t - t0 < 260 && far_ < 2.5f) {
      if (inCorner) { if (t0 - cornerAt < 420 && lastCorner == inCorner) { e = {EV_CORNER_TAP, inCorner == 1 ? LEFT : RIGHT, 0}; cornerAt = -1e9; } else { cornerAt = t; lastCorner = inCorner; } }
      else if (inBottom && cfg.bottomTap) { if (t0 - bottomAt < 420) { e.kind = EV_BOTTOM_TAP; bottomAt = -1e9; } else bottomAt = t; }
    }
    state = IDLE; edge = NO_EDGE; return e;
  }
  void start(const Contact& c, double t, bool allowed) {
    id = c.id; sx = lx = c.x; sy = ly = c.y; t0 = t; far_ = 0; mask = 0;
    if (allowed) {
      if (c.x < cfg.edge) mask |= 1u << LEFT;
      if (c.x > w - cfg.edge) mask |= 1u << RIGHT;
      if (c.y < cfg.edge) mask |= 1u << TOP;
      if (c.y > h - cfg.edge) mask |= 1u << BOTTOM;
      mask &= cfg.enabled;
    }
    inCorner = allowed && c.y < 15 ? (c.x < 15 ? 1 : c.x > w - 15 ? 2 : 0) & cfg.corners : 0;
    inBottom = allowed && cfg.bottomTap && c.y > h - cfg.edge && c.x > w * .3f && c.x < w * .7f;
    state = mask || inCorner || inBottom ? MAYBE : DEAD;
  }
  // One full picture of the fingers now on the touchpad.
  Event frame(const Contact* c, int n, double t, bool allowed = true) {
    if (n == 0) return state == IDLE ? Event{EV_NONE, NO_EDGE, 0} : lift(t);
    if (n > 1) {                      // two fingers: scrolling or zooming, not for us
      Event e{EV_NONE, NO_EDGE, 0}; if (state == SLIDE) e = {EV_END, edge, 0};
      state = DEAD; edge = NO_EDGE; return e;
    }
    if (state != IDLE && c->id != id) { Event e = lift(t); start(*c, t, allowed); return e; }
    if (state == IDLE) { start(*c, t, allowed); return {EV_NONE, NO_EDGE, 0}; }
    float dx = c->x - sx, dy = c->y - sy;
    far_ = std::fmax(far_, std::hypot(dx, dy));
    if (state == MAYBE) {
      const float go = 3.5f;
      for (int i = 0; i < 4; i++) if (mask & (1u << i)) {
        bool vertical = i == LEFT || i == RIGHT;
        float along = std::fabs(vertical ? dy : dx), across = std::fabs(vertical ? dx : dy);
        if (along > go && along > 1.8f * across) {
          state = SLIDE; edge = Edge(i); lx = c->x; ly = c->y; return {EV_BEGIN, edge, 0};
        }
        if (across > go) mask &= ~(1u << i);
      }
      if (!mask && far_ > 2.5f) state = DEAD;
    } else if (state == SLIDE) {
      float d = edge == LEFT || edge == RIGHT ? ly - c->y : c->x - lx;
      lx = c->x; ly = c->y; if (d) return {EV_MOVE, edge, d};
    }
    return {EV_NONE, NO_EDGE, 0};
  }
};
