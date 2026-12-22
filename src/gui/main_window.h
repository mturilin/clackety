#pragma once

#include "../platform/platform.h"
#include "backend.h"
#include "widgets.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardPaths>
#include <QStyleHints>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <optional>
#include <tuple>
#include <vector>

namespace clackety {

inline QString findImporterScript() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + "/../Resources/clackety-import.py",
        appDir + "/clackety-import.py",
        appDir + "/../bin/clackety-import.py",
        appDir + "/../share/clackety/clackety-import.py",
        "/usr/share/clackety/clackety-import.py",
        "/usr/local/share/clackety/clackety-import.py",
        "bin/clackety-import.py"
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) return c;
    }
    return {};
}

class ClacketyWindow final : public QWidget {
public:
    ClacketyWindow(ClacketyBackend *backend, bool enableTray, QWidget *parent = nullptr)
        : QWidget(parent), backend_(backend), enableTray_(enableTray) {
        setWindowTitle("Clackety");
        setWindowIcon(makeTrayIcon(true, false, false));
        setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
        setAutoFillBackground(true);
        lastHideTimer_.start();

        buildUI();
        if (enableTray_) setupTray();
        applyTheme();
        refreshAll();
        selectTab(0);

        statusTimer_ = new QTimer(this);
        statusTimer_->setTimerType(Qt::CoarseTimer);
        statusTimer_->setInterval(2000);
        connect(statusTimer_, &QTimer::timeout, this, [this]() {
            backend_->tick();
            refreshStatus(false);
        });
        statusTimer_->start();

        fgKeyTimer_ = new QTimer(this);
        fgKeyTimer_->setInterval(28);
        connect(fgKeyTimer_, &QTimer::timeout, this, [this]() { syncForegroundKeys(); });

        demoResetTimer_ = new QTimer(this);
        demoResetTimer_->setSingleShot(true);
        connect(demoResetTimer_, &QTimer::timeout, this, [this]() {
            demoRunning_ = false;
            updateDemoButton();
        });

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this]() {
            if (!forcedDark_.has_value()) applyTheme();
        });
#endif

        auto *closeSc = new QShortcut(QKeySequence::Close, this);
        connect(closeSc, &QShortcut::activated, this, [this]() { close(); });
        auto *quitSc = new QShortcut(QKeySequence::Quit, this);
        connect(quitSc, &QShortcut::activated, this, [this]() { requestQuit(); });
    }

    void toggleVisible() {
        if (isVisible() && !isMinimized() && isActiveWindow()) {
            hideToTray();
        } else {
            showAndFocus();
        }
    }

    void showAndFocus() {
        refreshAll();
        updateWindowHeight();
        if (!positionedOnce_) {
            positionWindow();
            positionedOnce_ = true;
        }
        show();
        raise();
        activateWindow();
        backend_->setWindowActive(true);
        updateTimers();
    }

    void hideToTray() {
        lastHideTimer_.restart();
        backend_->setWindowActive(false);
        for (auto *k : keycaps_) k->setExternallyPressed(false);
        hide();
        updateTimers();
    }

    bool recentlyHidden() const { return lastHideTimer_.elapsed() < 450; }
    bool isTrayMenuOpen() const { return trayMenu_ && trayMenu_->isVisible(); }

    void setForcedDarkMode(std::optional<bool> dark) {
        forcedDark_ = dark;
        applyTheme();
    }

    void selectTab(int index) {
        tabBar_->setIndex(index);
        switchesPage_->setVisible(index == 0);
        tunePage_->setVisible(index == 1);
        if (index == 1) refreshLaunchAtLogin();
        updateWindowHeight();
        updateTimers();
    }

    void updateWindowHeight() {
        if (switchesPage_) {
            switchesPage_->updateGeometry();
            if (switchesPage_->layout()) switchesPage_->layout()->invalidate();
        }
        if (tunePage_) {
            tunePage_->updateGeometry();
            if (tunePage_->layout()) tunePage_->layout()->invalidate();
        }
        if (layout()) {
            layout()->invalidate();
            layout()->activate();
        }
    }

    void requestQuit() {
        quitting_ = true;
        if (tray_) tray_->hide();
        QApplication::quit();
    }

protected:
    void closeEvent(QCloseEvent *e) override {
        if (tray_ && tray_->isVisible() && !quitting_) {
            hideToTray();
            e->ignore();
        } else {
            e->accept();
        }
    }

    void changeEvent(QEvent *e) override {
        if (e->type() == QEvent::ActivationChange || e->type() == QEvent::WindowStateChange) {
            bool act = isVisible() && isActiveWindow();
            backend_->setWindowActive(act);
            if (!act) {
                for (auto *k : keycaps_) k->setExternallyPressed(false);
            }
            updateTimers();
        } else if ((e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) &&
                   !forcedDark_.has_value()) {
            if (!applyingTheme_) applyTheme();
        }
        QWidget::changeEvent(e);
    }

private:
    void updateTimers() {
        if (!statusTimer_ || !fgKeyTimer_) return;
        const bool vis = isVisible() && !isMinimized();
        const bool act = vis && isActiveWindow();
        const int wantMs = act ? 350 : (vis ? 1200 : 2000);
        if (statusTimer_->interval() != wantMs) statusTimer_->setInterval(wantMs);
        const bool wantFg = act && switchesPage_ && switchesPage_->isVisible();
        if (wantFg && !fgKeyTimer_->isActive()) fgKeyTimer_->start();
        else if (!wantFg && fgKeyTimer_->isActive()) fgKeyTimer_->stop();
    }

    static void setLabelIfChanged(QLabel *lbl, const QString &text) {
        if (lbl && lbl->text() != text) lbl->setText(text);
    }

    void refreshLaunchAtLogin() {
#ifdef __APPLE__
        if (!loginSwitch_ || !loginSubLabel_) return;
        const bool supported = clackety_platform_supports_launch_at_login();
        loginSwitch_->setEnabled(supported);
        loginSwitch_->setChecked(supported && clackety_platform_is_launch_at_login(), false);
        if (loginError_.isEmpty()) {
            setLabelIfChanged(loginSubLabel_, supported
                                                  ? "Start quietly in the menu bar"
                                                  : "Available when running Clackety.app");
        }
#endif
    }

    bool detectDark() const {
        if (forcedDark_.has_value()) return *forcedDark_;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        auto cs = QGuiApplication::styleHints()->colorScheme();
        if (cs == Qt::ColorScheme::Dark) return true;
        if (cs == Qt::ColorScheme::Light) return false;
#endif
        return QApplication::palette().color(QPalette::Window).lightness() < 128;
    }

    void positionWindow() {
        QScreen *scr = QGuiApplication::primaryScreen();
        if (!scr) return;
        QRect avail = scr->availableGeometry();
#ifdef __APPLE__
        // Anchor cleanly near the menu bar if tray icon geometry is known, otherwise upper-right.
        QRect tg = (tray_ && tray_->isVisible()) ? tray_->geometry() : QRect();
        int x = avail.right() - width() - 18;
        int y = avail.top() + 10;
        if (tg.isValid() && tg.width() > 0) {
            x = std::clamp(tg.center().x() - width() / 2, avail.left() + 10, avail.right() - width() - 10);
            y = std::max(avail.top() + 6, tg.bottom() + 6);
        }
        move(x, y);
#else
        move(avail.center().x() - width() / 2, avail.center().y() - height() / 2);
#endif
    }

    QFrame *makeDivider() {
        auto *d = new QFrame();
        d->setFrameShape(QFrame::NoFrame);
        d->setFixedHeight(1);
        d->setAutoFillBackground(true);
        dividers_.push_back(d);
        return d;
    }

    RoundedCardFrame *buildVolumeBar(SpeakerIconButton **iconOut, AccentSlider **sliderOut, QLabel **pctOut) {
        auto *bar = new RoundedCardFrame(9.0);
        bar->setFixedHeight(32);
        bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        groupFrames_.push_back(bar);
        auto *lay = new QHBoxLayout(bar);
        lay->setContentsMargins(10, 6, 10, 6);
        lay->setSpacing(8);

        auto *icon = new SpeakerIconButton();
        icon->setOnClick([this]() {
            backend_->toggleEnabled(true);
            refreshStatus();
        });
        auto *sl = new AccentSlider();
        sl->setRange(0, 100);
        auto *pct = new QLabel("78%");
        pct->setFont(uiFont(11, QFont::Medium, true));
        pct->setFixedWidth(36);
        pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        secondaryLabels_.push_back(pct);

        connect(sl, &QSlider::valueChanged, this, [this](int v) {
            if (syncing_) return;
            backend_->setVolume(v);
            syncVolumeControls(v, status_.enabled);
        });
        connect(sl, &QSlider::sliderReleased, this, [this]() {
            previewSingleKey();
        });

        lay->addWidget(icon);
        lay->addWidget(sl, 1);
        lay->addWidget(pct);
        *iconOut = icon;
        *sliderOut = sl;
        *pctOut = pct;
        return bar;
    }

    void buildUI() {
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(16, 14, 16, 12);
        root->setSpacing(10);
        root->setSizeConstraint(QLayout::SetFixedSize);

        // Header
        auto *headerHost = new QWidget();
        headerHost->setFixedWidth(356);
        auto *header = new QHBoxLayout(headerHost);
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(10);
        header->addWidget(new HeaderEmblemWidget());

        auto *titleBox = new QVBoxLayout();
        titleBox->setSpacing(1);
        auto *nameRow = new QHBoxLayout();
        nameRow->setContentsMargins(0, 0, 0, 0);
        nameRow->setSpacing(6);
        auto *title = new QLabel("Clackety");
        title->setFont(uiFont(15, QFont::Bold));
        primaryLabels_.push_back(title);
        auto *verLabel = new QLabel("v" + QCoreApplication::applicationVersion());
        verLabel->setFont(uiFont(10, QFont::Medium, true));
        verLabel->setContentsMargins(0, 0, 0, 1);
        tertiaryLabels_.push_back(verLabel);
        nameRow->addWidget(title);
        nameRow->addWidget(verLabel, 0, Qt::AlignBottom);
        nameRow->addStretch();

        auto *subRow = new QHBoxLayout();
        subRow->setContentsMargins(0, 0, 0, 0);
        subRow->setSpacing(4);
        statusDot_ = new StatusDotWidget();
        statusLabel_ = new QLabel("Active");
        statusLabel_->setFont(uiFont(11, QFont::Medium));
        secondaryLabels_.push_back(statusLabel_);
        subRow->addWidget(statusDot_);
        subRow->addWidget(statusLabel_, 1);

        titleBox->addLayout(nameRow);
        titleBox->addLayout(subRow);
        header->addLayout(titleBox, 1);

        enableSwitch_ = new ToggleSwitchWidget(38, 22);
        enableSwitch_->setOnToggled([this](bool on) {
            backend_->setEnabled(on, true);
            refreshStatus();
        });
        header->addWidget(enableSwitch_);
        root->addWidget(headerHost);

        // Permission / daemon banner
        bannerFrame_ = new RoundedCardFrame(10.0);
        bannerFrame_->setFixedWidth(356);
        auto *bLay = new QVBoxLayout(bannerFrame_);
        bLay->setContentsMargins(10, 9, 10, 9);
        bLay->setSpacing(6);
        bannerTitle_ = new QLabel("Enable Input Monitoring");
        bannerTitle_->setFont(uiFont(12, QFont::DemiBold));
        primaryLabels_.push_back(bannerTitle_);
        bannerBody_ = new QLabel();
        bannerBody_->setFont(uiFont(10));
        bannerBody_->setWordWrap(true);
        secondaryLabels_.push_back(bannerBody_);
        bLay->addWidget(bannerTitle_);
        bLay->addWidget(bannerBody_);

        auto *bBtns = new QHBoxLayout();
        bBtns->setSpacing(6);
        bannerPrimaryBtn_ = new PillButton("Grant Access");
        bannerSecondaryBtn_ = new PillButton("Relaunch");
        bannerSecondaryBtn_->hide();
        bannerRefreshBtn_ = new PillButton("↻");
        bannerRefreshBtn_->setToolTip("Re-check permission");
        bannerPrimaryBtn_->setOnClick([this]() { onBannerPrimary(); });
        bannerSecondaryBtn_->setOnClick([this]() { onBannerSecondary(); });
        bannerRefreshBtn_->setOnClick([this]() {
            backend_->tick();
            refreshAll();
        });
        bBtns->addWidget(bannerPrimaryBtn_);
        bBtns->addWidget(bannerSecondaryBtn_);
        bBtns->addStretch();
        bBtns->addWidget(bannerRefreshBtn_);
        bLay->addLayout(bBtns);
        bannerFrame_->hide();
        root->addWidget(bannerFrame_);

        // Audio / import error banner
        errorFrame_ = new RoundedCardFrame(8.0);
        errorFrame_->setFixedWidth(356);
        auto *eLay = new QHBoxLayout(errorFrame_);
        eLay->setContentsMargins(9, 7, 9, 7);
        errorLabel_ = new QLabel();
        errorLabel_->setFont(uiFont(10));
        errorLabel_->setWordWrap(true);
        secondaryLabels_.push_back(errorLabel_);
        eLay->addWidget(errorLabel_);
        errorFrame_->hide();
        root->addWidget(errorFrame_);

        // Segmented tab bar
        tabBar_ = new SegmentedTabBar("Switches", "Tune");
        tabBar_->setFixedWidth(356);
        tabBar_->setOnChanged([this](int idx) { selectTab(idx); });
        root->addWidget(tabBar_);

        switchesPage_ = buildSwitchesPage();
        tunePage_ = buildTunePage();
        tunePage_->hide();
        root->addWidget(switchesPage_);
        root->addWidget(tunePage_);

        root->addWidget(makeDivider());

        // Footer
        auto *footerHost = new QWidget();
        footerHost->setFixedWidth(356);
        auto *footer = new QHBoxLayout(footerHost);
        footer->setContentsMargins(0, 0, 0, 0);
        footer->setSpacing(6);
        footerLeft_ = new QLabel();
        footerLeft_->setFont(uiFont(10));
        tertiaryLabels_.push_back(footerLeft_);

        footerClacks_ = new QLabel();
        footerClacks_->setFont(uiFont(10, QFont::Normal, true));
        tertiaryLabels_.push_back(footerClacks_);
        footerClacks_->hide();

        footerHint_ = new QLabel(
#ifdef __APPLE__
            "Close hides to menu bar"
#else
            "Close hides to tray"
#endif
        );
        footerHint_->setFont(uiFont(10));
        tertiaryLabels_.push_back(footerHint_);

        quitBtn_ = new QPushButton("Quit");
        quitBtn_->setFlat(true);
        quitBtn_->setCursor(Qt::PointingHandCursor);
        quitBtn_->setFont(uiFont(11, QFont::Medium));
        quitBtn_->setStyleSheet("QPushButton { border: none; padding: 1px 4px; background: transparent; }");
        connect(quitBtn_, &QPushButton::clicked, this, [this]() { requestQuit(); });

        footer->addWidget(footerLeft_);
        footer->addWidget(footerClacks_);
        footer->addStretch();
        footer->addWidget(footerHint_);
        footer->addWidget(quitBtn_);
        root->addWidget(footerHost);
    }

    QWidget *buildSwitchesPage() {
        auto *page = new QWidget();
        page->setFixedWidth(356);
        page->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 2, 0, 0);
        lay->setSpacing(9);
        lay->setSizeConstraint(QLayout::SetMinimumSize);

        auto *secRow = new QHBoxLayout();
        auto *secLbl = new QLabel("RECORDED SOUNDPACKS");
        QFont sf = uiFont(10, QFont::DemiBold);
        sf.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
        secLbl->setFont(sf);
        secondaryLabels_.push_back(secLbl);

        importBtn_ = new PillButton("+ Import Pack");
        importBtn_->setToolTip("Import a Mechvibes v1/v2 or Clackety soundpack folder or .zip");
        importBtn_->setOnClick([this]() { promptImportPack(); });
        secRow->addWidget(secLbl);
        secRow->addStretch();
        secRow->addWidget(importBtn_);
        lay->addLayout(secRow);

        packScroll_ = new QScrollArea();
        packScroll_->setWidgetResizable(true);
        packScroll_->setFrameShape(QFrame::NoFrame);
        packScroll_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        packScroll_->setFixedHeight(340);
        packScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        packScroll_->setStyleSheet("QScrollArea { background: transparent; } QScrollArea > QWidget > QWidget { background: transparent; }");
        packScroll_->viewport()->setAutoFillBackground(false);

        packGridHost_ = new QWidget();
        packGridHost_->setAutoFillBackground(false);
        packGrid_ = new QGridLayout(packGridHost_);
        packGrid_->setContentsMargins(0, 1, 2, 1);
        packGrid_->setHorizontalSpacing(7);
        packGrid_->setVerticalSpacing(7);
        packGrid_->setColumnStretch(0, 1);
        packGrid_->setColumnStretch(1, 1);
        packScroll_->setWidget(packGridHost_);
        lay->addWidget(packScroll_);

        // Selected pack year tag + summary
        auto *descRow = new QHBoxLayout();
        descRow->setSpacing(7);
        descRow->setAlignment(Qt::AlignTop);
        yearBadge_ = new QLabel("1986");
        yearBadge_->setFont(uiFont(9, QFont::DemiBold, true));
        yearBadge_->setAlignment(Qt::AlignCenter);
        yearBadge_->setFixedHeight(17);
        summaryLabel_ = new QLabel();
        summaryLabel_->setFont(uiFont(10));
        summaryLabel_->setWordWrap(true);
        summaryLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        summaryLabel_->setMinimumHeight(26);
        secondaryLabels_.push_back(summaryLabel_);
        descRow->addWidget(yearBadge_, 0, Qt::AlignTop);
        descRow->addWidget(summaryLabel_, 1);
        lay->addLayout(descRow);

        lay->addWidget(buildVolumeBar(&volIconSw_, &volSliderSw_, &volPctSw_));

        // Sound test header
        auto *testRow = new QHBoxLayout();
        auto *tLbl = new QLabel("SOUND TEST");
        tLbl->setFont(sf);
        secondaryLabels_.push_back(tLbl);
        auto *tHint = new QLabel("· click or type");
        tHint->setFont(uiFont(10));
        tertiaryLabels_.push_back(tHint);
        demoBtn_ = new PillButton("▶ Play Demo");
        demoBtn_->setOnClick([this]() {
            backend_->playDemo();
            demoRunning_ = true;
            updateDemoButton();
            demoResetTimer_->start(2100);
        });
        testRow->addWidget(tLbl);
        testRow->addWidget(tHint);
        testRow->addStretch();
        testRow->addWidget(demoBtn_);
        lay->addLayout(testRow);

        // Recessed mini keycap tray
        trayFrame_ = new RoundedCardFrame(11.0);
        trayFrame_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        trayFrame_->setFixedHeight(85);
        auto *tLay = new QVBoxLayout(trayFrame_);
        tLay->setContentsMargins(7, 7, 7, 7);
        tLay->setSpacing(5);

        auto onDown = [this](uint16_t code) { backend_->previewKey(code, true); };
        auto onUp = [this](uint16_t code) { backend_->previewKey(code, false); };
        auto makeKey = [&](const QString &lbl, uint16_t code, SculptedKeycapButton::Role role,
                           int fixedW = 0, bool homing = false) {
            auto *k = new SculptedKeycapButton(lbl, code, role, homing);
            if (fixedW > 0) k->setFixedWidth(fixedW);
            k->setCallbacks(onDown, onUp);
            keycaps_.push_back(k);
            return k;
        };

        auto *r1 = new QHBoxLayout();
        r1->setSpacing(5);
        r1->addWidget(makeKey("A", 30, SculptedKeycapButton::Role::Alpha), 1);
        r1->addWidget(makeKey("S", 31, SculptedKeycapButton::Role::Alpha), 1);
        r1->addWidget(makeKey("D", 32, SculptedKeycapButton::Role::Alpha), 1);
        r1->addWidget(makeKey("F", 33, SculptedKeycapButton::Role::Alpha, 0, true), 1);
        r1->addWidget(makeKey("⌫", 14, SculptedKeycapButton::Role::Modifier, 50));
        r1->addWidget(makeKey("⏎", 28, SculptedKeycapButton::Role::Accent, 58));
        tLay->addLayout(r1);

        auto *r2 = new QHBoxLayout();
        r2->setSpacing(5);
        r2->addWidget(makeKey("⇧", 42, SculptedKeycapButton::Role::Modifier, 52));
        r2->addWidget(makeKey("SPACE", 57, SculptedKeycapButton::Role::Space), 1);
#ifdef __APPLE__
        r2->addWidget(makeKey("⌘", 125, SculptedKeycapButton::Role::Modifier, 46));
#else
        r2->addWidget(makeKey("❖", 125, SculptedKeycapButton::Role::Modifier, 46));
#endif
        tLay->addLayout(r2);

        lay->addWidget(trayFrame_);
        return page;
    }

    QWidget *buildTunePage() {
        auto *page = new QWidget();
        page->setFixedWidth(356);
        page->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(0, 2, 0, 0);
        lay->setSpacing(10);
        lay->setSizeConstraint(QLayout::SetMinimumSize);

        lay->addWidget(buildVolumeBar(&volIconTn_, &volSliderTn_, &volPctTn_));

        // Sliders card
        auto *slidersCard = new RoundedCardFrame(11.0);
        slidersCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        groupFrames_.push_back(slidersCard);
        auto *sLay = new QVBoxLayout(slidersCard);
        sLay->setContentsMargins(11, 10, 11, 10);
        sLay->setSpacing(8);

        auto addSlider = [&](const QString &name, int lo, int hi, AccentSlider **slOut, QLabel **valOut,
                             std::function<QString(int)> fmt, std::function<void(int)> setter) {
            auto *hdr = new QHBoxLayout();
            auto *n = new QLabel(name);
            n->setFont(uiFont(11, QFont::Medium));
            primaryLabels_.push_back(n);
            auto *v = new QLabel();
            v->setFont(uiFont(11, QFont::Medium, true));
            secondaryLabels_.push_back(v);
            hdr->addWidget(n);
            hdr->addStretch();
            hdr->addWidget(v);
            sLay->addLayout(hdr);

            auto *sl = new AccentSlider();
            sl->setRange(lo, hi);
            connect(sl, &QSlider::valueChanged, this, [this, v, fmt, setter](int val) {
                v->setText(fmt(val));
                if (!syncing_) setter(val);
            });
            connect(sl, &QSlider::sliderReleased, this, [this]() { previewSingleKey(); });
            sLay->addWidget(sl);
            *slOut = sl;
            *valOut = v;
        };

        addSlider("Pitch", -25, 25, &pitchSlider_, &pitchVal_,
                  [](int v) { return v == 0 ? "0%" : (v > 0 ? QString("+%1%").arg(v) : QString("%1%").arg(v)); },
                  [this](int v) { backend_->setPitch(v); });
        addSlider("Key Variation", 0, 100, &varSlider_, &varVal_,
                  [](int v) { return v == 0 ? "Exact" : QString("%1%").arg(v); },
                  [this](int v) { backend_->setVariation(v); });
        addSlider("Stereo Width", 0, 100, &stereoSlider_, &stereoVal_,
                  [](int v) { return v == 0 ? "Mono" : QString("%1%").arg(v); },
                  [this](int v) { backend_->setStereo(v); });
        addSlider("Key-Up Volume", 0, 150, &upVolSlider_, &upVolVal_,
                  [](int v) { return v == 0 ? "Off" : QString("%1%").arg(v); },
                  [this](int v) { backend_->setKeyUpVolume(v); });
        lay->addWidget(slidersCard);

        // Behavior toggles card
        auto *togglesCard = new RoundedCardFrame(11.0);
        togglesCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        groupFrames_.push_back(togglesCard);
        auto *tLay = new QVBoxLayout(togglesCard);
        tLay->setContentsMargins(11, 4, 11, 4);
        tLay->setSpacing(0);

        auto addToggle = [&](const QString &title, const QString &sub, ToggleSwitchWidget **swOut,
                             std::function<void(bool)> onChange, bool addDivBefore, QLabel **subOut = nullptr) {
            if (addDivBefore) tLay->addWidget(makeDivider());
            auto *row = new QHBoxLayout();
            row->setContentsMargins(0, 7, 0, 7);
            row->setSpacing(10);
            auto *tb = new QVBoxLayout();
            tb->setSpacing(1);
            auto *tl = new QLabel(title);
            tl->setFont(uiFont(11, QFont::Medium));
            primaryLabels_.push_back(tl);
            auto *sl = new QLabel(sub);
            sl->setFont(uiFont(10));
            sl->setWordWrap(true);
            secondaryLabels_.push_back(sl);
            tb->addWidget(tl);
            tb->addWidget(sl);
            auto *sw = new ToggleSwitchWidget(32, 18);
            sw->setOnToggled(std::move(onChange));
            row->addLayout(tb, 1);
            row->addWidget(sw);
            tLay->addLayout(row);
            *swOut = sw;
            if (subOut) *subOut = sl;
        };

        addToggle("Key-up sounds", "Play return click and top-out on release", &keyUpSwitch_,
                  [this](bool on) { backend_->setPlayKeyUp(on); }, false);
#ifdef __APPLE__
        addToggle("Modifier keys", "Shift, Command, Option, Control, Fn, Caps Lock", &modSwitch_,
                  [this](bool on) { backend_->setPlayModifiers(on); }, true);
        addToggle("Mute in password fields", "Silence while macOS Secure Input is active", &secureSwitch_,
                  [this](bool on) { backend_->setMuteSecure(on); }, true);
        addToggle("Global mute shortcut", "Toggle sound anywhere with ⌃⌥⌘K", &shortcutSwitch_,
                  [this](bool on) { backend_->setGlobalShortcut(on); refreshStatus(true); }, true);
        addToggle("Launch at login", "Start quietly in the menu bar", &loginSwitch_,
                  [this](bool on) { onToggleLaunchAtLogin(on); }, true, &loginSubLabel_);
#else
        addToggle("Modifier keys", "Shift, Ctrl, Alt, Super, Caps Lock", &modSwitch_,
                  [this](bool on) { backend_->setPlayModifiers(on); }, true);
#endif
        lay->addWidget(togglesCard);

        // Permission status + Reset Tuning
        auto *bot = new QHBoxLayout();
        permFootLabel_ = new QLabel();
        permFootLabel_->setTextFormat(Qt::RichText);
        permFootLabel_->setFont(uiFont(10));
        secondaryLabels_.push_back(permFootLabel_);
        bot->addWidget(permFootLabel_);
        bot->addStretch();

        resetBtn_ = new PillButton("Reset Tuning");
        resetBtn_->setOnClick([this]() {
            backend_->resetTuning();
            refreshStatus();
        });
        bot->addWidget(resetBtn_);
        lay->addLayout(bot);
        return page;
    }

    void setupTray() {
        if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
        tray_ = new QSystemTrayIcon(makeTrayIcon(true, false, true), this);
        trayMenu_ = new QMenu(this);
#ifndef __APPLE__
        tray_->setContextMenu(trayMenu_);
#endif
        connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger) {
                if (QGuiApplication::keyboardModifiers() & Qt::AltModifier) {
                    backend_->toggleEnabled(true);
                    refreshStatus();
                } else {
                    toggleVisible();
                }
            } else if (reason == QSystemTrayIcon::MiddleClick) {
                backend_->toggleEnabled(true);
                refreshStatus();
            } else if (reason == QSystemTrayIcon::Context) {
                rebuildTrayMenu();
                trayMenu_->popup(QCursor::pos());
            }
        });
        tray_->show();
    }

    void rebuildTrayMenu() {
        if (!trayMenu_) return;
        trayMenu_->clear();

        auto *toggle = trayMenu_->addAction(status_.enabled ? "Mute Sounds" : "Enable Sounds");
        connect(toggle, &QAction::triggered, this, [this]() {
            backend_->toggleEnabled(true);
            refreshStatus();
        });
        trayMenu_->addSeparator();

        for (const auto &p : packs_) {
            auto *act = trayMenu_->addAction(p.name);
            act->setCheckable(true);
            act->setChecked(p.id == activePack_.id);
            QString id = p.id;
            connect(act, &QAction::triggered, this, [this, id]() {
                backend_->selectPack(id);
                refreshAll();
            });
        }

        trayMenu_->addSeparator();
        auto *openAct = trayMenu_->addAction("Open Clackety…");
        connect(openAct, &QAction::triggered, this, [this]() { showAndFocus(); });
        auto *quitAct = trayMenu_->addAction("Quit Clackety");
        connect(quitAct, &QAction::triggered, this, [this]() { requestQuit(); });
    }

    void refreshAll() {
        packs_ = backend_->packs();
        refreshStatus(true);
        rebuildPackCards();
        rebuildTrayMenu();
        applyAccentAndPackVisuals();
        updateWindowHeight();
    }

    static bool statusFieldsEqual(const AppStatus &a, const AppStatus &b) {
        return std::tie(a.connected, a.enabled, a.packID, a.volume, a.pitch, a.variation,
                        a.stereo, a.keyUpVolume, a.playKeyUp, a.playModifiers,
                        a.muteInSecureInput, a.globalShortcutEnabled, a.backendName,
                        a.lastError, a.keyboardCount, a.inputRunning, a.permissionDenied,
                        a.secureInputActive) ==
               std::tie(b.connected, b.enabled, b.packID, b.volume, b.pitch, b.variation,
                        b.stereo, b.keyUpVolume, b.playKeyUp, b.playModifiers,
                        b.muteInSecureInput, b.globalShortcutEnabled, b.backendName,
                        b.lastError, b.keyboardCount, b.inputRunning, b.permissionDenied,
                        b.secureInputActive);
    }

    void refreshStatus(bool force = false) {
        const AppStatus prev = status_;
        const AppStatus next = backend_->status();

        if (next.activitySeq > lastActivitySeq_ && lastActivitySeq_ != 0 && isVisible()) {
            statusDot_->pulse();
        }
        lastActivitySeq_ = next.activitySeq;

        if (!force && statusInitialized_ && statusFieldsEqual(prev, next)) {
            if (next.sessionClacks != prev.sessionClacks) {
                status_.sessionClacks = next.sessionClacks;
                if (isVisible()) updateFooter();
            }
            status_.activitySeq = next.activitySeq;
            return;
        }
        statusInitialized_ = true;
        status_ = next;

        bool packChanged = force || (status_.packID != activePack_.id) || (prev.packID != status_.packID);
        if (packChanged || packs_.empty()) {
            activePack_ = PackItem::fallback();
            for (const auto &p : packs_) {
                if (p.id == status_.packID) {
                    activePack_ = p;
                    break;
                }
            }
            if (activePack_.id != status_.packID && !packs_.empty()) {
                activePack_ = packs_.front();
            }
        }

        syncing_ = true;
        enableSwitch_->setChecked(status_.enabled, isVisible());
        syncVolumeControls(status_.volume, status_.enabled);
        if (pitchSlider_->value() != status_.pitch) pitchSlider_->setValue(status_.pitch);
        setLabelIfChanged(pitchVal_, status_.pitch == 0 ? "0%" : (status_.pitch > 0 ? QString("+%1%").arg(status_.pitch) : QString("%1%").arg(status_.pitch)));
        if (varSlider_->value() != status_.variation) varSlider_->setValue(status_.variation);
        setLabelIfChanged(varVal_, status_.variation == 0 ? "Exact" : QString("%1%").arg(status_.variation));
        if (stereoSlider_->value() != status_.stereo) stereoSlider_->setValue(status_.stereo);
        setLabelIfChanged(stereoVal_, status_.stereo == 0 ? "Mono" : QString("%1%").arg(status_.stereo));
        if (upVolSlider_->value() != status_.keyUpVolume) upVolSlider_->setValue(status_.keyUpVolume);
        setLabelIfChanged(upVolVal_, status_.keyUpVolume == 0 ? "Off" : QString("%1%").arg(status_.keyUpVolume));
        keyUpSwitch_->setChecked(status_.playKeyUp, isVisible());
        modSwitch_->setChecked(status_.playModifiers, isVisible());
#ifdef __APPLE__
        secureSwitch_->setChecked(status_.muteInSecureInput, isVisible());
        shortcutSwitch_->setChecked(status_.globalShortcutEnabled, isVisible());
        if (force) refreshLaunchAtLogin();
#endif
        syncing_ = false;

        // Status text & dot color
        QColor dotCol = QColor(52, 199, 89);
        QString statusText;
        if (!status_.connected) {
            dotCol = QColor(255, 149, 0);
            statusText = "Daemon stopped";
        } else if (!status_.enabled) {
            dotCol = theme_.textTertiary;
            statusText = "Muted";
        } else if (status_.secureInputActive && status_.muteInSecureInput) {
            dotCol = QColor(10, 132, 255);
            statusText = "Paused · Secure Input";
        } else if (status_.permissionDenied) {
            dotCol = QColor(255, 149, 0);
            statusText = "In-app preview only";
        } else {
#ifdef __APPLE__
            statusText = "Active · " + activePack_.shortName;
#else
            statusText = QString("Active · %1 (%2 · %3 kbd)")
                             .arg(activePack_.shortName, status_.backendName)
                             .arg(status_.keyboardCount);
#endif
        }
        const QString elidedStatus = statusLabel_->fontMetrics().elidedText(statusText, Qt::ElideRight, 248);
        setLabelIfChanged(statusLabel_, elidedStatus);
        if (statusLabel_->toolTip() != statusText) statusLabel_->setToolTip(statusText);
        statusDot_->setColor(dotCol);

        // Banner state
        const bool wasBanner = bannerFrame_->isVisible();
        if (!status_.connected) {
            setLabelIfChanged(bannerTitle_, "Clackety daemon is stopped");
            setLabelIfChanged(bannerBody_, "Start clacketyd to hear keyboard sounds across all apps.");
            bannerPrimaryBtn_->setText("Start Daemon");
            bannerPrimaryBtn_->show();
            bannerSecondaryBtn_->hide();
            bannerFrame_->show();
        } else if (status_.permissionDenied) {
#ifdef __APPLE__
            setLabelIfChanged(bannerTitle_, "Enable Input Monitoring");
            if (permissionRequested_) {
                setLabelIfChanged(bannerBody_, "Turn on Clackety in System Settings → Privacy & Security → Input Monitoring, then relaunch if prompted.");
                bannerPrimaryBtn_->setText("Open Settings");
                bannerSecondaryBtn_->setVisible(clackety_platform_supports_launch_at_login());
            } else {
                setLabelIfChanged(bannerBody_, "Required to play clicks while typing in other apps. Keys are never recorded or stored.");
                bannerPrimaryBtn_->setText("Grant Access");
                bannerSecondaryBtn_->hide();
            }
            bannerPrimaryBtn_->show();
#else
            setLabelIfChanged(bannerTitle_, "Input group required");
            setLabelIfChanged(bannerBody_, "Run: sudo usermod -aG input $USER — then log out and back in so Clackety can read /dev/input/event*.");
            bannerPrimaryBtn_->hide();
            bannerSecondaryBtn_->hide();
#endif
            bannerFrame_->show();
        } else {
            bannerFrame_->hide();
        }

        // Error banner
        const bool wasErr = errorFrame_->isVisible();
        if (!status_.lastError.isEmpty()) {
            setLabelIfChanged(errorLabel_, "⚠ " + status_.lastError);
            errorFrame_->show();
        } else {
            errorFrame_->hide();
        }

        if (wasBanner != bannerFrame_->isVisible() || wasErr != errorFrame_->isVisible()) {
            updateWindowHeight();
        }

        // Tune footer permission label (update only when permission state changes)
        if (force || prev.permissionDenied != status_.permissionDenied || !permLabelInitialized_) {
            permLabelInitialized_ = true;
#ifdef __APPLE__
            permFootLabel_->setText(status_.permissionDenied
                                        ? "<span style='color:#ff9500;font-weight:600;'>⚠</span>&nbsp; Input Monitoring off"
                                        : "<span style='color:#34c759;font-weight:700;'>✓</span>&nbsp; Input Monitoring enabled");
#else
            permFootLabel_->setText(status_.permissionDenied
                                        ? "<span style='color:#ff9500;font-weight:600;'>⚠</span>&nbsp; Input group needed"
                                        : "<span style='color:#34c759;font-weight:700;'>✓</span>&nbsp; evdev input active");
#endif
        }

        updateFooter();

        if (packChanged && !force) {
            applyAccentAndPackVisuals();
            for (size_t i = 0; i < packCards_.size() && i < packs_.size(); i++) {
                packCards_[i]->setSelected(packs_[i].id == activePack_.id);
            }
            rebuildTrayMenu();
        }

        if (tray_) {
            const bool trayActive = status_.connected && status_.enabled;
            const bool trayWarn = status_.permissionDenied;
            if (!trayIconInitialized_ || trayActive != lastTrayActive_ || trayWarn != lastTrayWarn_) {
                trayIconInitialized_ = true;
                lastTrayActive_ = trayActive;
                lastTrayWarn_ = trayWarn;
                tray_->setIcon(makeTrayIcon(trayActive, trayWarn, true));
            }
            const QString tip = status_.connected
                ? QString("Clackety v%1 · %2 (%3%)")
                      .arg(QCoreApplication::applicationVersion(), activePack_.name)
                      .arg(status_.volume)
                : QString("Clackety v%1 (daemon stopped)").arg(QCoreApplication::applicationVersion());
            if (tip != lastTrayTooltip_) {
                lastTrayTooltip_ = tip;
                tray_->setToolTip(tip);
            }
        }
    }

    void updateFooter() {
#ifdef __APPLE__
        setLabelIfChanged(footerLeft_, status_.globalShortcutEnabled ? "⌃⌥⌘K mute" : "Lives in your menu bar");
#else
        setLabelIfChanged(footerLeft_, backend_->isDaemonMode() ? "Daemon · " + status_.backendName : "Standalone");
#endif
        if (status_.sessionClacks > 0) {
            setLabelIfChanged(footerClacks_, QString("· %1 %2")
                                                 .arg(status_.sessionClacks)
                                                 .arg(status_.sessionClacks == 1 ? "clack" : "clacks"));
            if (!footerClacks_->isVisible()) footerClacks_->show();
        } else {
            if (footerClacks_->isVisible()) footerClacks_->hide();
        }
    }

    void syncVolumeControls(int v, bool enabled) {
        bool prev = syncing_;
        syncing_ = true;
        if (volSliderSw_->value() != v) volSliderSw_->setValue(v);
        if (volSliderTn_->value() != v) volSliderTn_->setValue(v);
        QString txt = QString("%1%").arg(v);
        setLabelIfChanged(volPctSw_, txt);
        setLabelIfChanged(volPctTn_, txt);
        QColor ic = enabled ? theme_.textSecondary : theme_.textTertiary;
        volIconSw_->setState(!enabled, v, ic);
        volIconTn_->setState(!enabled, v, ic);
        syncing_ = prev;
    }

    void rebuildPackCards() {
        packCards_.clear();
        while (QLayoutItem *it = packGrid_->takeAt(0)) {
            if (QWidget *w = it->widget()) {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete it;
        }
        for (int i = 0; i < static_cast<int>(packs_.size()); i++) {
            const auto &p = packs_[i];
            auto *card = new SwitchCardWidget(p, p.id == activePack_.id, theme_);
            QString id = p.id;
            card->setOnSelect([this, id]() {
                importStatus_.clear();
                backend_->selectPack(id);
                refreshAll();
            });
            if (p.isCustom) {
                QString name = p.name;
                card->setOnRemove([this, id, name]() {
                    if (QMessageBox::question(this, "Remove Soundpack",
                                              QString("Remove imported soundpack “%1”?").arg(name)) == QMessageBox::Yes) {
                        backend_->removeCustomPack(id);
                        refreshAll();
                    }
                });
            }
            packGrid_->addWidget(card, i / 2, i % 2);
            packCards_.push_back(card);
        }

        const int rows = std::max(1, (static_cast<int>(packs_.size()) + 1) / 2);
        const int naturalH = rows * 78 + (rows - 1) * 7 + 4;
        const int maxH = 340;
        const bool needsScroll = naturalH > maxH;
        packGrid_->setContentsMargins(0, 1, needsScroll ? 8 : 0, 1);
        packGridHost_->setFixedHeight(naturalH);
        packScroll_->setFixedHeight(std::min(naturalH, maxH));
        packScroll_->setVerticalScrollBarPolicy(needsScroll ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        packScroll_->updateGeometry();
        packGrid_->activate();
    }

    void applyTheme() {
        applyingTheme_ = true;
        theme_ = Theme::forDark(detectDark());

        QPalette pal = palette();
        pal.setColor(QPalette::Window, theme_.windowBg);
        pal.setColor(QPalette::WindowText, theme_.textPrimary);
        setPalette(pal);

        auto setLblColor = [](QLabel *l, const QColor &c) {
            if (!l) return;
            QPalette p = l->palette();
            p.setColor(QPalette::WindowText, c);
            l->setPalette(p);
        };
        for (auto *l : primaryLabels_) setLblColor(l, theme_.textPrimary);
        for (auto *l : secondaryLabels_) setLblColor(l, theme_.textSecondary);
        for (auto *l : tertiaryLabels_) setLblColor(l, theme_.textTertiary);
        if (loginSubLabel_ && !loginError_.isEmpty()) setLblColor(loginSubLabel_, QColor(255, 149, 0));

        for (auto *f : groupFrames_) f->setColors(theme_.surfaceFill, theme_.surfaceBorder);
        for (auto *d : dividers_) {
            QPalette dp = d->palette();
            dp.setColor(QPalette::Window, theme_.divider);
            d->setPalette(dp);
        }

        bannerFrame_->setColors(theme_.bannerBg, theme_.bannerBorder);
        bannerPrimaryBtn_->setColors(QColor(245, 140, 12), QColor(225, 125, 8), Qt::white);
        bannerSecondaryBtn_->setColors(theme_.pillBg, theme_.pillHover, theme_.textPrimary);
        bannerRefreshBtn_->setColors(theme_.pillBg, theme_.pillHover, theme_.textSecondary);
        errorFrame_->setColors(theme_.errorBg, theme_.errorBorder);

        tabBar_->setTheme(theme_);
        importBtn_->setColors(theme_.pillBg, theme_.pillHover, theme_.textSecondary);
        resetBtn_->setColors(theme_.pillBg, theme_.pillHover, theme_.textPrimary);
        quitBtn_->setStyleSheet(QString("QPushButton { border: none; padding: 1px 4px; background: transparent; color: %1; }"
                                        "QPushButton:hover { color: %2; }")
                                    .arg(theme_.textSecondary.name(), theme_.textPrimary.name()));

        for (auto *c : packCards_) c->setTheme(theme_);

        // Sleek modern overlay-style scrollbar (avoids Qt's wireframe QSS fallback scrollbar).
        const QString sbHandle = theme_.dark ? "rgba(255,255,255,0.26)" : "rgba(0,0,0,0.22)";
        const QString sbHover = theme_.dark ? "rgba(255,255,255,0.44)" : "rgba(0,0,0,0.38)";
        packScroll_->verticalScrollBar()->setStyleSheet(QString(
            "QScrollBar:vertical { background: transparent; width: 6px; margin: 2px 0; border: none; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::handle:vertical:hover { background: %2; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; border: none; background: none; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
            .arg(sbHandle, sbHover));

        enableSwitch_->setDark(theme_.dark);
        keyUpSwitch_->setDark(theme_.dark);
        modSwitch_->setDark(theme_.dark);
#ifdef __APPLE__
        secureSwitch_->setDark(theme_.dark);
        shortcutSwitch_->setDark(theme_.dark);
        loginSwitch_->setDark(theme_.dark);
#endif
        applyAccentAndPackVisuals();
        syncVolumeControls(status_.volume, status_.enabled);
        applyingTheme_ = false;
    }

    static QColor readableAccent(const QColor &c, bool dark) {
        if (!dark) return c;
        float h = 0, s = 0, l = 0, a = 1;
        c.getHslF(&h, &s, &l, &a);
        if (l < 0.62f) {
            return QColor::fromHslF(h < 0 ? 0.0f : h, std::min(1.0f, s * 1.12f), 0.62f, a);
        }
        return c;
    }

    void applyAccentAndPackVisuals() {
        const QColor ac = activePack_.accent;
        const QColor acText = readableAccent(ac, theme_.dark);
        enableSwitch_->setAccent(ac);
        keyUpSwitch_->setAccent(ac);
        modSwitch_->setAccent(ac);
#ifdef __APPLE__
        secureSwitch_->setAccent(ac);
        shortcutSwitch_->setAccent(ac);
        loginSwitch_->setAccent(ac);
#endif
        for (auto *sl : { volSliderSw_, volSliderTn_, pitchSlider_, varSlider_, stereoSlider_, upVolSlider_ }) {
            sl->setStyleColors(ac, theme_.sliderTrack, theme_.dark);
        }

        yearBadge_->setText(activePack_.year.isEmpty() ? "REC" : activePack_.year);
        yearBadge_->setStyleSheet(QString("background: rgba(%1,%2,%3,%4); color: rgb(%5,%6,%7); border-radius: 4px; padding: 0 5px; margin-top: 1px;")
                                      .arg(ac.red()).arg(ac.green()).arg(ac.blue())
                                      .arg(theme_.dark ? 62 : 30)
                                      .arg(acText.red()).arg(acText.green()).arg(acText.blue()));
        const QString sumText = importStatus_.isEmpty() ? activePack_.summary : importStatus_;
        if (summaryLabel_->text() != sumText) {
            summaryLabel_->setText(sumText);
            summaryLabel_->updateGeometry();
        }

        QColor trayBg = (activePack_.isRetroIBM && !theme_.dark)
            ? QColor::fromRgbF(0.76, 0.74, 0.69)
            : (theme_.dark ? QColor(0, 0, 0, 108) : QColor(0, 0, 0, 28));
        trayFrame_->setColors(trayBg, QColor(0, 0, 0, theme_.dark ? 115 : 32));

        for (auto *k : keycaps_) k->setVisuals(ac, activePack_.isRetroIBM, theme_.dark);
        updateDemoButton();
    }

    void updateDemoButton() {
        const QColor ac = activePack_.accent;
        const QColor acText = readableAccent(ac, theme_.dark);
        demoBtn_->setText(demoRunning_ ? "■ Playing…" : "▶ Play Demo");
        if (demoRunning_) {
            demoBtn_->setColors(ac, ac, Qt::white);
        } else {
            demoBtn_->setColors(withAlpha(ac, theme_.dark ? 0.24 : 0.12),
                                withAlpha(ac, theme_.dark ? 0.34 : 0.20),
                                acText);
        }
    }

    void previewSingleKey() {
        backend_->previewKey(33, true);
        QTimer::singleShot(65, this, [this]() { backend_->previewKey(33, false); });
    }

    void syncForegroundKeys() {
        if (!isVisible()) return;
        for (auto *k : keycaps_) {
            k->setExternallyPressed(backend_->isKeyDownForeground(k->evdevCode()));
        }
    }

    void onBannerPrimary() {
        if (!status_.connected) {
            backend_->startDaemon();
            QTimer::singleShot(500, this, [this]() { refreshAll(); });
            return;
        }
#ifdef __APPLE__
        if (permissionRequested_) {
            clackety_platform_open_input_settings();
        } else {
            permissionRequested_ = true;
            if (!clackety_platform_request_input_permission()) {
                clackety_platform_open_input_settings();
            }
            refreshStatus(true);
        }
#endif
    }

    void onBannerSecondary() {
#ifdef __APPLE__
        if (!clackety_platform_relaunch()) {
            QMessageBox::information(this, "Clackety", "Please quit and reopen Clackety to apply Input Monitoring.");
        }
#endif
    }

    void onToggleLaunchAtLogin(bool on) {
#ifdef __APPLE__
        char err[256] = {0};
        if (clackety_platform_set_launch_at_login(on, err, sizeof(err))) {
            loginError_.clear();
        } else {
            loginError_ = err[0] ? QString::fromUtf8(err) : "Could not update Login Item.";
            loginSwitch_->setChecked(clackety_platform_is_launch_at_login(), false);
        }
        applyTheme();
        if (loginSubLabel_ && !loginError_.isEmpty()) loginSubLabel_->setText(loginError_);
#else
        (void)on;
#endif
    }

    void promptImportPack() {
        const QString importer = findImporterScript();
        if (importer.isEmpty()) {
            QMessageBox::warning(this, "Clackety", "Could not locate clackety-import.py.");
            return;
        }
        const QString dlDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
#ifdef __APPLE__
        char buf[1024] = {0};
        if (!clackety_platform_pick_pack_path(buf, sizeof(buf))) return;
        runImport(importer, QString::fromUtf8(buf));
#else
        QMenu m(this);
        QAction *zipAct = m.addAction("Import .zip Archive…");
        QAction *dirAct = m.addAction("Import Pack Folder…");
        QAction *chosen = m.exec(importBtn_->mapToGlobal(QPoint(0, importBtn_->height() + 4)));
        QString path;
        if (chosen == zipAct) {
            path = QFileDialog::getOpenFileName(this, "Import Mechvibes Soundpack", dlDir, "Soundpack Archives (*.zip);;All Files (*)");
        } else if (chosen == dirAct) {
            path = QFileDialog::getExistingDirectory(this, "Select Mechvibes Soundpack Folder", dlDir);
        }
        if (!path.isEmpty()) runImport(importer, path);
#endif
    }

    void runImport(const QString &importer, const QString &sourcePath) {
        importBtn_->setEnabled(false);
        importBtn_->setText("Importing…");
        importStatus_ = "Converting and trimming soundpack…";
        summaryLabel_->setText(importStatus_);

        auto *proc = new QProcess(this);
        QStringList args = { importer, sourcePath };
        QString dest = backend_->customPacksDir();
        if (!dest.isEmpty()) args << dest;

        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc](int code, QProcess::ExitStatus) {
                    importBtn_->setEnabled(true);
                    importBtn_->setText("+ Import Pack");
                    QString out = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
                    QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                    proc->deleteLater();
                    if (code == 0 && !out.isEmpty()) {
                        importStatus_ = "Imported soundpack successfully.";
                        backend_->reloadPacks();
                        backend_->selectPack(out);
                        refreshAll();
                    } else {
                        importStatus_.clear();
                        summaryLabel_->setText(activePack_.summary);
                        QMessageBox::warning(this, "Import Failed", err.isEmpty() ? "Could not import pack." : err);
                    }
                });
        proc->start("python3", args);
    }

    ClacketyBackend *backend_ = nullptr;
    bool enableTray_ = true;
    bool quitting_ = false;
    bool syncing_ = false;
    bool applyingTheme_ = false;
    bool positionedOnce_ = false;
    bool permissionRequested_ = false;
    bool demoRunning_ = false;
    bool statusInitialized_ = false;
    bool permLabelInitialized_ = false;
    bool trayIconInitialized_ = false;
    bool lastTrayActive_ = false;
    bool lastTrayWarn_ = false;
    QString lastTrayTooltip_;
    uint64_t lastActivitySeq_ = 0;
    std::optional<bool> forcedDark_;
    Theme theme_ = Theme::forDark(false);
    AppStatus status_;
    PackItem activePack_ = PackItem::fallback();
    std::vector<PackItem> packs_;
    QString importStatus_;
    QString loginError_;
    QElapsedTimer lastHideTimer_;

    QSystemTrayIcon *tray_ = nullptr;
    QMenu *trayMenu_ = nullptr;
    QTimer *statusTimer_ = nullptr;
    QTimer *fgKeyTimer_ = nullptr;
    QTimer *demoResetTimer_ = nullptr;

    StatusDotWidget *statusDot_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    ToggleSwitchWidget *enableSwitch_ = nullptr;
    RoundedCardFrame *bannerFrame_ = nullptr;
    QLabel *bannerTitle_ = nullptr;
    QLabel *bannerBody_ = nullptr;
    PillButton *bannerPrimaryBtn_ = nullptr;
    PillButton *bannerSecondaryBtn_ = nullptr;
    PillButton *bannerRefreshBtn_ = nullptr;
    RoundedCardFrame *errorFrame_ = nullptr;
    QLabel *errorLabel_ = nullptr;

    SegmentedTabBar *tabBar_ = nullptr;
    QWidget *switchesPage_ = nullptr;
    QWidget *tunePage_ = nullptr;

    PillButton *importBtn_ = nullptr;
    QScrollArea *packScroll_ = nullptr;
    QWidget *packGridHost_ = nullptr;
    QGridLayout *packGrid_ = nullptr;
    std::vector<SwitchCardWidget *> packCards_;
    QLabel *yearBadge_ = nullptr;
    QLabel *summaryLabel_ = nullptr;

    SpeakerIconButton *volIconSw_ = nullptr;
    AccentSlider *volSliderSw_ = nullptr;
    QLabel *volPctSw_ = nullptr;
    SpeakerIconButton *volIconTn_ = nullptr;
    AccentSlider *volSliderTn_ = nullptr;
    QLabel *volPctTn_ = nullptr;

    PillButton *demoBtn_ = nullptr;
    RoundedCardFrame *trayFrame_ = nullptr;
    std::vector<SculptedKeycapButton *> keycaps_;

    AccentSlider *pitchSlider_ = nullptr;
    QLabel *pitchVal_ = nullptr;
    AccentSlider *varSlider_ = nullptr;
    QLabel *varVal_ = nullptr;
    AccentSlider *stereoSlider_ = nullptr;
    QLabel *stereoVal_ = nullptr;
    AccentSlider *upVolSlider_ = nullptr;
    QLabel *upVolVal_ = nullptr;

    ToggleSwitchWidget *keyUpSwitch_ = nullptr;
    ToggleSwitchWidget *modSwitch_ = nullptr;
#ifdef __APPLE__
    ToggleSwitchWidget *secureSwitch_ = nullptr;
    ToggleSwitchWidget *shortcutSwitch_ = nullptr;
    ToggleSwitchWidget *loginSwitch_ = nullptr;
#endif
    QLabel *loginSubLabel_ = nullptr;
    QLabel *permFootLabel_ = nullptr;
    PillButton *resetBtn_ = nullptr;

    QLabel *footerLeft_ = nullptr;
    QLabel *footerClacks_ = nullptr;
    QLabel *footerHint_ = nullptr;
    QPushButton *quitBtn_ = nullptr;

    std::vector<QLabel *> primaryLabels_;
    std::vector<QLabel *> secondaryLabels_;
    std::vector<QLabel *> tertiaryLabels_;
    std::vector<RoundedCardFrame *> groupFrames_;
    std::vector<QFrame *> dividers_;
};

} // namespace clackety
