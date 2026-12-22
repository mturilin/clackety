#include "../core/clackety_core.h"
#include "../platform/platform.h"
#include "backend.h"
#include "main_window.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSlider>
#include <QTemporaryDir>
#include <QTextEdit>

#include <cstdio>
#include <cstring>
#include <memory>

namespace {

int mapNativeKeyToEvdev(const QKeyEvent *ev) {
#ifdef __APPLE__
    return clackety_macos_vk_to_evdev(static_cast<uint16_t>(ev->nativeVirtualKey()));
#else
    quint32 sc = ev->nativeScanCode();
    return sc >= 8 ? static_cast<int>(sc - 8) : -1;
#endif
}

bool isTextInputWidget(QWidget *w) {
    return qobject_cast<QLineEdit *>(w) != nullptr ||
           qobject_cast<QTextEdit *>(w) != nullptr ||
           qobject_cast<QPlainTextEdit *>(w) != nullptr ||
           qobject_cast<QAbstractSpinBox *>(w) != nullptr ||
           qobject_cast<QComboBox *>(w) != nullptr;
}

class AppEventFilter final : public QObject {
public:
    AppEventFilter(clackety::ClacketyWindow *win, clackety::ClacketyBackend *backend, bool startInTray)
        : win_(win), backend_(backend), startInTray_(startInTray) {
        bootTimer_.start();
    }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override {
        if (ev->type() == QEvent::ApplicationActivate && win_) {
            if (!(startInTray_ && bootTimer_.elapsed() < 700) &&
                !win_->isVisible() && !win_->recentlyHidden() && !win_->isTrayMenuOpen() &&
                QApplication::activeModalWidget() == nullptr) {
                win_->showAndFocus();
            }
            return false;
        }

        if ((ev->type() == QEvent::KeyPress || ev->type() == QEvent::KeyRelease) &&
            win_ && win_->isActiveWindow() && QApplication::activeModalWidget() == nullptr) {
            auto *ke = static_cast<QKeyEvent *>(ev);
            QWidget *fw = QApplication::focusWidget();
            if (isTextInputWidget(fw)) return false;

            const Qt::KeyboardModifiers mods = ke->modifiers();
            const bool hasShortcutMod = mods.testFlag(Qt::ControlModifier) || mods.testFlag(Qt::MetaModifier);
            if (hasShortcutMod) return false;

            const int key = ke->key();
            if (key == Qt::Key_Escape) {
                if (ev->type() == QEvent::KeyPress) win_->close();
                return true;
            }
            if (key == Qt::Key_Tab || key == Qt::Key_Backtab) return false;
            if (qobject_cast<QSlider *>(fw) != nullptr &&
                (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down)) {
                return false;
            }

            int evdev = mapNativeKeyToEvdev(ke);
            if (evdev >= 0 && !ke->isAutoRepeat()) {
                backend_->injectLocalKey(static_cast<uint16_t>(evdev), ev->type() == QEvent::KeyPress);
            }
            // Swallow bare keyPress so macOS never plays NSBeep() while auditioning inside the open window.
            if (ev->type() == QEvent::KeyPress) return true;
        }
        return QObject::eventFilter(obj, ev);
    }

private:
    clackety::ClacketyWindow *win_;
    clackety::ClacketyBackend *backend_;
    bool startInTray_;
    QElapsedTimer bootTimer_;
};

int runImportPackCLI(const QString &sourcePath) {
    QString importer = clackety::findImporterScript();
    if (importer.isEmpty()) {
        std::fprintf(stderr, "error: could not locate clackety-import.py\n");
        return 1;
    }
    char bundled[512] = {0}, custom[512] = {0}, cfg[512] = {0};
    clackety_platform_resolve_paths(bundled, sizeof(bundled), custom, sizeof(custom), cfg, sizeof(cfg));

    QProcess proc;
    proc.setProcessChannelMode(QProcess::ForwardedChannels);
    proc.start("python3", { importer, sourcePath, QString::fromUtf8(custom) });
    if (!proc.waitForFinished(-1)) {
        std::fprintf(stderr, "error: failed to run python3\n");
        return 1;
    }
    return proc.exitCode();
}

int runSnapshotUI(const QString &outDir, const QString &customDirArg, const QString &packArg) {
    QDir().mkpath(outDir);
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        std::fprintf(stderr, "error: failed to create temporary directory\n");
        return 1;
    }

    QString bundled;
    const QString appDir = QCoreApplication::applicationDirPath();
    for (const QString &cand : { appDir + "/../Resources/Sounds", QString("Resources/Sounds"),
                                 QString("/usr/share/clackety/sounds") }) {
        if (QFileInfo::exists(cand)) { bundled = cand; break; }
    }
    if (bundled.isEmpty()) {
        std::fprintf(stderr, "error: could not locate bundled Sounds directory\n");
        return 1;
    }

    QString emptyCustom = tmp.path() + "/packs";
    QDir().mkpath(emptyCustom);

    clackety::InProcOptions opts;
    opts.bundledSoundsOverride = bundled;
    opts.customSoundsOverride = customDirArg.isEmpty() ? emptyCustom : customDirArg;
    opts.configPathOverride = tmp.path() + "/config.json";
    opts.disableAudio = true;
    opts.disableInput = true;
    opts.disableHotkey = true;

    std::unique_ptr<clackety::ClacketyBackend> backend(clackety::createInProcBackend(opts));
    if (!packArg.isEmpty()) backend->selectPack(packArg);
    clackety::ClacketyWindow win(backend.get(), false);
    win.setAttribute(Qt::WA_DontShowOnScreen, true);
    win.show();
    QApplication::processEvents();

    auto capture = [&](bool dark, int tab, const QString &file) {
        win.setForcedDarkMode(dark);
        win.selectTab(tab);
        QApplication::processEvents();
        QApplication::processEvents();
        std::printf("  %s: %dx%d\n", file.toUtf8().constData(), win.width(), win.height());
        QPixmap pm(win.size() * 2);
        pm.setDevicePixelRatio(2.0);
        pm.fill(Qt::transparent);
        win.render(&pm);
        pm.save(outDir + "/" + file);
    };

    capture(false, 0, "switches-light.png");
    capture(true, 0, "switches-dark.png");
    capture(false, 1, "tune-light.png");
    capture(true, 1, "tune-dark.png");
    /* Verify hide/show + tab round-trip never collapses layout height */
    win.hideToTray();
    QApplication::processEvents();
    win.showAndFocus();
    capture(false, 0, "switches-after-reopen.png");
    win.close();
    std::printf("Saved snapshots to %s\n", outDir.toUtf8().constData());
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    bool startInTray = false;
    QString importPath;
    QString snapshotDir;
    QString snapshotCustomDir;
    QString snapshotPack;

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-v") == 0) {
            std::printf("Clackety %s\n", CLACKETY_VERSION);
            return 0;
        } else if (std::strcmp(argv[i], "--tray") == 0) {
            startInTray = true;
        } else if (std::strcmp(argv[i], "--import-pack") == 0 && i + 1 < argc) {
            importPath = QString::fromLocal8Bit(argv[++i]);
        } else if (std::strcmp(argv[i], "--snapshot-ui") == 0 && i + 1 < argc) {
            snapshotDir = QString::fromLocal8Bit(argv[++i]);
        } else if (std::strcmp(argv[i], "--snapshot-custom-dir") == 0 && i + 1 < argc) {
            snapshotCustomDir = QString::fromLocal8Bit(argv[++i]);
        } else if (std::strcmp(argv[i], "--snapshot-pack") == 0 && i + 1 < argc) {
            snapshotPack = QString::fromLocal8Bit(argv[++i]);
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName("Clackety");
    app.setOrganizationName("Clackety");
    app.setApplicationVersion(QStringLiteral(CLACKETY_VERSION));
    app.setQuitOnLastWindowClosed(false);

    if (!importPath.isEmpty()) {
        return runImportPackCLI(importPath);
    }
    if (!snapshotDir.isEmpty()) {
        return runSnapshotUI(snapshotDir, snapshotCustomDir, snapshotPack);
    }

    std::unique_ptr<clackety::ClacketyBackend> backend;
#ifdef __linux__
    if (clackety::isLinuxDaemonRunning()) {
        backend.reset(clackety::createSocketBackend());
    } else {
        backend.reset(clackety::createInProcBackend({}));
    }
#else
    backend.reset(clackety::createInProcBackend({}));
#endif

    clackety::ClacketyWindow win(backend.get(), true);
    AppEventFilter filter(&win, backend.get(), startInTray);
    app.installEventFilter(&filter);

    if (!startInTray) {
        win.showAndFocus();
    }
    return app.exec();
}
