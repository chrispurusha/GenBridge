/*
 * GenBridge Monitor - route an input pair to an output pair with as little delay as two clocks allow.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/gmApp.m.md - "// notes §k" refers there.

// notes §1

#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AUCocoaUIView.h>
#import <CoreAudioKit/CoreAudioKit.h>

#include "gmDraw.h"
#include "synthlibUpdate.h"
#include "synthlibVersion.h"
#include "gmEngine.h"
#include "gmInsert.h"
#include "gmSettings.h"
#include "synthlibPanelView.h"
#include "inputState.h"
#include "prefs.h"
#include "tooltip.h"

#ifndef GM_VERSION_STRING
#define GM_VERSION_STRING    "dev"
#endif

static tGmConfig gConfig;
static bool      gRunning       = false;
static bool      gDisplayPaused = false;

// gmInsert notes §4 - the plug-in's own editor, in a window of its own, made afresh on every open
static NSWindow * gInsertWindow = nil;

@interface GmInsertWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation GmInsertWindowDelegate
- (void)windowWillClose:(NSNotification *)notification {
    NSWindow * window = notification.object;

    [NSNotificationCenter.defaultCenter removeObserver:self name:NSViewFrameDidChangeNotification object:nil];
    window.contentView = nil;     // the editor view goes with its window; the next open asks the unit for a new one
    window.delegate    = nil;

    if (window == gInsertWindow) {
        gInsertWindow = nil;
    }
}

// gmInsert notes §4 - a plug-in that changes its own size takes its window with it, top left corner still
- (void)editorResized:(NSNotification *)notification {
    static bool busy    = false;
    NSView *    view    = notification.object;
    NSView *    holder  = gInsertWindow.contentView;

    if (busy || (holder == nil) || (view.superview != holder) || NSEqualSizes(view.frame.size, holder.frame.size)) {
        return;
    }
    NSRect      content = [gInsertWindow contentRectForFrameRect:gInsertWindow.frame];

    busy                       = true;
    holder.autoresizesSubviews = NO;       // or the view would grow again by what the window grows
    content.origin.y          += content.size.height - view.frame.size.height;
    content.size               = view.frame.size;
    [gInsertWindow setFrame:[gInsertWindow frameRectForContentRect:content] display:YES];
    [view setFrameOrigin:NSZeroPoint];
    holder.autoresizesSubviews = YES;
    busy                       = false;
}
@end

static GmInsertWindowDelegate * gInsertDelegate = nil;

static void close_insert_editor(void) {
    if (gInsertWindow != nil) {
        NSWindow * window = gInsertWindow;

        gInsertWindow      = nil;
        window.delegate    = nil;
        [NSNotificationCenter.defaultCenter removeObserver:gInsertDelegate name:NSViewFrameDidChangeNotification object:nil];
        window.contentView = nil;   // the view goes before the unit it draws
        [window orderOut:nil];
    }
}

// The unit's own Cocoa view, or nil when it has none
static NSView * own_view(AudioUnit unit) {
    UInt32                   size = 0;
    Boolean                  writable;

    if (  (AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &size, &writable) != noErr)
       || (size < sizeof(AudioUnitCocoaViewInfo))) {
        return nil;
    }
    AudioUnitCocoaViewInfo * info = (AudioUnitCocoaViewInfo *)malloc(size);

    if ((info == NULL) || (AudioUnitGetProperty(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size) != noErr)) {
        free(info);
        return nil;
    }
    NSURL *    bundleUrl    = (__bridge_transfer NSURL *)info->mCocoaAUViewBundleLocation;
    NSString * className    = (__bridge_transfer NSString *)info->mCocoaAUViewClass[0];

    free(info);

    Class      factoryClass = [[NSBundle bundleWithURL:bundleUrl] classNamed:className];
    id         factory      = [[factoryClass alloc] init];

    return [factory conformsToProtocol:@protocol(AUCocoaUIBase)] ? [factory uiViewForAudioUnit:unit withSize:NSZeroSize] : nil;
}

static void show_insert_editor(void) {
    AudioUnit unit = gm_insert_unit();

    if (gInsertWindow != nil) {
        [gInsertWindow makeKeyAndOrderFront:nil];
        return;
    }

    if (unit == NULL) {
        return;
    }
    NSView *          view  = own_view(unit);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;

    if (view == nil) {
        view = [[AUGenericView alloc] initWithAudioUnit:unit];    // the system's plain sliders
    }

    if (view == nil) {
        return;
    }

    if ((view.autoresizingMask & (NSViewWidthSizable | NSViewHeightSizable)) != 0) {
        style |= NSWindowStyleMaskResizable;
    }
    gInsertWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, view.frame.size.width, view.frame.size.height)
                                                styleMask:style
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    gInsertWindow.title                = [NSString stringWithFormat:@"%s - GenBridge Monitor", gConfig.plugin.name];
    gInsertWindow.releasedWhenClosed   = NO;

    if (gInsertDelegate == nil) {
        gInsertDelegate = [[GmInsertWindowDelegate alloc] init];
    }
    gInsertWindow.delegate             = gInsertDelegate;

    NSView * holder = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, view.frame.size.width, view.frame.size.height)];

    [view setFrameOrigin:NSZeroPoint];
    [holder addSubview:view];
    gInsertWindow.contentView          = holder;
    [gInsertWindow center];               // until it has been put somewhere
    [gInsertWindow setFrameAutosaveName:[NSString stringWithFormat:@"GenBridgeMonitorPlugin-%08x-%08x-%08x",
                                         gConfig.plugin.type, gConfig.plugin.subType, gConfig.plugin.maker]];
    view.postsFrameChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:gInsertDelegate selector:@selector(editorResized:)
                                               name:NSViewFrameDidChangeNotification object:view];
    [gInsertWindow makeKeyAndOrderFront:nil];
}

static void apply_running(void) {
    if (gRunning) {
        gm_engine_start(&gConfig);
    } else {
        gm_engine_stop();
    }
    gm_settings_save(&gConfig, gRunning);
}

// ---- the plug-in menu - gmInsert notes §6 ---------------------------------------------------

static tGmPlugin gPlugins[GM_PLUGIN_MAX];

@interface GmPluginMenu : NSObject
- (void)offer;
- (void)choose:(NSMenuItem *)item;
@end

@implementation GmPluginMenu
- (void)offer {
    NSMenu *         menu    = [[NSMenu alloc] init];
    int              count   = gm_insert_list(gPlugins, GM_PLUGIN_MAX);
    NSMenuItem *     none    = [menu addItemWithTitle:@"None" action:@selector(choose:) keyEquivalent:@""];
    NSMenuItem *     maker   = nil;
    NSMenuItem *     current = none;

    none.target = self;
    none.tag    = -1;
    none.state  = gm_insert_chosen(&gConfig.plugin) ? NSControlStateValueOff : NSControlStateValueOn;
    [menu addItem:[NSMenuItem separatorItem]];

    for (int i = 0; i < count; i++) {
        // registered as "Maker: Name", and sorted, so each maker's are together
        NSString *   full  = @(gPlugins[i].name);
        NSRange      colon = [full rangeOfString:@": "];
        NSString *   who   = (colon.location != NSNotFound) ? [full substringToIndex:colon.location] : @"Other";
        NSString *   what  = (colon.location != NSNotFound) ? [full substringFromIndex:NSMaxRange(colon)] : full;

        if ((maker == nil) || ([maker.title caseInsensitiveCompare:who] != NSOrderedSame)) {
            NSInteger at = [menu indexOfItemWithTitle:who];

            maker = (at >= 0) ? [menu itemAtIndex:at] : [menu addItemWithTitle:who action:nil keyEquivalent:@""];

            if (maker.submenu == nil) {
                maker.submenu = [[NSMenu alloc] init];
            }
        }
        NSMenuItem * item  = [maker.submenu addItemWithTitle:what action:@selector(choose:) keyEquivalent:@""];

        item.target = self;
        item.tag    = i;

        if (  (gPlugins[i].type == gConfig.plugin.type) && (gPlugins[i].subType == gConfig.plugin.subType)
           && (gPlugins[i].maker == gConfig.plugin.maker)) {
            item.state  = NSControlStateValueOn;
            maker.state = NSControlStateValueOn;
            current     = maker;
        }
    }

    [menu popUpMenuPositioningItem:current atLocation:NSEvent.mouseLocation inView:nil];
}

- (void)choose:(NSMenuItem *)item {
    gConfig.plugin = (item.tag >= 0) ? gPlugins[item.tag] : (tGmPlugin){
        0
    };
    gm_draw_set_notice(NULL);
    apply_running();
}
@end

static GmPluginMenu * gPluginMenu = nil;

static bool panel_paused(void * user) {
    (void)user;
    return gDisplayPaused;
}

static void panel_frame(void * user, int pixelWidth, int pixelHeight) {
    (void)user;
    // SynthLib synthlibUpdate notes §7 - answers in the system's dialogs
    synthlib_update_use_native_dialogs();
    synthlib_update_tick("GenBridge Monitor", "chrispurusha/GenBridge", GM_VERSION_STRING, SYNTHLIB_IS_RELEASE_BUILD, __DATE__ " " __TIME__);
    gm_draw_frame(&gConfig, gRunning, gDisplayPaused, pixelWidth, pixelHeight);
}

static void apply_trims(void) {
    gm_engine_set_trim(gConfig.trim);
    gm_engine_set_input_trim(gConfig.inTrim);
    gm_settings_save(&gConfig, gRunning);
}

static bool panel_click(void * user, double x, double y) {
    (void)user;

    switch (gm_draw_click(&gConfig, gRunning, x, y)) {
        case eGmEditConfig:
            apply_running();     // a running monitor restarts on the new routing; a stopped one just saves
            return true;

        case eGmEditTrim:
            apply_trims();
            return true;

        case eGmEditRun:
            gRunning = !gRunning;
            apply_running();
            return true;

        case eGmEditInsertEditor:
            show_insert_editor();
            return true;

        case eGmEditInsertMenu:
            // after this click is done with, not inside it: the menu runs its own loop until it closes
            [gPluginMenu performSelector:@selector(offer) withObject:nil afterDelay:0.0];
            return true;

        case eGmEditDisplay:
            gDisplayPaused = !gDisplayPaused;    // the view stops or restarts its timer after this click; not saved - gmDraw notes §7
            return true;

        default:
            return false;
    }
}

static bool panel_keeps_pointer(void * user) {
    (void)user;
    return true;
}

static void panel_drag(void * user, double x, double y) {
    (void)user;
    (void)y;

    if (gm_draw_drag(&gConfig, x)) {
        apply_trims();
    }
}

static void turn_tooltips(void) {
    tooltip_turn(!tooltip_on());
    prefs_set_int("tooltips", tooltip_on() ? 1 : 0);
}

static bool panel_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat) {
    (void)user;
    (void)glfwKey;

    if (isRepeat || cmd_modifier_held() || ctrl_modifier_held() || gm_draw_menu_active() || !tooltip_key(codepoint)) {
        return false;
    }
    prefs_set_int("tooltips", tooltip_on() ? 1 : 0);
    return true;
}

static const tSynthLibPanel gPanel = {
    .canvasWidth = GM_CANVAS_W,
    .init        = gm_draw_init,
    .sync        = NULL,
    .frame       = panel_frame,
    .press       = panel_click,
    .keepsPointer = panel_keeps_pointer,
    .dragTo      = panel_drag,
    .pointer     = gm_draw_set_mouse,
    .key         = panel_key,
    .menuActive  = gm_draw_menu_active,
    .paused      = panel_paused,
};

@interface GmAppDelegate : NSObject <NSApplicationDelegate>
@property (strong) NSWindow * window;
@property (strong) NSTimer *  poller;
@end

@implementation GmAppDelegate

- (void)checkForUpdates:(id)sender {
    (void)sender;
    synthlib_update_check_now();
}

- (void)toggleTooltips:(id)sender {
    (void)sender;
    turn_tooltips();
}

- (BOOL)validateMenuItem:(NSMenuItem *)item {
    if (item.action == @selector(toggleTooltips:)) {
        item.state = tooltip_on() ? NSControlStateValueOn : NSControlStateValueOff;
    }
    return YES;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    gm_settings_load(&gConfig, &gRunning);
    prefs_init("GenBridge Monitor");
    tooltip_turn(prefs_get_int("tooltips", 1) != 0);
    gm_insert_on_close(close_insert_editor);
    gPluginMenu = [[GmPluginMenu alloc] init];

    // gmInsert notes §5
    tGmPlugin last;

    if (gm_insert_crashed(&last)) {
        char notice[200];

        snprintf(notice, sizeof(notice), "%.100s stopped the app while loading, so it was left out", last.name);
        gm_draw_set_notice(notice);
        memset(&gConfig.plugin, 0, sizeof(gConfig.plugin));
        gm_settings_save(&gConfig, gRunning);
    }
    NSRect rect = NSMakeRect(0, 0, GM_CANVAS_W, GM_CANVAS_H);

    self.window = [[NSWindow alloc] initWithContentRect:rect
                                              styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                         | NSWindowStyleMaskMiniaturizable)
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"GenBridge Monitor";
    self.window.contentView = (__bridge_transfer NSView *)synthlib_panel_view_create(&gPanel, NULL, GM_CANVAS_W, GM_CANVAS_H);
    [self.window center];
    [self.window setFrameAutosaveName:@"GenBridgeMonitorWindow"];
    [self.window makeKeyAndOrderFront:nil];

    // notes §2
    self.poller = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer * timer) {
        (void)timer;
        gm_engine_poll();
    }];

    [NSApp activateIgnoringOtherApps:YES];

    // notes §4 - after the window is up, never before: opening a device waits on coreaudiod
    if (gRunning) {
        dispatch_async(dispatch_get_main_queue(), ^{
            gm_engine_start(&gConfig);
        });
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

- (void)openGuide:(id)sender {
    (void)sender;
    synthlib_open_url("https://github.com/chrispurusha/GenBridge/blob/main/Docs/playing-out.md#with-genbridge-clock-and-genbridge-monitor");
}

- (void)openReadme:(id)sender {
    (void)sender;
    synthlib_open_url("https://github.com/chrispurusha/GenBridge#genbridge-monitor");
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    gm_settings_save(&gConfig, gRunning);
    gm_engine_stop();     // puts back any buffer size it changed
}

@end

static void build_menu(void) {
    NSMenu *     bar     = [[NSMenu alloc] init];
    NSMenuItem * appItem = [[NSMenuItem alloc] init];
    NSMenu *     appMenu = [[NSMenu alloc] init];
    NSString *   about   = [NSString stringWithFormat:@"GenBridge Monitor %s", GM_VERSION_STRING];

    [bar addItem:appItem];
    [appMenu addItemWithTitle:@"Check for Updates..." action:@selector(checkForUpdates:) keyEquivalent:@""];
    [appMenu addItemWithTitle:about action:nil keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Tooltips (?)" action:@selector(toggleTooltips:) keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Hide GenBridge Monitor" action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Quit GenBridge Monitor" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;

    NSMenuItem * windowItem = [[NSMenuItem alloc] init];
    NSMenu *     windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];

    [windowMenu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [windowMenu addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    windowItem.submenu = windowMenu;
    [bar addItem:windowItem];

    NSMenuItem * helpItem   = [[NSMenuItem alloc] init];
    NSMenu *     helpMenu   = [[NSMenu alloc] initWithTitle:@"Help"];

    [helpMenu addItemWithTitle:@"Guide: Hearing a DAW Through GenBridge Clock..." action:@selector(openGuide:) keyEquivalent:@""];
    [helpMenu addItemWithTitle:@"Guide: Using GenBridge Monitor..." action:@selector(openReadme:) keyEquivalent:@""];
    helpItem.submenu   = helpMenu;
    [bar addItem:helpItem];

    NSApp.mainMenu = bar;
}

int main(int argc, const char * argv[]) {
    SYNTHLIB_LOG_INIT();
    (void)argc;
    (void)argv;

    @autoreleasepool {
        // notes §3 - one instance: a second would route the same signal again and fight over the settings file
        NSString *  bundleId = [[NSBundle mainBundle] bundleIdentifier];
        pid_t       me       = [[NSProcessInfo processInfo] processIdentifier];

        for (NSRunningApplication * other in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId]) {
            if (other.processIdentifier != me) {
                [other activateWithOptions:0];
                return 0;
            }
        }

        NSApplication * app      = [NSApplication sharedApplication];
        GmAppDelegate * delegate = [[GmAppDelegate alloc] init];

        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        build_menu();
        app.delegate = delegate;
        [app run];
    }

    return 0;
}
