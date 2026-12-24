#ifdef CLACKETY_USE_PIPEWIRE

#include "platform.h"

#include <pipewire/pipewire.h>
#include <pipewire/extensions/metadata.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/props.h>
#include <spa/pod/iter.h>
#include <spa/utils/dict.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PW_SINKS 64

typedef struct {
    uint32_t id;
    char name[128];
} pw_sink_entry_t;

struct clackety_audio {
    clackety_mixer_t *mixer;
    struct pw_thread_loop *loop;
    struct pw_context *context;
    struct pw_core *core;
    struct pw_registry *registry;
    struct spa_hook registry_listener;
    bool has_registry_listener;

    struct pw_metadata *default_meta;
    struct spa_hook meta_listener;
    bool has_meta_listener;

    struct pw_node *bound_sink_node;
    struct spa_hook sink_node_listener;
    bool has_sink_node_listener;
    uint32_t bound_sink_id;

    pw_sink_entry_t sinks[MAX_PW_SINKS];
    size_t sink_count;

    char default_sink_name[128];
    float sink_linear;
    bool sink_linear_valid;
    bool sink_muted;

    clackety_sink_cb_t sink_cb;
    void *sink_cb_userdata;

    struct pw_stream *stream;
    struct spa_hook stream_listener;
    bool has_stream_listener;
};

static bool parse_default_sink_json(const char *json, char *out, size_t cap) {
    if (!json || !out || cap == 0) return false;
    const char *p = strstr(json, "\"name\"");
    if (!p) return false;
    p = strchr(p, ':');
    if (!p) return false;
    p = strchr(p, '"');
    if (!p) return false;
    p++;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < cap) {
        if (*p == '\\' && p[1]) p++;
        out[n++] = *p++;
    }
    out[n] = '\0';
    return n > 0;
}

static void notify_sink(clackety_audio_t *a) {
    if (!a->sink_cb || !a->default_sink_name[0]) return;
    float vol = a->sink_linear_valid ? a->sink_linear : -1.0f;
    a->sink_cb(a->default_sink_name, vol, a->sink_muted, a->sink_cb_userdata);
}

static void unbind_sink_node(clackety_audio_t *a) {
    if (a->has_sink_node_listener) {
        spa_hook_remove(&a->sink_node_listener);
        a->has_sink_node_listener = false;
    }
    if (a->bound_sink_node) {
        pw_proxy_destroy((struct pw_proxy *)a->bound_sink_node);
        a->bound_sink_node = NULL;
    }
    a->bound_sink_id = SPA_ID_INVALID;
    a->sink_linear_valid = false;
    a->sink_muted = false;
}

static void on_node_param(void *data, int seq, uint32_t id,
                          uint32_t index, uint32_t next, const struct spa_pod *param) {
    (void)seq; (void)index; (void)next;
    clackety_audio_t *a = (clackety_audio_t *)data;
    if (!param || id != SPA_PARAM_Props || !spa_pod_is_object(param)) return;

    bool muted = a->sink_muted;
    float vol = a->sink_linear;
    bool got_vol = false;
    bool got_mute = false;

    struct spa_pod_object *obj = (struct spa_pod_object *)param;
    struct spa_pod_prop *prop;
    SPA_POD_OBJECT_FOREACH(obj, prop) {
        if (prop->key == SPA_PROP_mute) {
            bool m = false;
            if (spa_pod_get_bool(&prop->value, &m) == 0) {
                muted = m;
                got_mute = true;
            }
        } else if (prop->key == SPA_PROP_channelVolumes) {
            float vols[32];
            uint32_t n_vals = spa_pod_copy_array(&prop->value, SPA_TYPE_Float, vols, 32);
            if (n_vals > 0) {
                float maxv = 0.0f;
                for (uint32_t i = 0; i < n_vals; i++) {
                    if (vols[i] > maxv) maxv = vols[i];
                }
                vol = maxv;
                got_vol = true;
            }
        }
    }

    if (got_vol) {
        a->sink_linear = vol;
        a->sink_linear_valid = true;
    }
    if (got_mute) {
        a->sink_muted = muted;
    }
    if (got_vol || got_mute) {
        notify_sink(a);
    }
}

static const struct pw_node_events NODE_EVENTS = {
    PW_VERSION_NODE_EVENTS,
    .param = on_node_param,
};

static void bind_default_sink(clackety_audio_t *a) {
    if (!a->registry || !a->default_sink_name[0]) return;
    uint32_t found_id = SPA_ID_INVALID;
    for (size_t i = 0; i < a->sink_count; i++) {
        if (strcmp(a->sinks[i].name, a->default_sink_name) == 0) {
            found_id = a->sinks[i].id;
            break;
        }
    }
    if (found_id == SPA_ID_INVALID) return;
    if (a->bound_sink_id == found_id && a->bound_sink_node) return;

    unbind_sink_node(a);
    struct pw_node *node = (struct pw_node *)pw_registry_bind(
        a->registry, found_id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0);
    if (!node) return;

    a->bound_sink_node = node;
    a->bound_sink_id = found_id;
    pw_node_add_listener(node, &a->sink_node_listener, &NODE_EVENTS, a);
    a->has_sink_node_listener = true;

    uint32_t sub_ids[] = { SPA_PARAM_Props };
    pw_node_subscribe_params(node, sub_ids, 1);
    pw_node_enum_params(node, 0, SPA_PARAM_Props, 0, UINT32_MAX, NULL);
    notify_sink(a);
}

static int on_metadata_property(void *data, uint32_t subject, const char *key,
                                const char *type, const char *value) {
    (void)type;
    clackety_audio_t *a = (clackety_audio_t *)data;
    if (subject != 0 || !key || strcmp(key, "default.audio.sink") != 0 || !value) return 0;

    char next_name[128] = {0};
    if (parse_default_sink_json(value, next_name, sizeof(next_name))) {
        if (strcmp(a->default_sink_name, next_name) != 0) {
            snprintf(a->default_sink_name, sizeof(a->default_sink_name), "%s", next_name);
            unbind_sink_node(a);
        }
        bind_default_sink(a);
    }
    return 0;
}

static const struct pw_metadata_events METADATA_EVENTS = {
    PW_VERSION_METADATA_EVENTS,
    .property = on_metadata_property,
};

static void on_registry_global(void *data, uint32_t id, uint32_t permissions,
                               const char *type, uint32_t version, const struct spa_dict *props) {
    (void)permissions; (void)version;
    clackety_audio_t *a = (clackety_audio_t *)data;
    if (!type || !props) return;

    if (strcmp(type, PW_TYPE_INTERFACE_Metadata) == 0) {
        const char *mname = spa_dict_lookup(props, PW_KEY_METADATA_NAME);
        if (mname && strcmp(mname, "default") == 0 && !a->default_meta) {
            struct pw_metadata *meta = (struct pw_metadata *)pw_registry_bind(
                a->registry, id, PW_TYPE_INTERFACE_Metadata, PW_VERSION_METADATA, 0);
            if (meta) {
                a->default_meta = meta;
                pw_metadata_add_listener(meta, &a->meta_listener, &METADATA_EVENTS, a);
                a->has_meta_listener = true;
            }
        }
        return;
    }

    if (strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
        const char *mclass = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
        if (!mclass || strcmp(mclass, "Audio/Sink") != 0) return;
        const char *name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
        if (!name || !name[0]) return;

        bool found = false;
        for (size_t i = 0; i < a->sink_count; i++) {
            if (a->sinks[i].id == id) {
                snprintf(a->sinks[i].name, sizeof(a->sinks[i].name), "%s", name);
                found = true;
                break;
            }
        }
        if (!found && a->sink_count < MAX_PW_SINKS) {
            a->sinks[a->sink_count].id = id;
            snprintf(a->sinks[a->sink_count].name, sizeof(a->sinks[a->sink_count].name), "%s", name);
            a->sink_count++;
        }

        if (a->default_sink_name[0] && strcmp(a->default_sink_name, name) == 0) {
            bind_default_sink(a);
        }
    }
}

static void on_registry_global_remove(void *data, uint32_t id) {
    clackety_audio_t *a = (clackety_audio_t *)data;
    if (a->bound_sink_id == id) {
        unbind_sink_node(a);
    }
    for (size_t i = 0; i < a->sink_count; i++) {
        if (a->sinks[i].id == id) {
            a->sinks[i] = a->sinks[a->sink_count - 1];
            a->sink_count--;
            break;
        }
    }
}

static const struct pw_registry_events REGISTRY_EVENTS = {
    PW_VERSION_REGISTRY_EVENTS,
    .global = on_registry_global,
    .global_remove = on_registry_global_remove,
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
    a->bound_sink_id = SPA_ID_INVALID;
    a->loop = pw_thread_loop_new("clackety-audio", NULL);
    if (!a->loop) { free(a); if (on_error) on_error("PipeWire loop init failed.", userdata); return NULL; }

    char latency_prop[32];
    uint32_t q = (target_frames >= 16 && target_frames <= 1024) ? target_frames : 64;
    snprintf(latency_prop, sizeof(latency_prop), "%u/48000", q);

    pw_thread_loop_lock(a->loop);
    a->context = pw_context_new(pw_thread_loop_get_loop(a->loop), NULL, 0);
    if (a->context) {
        a->core = pw_context_connect(a->context, NULL, 0);
    }
    if (!a->core) {
        if (a->context) pw_context_destroy(a->context);
        pw_thread_loop_unlock(a->loop);
        pw_thread_loop_destroy(a->loop);
        free(a);
        if (on_error) on_error("PipeWire core connect failed.", userdata);
        return NULL;
    }

    a->registry = pw_core_get_registry(a->core, PW_VERSION_REGISTRY, 0);
    if (a->registry) {
        pw_registry_add_listener(a->registry, &a->registry_listener, &REGISTRY_EVENTS, a);
        a->has_registry_listener = true;
    }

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
    a->stream = pw_stream_new(a->core, "Clackety", props);
    if (!a->stream) {
        unbind_sink_node(a);
        if (a->has_meta_listener) spa_hook_remove(&a->meta_listener);
        if (a->default_meta) pw_proxy_destroy((struct pw_proxy *)a->default_meta);
        if (a->has_registry_listener) spa_hook_remove(&a->registry_listener);
        if (a->registry) pw_proxy_destroy((struct pw_proxy *)a->registry);
        pw_core_disconnect(a->core);
        pw_context_destroy(a->context);
        pw_thread_loop_unlock(a->loop);
        pw_thread_loop_destroy(a->loop);
        free(a);
        if (on_error) on_error("PipeWire stream creation failed.", userdata);
        return NULL;
    }
    pw_stream_add_listener(a->stream, &a->stream_listener, &STREAM_EVENTS, a);
    a->has_stream_listener = true;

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
        unbind_sink_node(a);
        if (a->has_meta_listener) spa_hook_remove(&a->meta_listener);
        if (a->default_meta) pw_proxy_destroy((struct pw_proxy *)a->default_meta);
        if (a->has_registry_listener) spa_hook_remove(&a->registry_listener);
        if (a->registry) pw_proxy_destroy((struct pw_proxy *)a->registry);
        pw_stream_destroy(a->stream);
        pw_core_disconnect(a->core);
        pw_context_destroy(a->context);
        pw_thread_loop_unlock(a->loop);
        pw_thread_loop_destroy(a->loop);
        free(a);
        if (on_error) on_error("PipeWire stream connect failed.", userdata);
        return NULL;
    }
    return a;
}

void clackety_audio_set_sink_callback(clackety_audio_t *a, clackety_sink_cb_t cb, void *userdata) {
    if (!a || !a->loop) return;
    pw_thread_loop_lock(a->loop);
    a->sink_cb = cb;
    a->sink_cb_userdata = userdata;
    notify_sink(a);
    pw_thread_loop_unlock(a->loop);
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
        unbind_sink_node(a);
        if (a->has_meta_listener) spa_hook_remove(&a->meta_listener);
        if (a->default_meta) pw_proxy_destroy((struct pw_proxy *)a->default_meta);
        if (a->has_registry_listener) spa_hook_remove(&a->registry_listener);
        if (a->registry) pw_proxy_destroy((struct pw_proxy *)a->registry);
        if (a->has_stream_listener) spa_hook_remove(&a->stream_listener);
        if (a->stream) pw_stream_destroy(a->stream);
        if (a->core) pw_core_disconnect(a->core);
        if (a->context) pw_context_destroy(a->context);
        pw_thread_loop_destroy(a->loop);
    }
    free(a);
    pw_deinit();
}

#endif /* CLACKETY_USE_PIPEWIRE */
