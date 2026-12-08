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

#include "gmDraw.h"
#include "synthlibUpdate.h"
#include "synthlibVersion.h"
#include "gmEngine.h"
#include "gmInsert.h"
#include "gmSettings.h"
#include "synthlibPanelView.h"

#ifndef GM_VERSION_STRING
#define GM_VERSION_STRING    "dev"
#endif

static tGmConfig gConfig;
static bool      gRunning       = false;
static bool      gDisplayPaused = false;

// gmInsert notes §4 - Helix Native's own editor, in a window of its own, made afresh on every open
static NSWindow * gInsertWindow = nil;

@interface GmInsertWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation GmInsertWindowDelegate
- (void)windowWillClose:(NSNotification *)notification {
    NSWindow * window = notification.object;

    window.contentView = nil;     // the editor view goes with its window; the next open asks the unit for a new one
    window.delegate    = nil;

    if (window == gInsertWindow) {
        gInsertWindow = nil;
    }
}
@end

static GmInsertWindowDelegate * gInsertDelegate = nil;

static void close_insert_editor(void) {
    if (gInsertWindow != nil) {
        NSWindow * window = gInsertWindow;

        gInsertWindow      = nil;
        window.delegate    = nil;
        window.contentView = nil;   // the view goes before the unit it draws
        [window orderOut:nil];
    }
}

static void show_insert_editor(void) {
    AudioUnit unit = gm_insert_unit();
    UInt32    size = 0;
    Boolean   writable;

    if (gInsertWindow != nil) {
        [gInsertWindow makeKeyAndOrderFront:nil];
        return;
    }

    if (  (unit == NULL)
       || (AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &size, &writable) != noErr)
       || (size < sizeof(AudioUnitCocoaViewInfo))) {
        return;
    }
    AudioUnitCocoaViewInfo * info = (AudioUnitCocoaViewInfo *)malloc(size);

    if ((info == NULL) || (AudioUnitGetProperty(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size) != noErr)) {
        free(info);
        return;
    }
    NSURL *    bundleUrl = (__bridge_transfer NSURL *)info->mCocoaAUViewBundleLocation;
    NSString * className = (__bridge_transfer NSString *)info->mCocoaAUViewClass[0];

    free(info);

    Class      factoryClass = [[NSBundle bundleWithURL:bundleUrl] classNamed:className];
    id         factory      = [[factoryClass alloc] init];

    if (![factory conformsToProtocol:@protocol(AUCocoaUIBase)]) {
        return;
    }
    NSView *   view = [factory uiViewForAudioUnit:unit withSize:NSZeroSize];

    if (view == nil) {
        return;
    }
    gInsertWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, view.frame.size.width, view.frame.size.height)
                                                styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                           | NSWindowStyleMaskMiniaturizable)
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    gInsertWindow.title                = @"Helix Native - GenBridge Monitor";
    gInsertWindow.releasedWhenClosed   = NO;

    if (gInsertDelegate == nil) {
        gInsertDelegate = [[GmInsertWindowDelegate alloc] init];
    }
    gInsertWindow.delegate             = gInsertDelegate;
    gInsertWindow.contentView          = view;
    [gInsertWindow setFrameAutosaveName:@"GenBridgeMonitorHelix"];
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

static bool panel_click(void * user, double x, double y) {
    (void)user;

    switch (gm_draw_click(&gConfig, gRunning, x, y)) {
        case eGmEditConfig:
            apply_running();     // a running monitor restarts on the new routing; a stopped one just saves
            return true;

        case eGmEditTrim:
            gm_engine_set_trim(gConfig.trim);
            gm_engine_set_input_trim(gConfig.inTrim);
            gm_settings_save(&gConfig, gRunning);
            return true;

        case eGmEditRun:
            gRunning = !gRunning;
            apply_running();
            return true;

        case eGmEditInsertEditor:
            show_insert_editor();
            return true;

        case eGmEditDisplay:
            gDisplayPaused = !gDisplayPaused;    // the view stops or restarts its timer after this click; not saved - gmDraw notes §7
            return true;

        default:
            return false;
    }
}

static const tSynthLibPanel gPanel = {
    .canvasWidth = GM_CANVAS_W,
    .init        = gm_draw_init,
    .sync        = NULL,
    .frame       = panel_frame,
    .click       = panel_click,
    .pointer     = gm_draw_set_mouse,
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

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    gm_settings_load(&gConfig, &gRunning);
    gm_insert_on_close(close_insert_editor);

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
