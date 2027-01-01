// Tapu Edge for Mac. The edges of the trackpad become controls.
// Trackpad: MultitouchSupport. Brightness: DisplayServices. Both are parts of macOS without public documentation.
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <CoreAudio/CoreAudio.h>
#import <AudioToolbox/AudioToolbox.h>
#import <ServiceManagement/ServiceManagement.h>
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <atomic>
#include <algorithm>
#include <string>
#include <vector>
#include "../gesture.h"

enum Action { OFF, VOLUME, BRIGHT, MEDIA, TABS, ZOOM, DESKTOPS, ACTIONS };
enum Tap { TAP_OFF, TAP_MUTE, TAP_PLAY, TAP_SHOT, TAP_TAPU, TAP_DESKTOP, TAPS };
static NSString *const ACTION_NAME[] = {@"Off", @"Volume", @"Brightness", @"Video or music position", @"Browser tabs", @"Zoom", @"Switch desktops"};
static NSString *const TAP_NAME[] = {@"Off", @"Mute", @"Play or pause", @"Screenshot", @"Open Tapu", @"Show the desktop"};
static NSString *const SYMBOL[] = {@"circle", @"speaker.wave.2.fill", @"sun.max.fill", @"play.fill", @"square.on.square", @"magnifyingglass", @"rectangle.split.2x1.fill"};
static const char *ACT[] = {"", "volume", "brightness", "media", "tabs", "zoom", "desktops"};
static const unsigned COLOR[] = {0x6b7685, 0x5fd0c0, 0xffc24b, 0xff8b7e, 0xb9a5f5, 0xa4d45e, 0x8ccbee};
static NSColor *rgb(unsigned c, double a = 1) { return [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255. green:(c >> 8 & 255) / 255. blue:(c & 255) / 255. alpha:a]; }
static double now() { return CACurrentMediaTime() * 1000; }

// ---------- settings ----------
static int setting(NSString *k) { return (int)[NSUserDefaults.standardUserDefaults integerForKey:k]; }
static void setSetting(NSString *k, int v) { [NSUserDefaults.standardUserDefaults setInteger:v forKey:k]; }
static NSString *const EDGE_KEY[] = {@"Left", @"Right", @"Top", @"Bottom"}, *const TAP_KEY[] = {@"TapLeft", @"TapRight"};
static Gesture gest; static Trigger trigger;
static bool paused = false, demo = false, hold = false, tapReady = false;
static double noClickUntil = 0; static CGPoint touchCursor; static int triggerKey = 50;
static void applySettings() {
  gest.cfg.edge = setting(@"Width"); gest.cfg.bottomTap = setting(@"BottomTap"); gest.cfg.corners = (setting(@"TapLeft") ? 1 : 0) | (setting(@"TapRight") ? 2 : 0);
  gest.cfg.enabled = 0; for (int i = 0; i < 4; i++) if (setting(EDGE_KEY[i])) gest.cfg.enabled |= 1u << i;
}

// ---------- sound ----------
struct Sound {
  AudioDeviceID dev = 0;
  static AudioObjectPropertyAddress at(AudioObjectPropertySelector s) { return {s, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain}; }
  bool open() {
    AudioObjectPropertyAddress a{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain}; UInt32 n = sizeof dev; dev = 0;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, &dev) || !dev) return false;
    a = at(kAudioHardwareServiceDeviceProperty_VirtualMainVolume); return AudioObjectHasProperty(dev, &a);
  }
  float get() { auto a = at(kAudioHardwareServiceDeviceProperty_VirtualMainVolume); Float32 v = 0; UInt32 n = sizeof v; AudioObjectGetPropertyData(dev, &a, 0, nullptr, &n, &v); return v; }
  void set(float v) { auto a = at(kAudioHardwareServiceDeviceProperty_VirtualMainVolume); Float32 f = v; AudioObjectSetPropertyData(dev, &a, 0, nullptr, sizeof f, &f); }
  bool muted() { auto a = at(kAudioDevicePropertyMute); UInt32 v = 0, n = sizeof v; if (!AudioObjectHasProperty(dev, &a)) return false; AudioObjectGetPropertyData(dev, &a, 0, nullptr, &n, &v); return v; }
  bool mute(bool m) { auto a = at(kAudioDevicePropertyMute); UInt32 v = m; return AudioObjectHasProperty(dev, &a) && !AudioObjectSetPropertyData(dev, &a, 0, nullptr, sizeof v, &v); }
} static sound;

// ---------- brightness ----------
static int (*DSGet)(CGDirectDisplayID, float *); static int (*DSSet)(CGDirectDisplayID, float); static bool (*DSCan)(CGDirectDisplayID);
static void loadBrightness() {
  void *h = dlopen("/System/Library/PrivateFrameworks/DisplayServices.framework/DisplayServices", RTLD_LAZY); if (!h) return;
  DSGet = (decltype(DSGet))dlsym(h, "DisplayServicesGetBrightness"); DSSet = (decltype(DSSet))dlsym(h, "DisplayServicesSetBrightness"); DSCan = (decltype(DSCan))dlsym(h, "DisplayServicesCanChangeBrightness");
}
// The display under the pointer, or else the built-in one
static CGDirectDisplayID brightDisplay() {
  if (!DSGet || !DSSet) return 0;
  CGPoint p = CGEventGetLocation((CGEventRef)CFAutorelease(CGEventCreate(nullptr))); CGDirectDisplayID d = 0, all[16]; uint32_t n = 0; float v;
  auto ok = [&](CGDirectDisplayID x) { return (!DSCan || DSCan(x)) && !DSGet(x, &v); };
  if (!CGGetDisplaysWithPoint(p, 1, &d, &n) && n && ok(d)) return d;
  CGGetActiveDisplayList(16, all, &n); for (uint32_t i = 0; i < n; i++) if (CGDisplayIsBuiltin(all[i]) && ok(all[i])) return all[i];
  return 0;
}

// ---------- keys ----------
static const int64_t MINE = 0x54415055;   // marks the keys that this program sends
static void post(CGKeyCode k, bool down, CGEventFlags f = 0) {
  CGEventRef e = CGEventCreateKeyboardEvent(nullptr, k, down); CGEventSetFlags(e, f); CGEventSetIntegerValueField(e, kCGEventSourceUserData, MINE); CGEventPost(kCGSessionEventTap, e); CFRelease(e);
}
static void press(CGKeyCode k, CGEventFlags f = 0) { post(k, true, f); post(k, false, f); }
static void mediaKey(int k) {
  for (int down = 1; down >= 0; down--) {
    NSEvent *e = [NSEvent otherEventWithType:NSEventTypeSystemDefined location:NSZeroPoint modifierFlags:down ? 0xa00 : 0xb00 timestamp:0 windowNumber:0 context:nil subtype:8 data1:(k << 16) | ((down ? 0xa : 0xb) << 8) data2:-1];
    CGEventPost(kCGHIDEventTap, e.CGEvent);
  }
}

// ---------- the Tapu island ----------
static dispatch_queue_t islandQueue, mediaQueue; static std::atomic<bool> islandOk{false};
static int ask(const std::string &m) {     // 1: shown in the island, 0: not shown, -1: Tapu is not open
  static int s = -1;
  for (int tries = 0; tries < 2; tries++) {
    if (s < 0) {
      NSString *p = NSProcessInfo.processInfo.environment[@"TAPU_TEST_PIPE"] ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Tapu/edge.sock"];
      sockaddr_un a{}; a.sun_family = AF_UNIX; if (strlen(p.fileSystemRepresentation) >= sizeof a.sun_path) return -1; strcpy(a.sun_path, p.fileSystemRepresentation);
      s = socket(AF_UNIX, SOCK_STREAM, 0); timeval t{0, 300000}; int one = 1; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t); setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
      if (connect(s, (sockaddr *)&a, sizeof a)) { close(s); s = -1; return -1; }
    }
    char r = 0; if (write(s, m.data(), m.size()) == (ssize_t)m.size() && read(s, &r, 1) == 1) return r == '1';
    close(s); s = -1;
  }
  return -1;
}
static std::string line(const char *act, float level = -1, NSString *text = @"", NSString *sub = @"") {
  NSMutableDictionary *d = [@{@"act": @(act), @"text": text ?: @"", @"sub": sub ?: @""} mutableCopy]; if (level >= 0) d[@"level"] = @(level);
  NSData *j = [NSJSONSerialization dataWithJSONObject:d options:0 error:nil]; return std::string((const char *)j.bytes, j.length) + "\n";
}

// ---------- the light at the edge of the screen ----------
struct Hud { ::Edge edge = RIGHT; Action act = VOLUME; float level = 0; NSString *text = @"", *sub = @""; bool plain = false; };
static Hud hud; static NSPanel *hudPanel; static NSUInteger hudTurn = 0;
@interface HudView : NSView @end
@implementation HudView
- (void)drawRect:(NSRect)r {
  NSRect b = self.bounds; bool tall = b.size.height > b.size.width;
  [rgb(0x0d1420, .94) set]; [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, 1, 1) xRadius:20 yRadius:20] fill];
  [rgb(0xffffff, .14) set]; NSBezierPath *o = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, 1.5, 1.5) xRadius:19.5 yRadius:19.5]; o.lineWidth = 1; [o stroke];
  NSColor *c = rgb(COLOR[hud.act]);
  NSImage *i = [NSImage imageWithSystemSymbolName:SYMBOL[hud.act] accessibilityDescription:nil]; i = [i imageWithSymbolConfiguration:[[NSImageSymbolConfiguration configurationWithPointSize:19 weight:NSFontWeightSemibold] configurationByApplyingConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[c]]]];
  NSDictionary *big = @{NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:17 weight:NSFontWeightSemibold], NSForegroundColorAttributeName: NSColor.whiteColor}, *small = @{NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular], NSForegroundColorAttributeName: rgb(0xb9c3cf)};
  NSSize t = [hud.text sizeWithAttributes:big], s = [hud.sub sizeWithAttributes:small], g = i.size;
  if (tall) {
    [i drawInRect:NSMakeRect((b.size.width - g.width) / 2, b.size.height - 22 - g.height / 2 - 4, g.width, g.height)];
    NSRect bar = NSMakeRect(b.size.width / 2 - 8, 46, 16, b.size.height - 46 - 50);
    [rgb(0xffffff, .16) set]; [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:8 yRadius:8] fill];
    [NSGraphicsContext saveGraphicsState]; [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:8 yRadius:8] addClip]; [c set]; NSRectFill(NSMakeRect(bar.origin.x, bar.origin.y, 16, bar.size.height * hud.level)); [NSGraphicsContext restoreGraphicsState];
    [hud.text drawAtPoint:NSMakePoint((b.size.width - t.width) / 2, 15) withAttributes:big];
  } else {
    double m = b.size.height / 2, x = 20; [i drawInRect:NSMakeRect(x, m - g.height / 2, g.width, g.height)]; x += 36;
    if (hud.plain) { [hud.text drawAtPoint:NSMakePoint(x, m - t.height / 2) withAttributes:big]; return; }
    [hud.text drawAtPoint:NSMakePoint(x, m - t.height / 2) withAttributes:big]; x += std::max(t.width, 44.) + 12;
    double right = b.size.width - 20 - (s.width ? s.width + 12 : 0); NSRect bar = NSMakeRect(x, m - 5, std::max(20., right - x), 10);
    [rgb(0xffffff, .16) set]; [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:5 yRadius:5] fill];
    [NSGraphicsContext saveGraphicsState]; [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:5 yRadius:5] addClip]; [c set]; NSRectFill(NSMakeRect(x, bar.origin.y, bar.size.width * hud.level, 10)); [NSGraphicsContext restoreGraphicsState];
    if (s.width) [hud.sub drawAtPoint:NSMakePoint(b.size.width - 20 - s.width, m - s.height / 2) withAttributes:small];
  }
}
@end
static void showHud(double ms) {
  if (!hudPanel) {
    hudPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 60, 230) styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    hudPanel.opaque = NO; hudPanel.backgroundColor = NSColor.clearColor; hudPanel.level = NSScreenSaverWindowLevel; hudPanel.ignoresMouseEvents = YES; hudPanel.hidesOnDeactivate = NO; hudPanel.hasShadow = NO; hudPanel.releasedWhenClosed = NO;
    hudPanel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle; hudPanel.contentView = [HudView new];
  }
  NSPoint m = NSEvent.mouseLocation; NSScreen *sc = NSScreen.mainScreen; for (NSScreen *s in NSScreen.screens) if (NSMouseInRect(m, s.frame, NO)) sc = s;
  NSRect f = sc.frame, v = sc.visibleFrame; bool tall = !hud.plain && (hud.edge == LEFT || hud.edge == RIGHT); double w = 62, h = 232;
  if (!tall) { w = hud.plain ? 76 + [hud.text sizeWithAttributes:@{NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:17 weight:NSFontWeightSemibold]}].width : 360; h = 56; }
  double x = hud.edge == LEFT ? f.origin.x + 14 : hud.edge == RIGHT ? NSMaxX(f) - w - 14 : NSMidX(f) - w / 2, y = hud.edge == TOP ? NSMaxY(v) - h - 12 : hud.edge == BOTTOM ? v.origin.y + 14 : NSMidY(f) - h / 2;
  [hudPanel setFrame:NSMakeRect(round(x), round(y), ceil(w), h) display:NO]; hudPanel.contentView.needsDisplay = YES; hudPanel.animator.alphaValue = 1; hudPanel.alphaValue = 1; [hudPanel orderFrontRegardless];
  NSUInteger turn = ++hudTurn;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(ms * 1e6)), dispatch_get_main_queue(), ^{ if (turn != hudTurn) return;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = .18; hudPanel.animator.alphaValue = 0; } completionHandler:^{ if (turn == hudTurn) [hudPanel orderOut:nil]; }]; });
}
static void say(NSString *text, Action a = TABS, ::Edge e = TOP) { hud = Hud(); hud.edge = e; hud.act = a; hud.plain = true; hud.text = text; showHud(1600); }

// ---------- slides ----------
struct Slide { Action act = OFF; bool ready = false, failed = false, arrows = false; float value = 0, carry = 0, travel = 0; double pos = 0, len = 0; NSString *player = nil; CGDirectDisplayID display = 0; NSUInteger no = 0; };
static Slide sl; static NSUInteger slideNo = 0;
static NSString *clockText(double s) { int t = (int)s, h = t / 3600, m = t / 60 % 60; return h ? [NSString stringWithFormat:@"%d:%02d:%02d", h, m, t % 60] : [NSString stringWithFormat:@"%d:%02d", m, t % 60]; }
static void paintSlide(double ms = 900) {
  hud.act = sl.act; hud.plain = false; hud.sub = @"";
  if (sl.act == VOLUME || sl.act == BRIGHT) {
    if (sl.failed) { hud.plain = true; hud.text = sl.act == VOLUME ? @"No volume control" : @"No brightness control"; } else { hud.level = sl.value; hud.text = [NSString stringWithFormat:@"%d", int(sl.value * 100 + .5f)]; }
  } else if (sl.act == MEDIA && !sl.arrows) {
    if (sl.failed) { hud.plain = true; hud.text = @"Nothing is playing"; } else { hud.level = sl.len ? float(sl.pos / sl.len) : 0; hud.text = clockText(sl.pos); hud.sub = [@"of " stringByAppendingString:clockText(sl.len)]; }
  } else { hud.plain = true; bool back = sl.value < 0; hud.text = sl.act == MEDIA ? (back ? @"Back" : @"Forward") : sl.act == DESKTOPS ? (back ? @"Desktop on the left" : @"Desktop on the right") : sl.act == TABS ? (back ? @"Previous tab" : @"Next tab") : (back ? @"Zoom out" : @"Zoom in"); }
  if (setting(@"Island") && islandOk) {
    Hud h = hud; std::string m = line(ACT[h.act], h.plain ? -1 : h.level, h.text, h.sub); hudTurn++; [hudPanel orderOut:nil];
    dispatch_async(islandQueue, ^{ if (ask(m) != 1) { islandOk = false; dispatch_async(dispatch_get_main_queue(), ^{ hud = h; showHud(ms); }); } });
  } else showHud(ms);
}
static NSString *script(NSString *code) {     // never on the main thread
  NSTask *t = [NSTask new]; t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/osascript"]; t.arguments = @[@"-e", code]; NSPipe *p = [NSPipe pipe]; t.standardOutput = p; t.standardError = NSFileHandle.fileHandleWithNullDevice;
  if (![t launchAndReturnError:nil]) return @""; NSData *d = [p.fileHandleForReading readDataToEndOfFile]; [t waitUntilExit]; return [[[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] ?: @"";
}
static bool isOpen(NSString *bundle) { return [NSRunningApplication runningApplicationsWithBundleIdentifier:bundle].count > 0; }
// A video in a browser cannot be read on a Mac. The arrow keys move it in YouTube and most players.
static bool videoApp() {
  NSString *b = NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier.lowercaseString ?: @"";
  for (NSString *k in @[@"safari", @"chrome", @"firefox", @"edgemac", @"brave", @"arc", @"opera", @"vivaldi", @"quicktimeplayerx", @"vlc", @"iina", @"com.apple.tv"]) if ([b containsString:k]) return true;
  return false;
}
static void setBright(float v) { if (!demo && sl.display) DSSet(sl.display, v); }
static void begin(::Edge e) {
  sl = Slide(); sl.act = (Action)setting(EDGE_KEY[e]); sl.no = ++slideNo; hud.edge = e; hold = true;
  if (!demo) { CGWarpMouseCursorPosition(touchCursor); CGAssociateMouseAndMouseCursorPosition(false); }
  if (sl.act == VOLUME) { sl.ready = sound.open(); sl.failed = !sl.ready; if (demo && sl.failed) { sl.ready = true; sl.failed = false; sl.value = .4; } else if (sl.ready) sl.value = sound.muted() ? 0 : sound.get(); paintSlide(); }
  if (sl.act == BRIGHT) { sl.display = brightDisplay(); sl.ready = sl.display && !DSGet(sl.display, &sl.value); if (demo && !sl.ready) { sl.ready = true; sl.value = .5; } sl.failed = !sl.ready; paintSlide(); }
  if (sl.act == MEDIA) {
    if (demo) { sl.ready = true; sl.pos = 610; sl.len = 1440; paintSlide(); return; }
    NSUInteger no = sl.no; bool spotify = isOpen(@"com.spotify.client"), music = isOpen(@"com.apple.Music"), video = videoApp();
    dispatch_async(mediaQueue, ^{
      NSString *player = nil; double pos = 0, len = 0;
      for (NSString *p in @[@"Spotify", @"Music"]) {
        if (!([p isEqual:@"Spotify"] ? spotify : music)) continue;
        NSArray *a = [script([NSString stringWithFormat:@"tell application \"%@\" to if player state is playing then return ((player position) as integer as text) & \"/\" & ((duration of current track) as integer as text)", p]) componentsSeparatedByString:@"/"];
        if (a.count == 2) { player = p; pos = [a[0] doubleValue]; len = [a[1] doubleValue] / ([p isEqual:@"Spotify"] ? 1000 : 1); break; }
      }
      dispatch_async(dispatch_get_main_queue(), ^{ if (sl.no != no) return;
        if (player && len > 0) { sl.player = player; sl.len = len; sl.pos = std::max(0., std::min(len, pos + sl.carry * std::min(len, 1200.))); sl.ready = true; paintSlide(); } else if (video) { sl.ready = sl.arrows = true; } else { sl.failed = true; paintSlide(); } });
    });
  }
}
static void move(float mm) {
  bool vertical = hud.edge == LEFT || hud.edge == RIGHT; float full = (vertical ? gest.h : gest.w) * .85f, d = mm / full * setting(@"Speed") / 100;
  if (NSEvent.modifierFlags & NSEventModifierFlagShift) d /= 4;    // fine control
  if (!demo) CGWarpMouseCursorPosition(touchCursor);
  if (sl.act == VOLUME && sl.ready) { sl.value = std::max(0.f, std::min(1.f, sl.value + d)); if (!demo) { if (sl.value > 0 && sound.muted()) sound.mute(false); sound.set(sl.value); } paintSlide(); }
  if (sl.act == BRIGHT && sl.ready) { sl.value = std::max(0.f, std::min(1.f, sl.value + d)); setBright(sl.value); paintSlide(); }
  if (sl.act == MEDIA && !sl.ready) { sl.carry += d; return; }
  if (sl.act == MEDIA && !sl.arrows) { sl.pos = std::max(0., std::min(sl.len, sl.pos + d * std::min(sl.len, 1200.))); paintSlide(); return; }
  if (sl.act == TABS || sl.act == ZOOM || sl.act == DESKTOPS || sl.arrows) {
    sl.travel += mm * setting(@"Speed") / 100; const float step = sl.act == DESKTOPS ? 22.f : sl.act == ZOOM ? 7.f : 10.f;
    while (fabsf(sl.travel) >= step) {
      int dir = sl.travel > 0 ? 1 : -1; sl.travel -= dir * step; sl.value = dir;
      if (!demo) {
        if (sl.act == DESKTOPS) press(dir < 0 ? kVK_LeftArrow : kVK_RightArrow, kCGEventFlagMaskControl | kCGEventFlagMaskSecondaryFn | kCGEventFlagMaskNumericPad);
        else if (sl.act == TABS) press(kVK_Tab, kCGEventFlagMaskControl | (dir < 0 ? kCGEventFlagMaskShift : 0));
        else if (sl.act == ZOOM) press(dir < 0 ? kVK_ANSI_Minus : kVK_ANSI_Equal, kCGEventFlagMaskCommand);
        else press(dir < 0 ? kVK_LeftArrow : kVK_RightArrow, kCGEventFlagMaskSecondaryFn | kCGEventFlagMaskNumericPad);
      }
      paintSlide();
    }
  }
}
static void finish() {
  hold = false; if (!demo) CGAssociateMouseAndMouseCursorPosition(true);
  if (sl.act == MEDIA && sl.ready && !sl.arrows && sl.player && !demo) { NSString *p = sl.player; int at = (int)sl.pos; dispatch_async(mediaQueue, ^{ script([NSString stringWithFormat:@"tell application \"%@\" to set player position to %d", p, at]); }); }
  sl.act = OFF; sl.no = ++slideNo;
}
static void openTapu() {
  dispatch_async(islandQueue, ^{ if (ask(line("open")) >= 0) return;
    dispatch_async(dispatch_get_main_queue(), ^{ NSURL *u = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:@"np.tapu.island"]; if (u && !demo) [NSWorkspace.sharedWorkspace openApplicationAtURL:u configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil]; else say(@"Tapu is not on this Mac"); }); });
}
static void handle(const Event &e) {
  if (e.kind == EV_BEGIN) begin(e.edge); else if (e.kind == EV_MOVE) move(e.delta); else if (e.kind == EV_END) finish();
  else if (e.kind == EV_BOTTOM_TAP) { if (!demo) mediaKey(16); }
  else if (e.kind == EV_CORNER_TAP) {
    int t = setting(TAP_KEY[e.edge == LEFT ? 0 : 1]);
    if (t == TAP_TAPU) return openTapu();
    if (demo && t != TAP_MUTE) return;
    if (t == TAP_PLAY) mediaKey(16);
    if (t == TAP_SHOT) press(kVK_ANSI_4, kCGEventFlagMaskCommand | kCGEventFlagMaskShift);
    if (t == TAP_DESKTOP) { NSTask *m = [NSTask new]; m.executableURL = [NSURL fileURLWithPath:@"/System/Applications/Mission Control.app/Contents/MacOS/Mission Control"]; m.arguments = @[@"1"]; [m launchAndReturnError:nil]; }
    if (t != TAP_MUTE) return;
    if (!sound.open()) return say(@"No volume control", VOLUME, RIGHT);
    bool m = !sound.muted(); if (!sound.mute(m)) return say(@"This sound device has no mute", VOLUME, RIGHT);
    say(m ? @"Sound off" : @"Sound on", VOLUME, RIGHT);
  }
}

// ---------- fingers ----------
struct Touch { int32_t frame; double time; int32_t id, state, finger, hand; float x, y, vx, vy, size; int32_t z; float angle, major, minor, mx, my, mvx, mvy; int32_t a, b; float density; };
static_assert(sizeof(Touch) == 96, "touch record");
typedef void *Device; typedef int (*FrameFn)(Device, Touch *, int, double, int);
static CFArrayRef (*MTList)(); static void (*MTRegister)(Device, FrameFn), (*MTUnregister)(Device, FrameFn); static int (*MTStart)(Device, int), (*MTStop)(Device), (*MTSize)(Device, int *, int *);
static CFArrayRef devices; static std::vector<Contact> seen; static double lastFrame = 0; static unsigned long frames = 0; static NSView *board;
static void frame(const Contact *c, int n) {
  double t = now(); lastFrame = t; seen.assign(c, c + n); if (board.window.visible) board.needsDisplay = YES;
  static bool keyWas = false; bool held = trigger.down, needKey = setting(@"NeedKey"), allowed = !paused && (!needKey || held || demo);
  if (needKey && held && !keyWas && gest.state == Gesture::DEAD && n == 1) gest.state = Gesture::IDLE;   // the finger was there before the key: start now
  keyWas = held;
  if (gest.state == Gesture::IDLE && n) touchCursor = CGEventGetLocation((CGEventRef)CFAutorelease(CGEventCreate(nullptr)));
  bool zone = gest.tapZone(); Event e = gest.frame(c, n, t, allowed);
  if (gest.tapZone() || (zone && gest.state == Gesture::IDLE)) noClickUntil = t + 330; else if (zone) noClickUntil = 0;
  if (e.kind != EV_NONE || gest.tapZone()) trigger.used = true;
  handle(e);
}
static int onFrame(Device dev, Touch *t, int n, double, int) {    // on a thread of macOS
  int w = 0, h = 0; if (MTSize) MTSize(dev, &w, &h); float mw = w > 3000 && w < 30000 ? w / 100.f : 105, mh = h > 2000 && h < 20000 ? h / 100.f : 65;
  std::vector<Contact> c; for (int i = 0; i < n; i++) if (t[i].state == 4 || t[i].state == 5) c.push_back({t[i].id, t[i].x * mw, (1 - t[i].y) * mh});
  dispatch_async(dispatch_get_main_queue(), ^{ frames++; if (demo) return; if (gest.state == Gesture::IDLE) { gest.w = mw; gest.h = mh; } frame(c.data(), (int)c.size()); });
  return 0;
}
static void loadTrackpad() {
  void *h = dlopen("/System/Library/PrivateFrameworks/MultitouchSupport.framework/MultitouchSupport", RTLD_LAZY); if (!h) return;
  MTList = (decltype(MTList))dlsym(h, "MTDeviceCreateList"); MTRegister = (decltype(MTRegister))dlsym(h, "MTRegisterContactFrameCallback"); MTUnregister = (decltype(MTUnregister))dlsym(h, "MTUnregisterContactFrameCallback");
  MTStart = (decltype(MTStart))dlsym(h, "MTDeviceStart"); MTStop = (decltype(MTStop))dlsym(h, "MTDeviceStop"); MTSize = (decltype(MTSize))dlsym(h, "MTDeviceGetSensorSurfaceDimensions");
}
static void findTrackpads(bool again) {
  if (!MTList || !MTRegister || !MTStart) return;
  CFArrayRef list = MTList(); CFIndex n = list ? CFArrayGetCount(list) : 0, was = devices ? CFArrayGetCount(devices) : 0;
  if (!again && n == was) { if (list) CFRelease(list); return; }
  for (CFIndex i = 0; i < was; i++) { Device d = (Device)CFArrayGetValueAtIndex(devices, i); if (MTUnregister) MTUnregister(d, onFrame); if (MTStop) MTStop(d); }
  // the old list is kept: macOS can still use it for a moment
  devices = list; for (CFIndex i = 0; i < n; i++) { Device d = (Device)CFArrayGetValueAtIndex(list, i); MTRegister(d, onFrame); MTStart(d, 0); }
}

// ---------- keyboard and pointer ----------
static CFMachPortRef tapPort;
static CGEventRef onEvent(CGEventTapProxy, CGEventType type, CGEventRef e, void *) {
  if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) { trigger.down = false; CGEventTapEnable(tapPort, true); return e; }
  if (CGEventGetIntegerValueField(e, kCGEventSourceUserData) == MINE) return e;
  if (type == kCGEventKeyDown || type == kCGEventKeyUp) {
    if (paused || !setting(@"NeedKey")) { trigger.down = false; return e; }
    bool mine = CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode) == triggerKey, down = type == kCGEventKeyDown, mod = CGEventGetFlags(e) & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift);
    switch (trigger.key(mine, down, mine && mod, now())) {
      case Trigger::PASS: return e;
      case Trigger::EAT: return nullptr;
      case Trigger::TYPE: press(triggerKey); return nullptr;
      case Trigger::TYPE_FIRST: { press(triggerKey); CGEventRef c = CGEventCreateCopy(e); CGEventSetIntegerValueField(c, kCGEventSourceUserData, MINE); CGEventPost(kCGSessionEventTap, c); CFRelease(c); return nullptr; }
    }
  }
  static bool ate[2];
  if (type == kCGEventLeftMouseDown || type == kCGEventRightMouseDown) { bool r = type == kCGEventRightMouseDown; ate[r] = hold || now() < noClickUntil; return ate[r] ? nullptr : e; }
  if (type == kCGEventLeftMouseUp || type == kCGEventRightMouseUp) { bool r = type == kCGEventRightMouseUp; if (ate[r]) { ate[r] = false; return nullptr; } return e; }
  return hold ? nullptr : e;     // moves and scrolls
}
static bool makeTap() {
  if (tapPort) return true;
  CGEventMask m = 0; for (auto t : {kCGEventKeyDown, kCGEventKeyUp, kCGEventLeftMouseDown, kCGEventLeftMouseUp, kCGEventRightMouseDown, kCGEventRightMouseUp, kCGEventMouseMoved, kCGEventLeftMouseDragged, kCGEventScrollWheel}) m |= CGEventMaskBit(t);
  tapPort = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, m, onEvent, nullptr); if (!tapPort) return false;
  CFRunLoopAddSource(CFRunLoopGetMain(), CFMachPortCreateRunLoopSource(nullptr, tapPort, 0), kCFRunLoopCommonModes); CGEventTapEnable(tapPort, true); return true;
}

// ---------- window ----------
static const NSRect PAD = {{262, 92}, {256, 164}};
@interface Board : NSView @end
@implementation Board
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)r {
  auto fill = [](NSColor *c, NSRect r, double k) { [c set]; [[NSBezierPath bezierPathWithRoundedRect:r xRadius:k yRadius:k] fill]; };
  fill(rgb(0x0d1420), PAD, 18); double ex = std::min(60., gest.cfg.edge / gest.w * PAD.size.width), ey = std::min(60., gest.cfg.edge / gest.h * PAD.size.height), x = PAD.origin.x, y = PAD.origin.y, w = PAD.size.width, h = PAD.size.height, g = 6;
  auto strip = [&](::Edge e, NSRect q) { int a = setting(EDGE_KEY[e]); bool on = gest.state == Gesture::SLIDE && gest.edge == e; fill(a ? rgb(COLOR[a], on ? 1 : .8) : rgb(0x2a3442), q, 6); };
  strip(LEFT, NSMakeRect(x + 5, y + ey + g + 4, ex - 5, h - 2 * (ey + g) - 8)); strip(RIGHT, NSMakeRect(x + w - ex, y + ey + g + 4, ex - 5, h - 2 * (ey + g) - 8)); strip(TOP, NSMakeRect(x + ex + g, y + 5, w - 2 * (ex + g), ey - 5)); strip(BOTTOM, NSMakeRect(x + ex + g, y + h - ey, w - 2 * (ex + g), ey - 5));
  for (int i = 0; i < 2; i++) fill(setting(TAP_KEY[i]) ? NSColor.whiteColor : rgb(0x2a3442), NSMakeRect(i ? x + w - ex : x + 5, y + 5, ex - 5, ey - 5), 6);
  for (auto &c : seen) { double cx = x + c.x / gest.w * w, cy = y + c.y / gest.h * h; fill(rgb(0xffffff, .3), NSMakeRect(cx - 14, cy - 14, 28, 28), 14); fill(NSColor.whiteColor, NSMakeRect(cx - 7, cy - 7, 14, 14), 7); }
}
@end
@interface App : NSObject <NSApplicationDelegate, NSWindowDelegate> { @public NSWindow *win; NSStatusItem *item; NSTextField *hint, *widthText, *speedText; NSButton *allow, *login; NSTimer *demoTimer; int demoStep; NSString *demoEdge; } @end
static App *theApp;
@implementation App
- (NSTextField *)label:(NSString *)t at:(NSRect)f { NSTextField *l = [NSTextField labelWithString:t]; l.frame = f; [board addSubview:l]; return l; }
- (void)popup:(NSString *)key names:(NSString *const *)names count:(int)n at:(NSRect)f label:(NSString *)l {
  NSPopUpButton *p = [[NSPopUpButton alloc] initWithFrame:f pullsDown:NO]; for (int i = 0; i < n; i++) [p addItemWithTitle:names[i]]; [p selectItemAtIndex:setting(key)]; p.identifier = key; p.target = self; p.action = @selector(picked:); p.accessibilityLabel = l; [board addSubview:p];
}
- (void)picked:(NSPopUpButton *)p { setSetting(p.identifier, (int)p.indexOfSelectedItem); applySettings(); board.needsDisplay = YES; }
- (void)slid:(NSSlider *)s { setSetting(s.identifier, s.intValue); applySettings(); [self texts]; board.needsDisplay = YES; }
- (void)checked:(NSButton *)b { setSetting(b.identifier, b.state == NSControlStateValueOn); trigger.down = false; applySettings(); [self texts]; }
- (NSButton *)check:(NSString *)t key:(NSString *)k y:(double)y { NSButton *b = [NSButton checkboxWithTitle:t target:self action:@selector(checked:)]; b.identifier = k; b.state = setting(k); b.frame = NSMakeRect(28, y, 480, 22); [board addSubview:b]; return b; }
- (void)slider:(NSString *)k from:(double)a to:(double)b x:(double)x { NSSlider *s = [NSSlider sliderWithValue:setting(k) minValue:a maxValue:b target:self action:@selector(slid:)]; s.identifier = k; s.frame = NSMakeRect(x, 318, 170, 24); s.accessibilityLabel = k; [board addSubview:s]; }
- (void)texts {
  widthText.stringValue = [NSString stringWithFormat:@"%d mm", setting(@"Width")]; speedText.stringValue = [NSString stringWithFormat:@"%d%%", setting(@"Speed")];
  bool ok = tapReady; allow.hidden = ok; CFIndex n = devices ? CFArrayGetCount(devices) : 0;
  hint.stringValue = !ok ? @"One step is left. Turn on Tapu Edge in System Settings, Privacy & Security, Accessibility. If it is on and this text stays, remove it from that list with the minus button and add it again." : !n ? @"No trackpad was found. Connect one, and it works at once." : paused ? @"Paused. Click the icon in the menu bar to continue." : setting(@"NeedKey") ? @"Hold the ` key (below Esc) and slide one finger along an edge. A quick tap still types `. Hold Shift also for small steps." : @"Slide one finger along an edge. Hold Shift for small steps.";
}
- (void)build {
  win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 780, 560) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
  win.title = @"Tapu Edge"; win.releasedWhenClosed = NO; win.delegate = self; board = [Board new]; win.contentView = board;
  [self label:@"Top edge" at:NSMakeRect(282, 24, 220, 18)]; [self popup:@"Top" names:ACTION_NAME count:ACTIONS at:NSMakeRect(278, 44, 224, 28) label:@"Top edge"];
  [self popup:@"Bottom" names:ACTION_NAME count:ACTIONS at:NSMakeRect(278, 266, 224, 28) label:@"Bottom edge"];
  for (int i = 0; i < 2; i++) { double x = i ? 534 : 26;
    [self label:i ? @"Right corner, double-tap" : @"Left corner, double-tap" at:NSMakeRect(x + 4, 84, 214, 18)]; [self popup:TAP_KEY[i] names:TAP_NAME count:TAPS at:NSMakeRect(x, 104, 220, 28) label:i ? @"Top right corner" : @"Top left corner"];
    [self label:i ? @"Right edge" : @"Left edge" at:NSMakeRect(x + 4, 166, 214, 18)]; [self popup:EDGE_KEY[i] names:ACTION_NAME count:ACTIONS at:NSMakeRect(x, 186, 220, 28) label:i ? @"Right edge" : @"Left edge"]; }
  [self label:@"Edge width" at:NSMakeRect(28, 322, 80, 18)]; [self slider:@"Width" from:4 to:18 x:112]; widthText = [self label:@"" at:NSMakeRect(290, 322, 70, 18)];
  [self label:@"Speed" at:NSMakeRect(398, 322, 60, 18)]; [self slider:@"Speed" from:40 to:200 x:452]; speedText = [self label:@"" at:NSMakeRect(630, 322, 70, 18)];
  [self check:@"Work only while I hold the ` key (below Esc)" key:@"NeedKey" y:362]; [self check:@"Double-tap the bottom edge to play or pause" key:@"BottomTap" y:388]; [self check:@"Show slides in the Tapu island, not at the edge" key:@"Island" y:414];
  login = [NSButton checkboxWithTitle:@"Open at login" target:self action:@selector(loginClick:)]; login.frame = NSMakeRect(28, 440, 480, 22); [board addSubview:login];
  hint = [NSTextField wrappingLabelWithString:@""]; hint.textColor = NSColor.secondaryLabelColor; hint.frame = NSMakeRect(28, 484, 530, 54); [board addSubview:hint];
  allow = [NSButton buttonWithTitle:@"Open Accessibility" target:self action:@selector(allowClick)]; allow.frame = NSMakeRect(580, 486, 172, 30); allow.keyEquivalent = @"\r"; [board addSubview:allow];
  NSButton *d = [NSButton buttonWithTitle:@"Copy details" target:self action:@selector(copyDetails)]; d.frame = NSMakeRect(580, 436, 172, 30); [board addSubview:d];
  [self texts]; [win center];
}
- (void)show { if (!win) [self build]; login.state = SMAppService.mainAppService.status == SMAppServiceStatusEnabled; [self texts]; [NSApp activateIgnoringOtherApps:YES]; [win makeKeyAndOrderFront:nil]; }
- (void)loginClick:(NSButton *)b { NSError *e = nil; if (b.state) [SMAppService.mainAppService registerAndReturnError:&e]; else [SMAppService.mainAppService unregisterAndReturnError:&e]; b.state = SMAppService.mainAppService.status == SMAppServiceStatusEnabled; if (e) hint.stringValue = e.localizedDescription; }
- (void)allowClick { AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)@{(__bridge id)kAXTrustedCheckOptionPrompt: @YES}); [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]]; }
- (NSString *)details {
  float b = -1; CGDirectDisplayID d = brightDisplay(); if (d) DSGet(d, &b); bool s = sound.open();
  return [NSString stringWithFormat:@"Tapu Edge 0.3.1 for Mac\nmacOS %@\nTrackpad code: %s, trackpads: %ld, frames: %lu, size: %.0f x %.0f mm\nAccessibility: %s, key watcher: %s\nVolume: %s\nBrightness code: %s, value: %.2f\nTrigger key: %d\nTapu island: %s\n", NSProcessInfo.processInfo.operatingSystemVersionString, MTList && MTRegister && MTStart && MTSize ? "yes" : "no", devices ? (long)CFArrayGetCount(devices) : 0L, frames, gest.w, gest.h, AXIsProcessTrusted() ? "yes" : "no", tapPort ? "yes" : "no", s ? [NSString stringWithFormat:@"%.2f", sound.get()].UTF8String : "none", DSGet && DSSet ? "yes" : "no", b, triggerKey, islandOk ? "yes" : "no"];
}
- (void)copyDetails { [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:self.details forType:NSPasteboardTypeString]; hint.stringValue = @"Copied. You can paste it in a message."; }
- (void)pause { paused = !paused; trigger.down = false; if (hold) finish(); [self menu]; if (win) [self texts]; }
- (void)news { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://github.com/Nishan0879/kinara#download"]]; }
- (void)menu {
  if (!item) { item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength]; NSImage *i = [NSImage imageWithSystemSymbolName:@"rectangle.and.hand.point.up.left.fill" accessibilityDescription:@"Tapu Edge"]; [i setTemplate:YES]; item.button.image = i; }
  NSMenu *m = [NSMenu new]; [m addItemWithTitle:@"Settings" action:@selector(show) keyEquivalent:@""]; [m addItemWithTitle:paused ? @"Continue" : @"Pause" action:@selector(pause) keyEquivalent:@""]; [m addItemWithTitle:@"Look for a new version" action:@selector(news) keyEquivalent:@""]; [m addItem:NSMenuItem.separatorItem]; [m addItemWithTitle:@"Quit Tapu Edge" action:@selector(terminate:) keyEquivalent:@"q"]; for (NSMenuItem *x in m.itemArray) if (x.action != @selector(terminate:)) x.target = self;
  item.menu = m; item.button.appearsDisabled = paused;
}
// a slide played by the program itself, to test without a trackpad: --demo right|left|top|bottom|mute|tapu
- (void)demoTick {
  int i = demoStep++; const float W = gest.w, H = gest.h; Contact c{1, 0, 0}; float k = std::min(1.f, i / 45.f);
  if ([demoEdge isEqual:@"mute"] || [demoEdge isEqual:@"tapu"]) { c = {1, [demoEdge isEqual:@"mute"] ? W - 5 : 5, 5}; static double t0 = now(); double t = now() - t0; frame(&c, t < 90 || (t > 180 && t < 270)); if (t > 1000) { [demoTimer invalidate]; demo = false; } return; }
  if ([demoEdge isEqual:@"right"]) c = {1, W - 3, H - 12 - k * 36}; else if ([demoEdge isEqual:@"left"]) c = {1, 3, 12 + k * 26}; else if ([demoEdge isEqual:@"top"]) c = {1, 15 + k * 60, 3}; else c = {1, 20 + k * 40, H - 3};
  if (i <= 190) frame(&c, 1); else { frame(nullptr, 0); [demoTimer invalidate]; demo = false; }
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
  NSArray *args = NSProcessInfo.processInfo.arguments; if (KBGetLayoutType(LMGetKbdType()) == kKeyboardISO) triggerKey = kVK_ISO_Section;
  islandQueue = dispatch_queue_create("island", nullptr); mediaQueue = dispatch_queue_create("media", nullptr);
  [NSUserDefaults.standardUserDefaults registerDefaults:@{@"Left": @(BRIGHT), @"Right": @(VOLUME), @"Top": @(TABS), @"Bottom": @(MEDIA), @"Width": @9, @"Speed": @100, @"TapLeft": @(TAP_TAPU), @"TapRight": @(TAP_MUTE), @"BottomTap": @0, @"NeedKey": @1, @"Island": @0}];
  applySettings(); loadBrightness(); loadTrackpad(); findTrackpads(true); tapReady = AXIsProcessTrusted() && makeTap();
  if ([args containsObject:@"--details"]) { printf("%s", self.details.UTF8String); exit(0); }
  [self menu]; bool known = [NSUserDefaults.standardUserDefaults boolForKey:@"Known"]; [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"Known"];
  NSUInteger d = [args indexOfObject:@"--demo"]; if (d != NSNotFound && d + 1 < args.count) { demo = true; demoEdge = args[d + 1]; demoTimer = [NSTimer scheduledTimerWithTimeInterval:1 / 60. target:self selector:@selector(demoTick) userInfo:nil repeats:YES]; }
  if (![args containsObject:@"--hidden"] && (!known || !tapReady || [args containsObject:@"--show"])) [self show];
  [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *) { trigger.down = false; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ findTrackpads(true); }); }];
  [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *timer) {
    static int tick = 0; if (!tapReady && AXIsProcessTrusted() && makeTap()) { tapReady = true; if (self->win) [self texts]; }
    if (!demo && gest.state != Gesture::IDLE && now() - lastFrame > 1500 && !seen.empty()) { Event e = gest.lift(now()); seen.clear(); handle(e); if (hold) finish(); board.needsDisplay = YES; }   // no news from the trackpad: let go
    if (++tick % 5 == 0) findTrackpads(false);
    if (setting(@"Island") && tick % 3 == 1) dispatch_async(islandQueue, ^{ islandOk = ask(line("hello")) == 1; });
  }];
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)a hasVisibleWindows:(BOOL)v { [self show]; return NO; }
- (void)applicationWillTerminate:(NSNotification *)n { CGAssociateMouseAndMouseCursorPosition(true); }
@end
int main() { @autoreleasepool { NSApplication *a = NSApplication.sharedApplication; a.activationPolicy = NSApplicationActivationPolicyAccessory; theApp = [App new]; a.delegate = theApp; [a run]; } }
