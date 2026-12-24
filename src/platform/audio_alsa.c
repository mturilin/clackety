#ifdef CLACKETY_USE_ALSA

#include "platform.h"

#include <alsa/asoundlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

struct clackety_audio {
    clackety_mixer_t *mixer;
    snd_pcm_t *pcm;
    pthread_t thread;
    _Atomic bool running;
    _Atomic bool active;
    uint32_t period_frames;
};

static void *alsa_thread_main(void *arg) {
    clackety_audio_t *a = (clackety_audio_t *)arg;
    size_t n = a->period_frames;
    float *buf = (float *)calloc(n * 2, sizeof(float));
    if (!buf) return NULL;
    while (atomic_load(&a->running)) {
        if (!atomic_load(&a->active)) { usleep(10000); continue; }
        (void)clackety_mixer_render_interleaved(a->mixer, buf, n);
        snd_pcm_sframes_t w = snd_pcm_writei(a->pcm, buf, n);
        if (w == -EPIPE) snd_pcm_prepare(a->pcm);
        else if (w < 0) snd_pcm_recover(a->pcm, (int)w, 1);
    }
    free(buf);
    return NULL;
}

const char *clackety_audio_backend_name(void) { return "alsa"; }

clackety_audio_t *clackety_audio_start(clackety_mixer_t *mixer, uint32_t target_frames,
                                       clackety_error_cb_t on_error, void *userdata) {
    snd_pcm_t *pcm = NULL;
    if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0) {
        if (on_error) on_error("Could not open ALSA default output.", userdata);
        return NULL;
    }
    unsigned int rate = 48000;
    uint32_t period = (target_frames >= 32 && target_frames <= 1024) ? target_frames : 128;
    unsigned int latency_us = (unsigned int)((period * 2ULL * 1000000ULL) / rate);
    if (latency_us < 4000) latency_us = 4000;
    if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1, latency_us) < 0) {
        snd_pcm_close(pcm);
        if (on_error) on_error("Could not configure ALSA output.", userdata);
        return NULL;
    }
    clackety_mixer_set_sample_rate(mixer, (double)rate);
    clackety_audio_t *a = (clackety_audio_t *)calloc(1, sizeof(*a));
    if (!a) { snd_pcm_close(pcm); return NULL; }
    a->mixer = mixer;
    a->pcm = pcm;
    a->period_frames = period;
    atomic_init(&a->running, true);
    atomic_init(&a->active, true);
    if (pthread_create(&a->thread, NULL, alsa_thread_main, a) != 0) {
        snd_pcm_close(pcm); free(a); return NULL;
    }
    return a;
}

void clackety_audio_set_sink_callback(clackety_audio_t *a, clackety_sink_cb_t cb, void *userdata) {
    (void)a; (void)cb; (void)userdata;
}

void clackety_audio_set_active(clackety_audio_t *a, bool active) {
    if (a) atomic_store(&a->active, active);
}

void clackety_audio_stop(clackety_audio_t *a) {
    if (!a) return;
    atomic_store(&a->running, false);
    pthread_join(a->thread, NULL);
    if (a->pcm) { snd_pcm_drop(a->pcm); snd_pcm_close(a->pcm); }
    free(a);
}

#endif /* CLACKETY_USE_ALSA */
