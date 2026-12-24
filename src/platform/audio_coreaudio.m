#ifdef __APPLE__

#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>

#include "platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MONO_SCRATCH_CAP 8192

@interface ClacketyAudioState : NSObject {
@public
    clackety_mixer_t *mixer;
    dispatch_queue_t queue;
    AudioComponentInstance unit;
    uint32_t target_frames;
    bool running;
    bool want_active;
    bool stopped;
    bool has_modified_buf;
    AudioDeviceID mod_device;
    UInt32 mod_orig_size;
    UInt32 mod_applied_size;
    AudioObjectPropertyListenerBlock dev_listener;
    dispatch_block_t pending_reconfig;
    float *mono_scratch;
    clackety_error_cb_t on_error;
    void *userdata;
}
@end

@implementation ClacketyAudioState
- (void)dealloc {
    free(mono_scratch);
    mono_scratch = NULL;
}
@end

static AudioDeviceID get_default_output_device(void) {
    AudioDeviceID dev = kAudioObjectUnknown;
    UInt32 sz = sizeof(dev);
    AudioObjectPropertyAddress addr = {
        kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, NULL, &sz, &dev) != noErr) {
        return kAudioObjectUnknown;
    }
    return dev;
}

static double get_sample_rate(AudioDeviceID dev) {
    if (dev == kAudioObjectUnknown) return 48000.0;
    double sr = 48000.0;
    UInt32 sz = sizeof(sr);
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyNominalSampleRate,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain
    };
    if (AudioObjectGetPropertyData(dev, &addr, 0, NULL, &sz, &sr) != noErr || sr < 8000.0) {
        return 48000.0;
    }
    return sr;
}

static UInt32 get_transport(AudioDeviceID dev) {
    UInt32 tr = 0;
    UInt32 sz = sizeof(tr);
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyTransportType,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    (void)AudioObjectGetPropertyData(dev, &addr, 0, NULL, &sz, &tr);
    return tr;
}

static bool get_buf_size(AudioDeviceID dev, UInt32 *out) {
    UInt32 sz = sizeof(*out);
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyBufferFrameSize,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain
    };
    return AudioObjectGetPropertyData(dev, &addr, 0, NULL, &sz, out) == noErr;
}

static bool set_buf_size(AudioDeviceID dev, UInt32 frames) {
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyBufferFrameSize,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain
    };
    Boolean settable = false;
    if (AudioObjectIsPropertySettable(dev, &addr, &settable) != noErr || !settable) return false;
    return AudioObjectSetPropertyData(dev, &addr, 0, NULL, sizeof(frames), &frames) == noErr;
}

static void restore_buf_size(ClacketyAudioState *a) {
    if (!a->has_modified_buf) return;
    AudioDeviceID dev = a->mod_device;
    UInt32 orig = a->mod_orig_size;
    UInt32 applied = a->mod_applied_size;
    a->has_modified_buf = false;
    UInt32 cur = 0;
    if (get_buf_size(dev, &cur) && cur == applied) {
        (void)set_buf_size(dev, orig);
    }
}

static void apply_low_latency_buf(ClacketyAudioState *a) {
    AudioDeviceID dev = get_default_output_device();
    if (dev == kAudioObjectUnknown) return;
    UInt32 tr = get_transport(dev);
    if (tr == kAudioDeviceTransportTypeAirPlay) return;

    UInt32 desired = (tr == kAudioDeviceTransportTypeBluetooth || tr == kAudioDeviceTransportTypeBluetoothLE)
        ? 256u : (a->target_frames >= 16 && a->target_frames <= 1024 ? a->target_frames : 64u);

    UInt32 cur = 0;
    if (!get_buf_size(dev, &cur) || cur <= desired) return;

    UInt32 target = desired;
    AudioValueRange range = {0, 0};
    UInt32 rsz = sizeof(range);
    AudioObjectPropertyAddress raddr = {
        kAudioDevicePropertyBufferFrameSizeRange,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain
    };
    if (AudioObjectGetPropertyData(dev, &raddr, 0, NULL, &rsz, &range) == noErr && range.mMaximum >= range.mMinimum) {
        UInt32 lo = (UInt32)fmax(16.0, ceil(range.mMinimum));
        UInt32 hi = (UInt32)fmax((double)lo, floor(range.mMaximum));
        if (target < lo) target = lo;
        if (target > hi) target = hi;
    }
    if (target >= cur) return;

    if (set_buf_size(dev, target)) {
        UInt32 applied = target;
        (void)get_buf_size(dev, &applied);
        if (!a->has_modified_buf || a->mod_device != dev) {
            a->has_modified_buf = true;
            a->mod_device = dev;
            a->mod_orig_size = cur;
            a->mod_applied_size = applied;
        } else {
            a->mod_applied_size = applied;
        }
    }
}

static OSStatus render_cb(void *refcon, AudioUnitRenderActionFlags *flags,
                          const AudioTimeStamp *ts, UInt32 bus, UInt32 nframes,
                          AudioBufferList *io) {
    (void)ts; (void)bus;
    ClacketyAudioState *__unsafe_unretained a = (__bridge ClacketyAudioState *)refcon;
    if (!io || io->mNumberBuffers == 0 || nframes == 0) {
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
        return noErr;
    }

    if (io->mNumberBuffers >= 2 && io->mBuffers[0].mData && io->mBuffers[1].mData) {
        float *l = (float *)io->mBuffers[0].mData;
        float *r = (float *)io->mBuffers[1].mData;
        if (clackety_mixer_render_planar(a->mixer, l, r, nframes)) {
            *flags |= kAudioUnitRenderAction_OutputIsSilence;
        }
    } else if (io->mBuffers[0].mData && a->mono_scratch && nframes <= MONO_SCRATCH_CAP) {
        float *l = (float *)io->mBuffers[0].mData;
        if (clackety_mixer_render_planar(a->mixer, l, a->mono_scratch, nframes)) {
            *flags |= kAudioUnitRenderAction_OutputIsSilence;
        } else {
            for (UInt32 i = 0; i < nframes; i++) l[i] = 0.5f * (l[i] + a->mono_scratch[i]);
        }
    } else {
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
    }
    return noErr;
}

static void report_err(ClacketyAudioState *a, const char *msg) {
    if (!a->stopped && a->on_error) a->on_error(msg, a->userdata);
}

static void teardown_unit(ClacketyAudioState *a) {
    if (a->running && a->unit) {
        AudioOutputUnitStop(a->unit);
        a->running = false;
    }
    if (a->unit) {
        AudioUnitUninitialize(a->unit);
        AudioComponentInstanceDispose(a->unit);
        a->unit = NULL;
    }
}

static void start_if_wanted(ClacketyAudioState *a) {
    if (a->stopped) return;
    if (!a->want_active) {
        if (a->running && a->unit) {
            AudioOutputUnitStop(a->unit);
            a->running = false;
        }
        restore_buf_size(a);
        return;
    }
    if (a->running || !a->unit) return;
    apply_low_latency_buf(a);
    OSStatus st = AudioOutputUnitStart(a->unit);
    if (st == noErr) {
        a->running = true;
        report_err(a, NULL);
    } else {
        char buf[96];
        snprintf(buf, sizeof(buf), "Audio output unavailable (OSStatus %d).", (int)st);
        report_err(a, buf);
    }
}

static void configure_unit(ClacketyAudioState *a) {
    if (a->stopped) return;
    teardown_unit(a);
    restore_buf_size(a);

    AudioDeviceID dev = get_default_output_device();
    double sr = get_sample_rate(dev);
    clackety_mixer_set_sample_rate(a->mixer, sr);

    AudioComponentDescription desc = {
        .componentType = kAudioUnitType_Output,
        .componentSubType = kAudioUnitSubType_DefaultOutput,
        .componentManufacturer = kAudioUnitManufacturer_Apple,
    };
    AudioComponent comp = AudioComponentFindNext(NULL, &desc);
    if (!comp) { report_err(a, "Could not find DefaultOutput audio component."); return; }

    AudioComponentInstance unit = NULL;
    if (AudioComponentInstanceNew(comp, &unit) != noErr || !unit) {
        report_err(a, "Could not create audio output unit.");
        return;
    }

    AudioStreamBasicDescription fmt = {
        .mSampleRate = sr,
        .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = 4,
        .mFramesPerPacket = 1,
        .mBytesPerFrame = 4,
        .mChannelsPerFrame = 2,
        .mBitsPerChannel = 32,
    };
    AURenderCallbackStruct cb = { .inputProc = render_cb, .inputProcRefCon = (__bridge void *)a };
    UInt32 max_frames = 4096;

    if (AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt)) != noErr ||
        AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb)) != noErr ||
        AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &max_frames, sizeof(max_frames)) != noErr ||
        AudioUnitInitialize(unit) != noErr) {
        AudioComponentInstanceDispose(unit);
        report_err(a, "Could not initialize CoreAudio output unit.");
        return;
    }

    a->unit = unit;
    start_if_wanted(a);
}

const char *clackety_audio_backend_name(void) { return "coreaudio"; }

clackety_audio_t *clackety_audio_start(clackety_mixer_t *mixer, uint32_t target_frames,
                                       clackety_error_cb_t on_error, void *userdata) {
    @autoreleasepool {
        ClacketyAudioState *a = [[ClacketyAudioState alloc] init];
        if (!a) return NULL;
        a->mixer = mixer;
        a->target_frames = target_frames > 0 ? target_frames : 64;
        a->want_active = true;
        a->on_error = on_error;
        a->userdata = userdata;
        a->mono_scratch = (float *)calloc(MONO_SCRATCH_CAP, sizeof(float));
        a->queue = dispatch_queue_create(
            "com.clackety.coreaudio",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));

        AudioObjectPropertyAddress addr = {
            kAudioHardwarePropertyDefaultOutputDevice,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain
        };
        __weak ClacketyAudioState *weakA = a;
        a->dev_listener = ^(UInt32 count, const AudioObjectPropertyAddress *addrs) {
            (void)count; (void)addrs;
            ClacketyAudioState *s = weakA;
            if (!s || s->stopped) return;
            if (s->pending_reconfig) {
                dispatch_block_cancel(s->pending_reconfig);
                s->pending_reconfig = nil;
            }
            dispatch_block_t blk = dispatch_block_create((dispatch_block_flags_t)0, ^{
                ClacketyAudioState *s2 = weakA;
                if (!s2 || s2->stopped) return;
                s2->pending_reconfig = nil;
                configure_unit(s2);
            });
            s->pending_reconfig = blk;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_MSEC), s->queue, blk);
        };
        AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &addr, a->queue, a->dev_listener);

        dispatch_sync(a->queue, ^{ configure_unit(a); });
        return (clackety_audio_t *)CFBridgingRetain(a);
    }
}

void clackety_audio_set_sink_callback(clackety_audio_t *handle, clackety_sink_cb_t cb, void *userdata) {
    (void)handle; (void)cb; (void)userdata;
}

void clackety_audio_set_active(clackety_audio_t *handle, bool active) {
    if (!handle) return;
    ClacketyAudioState *a = (__bridge ClacketyAudioState *)handle;
    dispatch_async(a->queue, ^{
        if (a->stopped) return;
        a->want_active = active;
        if (!a->unit && active) configure_unit(a);
        else start_if_wanted(a);
    });
}

void clackety_audio_stop(clackety_audio_t *handle) {
    if (!handle) return;
    @autoreleasepool {
        ClacketyAudioState *a = (__bridge_transfer ClacketyAudioState *)handle;
        AudioObjectPropertyAddress addr = {
            kAudioHardwarePropertyDefaultOutputDevice,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain
        };
        if (a->dev_listener) {
            AudioObjectRemovePropertyListenerBlock(kAudioObjectSystemObject, &addr, a->queue, a->dev_listener);
            a->dev_listener = nil;
        }
        dispatch_sync(a->queue, ^{
            a->stopped = true;
            a->want_active = false;
            if (a->pending_reconfig) {
                dispatch_block_cancel(a->pending_reconfig);
                a->pending_reconfig = nil;
            }
            teardown_unit(a);
            restore_buf_size(a);
            a->on_error = NULL;
            a->userdata = NULL;
            a->mixer = NULL;
        });
    }
}

#endif /* __APPLE__ */
