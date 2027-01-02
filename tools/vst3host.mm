/*
 * The G2 Editor application.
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
// Notes: Docs/code-notes/vst3host.mm.md - "// notes §k" refers there.

// notes §1

#import <Cocoa/Cocoa.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"   // kVstAudioEffectClass lives here, not in ivstcomponent.h
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "vst3HostParts.h"
#include "gbDraw.h"                                  // the canvas --click and --drag are in
#include "gbStatus.h"

#include <atomic>
#include <mach/mach_time.h>
#include <thread>

using namespace Steinberg;

// notes §2
DEF_CLASS_IID(IPlugFrame)

// notes §8 - runs the plug-in in real time, on silence with a tone far too quiet to hear
static std::atomic<bool> gRunning;

static double gHostRate = 48000.0;
static double gShown[2] = { -999.0, -999.0 };
static tGbStatus * (*gStatusFn)(int) = nullptr;

static void run_audio(Vst::IAudioProcessor * processor) {
    mach_timebase_info_data_t base;
    float                     in[2][128], out[2][128];
    float *                   ins[2]  = { in[0], in[1] };
    float *                   outs[2] = { out[0], out[1] };
    double                    phase   = 0.0;

    mach_timebase_info(&base);

    const double              step    = (128.0 / gHostRate) * 1.0e9 * (double)base.denom / (double)base.numer;
    const uint64_t            began   = mach_absolute_time();

    for (uint64_t block = 0; gRunning; block++) {
        for (int i = 0; i < 128; i++) {
            in[0][i] = in[1][i] = 1.0e-5f * (float)sin(phase);
            phase   += 2.0 * M_PI * 440.0 / gHostRate;
        }
        Vst::ProcessData     data;
        Vst::AudioBusBuffers from, to;

        memset((void *)&data, 0, sizeof(data));
        memset((void *)&from, 0, sizeof(from));
        memset((void *)&to, 0, sizeof(to));
        from.numChannels        = to.numChannels = 2;
        from.channelBuffers32   = ins;
        to.channelBuffers32     = outs;
        data.numSamples         = 128;
        data.numInputs          = data.numOutputs = 1;
        data.inputs             = &from;
        data.outputs            = &to;
        data.symbolicSampleSize = Vst::kSample32;
        data.processMode        = Vst::kRealtime;
        processor->process(data);

        if (gShown[0] > -200.0) {                    // --level: the meter's figures alone, nothing louder is played
            for (int i = 0; (gStatusFn != nullptr) && (i < GB_STATUS_SLOTS); i++) {
                tGbStatus * status = gStatusFn(i);

                if ((status != nullptr) && atomic_load(&status->active)) {
                    atomic_store(&status->topLeft, (float)pow(10.0, gShown[0] / 20.0));
                    atomic_store(&status->topRight, (float)pow(10.0, gShown[1] / 20.0));
                    atomic_store(&status->meanLeft, (float)pow(10.0, (gShown[0] - 9.0) / 10.0));
                    atomic_store(&status->meanRight, (float)pow(10.0, (gShown[1] - 9.0) / 10.0));
                }
            }
        }
        mach_wait_until(began + (uint64_t)((double)(block + 1) * step));
    }
}

static std::string file_text(const char * path) {
    std::string text;
    FILE *      file = fopen(path, "rb");
    char        room[4096];

    for (size_t got; (file != nullptr) && ((got = fread(room, 1, sizeof(room), file)) > 0);) {
        text.append(room, got);
    }

    if (file != nullptr) {
        fclose(file);
    }
    return text;
}

// The host side of IPlugFrame. A view calls resizeView() when it wants to change size; a host that
// does not implement this at all is a host the plug-in cannot resize itself in, which is a
// realistic thing to test against but not a useful default. Ours agrees to whatever is asked.
class HostFrame : public IPlugFrame {
public:
    NSWindow * window = nil;

    tresult PLUGIN_API queryInterface(const TUID iid, void ** obj) SMTG_OVERRIDE {
        if ((memcmp(iid, IPlugFrame::iid, sizeof(TUID)) == 0)
           || (memcmp(iid, FUnknown::iid, sizeof(TUID)) == 0)) {
            *obj = this;
            return kResultTrue;
        }
        *obj = nullptr;
        return kNoInterface;
    }

    uint32 PLUGIN_API addRef() SMTG_OVERRIDE {
        return 1;
    }

    uint32 PLUGIN_API release() SMTG_OVERRIDE {
        return 1;
    }

    tresult PLUGIN_API resizeView(IPlugView * view, ViewRect * rect) SMTG_OVERRIDE {
        if ((rect == nullptr) || (window == nil)) {
            return kResultFalse;
        }
        NSRect frame = [window frame];
        NSRect content = NSMakeRect(0, 0, rect->getWidth(), rect->getHeight());
        NSRect wanted  = [window frameRectForContentRect:content];

        frame.origin.y += (frame.size.height - wanted.size.height);
        frame.size      = wanted.size;
        [window setFrame:frame display:YES];

        if (view != nullptr) {
            view->onSize(rect);
        }
        return kResultTrue;
    }
};

static void usage(void) {
    fprintf(stderr,
            "usage: vst3host <plugin.vst3> [--seconds N] [--shot out.png] [--size WxH] [--click X,Y]\n"
            "  --audio N     which audio class to load when the plug-in registers several (default 0)\n"
            "  --state FILE  load FILE as the saved state and run the plug-in in real time, so its figures live\n"
            "  --gap S       seconds between two --click, 0.5 if not given; 0.2 makes a double-click\n"
            "  --drag X,Y,X2,Y2   press at the first point, drag to the second and let go; --hold never lets go\n"
            "  --level L,R   show these dB on the meter, with --state; nothing louder is played\n"
            "  --rate HZ     what the host runs at with --state, 48000 if not given\n"
            "  --click X,Y   send a mouse-down to the plug-in's view at canvas point X,Y before the\n"
            "                shot, so a drop-down or other click-driven state can be captured\n"
            "  --seconds N   quit after N seconds (default: run until the window is closed)\n"
            "  --shot PATH   screenshot the window just before quitting; implies --seconds\n"
            "  --size WxH    ask the view for this size in points before attaching\n");
}

int main(int argc, const char ** argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    const char * bundlePath = argv[1];
    const char * shotPath   = nullptr;
    double       seconds    = 0.0;

    // notes §3
    int          audioIndex = 0;    // which audio class to load, in registration order
    int          audioSeen   = 0;
    double       clickX[4]  = { -1.0, -1.0, -1.0, -1.0 };
    double       gap        = 0.5;          // seconds between two clicks
    double       clickY[4]  = { -1.0, -1.0, -1.0, -1.0 };
    int          clicks     = 0;
    double       drag[4]    = { -1.0, -1.0, -1.0, -1.0 };
    bool         hold       = false;
    const char * statePath  = nullptr;
    int          wantW      = 0;
    int          wantH      = 0;

    for (int i = 2; i < argc; i++) {
        if ((strcmp(argv[i], "--seconds") == 0) && ((i + 1) < argc)) {
            seconds = atof(argv[++i]);
        } else if ((strcmp(argv[i], "--shot") == 0) && ((i + 1) < argc)) {
            shotPath = argv[++i];

            if (seconds <= 0.0) {
                seconds = 3.0;
            }
        } else if ((strcmp(argv[i], "--state") == 0) && ((i + 1) < argc)) {
            statePath = argv[++i];
        } else if ((strcmp(argv[i], "--audio") == 0) && ((i + 1) < argc)) {
            audioIndex = atoi(argv[++i]);
        } else if ((strcmp(argv[i], "--click") == 0) && ((i + 1) < argc) && (clicks < 4)) {
            sscanf(argv[++i], "%lf,%lf", &clickX[clicks], &clickY[clicks]);
            clicks++;

            if (seconds <= 0.0) {
                seconds = 3.0;
            }
        } else if ((strcmp(argv[i], "--drag") == 0) && ((i + 1) < argc)) {
            sscanf(argv[++i], "%lf,%lf,%lf,%lf", &drag[0], &drag[1], &drag[2], &drag[3]);
            seconds = (seconds <= 0.0) ? 3.0 : seconds;
        } else if ((strcmp(argv[i], "--rate") == 0) && ((i + 1) < argc)) {
            gHostRate = atof(argv[++i]);
        } else if ((strcmp(argv[i], "--level") == 0) && ((i + 1) < argc)) {
            sscanf(argv[++i], "%lf,%lf", &gShown[0], &gShown[1]);
        } else if (strcmp(argv[i], "--hold") == 0) {
            hold = true;
        } else if ((strcmp(argv[i], "--gap") == 0) && ((i + 1) < argc)) {
            gap = atof(argv[++i]);
        } else if ((strcmp(argv[i], "--size") == 0) && ((i + 1) < argc)) {
            sscanf(argv[++i], "%dx%d", &wantW, &wantH);
        } else {
            usage();
            return 2;
        }
    }
    @autoreleasepool {
        // A .vst3 is a bundle; the binary is Contents/MacOS/<name>. Loading it with dlopen rather
        // than CFBundle is deliberate — it is the smallest thing that works and it keeps the
        // failure messages legible.
        NSString * base   = [NSString stringWithUTF8String:bundlePath];
        NSString * name   = [[base lastPathComponent] stringByDeletingPathExtension];
        NSString * binary = [NSString stringWithFormat:@"%@/Contents/MacOS/%@", base, name];

        void *     handle = dlopen([binary UTF8String], RTLD_NOW | RTLD_LOCAL);

        if (handle == nullptr) {
            fprintf(stderr, "dlopen failed: %s\n", dlerror());
            return 1;
        }
        // macOS bundles are expected to export bundleEntry/bundleExit; call them if present.
        typedef bool (*BundleEntryFn)(CFBundleRef);
        gStatusFn = (tGbStatus * (*)(int))dlsym(handle, "gb_status");
        BundleEntryFn entry = (BundleEntryFn)dlsym(handle, "bundleEntry");

        if (entry != nullptr) {
            entry(nullptr);
        }
        typedef IPluginFactory * (*GetFactoryFn)();
        GetFactoryFn getFactory = (GetFactoryFn)dlsym(handle, "GetPluginFactory");

        if (getFactory == nullptr) {
            fprintf(stderr, "no GetPluginFactory export\n");
            return 1;
        }
        IPluginFactory * factory = getFactory();

        if (factory == nullptr) {
            fprintf(stderr, "GetPluginFactory returned null\n");
            return 1;
        }
        // IPluginFactory2 SPECIFICALLY, because its absence is what a host rejects an instrument
        // for and the previous harness could not see. Reported, not required.
        IPluginFactory2 * factory2 = nullptr;

        if (factory->queryInterface(IPluginFactory2::iid, (void **)&factory2) != kResultTrue) {
            factory2 = nullptr;
        }
        printf("factory: %d classes, IPluginFactory2 %s\n",
               factory->countClasses(), (factory2 != nullptr) ? "YES" : "NO — a host may refuse this");

        TUID controllerCid;
        TUID componentCid;
        bool haveController = false;
        bool haveComponent  = false;

        for (int32 i = 0; i < factory->countClasses(); i++) {
            PClassInfo info = {};

            if (factory->getClassInfo(i, &info) != kResultTrue) {
                continue;
            }
            const char * sub = "";
            PClassInfo2  info2 = {};

            if ((factory2 != nullptr) && (factory2->getClassInfo2(i, &info2) == kResultTrue)) {
                sub = info2.subCategories;
            }
            printf("  [%d] %-28s category=%-24s %s\n", i, info.name, info.category, sub);

            if (strcmp(info.category, kVstComponentControllerClass) == 0) {
                memcpy(controllerCid, info.cid, sizeof(TUID));
                haveController = true;
            } else if (strcmp(info.category, kVstAudioEffectClass) == 0) {
                // notes §4
                if (audioIndex == audioSeen) {
                    memcpy(componentCid, info.cid, sizeof(TUID));
                    haveComponent = true;
                }
                audioSeen++;
            }
        }

        // notes §5
        static HostApp    hostApp;
        Vst::IComponent * component = nullptr;

        if (haveComponent) {
            if ((factory->createInstance(componentCid, Vst::IComponent::iid, (void **)&component) == kResultTrue)
               && (component != nullptr)) {
                component->initialize((statePath != nullptr) ? &hostApp : nullptr);
                printf("component: initialised\n");
            } else {
                printf("component: could not be created (the editor will draw an empty patch)\n");
            }
        }

        // notes §6
        if ((component != nullptr) && (component->getControllerClassId(controllerCid) == kResultOk)) {
            haveController = true;
        }

        if (!haveController) {
            fprintf(stderr, "no class registered under %s — a host would find no editor\n",
                    kVstComponentControllerClass);
            return 1;
        }
        Vst::IEditController * controller = nullptr;

        if ((factory->createInstance(controllerCid, Vst::IEditController::iid, (void **)&controller) != kResultTrue)
           || (controller == nullptr)) {
            fprintf(stderr, "could not create the controller\n");
            return 1;
        }
        controller->initialize((statePath != nullptr) ? &hostApp : nullptr);
        printf("controller: %d parameters\n", controller->getParameterCount());

        // notes §8
        Vst::IAudioProcessor * processor = nullptr;
        std::thread            audio;

        if ((statePath != nullptr) && (component != nullptr)) {
            Vst::IConnectionPoint * a = nullptr;
            Vst::IConnectionPoint * b = nullptr;
            MemStream               forComponent;
            MemStream               forController;
            Vst::ProcessSetup       setup = { Vst::kRealtime, Vst::kSample32, 128, gHostRate };

            component->queryInterface(Vst::IConnectionPoint::iid, (void **)&a);
            controller->queryInterface(Vst::IConnectionPoint::iid, (void **)&b);

            if ((a != nullptr) && (b != nullptr)) {
                a->connect(b);
                b->connect(a);
            }
            forComponent.buf  = forController.buf = file_text(statePath);
            component->setState(&forComponent);
            controller->setComponentState(&forController);
            component->queryInterface(Vst::IAudioProcessor::iid, (void **)&processor);

            if (processor != nullptr) {
                processor->setupProcessing(setup);
                component->setActive(true);
                processor->setProcessing(true);
                gRunning = true;
                audio    = std::thread(run_audio, processor);
            }
        }
        IPlugView * view = controller->createView(Vst::ViewType::kEditor);

        if (view == nullptr) {
            fprintf(stderr, "createView returned null — no editor\n");
            return 1;
        }

        if (view->isPlatformTypeSupported(kPlatformTypeNSView) != kResultTrue) {
            fprintf(stderr, "the view does not support NSView\n");
            return 1;
        }
        ViewRect size = {};

        if ((wantW > 0) && (wantH > 0)) {
            size.right  = wantW;
            size.bottom = wantH;
            view->onSize(&size);
        } else if (view->getSize(&size) != kResultTrue) {
            fprintf(stderr, "getSize failed; falling back to 1000x700\n");
            size.right  = 1000;
            size.bottom = 700;
        }
        printf("view size: %dx%d\n", size.getWidth(), size.getHeight());

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        NSRect     rect   = NSMakeRect(200, 200, size.getWidth(), size.getHeight());
        NSWindow * window = [[NSWindow alloc]
                             initWithContentRect:rect
                                       styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                  | NSWindowStyleMaskResizable)
                                         backing:NSBackingStoreBuffered
                                           defer:NO];

        [window setTitle:[NSString stringWithFormat:@"vst3host — %@", name]];

        // THE POINT OF THE HARNESS: the view goes in as a SUBVIEW of a window the host owns,
        // which is the relationship a real host has with it, and the one that catches the
        // difference between a view that draws and a view that only draws when it owns its window.
        HostFrame frame;

        frame.window = window;
        view->setFrame(&frame);

        NSView * container = [window contentView];

        if (view->attached((__bridge void *)container, kPlatformTypeNSView) != kResultTrue) {
            fprintf(stderr, "attached() refused\n");
            return 1;
        }
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];

        // Half a second in, so the editor has drawn at least one frame and knows its own size before
        // being asked where the click landed.
        for (int c = 0; c < clicks; c++) {
            double cx = clickX[c];
            double cy = clickY[c];

            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((0.5 + (gap * c)) * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), ^{
                NSView * target = [[container subviews] firstObject];

                if (target == nil) {
                    fprintf(stderr, "no plug-in view to click\n");
                    return;
                }
                // The plug-in's view flips y itself (its canvas origin is top left), so the point
                // handed over here is in AppKit's bottom-left space - the same space a real event
                // would arrive in.
                double  scale = [target bounds].size.width / GB_CANVAS_W;
                NSPoint local = NSMakePoint(cx * scale,
                                            [target bounds].size.height - (cy * scale));
                NSEvent * down =
                    [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                       location:[target convertPoint:local toView:nil]
                                  modifierFlags:0
                                      timestamp:[[NSProcessInfo processInfo] systemUptime]
                                   windowNumber:[window windowNumber]
                                        context:nil
                                    eventNumber:0
                                     clickCount:1
                                       pressure:1.0];

                [target mouseDown:down];
                fprintf(stdout, "clicked the plug-in view at canvas %.0f,%.0f\n", cx, cy);
            });
        }

        if (drag[0] >= 0.0) {
            double x = drag[0], y = drag[1], toX = drag[2], toY = drag[3];

            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                NSView * target = [[container subviews] firstObject];
                double   scale  = [target bounds].size.width / GB_CANVAS_W;

                for (int step = 0; step <= (hold ? 9 : 10); step++) {
                    double      along = (step > 8) ? 1.0 : ((double)step / 8.0);
                    NSPoint     local = NSMakePoint((x + ((toX - x) * along)) * scale, [target bounds].size.height - ((y + ((toY - y) * along)) * scale));
                    NSEventType type  = (step == 0) ? NSEventTypeLeftMouseDown : ((step == 10) ? NSEventTypeLeftMouseUp : NSEventTypeLeftMouseDragged);
                    NSEvent *   event = [NSEvent mouseEventWithType:type location:[target convertPoint:local toView:nil] modifierFlags:0
                                                          timestamp:[[NSProcessInfo processInfo] systemUptime] windowNumber:[window windowNumber]
                                                            context:nil eventNumber:0 clickCount:1 pressure:1.0];

                    if (type == NSEventTypeLeftMouseDown) {
                        [target mouseDown:event];
                    } else if (type == NSEventTypeLeftMouseUp) {
                        [target mouseUp:event];
                    } else {
                        [target mouseDragged:event];
                    }
                }
            });
        }

        if (seconds > 0.0) {
            // notes §7
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), ^{
                [NSApp stop:nil];
                [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                                    location:NSZeroPoint
                                               modifierFlags:0
                                                   timestamp:0
                                                windowNumber:0
                                                     context:nil
                                                     subtype:0
                                                       data1:0
                                                       data2:0]
                         atStart:YES];
            });

            if (shotPath != nullptr) {
                // Just before the stop, so the window has had the full time to draw.
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                             (int64_t)((seconds - 0.25) * NSEC_PER_SEC)),
                               dispatch_get_main_queue(), ^{
                    // By window, so nothing lying over it is in the picture
                    NSString * cmd = [NSString stringWithFormat:@"/usr/sbin/screencapture -x -o -l %ld '%s'", (long)[window windowNumber], shotPath];

                    system([cmd UTF8String]);
                });
            }
        }
        [NSApp run];

        if (audio.joinable()) {
            gRunning = false;
            audio.join();
            processor->setProcessing(false);
            component->setActive(false);
            processor->release();
        }
        view->removed();
        view->release();
        controller->terminate();
        controller->release();

        if (component != nullptr) {
            component->terminate();
            component->release();
        }
    }
    return 0;
}
