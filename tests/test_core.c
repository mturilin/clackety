#include "../src/core/clackety_core.h"
#include "../src/engine/engine.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void test_key_map_and_modifiers(void) {
    assert(clackety_w3c_to_evdev("KeyA") == 30);
    assert(clackety_w3c_to_evdev("Space") == 57);
    assert(clackety_w3c_to_evdev("Enter") == 28);
    assert(clackety_w3c_to_evdev("Backspace") == 14);
    assert(clackety_w3c_to_evdev("ShiftLeft") == 42);
    assert(clackety_w3c_to_evdev("MetaLeft") == 125);
    assert(clackety_w3c_to_evdev("NoSuchKey") == -1);

    /* macOS kVK_* -> evdev */
    assert(clackety_macos_vk_to_evdev(0) == 30);   /* A */
    assert(clackety_macos_vk_to_evdev(3) == 33);   /* F */
    assert(clackety_macos_vk_to_evdev(49) == 57);  /* Space */
    assert(clackety_macos_vk_to_evdev(36) == 28);  /* Return */
    assert(clackety_macos_vk_to_evdev(51) == 14);  /* Delete/Backspace */
    assert(clackety_macos_vk_to_evdev(56) == 42);  /* Left Shift */
    assert(clackety_macos_vk_to_evdev(55) == 125); /* Left Command */
    assert(clackety_macos_vk_to_evdev(57) == 58);  /* Caps Lock */

    assert(clackety_evdev_pan(30) < -0.4f);
    assert(clackety_evdev_pan(38) > 0.2f);
    assert(clackety_evdev_pan(57) == 0.0f);
    assert(clackety_evdev_is_modifier(42));
    assert(clackety_evdev_is_modifier(125));
    assert(!clackety_evdev_is_modifier(30));

    /* Modifier tracker (independent left & right Shift + Caps Lock toggle) */
    clackety_modifier_tracker_t mt;
    clackety_mod_tracker_reset(&mt);
    const uint64_t MASK_SHIFT = 0x00020000ULL;
    const uint64_t DEV_LSHIFT = 0x00000002ULL;
    const uint64_t DEV_RSHIFT = 0x00000004ULL;
    const uint64_t MASK_ALPHA = 0x00010000ULL;

    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_LSHIFT) == CLACKETY_MOD_DOWN);
    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_LSHIFT) == CLACKETY_MOD_NONE);
    assert(clackety_mod_tracker_handle_macos(&mt, 60, MASK_SHIFT | DEV_LSHIFT | DEV_RSHIFT) == CLACKETY_MOD_DOWN);
    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_RSHIFT) == CLACKETY_MOD_UP);
    assert(clackety_mod_tracker_handle_macos(&mt, 60, 0) == CLACKETY_MOD_UP);

    assert(clackety_mod_tracker_handle_macos(&mt, 57, MASK_ALPHA) == CLACKETY_MOD_TAP);
    assert(clackety_mod_tracker_handle_macos(&mt, 57, MASK_ALPHA) == CLACKETY_MOD_NONE);
    assert(clackety_mod_tracker_handle_macos(&mt, 57, 0) == CLACKETY_MOD_TAP);

    printf("  [ok] key_map & modifier tracker\n");
}

static void test_wav_roundtrip(void) {
    char tmpl[] = "/tmp/clackety-wav-XXXXXX.wav";
    int fd = mkstemps(tmpl, 4);
    assert(fd >= 0);
    close(fd);

    float src[128];
    for (int i = 0; i < 128; i++) {
        src[i] = sinf((float)i * 0.25f) * 0.75f;
    }
    assert(clackety_write_wav_mono(tmpl, src, 128, 48000) == 0);

    float *dst = NULL;
    size_t count = 0;
    double sr = 0.0;
    assert(clackety_read_wav_mono(tmpl, &dst, &count, &sr) == 0);
    assert(count == 128);
    assert(sr == 48000.0);
    for (int i = 0; i < 128; i++) {
        assert(fabsf(dst[i] - src[i]) < 1.0f / 16384.0f);
    }
    free(dst);
    unlink(tmpl);
    printf("  [ok] WAV mono 16-bit round-trip\n");
}

static void test_packs_and_mixer(const char *sounds_dir) {
    const char *dirs[1] = { sounds_dir };
    const bool custom[1] = { false };
    clackety_pack_desc_t *descs = NULL;
    size_t count = clackety_discover_packs(dirs, custom, 1, &descs);
    assert(count == 12);
    assert(strcmp(descs[0].id, "ibm-model-m") == 0);
    assert(descs[0].stem_style == CLACKETY_STEM_BUCKLING_SPRING);
    assert(descs[0].is_retro_ibm == true);
    assert(strcmp(descs[0].year, "1986") == 0);
    assert(strlen(descs[0].summary) > 10);

    for (size_t i = 0; i < count; i++) {
        clackety_pack_t *p = clackety_load_pack(&descs[i]);
        assert(p != NULL);
        assert(p->sample_rate == 48000.0);
        assert(p->mapped_keys >= 95);
        assert(p->up_keys >= 90);
        assert(descs[i].accent_rgb[0] + descs[i].accent_rgb[1] + descs[i].accent_rgb[2] > 0.1f);

        clackety_slice_t s_a, s_sp, s_up;
        assert(clackety_pack_slice(p, 30, CLACKETY_PHASE_DOWN, &s_a));
        assert(clackety_pack_slice(p, 57, CLACKETY_PHASE_DOWN, &s_sp));
        assert(clackety_pack_slice(p, 30, CLACKETY_PHASE_UP, &s_up));
        assert(s_a.offset != s_sp.offset);
        clackety_free_pack(p);
    }

    clackety_pack_t *m_pack = clackety_load_pack(&descs[0]);
    assert(m_pack != NULL);
    clackety_mixer_t *mixer = clackety_mixer_create(48000.0, 1.0f);
    assert(mixer != NULL);

    float buf[512 * 2];
    float left[512], right[512];

    assert(clackety_mixer_render_interleaved(mixer, buf, 512) == true);
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == true);

    clackety_settings_t s;
    clackety_settings_default(&s);
    s.volume = 1.0;
    s.variation = 0.0;
    s.stereo_width = 0.0;
    s.pitch_shift = 0.0;

    clackety_slice_t f_slice;
    assert(clackety_pack_slice(m_pack, 33, CLACKETY_PHASE_DOWN, &f_slice));
    assert(clackety_mixer_trigger(mixer, m_pack, 33, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_interleaved(mixer, buf, 256) == false);
    for (int i = 0; i < 256 && i < f_slice.count; i++) {
        float expected = m_pack->samples[f_slice.offset + i];
        if (fabsf(expected) < 0.85f) {
            assert(fabsf(buf[i * 2] - expected) < 1e-5f);
            assert(fabsf(buf[i * 2 + 1] - expected) < 1e-5f);
        }
    }

    clackety_mixer_stop_all(mixer);
    assert(clackety_mixer_render_planar(mixer, left, right, 64) == true);
    assert(clackety_mixer_trigger(mixer, m_pack, 33, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_planar(mixer, left, right, 256) == false);
    for (int i = 0; i < 256 && i < f_slice.count; i++) {
        float expected = m_pack->samples[f_slice.offset + i];
        if (fabsf(expected) < 0.85f) {
            assert(fabsf(left[i] - expected) < 1e-5f);
            assert(fabsf(right[i] - expected) < 1e-5f);
        }
    }

    clackety_mixer_stop_all(mixer);
    assert(clackety_mixer_render_planar(mixer, left, right, 64) == true);
    s.stereo_width = 0.6;
    assert(clackety_mixer_trigger(mixer, m_pack, 30, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == false);
    float pkL = 0.0f, pkR = 0.0f;
    for (int i = 0; i < 512; i++) {
        if (fabsf(left[i]) > pkL) pkL = fabsf(left[i]);
        if (fabsf(right[i]) > pkR) pkR = fabsf(right[i]);
    }
    assert(pkL > 0.05f && pkL > pkR);

    for (int i = 0; i < 80; i++) {
        clackety_mixer_trigger(mixer, m_pack, (uint16_t)(16 + (i % 20)), CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f);
    }
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == false);
    for (int i = 0; i < 512; i++) {
        assert(isfinite(left[i]) && fabsf(left[i]) < 0.99f);
        assert(isfinite(right[i]) && fabsf(right[i]) < 0.99f);
    }

    clackety_mixer_destroy(mixer);
    clackety_free_pack(m_pack);
    free(descs);
    printf("  [ok] packs (12 bundled + metadata) & mixer (planar/interleaved, panning, 80-voice limiter)\n");
}

static void test_engine_lifecycle(const char *sounds_dir) {
    char tmpdir[] = "/tmp/clackety-eng-XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);
    char custom_dir[512], cfg_path[512];
    snprintf(custom_dir, sizeof(custom_dir), "%s/packs", tmpdir);
    snprintf(cfg_path, sizeof(cfg_path), "%s/config.json", tmpdir);

    clackety_engine_opts_t opts = {0};
    opts.bundled_sounds_override = sounds_dir;
    opts.custom_sounds_override = custom_dir;
    opts.config_path_override = cfg_path;
    opts.disable_audio = true;
    opts.disable_input = true;
    opts.disable_hotkey = true;

    clackety_engine_t *e = clackety_engine_create(&opts);
    assert(e != NULL);

    clackety_status_t st;
    clackety_engine_get_status(e, &st);
    assert(st.is_first_launch == true);
    assert(strcmp(st.settings.pack_id, "ibm-model-m") == 0);
    assert(st.settings.is_enabled == true);

    assert(clackety_engine_select_pack(e, "cherry-mx-blue", false));
    clackety_engine_set_volume(e, 0.55);
    clackety_engine_set_pitch(e, 0.12);
    clackety_engine_set_enabled(e, false, false);
    clackety_engine_set_window_active(e, true);
    clackety_engine_inject_local_key(e, 33, CLACKETY_PHASE_DOWN);
    assert(clackety_engine_is_key_down_foreground(e, 33) == true);
    clackety_engine_inject_local_key(e, 33, CLACKETY_PHASE_UP);
    assert(clackety_engine_is_key_down_foreground(e, 33) == false);
    clackety_engine_destroy(e);

    e = clackety_engine_create(&opts);
    assert(e != NULL);
    clackety_engine_get_status(e, &st);
    assert(st.is_first_launch == false);
    assert(strcmp(st.settings.pack_id, "cherry-mx-blue") == 0);
    assert(fabs(st.settings.volume - 0.55) < 0.001);
    assert(fabs(st.settings.pitch_shift - 0.12) < 0.001);
    assert(st.settings.is_enabled == false);

    clackety_engine_reset_tuning(e);
    clackety_engine_get_status(e, &st);
    assert(fabs(st.settings.pitch_shift) < 0.001);
    assert(fabs(st.settings.variation - 0.25) < 0.001);

    /* trigger_key respects mute, play_modifiers, play_key_up, and counters */
    uint64_t clacks_before = st.session_clacks;
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == false); /* still muted */
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before);

    clackety_engine_set_enabled(e, true, false);
    clackety_engine_set_play_modifiers(e, false);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == false);
    assert(clackety_engine_trigger_key(e, 30, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    clackety_engine_set_play_modifiers(e, true);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    clackety_engine_set_play_keyup(e, false);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_UP) == false);
    clackety_engine_set_play_keyup(e, true);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_UP) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    assert(clackety_engine_remove_custom_pack(e, "ibm-model-m") == false);

    /* suppress() blocks global input without flipping is_enabled or writing config */
    clackety_engine_get_status(e, &st);
    assert(st.settings.is_enabled == true);
    clacks_before = st.session_clacks;

    clackety_engine_suppress(e, 200);
    assert(clackety_engine_is_suppressed(e) == true);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.settings.is_enabled == true);
    assert(st.session_clacks == clacks_before);

    clackety_engine_suppress(e, 0);
    assert(clackety_engine_is_suppressed(e) == false);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    clackety_engine_suppress(e, 60);
    assert(clackety_engine_is_suppressed(e) == true);
    usleep(90000);
    assert(clackety_engine_is_suppressed(e) == false);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    clackety_engine_destroy(e);

    /* Config without ignoredKeys should not emit the key */
    {
        FILE *cf = fopen(cfg_path, "rb");
        assert(cf != NULL);
        char cbuf[2048];
        size_t n = fread(cbuf, 1, sizeof(cbuf) - 1, cf);
        fclose(cf);
        cbuf[n] = '\0';
        assert(strstr(cbuf, "ignoredKeys") == NULL);
    }

    /* ignoredKeys parses 0..255, suppresses global input only, and round-trips on save */
    {
        FILE *cf = fopen(cfg_path, "wb");
        assert(cf != NULL);
        fputs("{\n"
              "  \"isEnabled\": true,\n"
              "  \"packID\": \"ibm-model-m\",\n"
              "  \"playModifiers\": true,\n"
              "  \"ignoredKeys\": [97, 100, -1, 300]\n"
              "}\n", cf);
        fclose(cf);
    }
    e = clackety_engine_create(&opts);
    assert(e != NULL);
    clackety_engine_get_status(e, &st);
    assert((st.settings.ignored_keys[97 >> 6] & (1ULL << (97 & 63))) != 0);
    assert((st.settings.ignored_keys[100 >> 6] & (1ULL << (100 & 63))) != 0);
    clacks_before = st.session_clacks;

    /* Global input ignores 97 but plays 30 */
    clackety_engine_inject_local_key(e, 97, CLACKETY_PHASE_DOWN);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    /* Explicit IPC trigger still plays ignored key 97 */
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    /* Save preserves ignoredKeys */
    clackety_engine_set_volume(e, 0.70);
    clackety_engine_destroy(e);
    {
        FILE *cf = fopen(cfg_path, "rb");
        assert(cf != NULL);
        char cbuf[2048];
        size_t n = fread(cbuf, 1, sizeof(cbuf) - 1, cf);
        fclose(cf);
        cbuf[n] = '\0';
        assert(strstr(cbuf, "\"ignoredKeys\": [97, 100]") != NULL);
    }

    unlink(cfg_path);
    rmdir(custom_dir);
    rmdir(tmpdir);
    printf("  [ok] engine lifecycle, suppress, ignoredKeys & foreground key tracking\n");
}

int main(int argc, char **argv) {
    const char *sounds = argc > 1 ? argv[1] : "Resources/Sounds";
    printf("Running Clackety core tests (%s)...\n", sounds);
    test_key_map_and_modifiers();
    test_wav_roundtrip();
    test_packs_and_mixer(sounds);
    test_engine_lifecycle(sounds);
    printf("All Clackety core tests passed.\n");
    return 0;
}
