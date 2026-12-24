#pragma once

#include "../core/clackety_core.h"

#include <QColor>
#include <QString>
#include <cstdint>
#include <vector>

namespace clackety {

struct PackItem {
    QString id;
    QString name;
    QString shortName;
    QString subtitle;
    QString year;
    QString badge;
    QString summary;
    clackety_stem_style_t stemStyle = CLACKETY_STEM_CHERRY_MX;
    QColor accent = QColor::fromRgbF(0.24, 0.56, 0.86);
    QColor housing = QColor::fromRgbF(0.22, 0.23, 0.26);
    bool isRetroIBM = false;
    bool isCustom = false;
    bool isActive = false;

    static PackItem fallback() {
        PackItem p;
        p.id = "ibm-model-m";
        p.name = "IBM Model M";
        p.shortName = "Model M";
        p.subtitle = "Buckling Spring · 70g";
        p.year = "1986";
        p.badge = "Classic";
        p.summary = "Real per-key IBM Model M Space Saver recording.";
        p.stemStyle = CLACKETY_STEM_BUCKLING_SPRING;
        p.accent = QColor::fromRgbF(0.23, 0.44, 0.67);
        p.housing = QColor::fromRgbF(0.84, 0.81, 0.74);
        p.isRetroIBM = true;
        return p;
    }
};

struct AppStatus {
    bool connected = true;
    bool isDaemonMode = false;
    bool enabled = true;
    QString packID;
    QString packName = "IBM Model M";
    QString shortName = "Model M";
    int volume = 78;
    int pitch = 0;
    int variation = 25;
    int stereo = 30;
    int keyUpVolume = 100;
    bool playKeyUp = true;
    bool playModifiers = true;
    bool constantVolume = false;
    QString activeSink;
    int sinkVolume = -1;
    bool sinkMuted = false;
    int effectiveVolume = 78;
    int effectiveGain = 0;
    bool muteInSecureInput = true;
    bool globalShortcutEnabled = true;
    QString backendName;
    QString lastError;
    int keyboardCount = 0;
    bool inputRunning = false;
    bool permissionDenied = false;
    bool secureInputActive = false;
    bool isFirstLaunch = false;
    uint64_t sessionClacks = 0;
    uint64_t activitySeq = 0;
};

class ClacketyBackend {
public:
    virtual ~ClacketyBackend() = default;

    virtual AppStatus status() = 0;
    virtual std::vector<PackItem> packs() = 0;
    virtual QString customPacksDir() const = 0;
    virtual bool isDaemonMode() const = 0;

    virtual void setEnabled(bool enabled, bool preview) = 0;
    virtual void toggleEnabled(bool preview) = 0;
    virtual void selectPack(const QString &packID) = 0;
    virtual bool removeCustomPack(const QString &packID) = 0;
    virtual void reloadPacks() = 0;

    virtual void setVolume(int pct) = 0;
    virtual void setPitch(int pct) = 0;
    virtual void setVariation(int pct) = 0;
    virtual void setStereo(int pct) = 0;
    virtual void setKeyUpVolume(int pct) = 0;
    virtual void setPlayKeyUp(bool on) = 0;
    virtual void setPlayModifiers(bool on) = 0;
    virtual void setConstantVolume(bool on) { (void)on; }
    virtual void setMuteSecure(bool on) = 0;
    virtual void setGlobalShortcut(bool on) = 0;
    virtual void resetTuning() = 0;

    virtual void previewKey(uint16_t evdevCode, bool down) = 0;
    virtual void playDemo() = 0;
    virtual void injectLocalKey(uint16_t evdevCode, bool down) = 0;

    virtual void tick() = 0;
    virtual void setWindowActive(bool active) = 0;
    virtual bool isKeyDownForeground(uint16_t evdevCode) = 0;

    virtual void startDaemon() {}
};

struct InProcOptions {
    QString bundledSoundsOverride;
    QString customSoundsOverride;
    QString configPathOverride;
    bool disableAudio = false;
    bool disableInput = false;
    bool disableHotkey = false;
};

ClacketyBackend *createInProcBackend(const InProcOptions &opts);
#ifdef __linux__
bool isLinuxDaemonRunning();
ClacketyBackend *createSocketBackend();
#endif

} // namespace clackety
