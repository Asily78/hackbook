// SPDX-License-Identifier: GPL-3.0-or-later
// The last step, in Recovery. macOS opens this app from the volume hackbook when the power button was held.
// It allows our startup file for this one volume and restarts into GooglebookOS. macOS keeps its own security settings.
// Recovery is a small macOS: only AppKit and the tools in it are used.
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <CommonCrypto/CommonDigest.h>
#import <poll.h>
#import <sys/ioctl.h>
#import <sys/wait.h>
#import <termios.h>
#import <util.h>

typedef NS_ENUM(int, State) { Ready, Finished, NotHeld, NotPaired, Damaged };
static NSString *root;  // The volume hackbook
static NSDictionary *plan;
static NSString *text(NSString *key) { id v = plan[key]; return [v isKindOfClass:NSString.class] ? v : @""; }
static NSString *in(NSString *name) { return [root stringByAppendingPathComponent:name]; }
static NSString *const Opens = @".IAPhysicalMedia", *const OpensOff = @"IAPhysicalMedia-disabled.plist",
  *const Version = @"System/Library/CoreServices/SystemVersion.plist", *const VersionOff = @"System/Library/CoreServices/SystemVersion-disabled.plist";

static NSString *const Object = @"hackbook/start.macho";

static NSString *tool(NSString *path) {
#ifdef TEST
  const char *t = getenv("HKTOOLS");
  if (t) { NSString *p = [@(t) stringByAppendingPathComponent:path.lastPathComponent]; if ([NSFileManager.defaultManager fileExistsAtPath:p]) return p; }
#endif
  return path;
}
static void note(NSString *s) {  // Stays on the volume, for a problem report. A password never comes here, because the tools do not show it
  NSFileHandle *f = [NSFileHandle fileHandleForWritingAtPath:in(@"hackbook/finish.log")];
  if (!f) { [NSData.data writeToFile:in(@"hackbook/finish.log") atomically:NO]; f = [NSFileHandle fileHandleForWritingAtPath:in(@"hackbook/finish.log")]; }
  [f seekToEndReturningOffset:NULL error:NULL];
  [f writeData:[[s stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding] error:NULL];
  [f closeAndReturnError:NULL];
}

static BOOL has(NSString *s, NSString *what) { return [s rangeOfString:what options:NSCaseInsensitiveSearch].location != NSNotFound; }
// "(enter y or n)" of kmutil, and the other ways to ask it
static BOOL yesOrNo(NSString *s) { return [s rangeOfString:@"\\b(y|yes)\\b\\W{0,3}(or)?\\W{0,3}\\b(n|no)\\b" options:NSRegularExpressionSearch | NSCaseInsensitiveSearch].location != NSNotFound; }

// Runs a tool on a terminal of its own, because bputil and kmutil read the answers from one. The password is sent only
// after the tool has switched off the echo: earlier it would be thrown away, or shown.
static int run(NSArray<NSString *> *command, NSString *password, NSString **answer) {
  NSMutableData *all = NSMutableData.data;
  char *argv[24] = {0};
  for (NSUInteger i = 0; i < command.count && i < 23; i++) argv[i] = strdup(i ? command[i].UTF8String : tool(command[0]).UTF8String);
  int m, s, status = -1, sent = 0, named = 0, agreed = 0;
  struct termios t;
  if (openpty(&m, &s, NULL, NULL, NULL)) return -1;
  tcgetattr(s, &t);
  t.c_lflag |= ECHO; t.c_lflag &= ~(tcflag_t)ECHONL;
  tcsetattr(s, TCSANOW, &t);
  pid_t child = fork();
  if (!child) {
    close(m);
    login_tty(s);
    execv(argv[0], argv);
    _exit(127);
  }
  close(s);
  for (int i = 0; argv[i]; i++) free(argv[i]);
  if (child < 0) { close(m); return -1; }
  // kmutil works through a large file without a word, which can take minutes
  NSDate *end = [NSDate dateWithTimeIntervalSinceNow:1800];
  NSDate *heard = NSDate.date;
  NSUInteger seen = 0;
  BOOL gone = NO, asked = NO, late = NO, told = NO;
  while (1) {
    if (!gone && waitpid(child, &status, WNOHANG) == child) gone = YES;
    if (!gone && end.timeIntervalSinceNow < 0) { late = YES; break; }
    // A tool that waits is in the report too, also when the Mac is switched off here
    if (!gone && !told && heard.timeIntervalSinceNow < -20) { told = YES; note([NSString stringWithFormat:@"%@ %@ is still working\n%@", NSDate.date, command[0].lastPathComponent, [[NSString alloc] initWithData:all encoding:NSUTF8StringEncoding]]); }
    // The echo goes off for a password only, even if its question did not arrive
    if (password && !gone && !asked && !sent && heard.timeIntervalSinceNow < -2 && !tcgetattr(m, &t) && !(t.c_lflag & ECHO)) { sent++; asked = YES; seen = all.length; }
    if (asked && !tcgetattr(m, &t) && !(t.c_lflag & ECHO)) {
      NSMutableData *d = [[password stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding].mutableCopy;
      write(m, d.bytes, d.length);
      memset(d.mutableBytes, 0, d.length);
      asked = NO;
    }
    struct pollfd p = {m, POLLIN, 0};
    if (poll(&p, 1, gone ? 0 : asked ? 10 : 100) <= 0 || !(p.revents & POLLIN)) { if (gone) break; continue; }
    char b[4096];
    ssize_t n = read(m, b, sizeof b);
    if (n <= 0) { if (gone) break; usleep(10000); continue; }
    heard = NSDate.date;
    if (all.length < 1 << 18) [all appendBytes:b length:(NSUInteger)n];
    if (!password || gone) continue;
    // The question is the last line, and it may arrive in pieces
    NSString *now = [[NSString alloc] initWithData:[all subdataWithRange:NSMakeRange(seen, all.length - seen)] encoding:NSUTF8StringEncoding] ?: @"";
    NSString *line = [[now stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet].lastObject;
    NSString *say = nil;
    if (yesOrNo(line)) { if (agreed++) break; say = has(line, @"yes") ? @"yes\n" : @"y\n"; }
    else if (![line hasSuffix:@":"]) continue;
    else if (has(line, @"password")) { if (sent++) break; asked = YES; seen = all.length; }  // Asked again: it was wrong
    else if (has(line, @"user")) { if (named++) break; say = [text(@"user") stringByAppendingString:@"\n"]; }
    if (say) { seen = all.length; write(m, say.UTF8String, strlen(say.UTF8String)); }
  }
  if (!gone) { kill(-child, SIGKILL); kill(child, SIGKILL); waitpid(child, &status, 0); }
  close(m);
  NSString *out = [[NSString alloc] initWithData:all encoding:NSUTF8StringEncoding] ?: @"";
  if (password.length) out = [out stringByReplacingOccurrencesOfString:password withString:@"***"];
  if (answer) *answer = out;
  int code = !gone ? late ? -2 : -3 : WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  note([NSString stringWithFormat:@"%@ %@: %d\n%@", NSDate.date, command[0].lastPathComponent, code, out]);
  return code;
}

static NSString *value(NSString *answer, NSString *name) {  // "Name (abcd): value" of bputil
  for (NSString *l in [answer componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
    NSRange c = [l rangeOfString:@": "];
    if ([l hasPrefix:name] && c.location != NSNotFound) return [[l substringFromIndex:NSMaxRange(c)] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
  }
  return @"";
}
typedef struct { BOOL held, paired, open, object; } Policy;
static Policy policy(void) {
  NSString *a;
  run(@[@"/usr/bin/bputil", @"-d", @"-v", text(@"group")], nil, &a);
  NSString *object = value(a, @"CustomKC or fuOS Image4 Hash");
  return (Policy){[value(a, @"OS Type") isEqual:@"one true recoveryOS"], [value(a, @"OS Pairing Status") isEqual:@"Paired"],
    [value(a, @"Security Mode:") hasPrefix:@"Permissive"] && [value(a, @"Kernel CTRR Status:") hasPrefix:@"Disabled"], object.length > 40};
}

static BOOL same(NSString *file, NSString *sum) {
  NSData *d = [NSData dataWithContentsOfFile:file options:NSDataReadingMappedIfSafe error:NULL];
  if (!d || d.length > UINT32_MAX) return NO;
  unsigned char h[32];
  CC_SHA256(d.bytes, (CC_LONG)d.length, h);
  NSMutableString *s = NSMutableString.string;
  for (int i = 0; i < 32; i++) [s appendFormat:@"%02x", h[i]];
  return [s isEqual:sum];
}
static NSDictionary *disk(NSString *what) {
  NSTask *t = NSTask.new;
  t.executableURL = [NSURL fileURLWithPath:tool(@"/usr/sbin/diskutil")];
  t.arguments = @[@"info", @"-plist", what];
  NSPipe *p = t.standardOutput = NSPipe.pipe;
  if (![t launchAndReturnError:NULL]) return nil;
  NSData *d = [p.fileHandleForReading readDataToEndOfFile];
  [t waitUntilExit];
  id x = [NSPropertyListSerialization propertyListWithData:d options:0 format:NULL error:NULL];
  return !t.terminationStatus && [x isKindOfClass:NSDictionary.class] ? x : nil;
}

// Looks only. Nothing is changed here
static State look(void) {
  plan = [NSDictionary dictionaryWithContentsOfFile:in(@"hackbook/plan.plist")];
  NSDictionary *v = disk(root);
  for (NSString *k in @[@"group", @"system", @"macos", @"files"]) if (![NSUUID.alloc initWithUUIDString:text(k)]) return Damaged;
  if (!text(@"user").length || ![v[@"VolumeUUID"] isEqual:text(@"system")] || ![v[@"APFSVolumeGroupID"] isEqual:text(@"group")] || !same(in(Object), text(@"sum")) || !disk(text(@"files"))) return Damaged;
  Policy p = policy();
  if (!p.held) return NotHeld;
  if (!p.paired) return NotPaired;
  return p.open && p.object && [NSFileManager.defaultManager fileExistsAtPath:in(@"hackbook/finished")] ? Finished : Ready;
}

static BOOL swap(NSString *from, NSString *to) {  // Also fine when it was done before
  if (access(in(from).fileSystemRepresentation, F_OK)) return !access(in(to).fileSystemRepresentation, F_OK);
  return !rename(in(from).fileSystemRepresentation, in(to).fileSystemRepresentation);
}

// Can stop at any point and be started again: the volume keeps opening this app until the very last line
static NSString *const Wrong = @"The password is not right.", *const Refused = @"That did not work. Check the password and try again.";
static NSString *why(int code) { return code == -3 ? Wrong : Refused; }  // -3: the tool asked for the password a second time
static NSString *finish(NSString *password) {
  NSString *a;
  int r;
  if (run(@[@"/sbin/mount", @"-u", @"-w", root], nil, NULL)) return @"The startup volume cannot be changed.";
  // A file that would start Apple's own protected mode does not start on a Mac that has it
  run(@[@"/usr/bin/kmutil", @"inspect", @"-z", @"-B", in(Object), @"--show-mach-boot-properties"], nil, &a);
  if (![[a stringByReplacingOccurrencesOfString:@" " withString:@""] containsString:@"kcbz:0\r"]) return @"The startup file is damaged. Install GooglebookOS again with Setup on macOS.";
  Policy p = policy();
  if (!p.held || !p.paired) return @"Shut down your Mac and hold the power button again.";
  if (!p.open) {
    r = run(@[@"/usr/bin/bputil", @"-nc", @"-v", text(@"group")], password, &a);
    p = policy();
    if (!p.open) return why(r);
  }
  r = run(@[@"/usr/bin/kmutil", @"configure-boot", @"-c", in(Object), @"-v", root, @"--compress"], password, &a);
  if (r) return why(r);
  p = policy();
  if (!p.open || !p.object) return @"macOS did not keep the startup file.";
  if (!swap(VersionOff, Version) || ![[@"1" dataUsingEncoding:NSUTF8StringEncoding] writeToFile:in(@"hackbook/finished") atomically:YES]) return @"The startup volume cannot be changed.";
  sync();
  if (!swap(Opens, OpensOff)) return @"The startup volume cannot be changed.";
  sync();
  return nil;
}

// macOS becomes the startup disk again
static NSString *back(NSString *password) {
  NSDictionary *v = nil;
  NSArray *all = [NSFileManager.defaultManager mountedVolumeURLsIncludingResourceValuesForKeys:nil options:0];
  for (NSURL *u in all) { NSDictionary *d = disk(u.path); if ([d[@"APFSVolumeGroupID"] isEqual:text(@"macos")] && ![d[@"VolumeUUID"] isEqual:text(@"macos")]) v = d; }
  if (![v[@"MountPoint"] length]) return @"macOS was not found. Restart, hold the power button and choose Macintosh HD.";
  int r = run(@[@"/usr/sbin/bless", @"--setBoot", @"--mount", v[@"MountPoint"], @"--user", text(@"user")], password, NULL);
  return r ? why(r) : nil;
}
static void leave(BOOL again) { sync(); run(@[again ? @"/sbin/reboot" : @"/sbin/halt"], nil, NULL); }

// The window. One question on black, like the screen before it

@interface Black : NSView
@end
@implementation Black
- (void)drawRect:(NSRect)r { [NSColor.blackColor set]; NSRectFill(r); }
@end

static NSFont *Look(CGFloat size) {  // Google Sans Flex from this app
  static dispatch_once_t once;
  dispatch_once(&once, ^{ NSURL *f = [NSBundle.mainBundle URLForResource:@"GoogleSansFlex" withExtension:@"ttf"]; if (f) CTFontManagerRegisterFontsForURL((__bridge CFURLRef)f, kCTFontManagerScopeProcess, NULL); });
  return [NSFont fontWithName:@"GoogleSansFlex-Regular" size:size] ?: [NSFont systemFontOfSize:size];
}

@interface App : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property NSWindow *window;
@property NSSecureTextField *field;
@property NSView *page;
@end
@implementation App
- (NSTextField *)words:(NSString *)s size:(CGFloat)z grey:(CGFloat)g y:(CGFloat)y height:(CGFloat)h {
  NSTextField *t = [NSTextField wrappingLabelWithString:s];
  t.frame = NSMakeRect(60, y, 600, h);
  t.font = Look(z);
  t.textColor = [NSColor colorWithWhite:g alpha:1];
  t.alignment = NSTextAlignmentCenter;
  t.selectable = NO;
  [self.page addSubview:t];
  return t;
}
- (NSButton *)button:(NSString *)s action:(SEL)a x:(CGFloat)x main:(BOOL)main {
  NSButton *b = [NSButton buttonWithTitle:s target:self action:a];
  b.frame = NSMakeRect(x, 44, 180, 34);
  b.bezelStyle = NSBezelStyleRounded;
  b.controlSize = NSControlSizeLarge;
  b.font = Look(14);
  if (main) b.keyEquivalent = @"\r";
  [self.page addSubview:b];
  return b;
}
- (void)title:(NSString *)t text:(NSString *)s {
  self.field = nil;
  self.page = [Black.alloc initWithFrame:NSMakeRect(0, 0, 720, 420)];
  self.window.contentView = self.page;
  [self words:t size:32 grey:1 y:270 height:44];
  [self words:s size:15 grey:0.7 y:190 height:66];
}
- (void)show:(State)s {
  switch (s) {
    case Ready: [self ask:@""]; break;
    case Finished:
      [self title:@"GooglebookOS is ready" text:@"Your Mac restarts into GooglebookOS."];
      [self button:@"Restart" action:@selector(restart) x:270 main:YES];
      break;
    case NotHeld:
      [self title:@"Hold the power button" text:@"Your Mac was not started with the power button held down. Shut it down, then press and hold the power button until the startup options appear, and choose Hackbook."];
      [self button:@"Shut down" action:@selector(halt) x:270 main:YES];
      break;
    case NotPaired:
      [self title:@"One more try" text:@"Your Mac opened another Recovery. Enter your password, so it opens the right one. Then it shuts down. Hold the power button again and choose Hackbook."];
      [self password:@""];
      [self button:@"Shut down" action:@selector(pair) x:270 main:YES];
      break;
    case Damaged:
      [self title:@"Something is missing" text:@"The files for this step are not complete. Nothing was changed. Restart, hold the power button, choose Macintosh HD and open Hackbook Setup again."];
      [self button:@"Restart" action:@selector(restart) x:270 main:YES];
  }
}
- (void)password:(NSString *)problem {
  self.field = [NSSecureTextField.alloc initWithFrame:NSMakeRect(230, 140, 260, 28)];
  self.field.placeholderString = @"Password";
  self.field.accessibilityLabel = @"Mac password";
  self.field.font = Look(15);
  [self.page addSubview:self.field];
  [self words:problem size:13 grey:0.9 y:98 height:34];
  [self.window makeFirstResponder:self.field];
}
- (void)ask:(NSString *)problem {
  [self title:@"Enter your Mac password" text:[NSString stringWithFormat:@"The password of %@ in macOS. It allows Hackbook to start next to macOS. The security of macOS stays as it is.", text(@"name").length ? text(@"name") : text(@"user")]];
  [self password:problem];
  [self button:@"Back to macOS" action:@selector(macos) x:170 main:NO];
  [self button:@"Continue" action:@selector(go) x:370 main:YES];
}
- (void)work:(NSString *)title then:(NSString * (^)(NSString *))job done:(void (^)(NSString *))done {
  NSString *p = self.field.stringValue;
  if (!p.length) { NSBeep(); return; }
  [self title:title text:@"This can take a few minutes. Leave your Mac plugged in."];
  NSProgressIndicator *i = [NSProgressIndicator.alloc initWithFrame:NSMakeRect(344, 130, 32, 32)];
  i.style = NSProgressIndicatorStyleSpinning;
  [i startAnimation:nil];
  [self.page addSubview:i];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    NSString *e = job(p);
    dispatch_async(dispatch_get_main_queue(), ^{ done(e); });
  });
}
- (void)go { [self work:@"Finishing the installation" then:^(NSString *p) { return finish(p); } done:^(NSString *e) { if (e) [self ask:e]; else { [self show:Finished]; [self performSelector:@selector(restart) withObject:nil afterDelay:5]; } }]; }
- (void)macos { [self work:@"Back to macOS" then:^(NSString *p) { return back(p); } done:^(NSString *e) { if (e) [self ask:e]; else leave(YES); }]; }
- (void)pair {
  [self work:@"Choosing Hackbook" then:^NSString *(NSString *p) {
    run(@[@"/sbin/mount", @"-u", @"-w", root], nil, NULL);
    swap(VersionOff, Version);
    int r = run(@[@"/usr/sbin/bless", @"--setBoot", @"--mount", root, @"--user", text(@"user")], p, NULL);
    swap(Version, VersionOff);
    return r ? why(r) : nil;
  } done:^(NSString *e) { if (e) { [self show:NotPaired]; [self words:e size:13 grey:0.9 y:98 height:34]; } else leave(NO); }];
}
- (void)restart { leave(YES); }
- (void)halt { leave(NO); }
- (void)start {
  self.window = [NSWindow.alloc initWithContentRect:NSMakeRect(0, 0, 720, 420) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
  self.window.title = @"Hackbook";
  self.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  self.window.backgroundColor = NSColor.blackColor;
  self.window.titlebarAppearsTransparent = YES;
  self.window.titleVisibility = NSWindowTitleHidden;
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
  [self start];
  [self title:@"Looking at your Mac" text:@""];
  [self.window center];
  [self.window makeKeyAndOrderFront:nil];
  [NSApp activateIgnoringOtherApps:YES];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    State s = look();
    dispatch_async(dispatch_get_main_queue(), ^{ [self show:s]; });
  });
}
@end

int main(int argc, char **argv) {
  @autoreleasepool {
    root = NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent;
#ifdef TEST  // finish ROOT look | go | back, with the password in HKPASS, or finish ROOT pictures OUT
    root = @(argv[1]);
    NSString *what = @(argv[2]);
    if ([what isEqual:@"pictures"]) {
      [NSApplication sharedApplication];
      plan = @{@"user": @"jane", @"name": @"Jane Appleseed"};
      App *a = App.new;
      [a start];
      for (int s = Ready; s <= Damaged + 1; s++) {
        if (s > Damaged) [a ask:Wrong]; else [a show:s];
        NSView *v = a.window.contentView;
        NSBitmapImageRep *r = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v layoutSubtreeIfNeeded];
        [a.window.appearance performAsCurrentDrawingAppearance:^{ [v cacheDisplayInRect:v.bounds toBitmapImageRep:r]; }];
        [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithFormat:@"%s/finish-%d.png", argv[3], s] atomically:YES];
      }
      return 0;
    }
    State s = look();
    if ([what isEqual:@"look"]) return printf("%d\n", s), 0;
    NSString *e = [what isEqual:@"back"] ? back(@(getenv("HKPASS"))) : s == Ready ? finish(@(getenv("HKPASS"))) : @"not ready";
    puts(e.UTF8String ?: "done");
    return 0;
#endif
    (void)argc; (void)argv;
    NSApplication *app = NSApplication.sharedApplication;
    App *a = App.new;
    app.delegate = a;
    app.activationPolicy = NSApplicationActivationPolicyRegular;
    [app run];
  }
}
