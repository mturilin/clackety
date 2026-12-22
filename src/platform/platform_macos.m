#ifdef __APPLE__

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "platform.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* --- Global CGEventTap (passive .listenOnly on dedicated user-interactive CFRunLoop thread) --- */

struct clackety_input {
    clackety_key_cb_t cb;
    void *userdata;
    pthread_mutex_t mu;
    pthread_cond_t ready_cv;
    bool thread_ready;
    CFMachPortRef tap;
    CFRunLoopSourceRef source;
    CFRunLoopRef run_loop;
    pthread_t thread;
    bool has_thread;
    _Atomic bool running;
    _Atomic bool reset_flag;
    uint64_t pressed[4]; /* 256-bit bitmap indexed by macOS vk */
    clackety_modifier_tracker_t mods;
};

static void set_vk_pressed(struct clackety_input *in, uint16_t vk, bool down) {
    if (vk >= 256) return;
    uint64_t bit = 1ULL << (vk & 63u);
    if (down) in->pressed[vk >> 6] |= bit;
    else in->pressed[vk >> 6] &= ~bit;
}

static bool test_and_clear_vk(struct clackety_input *in, uint16_t vk) {
    if (vk >= 256) return false;
    uint64_t bit = 1ULL << (vk & 63u);
    bool was = (in->pressed[vk >> 6] & bit) != 0;
    in->pressed[vk >> 6] &= ~bit;
    return was;
}

static CGEventRef tap_callback(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon) {
    (void)proxy;
    struct clackety_input *in = (struct clackety_input *)refcon;
    if (!in || !in->cb) return event;

    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        pthread_mutex_lock(&in->mu);
        if (in->tap) CGEventTapEnable(in->tap, true);
        pthread_mutex_unlock(&in->mu);
        return event;
    }

    if (atomic_exchange(&in->reset_flag, false)) {
        memset(in->pressed, 0, sizeof(in->pressed));
        clackety_mod_tracker_reset(&in->mods);
    }

    uint16_t vk = (uint16_t)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
    int evdev = clackety_macos_vk_to_evdev(vk);
    if (evdev < 0) return event;
    bool is_secure = IsSecureEventInputEnabled();

    if (type == kCGEventKeyDown) {
        if (CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) != 0) return event;
        if (!is_secure) set_vk_pressed(in, vk, true);
        in->cb((uint16_t)evdev, CLACKETY_PHASE_DOWN, is_secure, 0.0, in->userdata);
    } else if (type == kCGEventKeyUp) {
        if (!test_and_clear_vk(in, vk)) return event;
        in->cb((uint16_t)evdev, CLACKETY_PHASE_UP, is_secure, 0.0, in->userdata);
    } else if (type == kCGEventFlagsChanged) {
        uint64_t flags = (uint64_t)CGEventGetFlags(event);
        clackety_mod_transition_t tr = clackety_mod_tracker_handle_macos(&in->mods, vk, flags);
        if (tr == CLACKETY_MOD_DOWN) {
            in->cb((uint16_t)evdev, CLACKETY_PHASE_DOWN, is_secure, 0.0, in->userdata);
        } else if (tr == CLACKETY_MOD_UP) {
            in->cb((uint16_t)evdev, CLACKETY_PHASE_UP, is_secure, 0.0, in->userdata);
        } else if (tr == CLACKETY_MOD_TAP) {
            in->cb((uint16_t)evdev, CLACKETY_PHASE_DOWN, is_secure, 0.0, in->userdata);
            in->cb((uint16_t)evdev, CLACKETY_PHASE_UP, is_secure, 0.068, in->userdata);
        }
    }
    return event;
}

static void *tap_thread_main(void *raw) {
    struct clackety_input *in = (struct clackety_input *)raw;
    pthread_setname_np("com.clackety.event-tap");
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

    CFRunLoopRef rl = CFRunLoopGetCurrent();
    pthread_mutex_lock(&in->mu);
    in->run_loop = rl;
    CFRunLoopSourceRef src = in->source;
    CFMachPortRef tap = in->tap;
    if (src && tap) {
        CFRunLoopAddSource(rl, src, kCFRunLoopCommonModes);
        CGEventTapEnable(tap, true);
    }
    in->thread_ready = true;
    pthread_cond_signal(&in->ready_cv);
    pthread_mutex_unlock(&in->mu);

    if (src && tap) {
        while (atomic_load(&in->running)) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false);
        }
        CFRunLoopRemoveSource(rl, src, kCFRunLoopCommonModes);
    }
    return NULL;
}

static void stop_tap(clackety_input_t *in) {
    pthread_mutex_lock(&in->mu);
    CFMachPortRef tap = in->tap;
    CFRunLoopSourceRef src = in->source;
    CFRunLoopRef rl = in->run_loop;
    bool join = in->has_thread;
    in->tap = NULL;
    in->source = NULL;
    in->run_loop = NULL;
    in->has_thread = false;
    atomic_store(&in->running, false);
    pthread_mutex_unlock(&in->mu);

    if (tap) {
        CGEventTapEnable(tap, false);
        CFMachPortInvalidate(tap);
    }
    if (rl) CFRunLoopStop(rl);
    if (join) pthread_join(in->thread, NULL);
    if (src) CFRelease(src);
    if (tap) CFRelease(tap);
}

clackety_input_t *clackety_input_create(clackety_key_cb_t cb, void *userdata) {
    clackety_input_t *in = (clackety_input_t *)calloc(1, sizeof(*in));
    if (!in) return NULL;
    in->cb = cb;
    in->userdata = userdata;
    pthread_mutex_init(&in->mu, NULL);
    pthread_cond_init(&in->ready_cv, NULL);
    clackety_mod_tracker_reset(&in->mods);
    return in;
}

bool clackety_input_refresh(clackety_input_t *in) {
    if (!in) return false;
    bool has_perm = clackety_platform_has_input_permission();
    if (atomic_load(&in->running)) {
        if (!has_perm) stop_tap(in);
        return has_perm;
    }
    if (!has_perm) return false;

    CGEventMask mask = CGEventMaskBit(kCGEventKeyDown) |
                       CGEventMaskBit(kCGEventKeyUp) |
                       CGEventMaskBit(kCGEventFlagsChanged);
    CFMachPortRef tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                         kCGEventTapOptionListenOnly, mask, tap_callback, in);
    if (!tap) return false;
    CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0);
    if (!src) {
        CFMachPortInvalidate(tap);
        CFRelease(tap);
        return false;
    }

    pthread_mutex_lock(&in->mu);
    in->tap = tap;
    in->source = src;
    in->thread_ready = false;
    atomic_store(&in->running, true);
    if (pthread_create(&in->thread, NULL, tap_thread_main, in) != 0) {
        pthread_mutex_unlock(&in->mu);
        stop_tap(in);
        return false;
    }
    in->has_thread = true;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 1;
    while (!in->thread_ready) {
        if (pthread_cond_timedwait(&in->ready_cv, &in->mu, &ts) != 0) break;
    }
    pthread_mutex_unlock(&in->mu);
    return true;
}

bool clackety_input_is_running(clackety_input_t *in) { return in ? atomic_load(&in->running) : false; }
int clackety_input_device_count(clackety_input_t *in) { return clackety_input_is_running(in) ? 1 : 0; }
bool clackety_input_permission_denied(clackety_input_t *in) { return !clackety_input_is_running(in); }
void clackety_input_reset_state(clackety_input_t *in) {
    if (!in) return;
    atomic_store(&in->reset_flag, true);
    pthread_mutex_lock(&in->mu);
    if (in->tap && !CGEventTapIsEnabled(in->tap)) CGEventTapEnable(in->tap, true);
    pthread_mutex_unlock(&in->mu);
}
void clackety_input_destroy(clackety_input_t *in) {
    if (!in) return;
    stop_tap(in);
    pthread_cond_destroy(&in->ready_cv);
    pthread_mutex_destroy(&in->mu);
    free(in);
}

/* --- Carbon Global HotKey (⌃⌥⌘K) --- */

struct clackety_hotkey {
    clackety_hotkey_cb_t cb;
    void *userdata;
    EventHotKeyRef ref;
    EventHandlerRef handler;
};

static OSStatus hotkey_handler(EventHandlerCallRef next, EventRef ev, void *userData) {
    (void)next;
    struct clackety_hotkey *hk = (struct clackety_hotkey *)userData;
    EventHotKeyID hkid = {0, 0};
    if (GetEventParameter(ev, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof(hkid), NULL, &hkid) != noErr) {
        return eventNotHandledErr;
    }
    if (hkid.signature == 'CLKY' && hkid.id == 1 && hk && hk->cb) {
        hk->cb(hk->userdata);
        return noErr;
    }
    return eventNotHandledErr;
}

clackety_hotkey_t *clackety_hotkey_create(clackety_hotkey_cb_t cb, void *userdata) {
    clackety_hotkey_t *hk = (clackety_hotkey_t *)calloc(1, sizeof(*hk));
    if (!hk) return NULL;
    hk->cb = cb;
    hk->userdata = userdata;
    return hk;
}

void clackety_hotkey_set_enabled(clackety_hotkey_t *hk, bool enabled) {
    if (!hk) return;
    if (enabled) {
        if (hk->ref) return;
        if (!hk->handler) {
            EventTypeSpec spec = { kEventClassKeyboard, kEventHotKeyPressed };
            if (InstallEventHandler(GetApplicationEventTarget(), hotkey_handler, 1, &spec, hk, &hk->handler) != noErr) {
                return;
            }
        }
        EventHotKeyID hkid = { 'CLKY', 1 };
        RegisterEventHotKey(kVK_ANSI_K, controlKey | optionKey | cmdKey, hkid, GetApplicationEventTarget(), 0, &hk->ref);
    } else {
        if (hk->ref) { UnregisterEventHotKey(hk->ref); hk->ref = NULL; }
        if (hk->handler) { RemoveEventHandler(hk->handler); hk->handler = NULL; }
    }
}

void clackety_hotkey_destroy(clackety_hotkey_t *hk) {
    if (!hk) return;
    clackety_hotkey_set_enabled(hk, false);
    free(hk);
}

/* --- macOS Helpers --- */

bool clackety_platform_has_input_permission(void) {
    return CGPreflightListenEventAccess() || AXIsProcessTrusted();
}

bool clackety_platform_request_input_permission(void) {
    return CGRequestListenEventAccess();
}

void clackety_platform_open_input_settings(void) {
    @autoreleasepool {
        NSArray<NSString *> *urls = @[
            @"x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent",
            @"x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Privacy_ListenEvent",
            @"x-apple.systempreferences:com.apple.preference.security"
        ];
        for (NSString *s in urls) {
            NSURL *u = [NSURL URLWithString:s];
            if (u && [[NSWorkspace sharedWorkspace] openURL:u]) return;
        }
    }
}

bool clackety_platform_is_secure_input(void) {
    return IsSecureEventInputEnabled();
}

bool clackety_platform_supports_launch_at_login(void) {
    @autoreleasepool {
        return [[[NSBundle mainBundle].bundleURL.pathExtension lowercaseString] isEqualToString:@"app"];
    }
}

bool clackety_platform_is_launch_at_login(void) {
    @autoreleasepool {
        if (@available(macOS 13.0, *)) {
            return [SMAppService mainAppService].status == SMAppServiceStatusEnabled;
        }
        return false;
    }
}

bool clackety_platform_set_launch_at_login(bool enabled, char *err_buf, size_t err_cap) {
    @autoreleasepool {
        if (err_buf && err_cap > 0) err_buf[0] = '\0';
        if (!clackety_platform_supports_launch_at_login()) {
            if (err_buf) snprintf(err_buf, err_cap, "Available when running the packaged Clackety.app.");
            return false;
        }
        if (@available(macOS 13.0, *)) {
            NSError *err = nil;
            BOOL ok = enabled
                ? [[SMAppService mainAppService] registerAndReturnError:&err]
                : [[SMAppService mainAppService] unregisterAndReturnError:&err];
            if (!ok && err && err_buf) {
                snprintf(err_buf, err_cap, "%s", err.localizedDescription.UTF8String);
            }
            return ok;
        }
        return false;
    }
}

bool clackety_platform_relaunch(void) {
    @autoreleasepool {
        NSURL *bundleURL = [NSBundle mainBundle].bundleURL;
        if (![[bundleURL.pathExtension lowercaseString] isEqualToString:@"app"]) return false;
        NSWorkspaceOpenConfiguration *cfg = [NSWorkspaceOpenConfiguration configuration];
        cfg.createsNewApplicationInstance = YES;
        [[NSWorkspace sharedWorkspace] openApplicationAtURL:bundleURL configuration:cfg completionHandler:^(__unused NSRunningApplication *app, __unused NSError *err) {
            dispatch_async(dispatch_get_main_queue(), ^{
                [NSApp terminate:nil];
            });
        }];
        return true;
    }
}

bool clackety_platform_pick_pack_path(char *out_path, size_t out_cap) {
    @autoreleasepool {
        if (!out_path || out_cap == 0) return false;
        out_path[0] = '\0';
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.title = @"Import Soundpack";
        panel.message = @"Select a Mechvibes v1/v2 or Clackety soundpack folder or .zip archive.";
        panel.prompt = @"Import";
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = YES;
        panel.allowsMultipleSelection = NO;
        panel.allowedContentTypes = @[UTTypeZIP, UTTypeFolder];
        NSArray<NSURL *> *dl = [[NSFileManager defaultManager] URLsForDirectory:NSDownloadsDirectory inDomains:NSUserDomainMask];
        if (dl.firstObject) panel.directoryURL = dl.firstObject;
        if ([panel runModal] == NSModalResponseOK && panel.URL) {
            snprintf(out_path, out_cap, "%s", panel.URL.fileSystemRepresentation);
            return out_path[0] != '\0';
        }
        return false;
    }
}

void clackety_platform_resolve_paths(char *bundled_sounds, size_t bundled_cap,
                                     char *custom_sounds, size_t custom_cap,
                                     char *config_file, size_t config_cap) {
    @autoreleasepool {
        NSFileManager *fm = [NSFileManager defaultManager];
        NSString *resSounds = [[NSBundle mainBundle].resourcePath stringByAppendingPathComponent:@"Sounds"];
        if (resSounds && [fm fileExistsAtPath:resSounds]) {
            snprintf(bundled_sounds, bundled_cap, "%s", resSounds.fileSystemRepresentation);
        } else {
            snprintf(bundled_sounds, bundled_cap, "Resources/Sounds");
        }

        NSString *appSupport = [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject
            stringByAppendingPathComponent:@"Clackety"];
        if (!appSupport) appSupport = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Clackety"];
        [fm createDirectoryAtPath:appSupport withIntermediateDirectories:YES attributes:nil error:nil];

        NSString *custom = [appSupport stringByAppendingPathComponent:@"Soundpacks"];
        NSString *cfg = [appSupport stringByAppendingPathComponent:@"config.json"];

        /* One-time migration of legacy Swift UserDefaults settings -> config.json. */
        if (![fm fileExistsAtPath:cfg]) {
            NSUserDefaults *ud = [[NSBundle mainBundle].bundleIdentifier isEqualToString:@"com.clackety.app"]
                ? [NSUserDefaults standardUserDefaults]
                : [[NSUserDefaults alloc] initWithSuiteName:@"com.clackety.app"];
            NSData *legacy = [ud dataForKey:@"com.clackety.soundSettings.v1"];
            if (legacy && legacy.length > 0) {
                [legacy writeToFile:cfg atomically:YES];
            }
        }

        snprintf(custom_sounds, custom_cap, "%s", custom.fileSystemRepresentation);
        snprintf(config_file, config_cap, "%s", cfg.fileSystemRepresentation);
    }
}

#endif /* __APPLE__ */
