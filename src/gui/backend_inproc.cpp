#include "backend.h"
#include "../engine/engine.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace clackety {
namespace {

class InProcBackend final : public ClacketyBackend {
public:
    explicit InProcBackend(const InProcOptions &opts) {
        QByteArray bundled = opts.bundledSoundsOverride.toUtf8();
        QByteArray custom = opts.customSoundsOverride.toUtf8();
        QByteArray cfg = opts.configPathOverride.toUtf8();

        clackety_engine_opts_t eo {};
        if (!bundled.isEmpty()) eo.bundled_sounds_override = bundled.constData();
        if (!custom.isEmpty()) eo.custom_sounds_override = custom.constData();
        if (!cfg.isEmpty()) eo.config_path_override = cfg.constData();
        eo.disable_audio = opts.disableAudio;
        eo.disable_input = opts.disableInput;
        eo.disable_hotkey = opts.disableHotkey;
        engine_ = clackety_engine_create(&eo);
    }

    ~InProcBackend() override {
        if (engine_) clackety_engine_destroy(engine_);
    }

    AppStatus status() override {
        AppStatus out;
        out.connected = (engine_ != nullptr);
        out.isDaemonMode = false;
        if (!engine_) return out;

        clackety_status_t st {};
        clackety_engine_get_status(engine_, &st);
        out.enabled = st.settings.is_enabled;
        out.packID = QString::fromUtf8(st.settings.pack_id);
        out.packName = QString::fromUtf8(st.active_pack_name);
        out.shortName = QString::fromUtf8(st.active_pack_short);
        out.volume = static_cast<int>(std::llround(st.settings.volume * 100.0));
        out.pitch = static_cast<int>(std::llround(st.settings.pitch_shift * 100.0));
        out.variation = static_cast<int>(std::llround(st.settings.variation * 100.0));
        out.stereo = static_cast<int>(std::llround(st.settings.stereo_width * 100.0));
        out.keyUpVolume = static_cast<int>(std::llround(st.settings.key_up_volume * 100.0));
        out.playKeyUp = st.settings.play_key_up;
        out.playModifiers = st.settings.play_modifiers;
        out.constantVolume = st.settings.constant_volume;
        out.activeSink = QString::fromUtf8(st.active_sink);
        out.sinkVolume = st.sink_known ? static_cast<int>(std::llround(static_cast<double>(st.sink_linear) * 100.0)) : -1;
        out.sinkMuted = st.sink_muted;
        out.effectiveVolume = static_cast<int>(std::llround(st.effective_target_volume * 100.0));
        out.effectiveGain = static_cast<int>(std::llround(static_cast<double>(st.effective_gain) * 100.0));
        out.muteInSecureInput = st.settings.mute_in_secure_input;
        out.globalShortcutEnabled = st.settings.global_shortcut_enabled;
        out.backendName = QString::fromUtf8(st.backend_name);
        out.lastError = QString::fromUtf8(st.last_error);
        out.keyboardCount = st.keyboard_count;
        out.inputRunning = st.input_running;
        out.permissionDenied = st.permission_denied;
        out.secureInputActive = st.secure_input_active;
        out.isFirstLaunch = st.is_first_launch;
        out.sessionClacks = st.session_clacks;
        out.activitySeq = st.activity_seq;
        return out;
    }

    std::vector<PackItem> packs() override {
        std::vector<PackItem> list;
        if (!engine_) return list;

        clackety_status_t st {};
        clackety_engine_get_status(engine_, &st);
        clackety_pack_desc_t *raw = nullptr;
        size_t n = clackety_engine_copy_packs(engine_, &raw);
        list.reserve(n);
        for (size_t i = 0; i < n; i++) {
            const auto &d = raw[i];
            PackItem p;
            p.id = QString::fromUtf8(d.id);
            p.name = QString::fromUtf8(d.name);
            p.shortName = QString::fromUtf8(d.short_name);
            p.subtitle = QString::fromUtf8(d.subtitle);
            p.year = QString::fromUtf8(d.year);
            p.badge = QString::fromUtf8(d.badge);
            p.summary = QString::fromUtf8(d.summary);
            p.stemStyle = d.stem_style;
            p.accent = QColor::fromRgbF(d.accent_rgb[0], d.accent_rgb[1], d.accent_rgb[2]);
            p.housing = QColor::fromRgbF(d.housing_rgb[0], d.housing_rgb[1], d.housing_rgb[2]);
            p.isRetroIBM = d.is_retro_ibm;
            p.isCustom = d.is_custom;
            p.isActive = (std::strcmp(st.settings.pack_id, d.id) == 0);
            list.push_back(std::move(p));
        }
        std::free(raw);
        return list;
    }

    QString customPacksDir() const override {
        return engine_ ? QString::fromUtf8(clackety_engine_custom_dir(engine_)) : QString();
    }

    bool isDaemonMode() const override { return false; }

    void setEnabled(bool enabled, bool preview) override {
        clackety_engine_set_enabled(engine_, enabled, preview);
    }
    void toggleEnabled(bool preview) override {
        clackety_engine_toggle_enabled(engine_, preview);
    }
    void selectPack(const QString &packID) override {
        QByteArray b = packID.toUtf8();
        clackety_engine_select_pack(engine_, b.constData(), true);
    }
    bool removeCustomPack(const QString &packID) override {
        QByteArray b = packID.toUtf8();
        return clackety_engine_remove_custom_pack(engine_, b.constData());
    }
    void reloadPacks() override { clackety_engine_reload_packs(engine_); }

    void setVolume(int pct) override { clackety_engine_set_volume(engine_, pct / 100.0); }
    void setPitch(int pct) override { clackety_engine_set_pitch(engine_, pct / 100.0); }
    void setVariation(int pct) override { clackety_engine_set_variation(engine_, pct / 100.0); }
    void setStereo(int pct) override { clackety_engine_set_stereo(engine_, pct / 100.0); }
    void setKeyUpVolume(int pct) override { clackety_engine_set_keyup_volume(engine_, pct / 100.0); }
    void setPlayKeyUp(bool on) override { clackety_engine_set_play_keyup(engine_, on); }
    void setPlayModifiers(bool on) override { clackety_engine_set_play_modifiers(engine_, on); }
    void setConstantVolume(bool on) override { clackety_engine_set_constant_volume(engine_, on); }
    void setMuteSecure(bool on) override { clackety_engine_set_mute_secure(engine_, on); }
    void setGlobalShortcut(bool on) override { clackety_engine_set_global_shortcut(engine_, on); }
    void resetTuning() override { clackety_engine_reset_tuning(engine_); }

    void previewKey(uint16_t evdevCode, bool down) override {
        clackety_engine_preview_key(engine_, evdevCode, down ? CLACKETY_PHASE_DOWN : CLACKETY_PHASE_UP, 0.0, 1.0f);
    }
    void playDemo() override { clackety_engine_play_demo(engine_); }
    void injectLocalKey(uint16_t evdevCode, bool down) override {
        clackety_engine_inject_local_key(engine_, evdevCode, down ? CLACKETY_PHASE_DOWN : CLACKETY_PHASE_UP);
    }

    void tick() override { clackety_engine_tick(engine_); }
    void setWindowActive(bool active) override { clackety_engine_set_window_active(engine_, active); }
    bool isKeyDownForeground(uint16_t evdevCode) override {
        return clackety_engine_is_key_down_foreground(engine_, evdevCode);
    }

private:
    clackety_engine_t *engine_ = nullptr;
};

} // namespace

ClacketyBackend *createInProcBackend(const InProcOptions &opts) {
    return new InProcBackend(opts);
}

} // namespace clackety
