// Sends keys as a keyboard does, and writes what other programs receive.
#import <Cocoa/Cocoa.h>
#include <string>
static std::string got; static int trig = 50;
static CGEventRef on(CGEventTapProxy, CGEventType t, CGEventRef e, void *) { if (t == kCGEventKeyDown) { int k = (int)CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode); got += k == trig ? '`' : k == 0 ? 'a' : k == 11 ? 'b' : k == 8 ? 'c' : '?'; } return e; }
static void wait(double s) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, s, false); }
static void key(int k, bool d) { CGEventRef e = CGEventCreateKeyboardEvent(nullptr, k, d); CGEventSetFlags(e, (CGEventFlags)0); CGEventPost(kCGHIDEventTap, e); CFRelease(e); wait(.05); }
int main(int n, char **v) { if (n > 1) trig = atoi(v[1]);
  CFMachPortRef p = CGEventTapCreate(kCGAnnotatedSessionEventTap, kCGTailAppendEventTap, kCGEventTapOptionListenOnly, CGEventMaskBit(kCGEventKeyDown), on, nullptr); if (!p) { puts("no permission"); return 2; }
  CFRunLoopAddSource(CFRunLoopGetMain(), CFMachPortCreateRunLoopSource(nullptr, p, 0), kCFRunLoopCommonModes); wait(.3);
  key(0, 1); key(0, 0); key(trig, 1); key(trig, 0); wait(.2);          // a, quick `
  key(trig, 1); wait(.7); key(trig, 0); wait(.2);                       // long `: nothing
  key(trig, 1); key(11, 1); key(trig, 0); key(11, 0); wait(.2);         // fast typing: `b
  key(trig, 1); wait(.6); key(8, 1); key(8, 0); key(trig, 0); wait(.4); // held, then c
  puts(got.c_str()); return got == "a``bc" ? 0 : 1; }
