#ifdef CLACKETY_USE_PIPEWIRE

#include "platform.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct clackety_audio {
    clackety_mixer_t *mixer;
    struct pw_thread_loop *loop;
    struct pw_stream *stream;
};

static void on_process(void *userdata) {
    clackety_audio_t *a = (clackety_audio_t *)userdata;
    struct pw_buffer *b = pw_stream_dequeue_buffer(a->stream);
    if (!b) return;

    struct spa_buffer *buf = b->buffer;
    float *dst = (float *)buf->datas[0].data;
    if (!dst) { pw_stream_queue_buffer(a->stream, b); return; }

    const uint32_t stride = sizeof(float) * 2;
    uint32_t max_frames = buf->datas[0].maxsize / stride;
    uint32_t n_frames = max_frames;
#if PW_CHECK_VERSION(0, 3, 49)
    if (b->requested > 0 && b->requested < n_frames) n_frames = (uint32_t)b->requested;
#endif
    if (n_frames == 0) n_frames = max_frames;

    (void)clackety_mixer_render_interleaved(a->mixer, dst, n_frames);
    buf->datas[0].chunk->offset = 0;
    buf->datas[0].chunk->stride = (int32_t)stride;
    buf->datas[0].chunk->size = n_frames * stride;
    pw_stream_queue_buffer(a->stream, b);
}

static const struct pw_stream_events STREAM_EVENTS = {
    PW_VERSION_STREAM_EVENTS,
    .process = on_process,
};

const char *clackety_audio_backend_name(void) { return "pipewire"; }

clackety_audio_t *clackety_audio_start(clackety_mixer_t *mixer, uint32_t target_frames,
                                       clackety_error_cb_t on_error, void *userdata) {
    pw_init(NULL, NULL);
    clackety_audio_t *a = (clackety_audio_t *)calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->mixer = mixer;
    a->loop = pw_thread_loop_new("clackety-audio", NULL);
    if (!a->loop) { free(a); if (on_error) on_error("PipeWire loop init failed.", userdata); return NULL; }

    char latency_prop[32];
    uint32_t q = (target_frames >= 16 && target_frames <= 1024) ? target_frames : 64;
    snprintf(latency_prop, sizeof(latency_prop), "%u/48000", q);

    pw_thread_loop_lock(a->loop);
    struct pw_properties *props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE, "Game",
        PW_KEY_APP_NAME, "Clackety",
        PW_KEY_NODE_NAME, "clackety",
        PW_KEY_NODE_DESCRIPTION, "Clackety Mechanical Keyboard",
        PW_KEY_NODE_LATENCY, latency_prop,
        NULL
    );
    a->stream = pw_stream_new_simple(pw_thread_loop_get_loop(a->loop), "Clackety", props, &STREAM_EVENTS, a);
    if (!a->stream) {
        pw_thread_loop_unlock(a->loop);
        pw_thread_loop_destroy(a->loop);
        free(a);
        if (on_error) on_error("PipeWire stream creation failed.", userdata);
        return NULL;
    }

    uint8_t pod_buf[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(pod_buf, sizeof(pod_buf));
    const struct spa_pod *params[1];
    params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat,
        &SPA_AUDIO_INFO_RAW_INIT(.format = SPA_AUDIO_FORMAT_F32, .channels = 2, .rate = 48000));
    clackety_mixer_set_sample_rate(mixer, 48000.0);

    int res = pw_stream_connect(a->stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
        PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS, params, 1);
    pw_thread_loop_unlock(a->loop);

    if (res < 0 || pw_thread_loop_start(a->loop) < 0) {
        pw_thread_loop_lock(a->loop);
        pw_stream_destroy(a->stream);
        pw_thread_loop_unlock(a->loop);
        pw_thread_loop_destroy(a->loop);
        free(a);
        if (on_error) on_error("PipeWire stream connect failed.", userdata);
        return NULL;
    }
    return a;
}

void clackety_audio_set_active(clackety_audio_t *a, bool active) {
    if (!a || !a->loop || !a->stream) return;
    pw_thread_loop_lock(a->loop);
    pw_stream_set_active(a->stream, active);
    pw_thread_loop_unlock(a->loop);
}

void clackety_audio_stop(clackety_audio_t *a) {
    if (!a) return;
    if (a->loop) {
        pw_thread_loop_stop(a->loop);
        if (a->stream) pw_stream_destroy(a->stream);
        pw_thread_loop_destroy(a->loop);
    }
    free(a);
    pw_deinit();
}

#endif /* CLACKETY_USE_PIPEWIRE */
