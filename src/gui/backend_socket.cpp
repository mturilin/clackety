#ifdef __linux__

#include "backend.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <array>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace clackety {
namespace {

QString daemonSocketPath() {
    const char *rt = std::getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) return QString::fromLocal8Bit(rt) + "/clackety.sock";
    return QString("/tmp/clackety-%1.sock").arg(static_cast<unsigned>(::getuid()));
}

QByteArray sendCmd(const QString &cmd, bool *ok = nullptr) {
    if (ok) *ok = false;
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return {};

    struct timeval tv { 1, 0 };
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    QByteArray path = daemonSocketPath().toLocal8Bit();
    if (path.size() >= static_cast<int>(sizeof(addr.sun_path))) {
        ::close(fd);
        return {};
    }
    std::memcpy(addr.sun_path, path.constData(), static_cast<size_t>(path.size()));
    if (::connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return {};
    }

    QByteArray payload = (cmd + "\n").toUtf8();
    if (::write(fd, payload.constData(), static_cast<size_t>(payload.size())) < 0) {
        ::close(fd);
        return {};
    }

    QByteArray resp;
    char buf[4096];
    ssize_t n = 0;
    while ((n = ::read(fd, buf, sizeof(buf))) > 0) {
        resp.append(buf, static_cast<int>(n));
    }
    ::close(fd);
    if (ok) *ok = !resp.isEmpty();
    return resp;
}

QColor parseRGB(const QJsonArray &arr, QColor fallback) {
    if (arr.size() != 3) return fallback;
    return QColor::fromRgbF(
        static_cast<float>(arr[0].toDouble(fallback.redF())),
        static_cast<float>(arr[1].toDouble(fallback.greenF())),
        static_cast<float>(arr[2].toDouble(fallback.blueF())));
}

clackety_stem_style_t parseStem(const QString &s) {
    if (s == "bucklingSpring") return CLACKETY_STEM_BUCKLING_SPRING;
    if (s == "box") return CLACKETY_STEM_BOX;
    if (s == "topre") return CLACKETY_STEM_TOPRE;
    return CLACKETY_STEM_CHERRY_MX;
}

class SocketBackend final : public ClacketyBackend {
public:
    AppStatus status() override {
        AppStatus st;
        st.isDaemonMode = true;
        bool ok = false;
        QByteArray raw = sendCmd("status", &ok);
        st.connected = ok;
        if (!ok) return st;

        QJsonObject o = QJsonDocument::fromJson(raw).object();
        st.enabled = o.value("enabled").toBool(true);
        st.packID = o.value("packID").toString();
        st.packName = o.value("packName").toString("None");
        st.shortName = o.value("shortName").toString(st.packName);
        st.volume = o.value("volume").toInt(78);
        st.pitch = o.value("pitch").toInt(0);
        st.variation = o.value("variation").toInt(25);
        st.stereo = o.value("stereo").toInt(30);
        st.keyUpVolume = o.value("keyUpVolume").toInt(100);
        st.playKeyUp = o.value("playKeyUp").toBool(true);
        st.playModifiers = o.value("playModifiers").toBool(true);
        st.constantVolume = o.value("constantVolume").toBool(false);
        st.activeSink = o.value("activeSink").toString();
        st.sinkVolume = o.value("sinkVolume").toInt(-1);
        st.sinkMuted = o.value("sinkMuted").toBool(false);
        st.effectiveVolume = o.value("effectiveVolume").toInt(st.volume);
        st.effectiveGain = o.value("effectiveGain").toInt(0);
        st.backendName = o.value("backend").toString("pipewire");
        st.lastError = o.value("lastError").toString();
        st.keyboardCount = o.value("keyboards").toInt(0);
        st.permissionDenied = o.value("permissionDenied").toBool(false);
        st.inputRunning = (st.keyboardCount > 0 && !st.permissionDenied);
        st.sessionClacks = static_cast<uint64_t>(o.value("sessionClacks").toInteger(0));
        st.activitySeq = static_cast<uint64_t>(o.value("activitySeq").toInteger(0));
        lastInputRunning_ = st.inputRunning;
        return st;
    }

    std::vector<PackItem> packs() override {
        std::vector<PackItem> out;
        bool ok = false;
        QByteArray raw = sendCmd("list", &ok);
        if (!ok) return out;
        for (const QJsonValue &v : QJsonDocument::fromJson(raw).array()) {
            QJsonObject o = v.toObject();
            PackItem p;
            p.id = o.value("id").toString();
            p.name = o.value("name").toString();
            p.shortName = o.value("shortName").toString(p.name);
            p.subtitle = o.value("subtitle").toString();
            p.year = o.value("year").toString("REC");
            p.badge = o.value("badge").toString(o.value("custom").toBool() ? "Imported" : "Recorded");
            p.summary = o.value("summary").toString();
            p.stemStyle = parseStem(o.value("stemStyle").toString());
            p.accent = parseRGB(o.value("accentRGB").toArray(), p.accent);
            p.housing = parseRGB(o.value("housingRGB").toArray(), p.housing);
            p.isRetroIBM = o.value("isRetroIBM").toBool(false);
            p.isCustom = o.value("custom").toBool(false);
            p.isActive = o.value("active").toBool(false);
            out.push_back(std::move(p));
        }
        return out;
    }

    QString customPacksDir() const override {
        const char *xdg = std::getenv("XDG_DATA_HOME");
        if (xdg && xdg[0]) return QString::fromLocal8Bit(xdg) + "/clackety/soundpacks";
        return QDir::homePath() + "/.local/share/clackety/soundpacks";
    }

    bool isDaemonMode() const override { return true; }

    void setEnabled(bool enabled, bool) override { sendCmd(enabled ? "unmute" : "mute"); }
    void toggleEnabled(bool) override { sendCmd("toggle"); }
    void selectPack(const QString &packID) override { sendCmd("pack " + packID); }
    bool removeCustomPack(const QString &packID) override {
        bool ok = false;
        QByteArray r = sendCmd("remove " + packID, &ok);
        return ok && !r.contains("\"error\"");
    }
    void reloadPacks() override { sendCmd("reload"); }

    void setVolume(int pct) override { sendCmd(QString("volume %1").arg(pct)); }
    void setPitch(int pct) override { sendCmd(QString("pitch %1").arg(pct)); }
    void setVariation(int pct) override { sendCmd(QString("variation %1").arg(pct)); }
    void setStereo(int pct) override { sendCmd(QString("stereo %1").arg(pct)); }
    void setKeyUpVolume(int pct) override { sendCmd(QString("keyup-volume %1").arg(pct)); }
    void setPlayKeyUp(bool on) override { sendCmd(on ? "keyup on" : "keyup off"); }
    void setPlayModifiers(bool on) override { sendCmd(on ? "modifiers on" : "modifiers off"); }
    void setConstantVolume(bool on) override { sendCmd(on ? "constant-volume on" : "constant-volume off"); }
    void setMuteSecure(bool) override {}
    void setGlobalShortcut(bool) override {}
    void resetTuning() override { sendCmd("reset"); }

    void previewKey(uint16_t evdevCode, bool down) override {
        sendCmd(QString("key %1 %2").arg(evdevCode).arg(down ? "down" : "up"));
    }
    void playDemo() override { sendCmd("test"); }
    void injectLocalKey(uint16_t evdevCode, bool down) override {
        if (evdevCode < fgPressed_.size()) fgPressed_[evdevCode] = down;
        if (!lastInputRunning_) previewKey(evdevCode, down);
    }

    void tick() override {}
    void setWindowActive(bool active) override {
        if (!active) fgPressed_.fill(false);
    }
    bool isKeyDownForeground(uint16_t evdevCode) override {
        return evdevCode < fgPressed_.size() ? fgPressed_[evdevCode] : false;
    }

    void startDaemon() override {
        if (QProcess::execute("systemctl", { "--user", "start", "clackety.service" }) != 0) {
            QProcess::startDetached("clacketyd", {});
        }
    }

private:
    bool lastInputRunning_ = false;
    std::array<bool, 256> fgPressed_ {};
};

} // namespace

bool isLinuxDaemonRunning() {
    struct stat st {};
    QByteArray path = daemonSocketPath().toLocal8Bit();
    if (::stat(path.constData(), &st) != 0 || !S_ISSOCK(st.st_mode)) return false;
    bool ok = false;
    (void)sendCmd("status", &ok);
    return ok;
}

ClacketyBackend *createSocketBackend() {
    return new SocketBackend();
}

} // namespace clackety

#endif /* __linux__ */
