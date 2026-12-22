#pragma once

#include "backend.h"

#include <QColor>
#include <QContextMenuEvent>
#include <QEnterEvent>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QIcon>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QRadialGradient>
#include <QSlider>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <functional>

namespace clackety {

struct Theme {
    bool dark = false;
    QColor windowBg;
    QColor textPrimary;
    QColor textSecondary;
    QColor textTertiary;
    QColor surfaceFill;
    QColor surfaceHover;
    QColor surfaceBorder;
    QColor surfaceBorderHover;
    QColor segmentTrack;
    QColor segmentThumb;
    QColor segmentShadow;
    QColor divider;
    QColor pillBg;
    QColor pillHover;
    QColor sliderTrack;
    QColor bannerBg;
    QColor bannerBorder;
    QColor errorBg;
    QColor errorBorder;

    static Theme forDark(bool isDark) {
        Theme t;
        t.dark = isDark;
        if (isDark) {
            t.windowBg = QColor(28, 28, 30);
            t.textPrimary = QColor(245, 245, 247);
            t.textSecondary = QColor(161, 161, 166);
            t.textTertiary = QColor(118, 118, 124);
            t.surfaceFill = QColor(255, 255, 255, 13);
            t.surfaceHover = QColor(255, 255, 255, 23);
            t.surfaceBorder = QColor(255, 255, 255, 24);
            t.surfaceBorderHover = QColor(255, 255, 255, 48);
            t.segmentTrack = QColor(255, 255, 255, 20);
            t.segmentThumb = QColor(255, 255, 255, 38);
            t.segmentShadow = QColor(0, 0, 0, 64);
            t.divider = QColor(255, 255, 255, 24);
            t.pillBg = QColor(255, 255, 255, 22);
            t.pillHover = QColor(255, 255, 255, 36);
            t.sliderTrack = QColor(255, 255, 255, 34);
            t.bannerBg = QColor(255, 159, 10, 36);
            t.bannerBorder = QColor(255, 159, 10, 98);
            t.errorBg = QColor(255, 69, 58, 34);
            t.errorBorder = QColor(255, 69, 58, 92);
        } else {
            t.windowBg = QColor(244, 244, 246);
            t.textPrimary = QColor(29, 29, 31);
            t.textSecondary = QColor(99, 99, 102);
            t.textTertiary = QColor(142, 142, 147);
            t.surfaceFill = QColor(0, 0, 0, 9);
            t.surfaceHover = QColor(0, 0, 0, 16);
            t.surfaceBorder = QColor(0, 0, 0, 22);
            t.surfaceBorderHover = QColor(0, 0, 0, 46);
            t.segmentTrack = QColor(0, 0, 0, 16);
            t.segmentThumb = QColor(255, 255, 255);
            t.segmentShadow = QColor(0, 0, 0, 22);
            t.divider = QColor(0, 0, 0, 22);
            t.pillBg = QColor(0, 0, 0, 16);
            t.pillHover = QColor(0, 0, 0, 28);
            t.sliderTrack = QColor(0, 0, 0, 26);
            t.bannerBg = QColor(255, 149, 0, 26);
            t.bannerBorder = QColor(255, 149, 0, 96);
            t.errorBg = QColor(255, 59, 48, 24);
            t.errorBorder = QColor(255, 59, 48, 86);
        }
        return t;
    }
};

inline QColor withAlpha(QColor c, qreal a) {
    c.setAlphaF(std::clamp(a, 0.0, 1.0));
    return c;
}

inline QFont uiFont(int px, QFont::Weight weight = QFont::Normal, bool mono = false) {
    QFont f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont();
    f.setPixelSize(px);
    f.setWeight(weight);
    return f;
}

inline void paintSwitchBadge(QPainter &p, const QRectF &r, const PackItem &pack, bool dark) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal size = std::min(r.width(), r.height());
    const QPointF c = r.center();
    const QRectF box(c.x() - size / 2.0, c.y() - size / 2.0, size, size);

    const QColor accent = pack.accent;
    const QColor housing = pack.housing;
    const bool isLightHousing = (housing.redF() * 0.299 + housing.greenF() * 0.587 + housing.blueF() * 0.114) > 0.6;

    // Subtle drop shadow
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 42));
    p.drawRoundedRect(box.translated(0, 1.0), size * 0.24, size * 0.24);

    // Outer housing
    QLinearGradient hg(box.topLeft(), box.bottomRight());
    hg.setColorAt(0.0, withAlpha(housing, 0.98));
    hg.setColorAt(1.0, withAlpha(housing, 0.80));
    p.setBrush(hg);
    p.setPen(QPen(dark ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 42), 1.0));
    p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), size * 0.24, size * 0.24);

    // Inner recess
    const qreal recSz = size * 0.72;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, isLightHousing ? 30 : 88));
    p.drawRoundedRect(QRectF(c.x() - recSz / 2.0, c.y() - recSz / 2.0, recSz, recSz), size * 0.16, size * 0.16);

    switch (pack.stemStyle) {
        case CLACKETY_STEM_BUCKLING_SPRING: {
            const qreal br = size * 0.56;
            p.setBrush(QColor(33, 36, 41));
            p.setPen(QPen(withAlpha(accent, 0.88), std::max(1.2, size * 0.055)));
            p.drawEllipse(c, br / 2.0, br / 2.0);

            const qreal r1 = size * 0.30;
            QLinearGradient sg(c - QPointF(r1 / 2.0, r1 / 2.0), c + QPointF(r1 / 2.0, r1 / 2.0));
            sg.setColorAt(0.0, QColor(255, 255, 255, 235));
            sg.setColorAt(1.0, QColor(148, 148, 148));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QBrush(sg), std::max(1.1, size * 0.055)));
            p.drawEllipse(c + QPointF(-size * 0.02, -size * 0.015), r1 / 2.0, r1 / 2.0);

            const qreal r2 = size * 0.16;
            p.setPen(QPen(QColor(255, 255, 255, 140), std::max(0.8, size * 0.038)));
            p.drawEllipse(c + QPointF(size * 0.02, size * 0.02), r2 / 2.0, r2 / 2.0);
            break;
        }
        case CLACKETY_STEM_BOX: {
            const qreal o = size * 0.52;
            p.setBrush(accent);
            p.drawRoundedRect(QRectF(c.x() - o / 2.0, c.y() - o / 2.0, o, o), size * 0.10, size * 0.10);
            const qreal in = size * 0.36;
            p.setBrush(QColor(0, 0, 0, 62));
            p.drawRoundedRect(QRectF(c.x() - in / 2.0, c.y() - in / 2.0, in, in), size * 0.05, size * 0.05);
            const qreal cw = size * 0.30, ct = size * 0.095;
            p.setBrush(withAlpha(accent, 0.95));
            p.drawRoundedRect(QRectF(c.x() - cw / 2.0, c.y() - ct / 2.0, cw, ct), size * 0.02, size * 0.02);
            p.drawRoundedRect(QRectF(c.x() - ct / 2.0, c.y() - cw / 2.0, ct, cw), size * 0.02, size * 0.02);
            break;
        }
        case CLACKETY_STEM_TOPRE: {
            p.setBrush(accent);
            p.drawEllipse(c, size * 0.27, size * 0.27);
            p.setBrush(QColor(0, 0, 0, 108));
            p.drawEllipse(c, size * 0.15, size * 0.15);
            const qreal nw = size * 0.44, nh = size * 0.06;
            p.setBrush(accent);
            p.drawRect(QRectF(c.x() - nw / 2.0, c.y() - nh / 2.0, nw, nh));
            break;
        }
        case CLACKETY_STEM_CHERRY_MX:
        default: {
            const qreal kw = size * 0.54, kh = size * 0.48;
            p.setBrush(QColor(0, 0, 0, 115));
            p.drawRoundedRect(QRectF(c.x() - kw / 2.0, c.y() - kh / 2.0, kw, kh), size * 0.09, size * 0.09);
            const qreal cw = size * 0.38, ct = size * 0.125;
            p.setBrush(accent);
            p.drawRoundedRect(QRectF(c.x() - cw / 2.0, c.y() - ct / 2.0, cw, ct), size * 0.03, size * 0.03);
            p.drawRoundedRect(QRectF(c.x() - ct / 2.0, c.y() - cw / 2.0, ct, cw), size * 0.03, size * 0.03);
            const qreal sw = size * 0.34, sh = size * 0.04;
            p.setBrush(QColor(255, 255, 255, 72));
            p.drawRoundedRect(QRectF(c.x() - sw / 2.0, c.y() - size * 0.03 - sh / 2.0, sw, sh), size * 0.02, size * 0.02);
            break;
        }
    }
    p.restore();
}

class HeaderEmblemWidget final : public QWidget {
public:
    explicit HeaderEmblemWidget(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(30, 30);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QRectF r(1, 1, 28, 27);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 42));
        p.drawRoundedRect(r.translated(0, 1.5), 8, 8);

        QLinearGradient g(r.topLeft(), r.bottomLeft());
        g.setColorAt(0.0, QColor::fromRgbF(0.94, 0.92, 0.87));
        g.setColorAt(1.0, QColor::fromRgbF(0.82, 0.79, 0.73));
        p.setBrush(g);
        p.setPen(QPen(QColor(0, 0, 0, 46), 0.9));
        p.drawRoundedRect(r.adjusted(0.4, 0.4, -0.4, -0.4), 8, 8);

        // Minimal drawn keyboard icon
        const QColor ink(44, 48, 56);
        QRectF kb(6.5, 9.5, 17, 10.5);
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawRoundedRect(kb, 2.2, 2.2);

        p.setBrush(QColor(235, 230, 218));
        for (int i = 0; i < 5; i++) {
            p.drawRoundedRect(QRectF(8.3 + i * 2.8, 11.4, 2.0, 1.9), 0.5, 0.5);
        }
        for (int i = 0; i < 4; i++) {
            p.drawRoundedRect(QRectF(9.1 + i * 3.1, 14.1, 2.2, 1.9), 0.5, 0.5);
        }
        p.drawRoundedRect(QRectF(10.8, 16.9, 8.4, 1.6), 0.5, 0.5);
    }
};

class StatusDotWidget final : public QWidget {
public:
    explicit StatusDotWidget(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(12, 12);
        decay_.setSingleShot(true);
        decay_.setInterval(95);
        connect(&decay_, &QTimer::timeout, this, [this]() {
            lit_ = false;
            update();
        });
    }

    void setColor(const QColor &c) {
        if (color_ != c) {
            color_ = c;
            update();
        }
    }

    void pulse() {
        lit_ = true;
        update();
        decay_.start();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c = rect().center() + QPointF(0.5, 0.5);
        if (lit_) {
            QRadialGradient glow(c, 5.8);
            glow.setColorAt(0.0, withAlpha(color_, 0.72));
            glow.setColorAt(1.0, withAlpha(color_, 0.0));
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawEllipse(c, 5.8, 5.8);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(color_);
        const qreal rad = lit_ ? 4.2 : 3.25;
        p.drawEllipse(c, rad, rad);
    }

private:
    QColor color_ = QColor(52, 199, 89);
    bool lit_ = false;
    QTimer decay_;
};

class ToggleSwitchWidget final : public QWidget {
public:
    ToggleSwitchWidget(int w, int h, QWidget *parent = nullptr)
        : QWidget(parent), w_(w), h_(h) {
        setFixedSize(w, h);
        setCursor(Qt::PointingHandCursor);
        anim_ = new QVariantAnimation(this);
        anim_->setDuration(120);
        anim_->setEasingCurve(QEasingCurve::OutCubic);
        connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            pos_ = v.toReal();
            update();
        });
    }

    void setChecked(bool on, bool animate = true) {
        if (checked_ == on) return;
        checked_ = on;
        if (animate && isVisible()) {
            anim_->stop();
            anim_->setStartValue(pos_);
            anim_->setEndValue(on ? 1.0 : 0.0);
            anim_->start();
        } else {
            anim_->stop();
            pos_ = on ? 1.0 : 0.0;
            update();
        }
    }

    bool isChecked() const { return checked_; }

    void setAccent(const QColor &c) {
        if (accent_ != c) {
            accent_ = c;
            update();
        }
    }

    void setDark(bool dark) {
        if (dark_ != dark) {
            dark_ = dark;
            update();
        }
    }

    void setOnToggled(std::function<void(bool)> cb) { onToggled_ = std::move(cb); }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            setChecked(!checked_, true);
            if (onToggled_) onToggled_(checked_);
            e->accept();
        }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track(0.5, 0.5, w_ - 1.0, h_ - 1.0);
        const QColor offCol = dark_ ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 38);
        QColor bg(
            int(std::lround(offCol.red() + (accent_.red() - offCol.red()) * pos_)),
            int(std::lround(offCol.green() + (accent_.green() - offCol.green()) * pos_)),
            int(std::lround(offCol.blue() + (accent_.blue() - offCol.blue()) * pos_)),
            int(std::lround(offCol.alpha() + (255 - offCol.alpha()) * pos_)));

        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(track, h_ / 2.0, h_ / 2.0);

        const qreal pad = 2.0;
        const qreal d = h_ - pad * 2.0;
        const qreal x = pad + (w_ - pad * 2.0 - d) * pos_;
        const QRectF knob(x, pad, d, d);

        p.setBrush(QColor(0, 0, 0, 52));
        p.drawEllipse(knob.translated(0, 0.8));
        p.setBrush(Qt::white);
        p.drawEllipse(knob);
    }

private:
    int w_, h_;
    bool checked_ = false;
    bool dark_ = false;
    qreal pos_ = 0.0;
    QColor accent_ = QColor::fromRgbF(0.23, 0.44, 0.67);
    QVariantAnimation *anim_ = nullptr;
    std::function<void(bool)> onToggled_;
};

class SegmentedTabBar final : public QWidget {
public:
    SegmentedTabBar(const QString &left, const QString &right, QWidget *parent = nullptr)
        : QWidget(parent), labels_{left, right} {
        setFixedHeight(30);
        setCursor(Qt::PointingHandCursor);
    }

    void setIndex(int idx) {
        if (idx != 0 && idx != 1) return;
        if (index_ != idx) {
            index_ = idx;
            update();
        }
    }

    int index() const { return index_; }
    void setTheme(const Theme &t) { theme_ = t; update(); }
    void setOnChanged(std::function<void(int)> cb) { onChanged_ = std::move(cb); }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            int next = (e->position().x() < width() / 2.0) ? 0 : 1;
            if (next != index_) {
                index_ = next;
                update();
                if (onChanged_) onChanged_(index_);
            }
        }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = rect();
        p.setPen(Qt::NoPen);
        p.setBrush(theme_.segmentTrack);
        p.drawRoundedRect(r, 9.5, 9.5);

        const qreal pad = 3.0;
        const qreal gap = 3.0;
        const qreal segW = (r.width() - pad * 2.0 - gap) / 2.0;
        const QRectF thumb(pad + index_ * (segW + gap), pad, segW, r.height() - pad * 2.0);

        p.setBrush(theme_.segmentShadow);
        p.drawRoundedRect(thumb.translated(0, 1.0), 7.0, 7.0);
        p.setBrush(theme_.segmentThumb);
        p.drawRoundedRect(thumb, 7.0, 7.0);

        for (int i = 0; i < 2; i++) {
            const QRectF cell(pad + i * (segW + gap), pad, segW, r.height() - pad * 2.0);
            p.setFont(uiFont(12, i == index_ ? QFont::DemiBold : QFont::Medium));
            p.setPen(i == index_ ? theme_.textPrimary : theme_.textSecondary);
            p.drawText(cell, Qt::AlignCenter, labels_[i]);
        }
    }

private:
    QString labels_[2];
    int index_ = 0;
    Theme theme_ = Theme::forDark(false);
    std::function<void(int)> onChanged_;
};

class SwitchCardWidget final : public QWidget {
public:
    SwitchCardWidget(const PackItem &pack, bool selected, const Theme &theme, QWidget *parent = nullptr)
        : QWidget(parent), pack_(pack), selected_(selected), theme_(theme) {
        setFixedHeight(78);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setToolTip(pack.name + " — " + pack.subtitle);
    }

    void setOnSelect(std::function<void()> cb) { onSelect_ = std::move(cb); }
    void setOnRemove(std::function<void()> cb) { onRemove_ = std::move(cb); }
    void setTheme(const Theme &t) { theme_ = t; update(); }
    void setSelected(bool s) { if (selected_ != s) { selected_ = s; update(); } }

protected:
    void enterEvent(QEnterEvent *) override { hovered_ = true; update(); }
    void leaveEvent(QEvent *) override { hovered_ = false; pressed_ = false; update(); }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) { pressed_ = true; update(); }
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            bool fire = pressed_ && rect().contains(e->position().toPoint());
            pressed_ = false;
            update();
            if (fire && onSelect_) onSelect_();
        }
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        if (!pack_.isCustom || !onRemove_) return;
        QMenu m(this);
        QAction *rm = m.addAction("Remove Imported Pack");
        if (m.exec(e->globalPos()) == rm) onRemove_();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
        if (pressed_) {
            p.translate(r.center());
            p.scale(0.978, 0.978);
            p.translate(-r.center());
        }

        const QColor fill = selected_
            ? withAlpha(pack_.accent, theme_.dark ? 0.16 : 0.10)
            : (hovered_ ? theme_.surfaceHover : theme_.surfaceFill);
        const QColor border = selected_
            ? withAlpha(pack_.accent, theme_.dark ? 0.85 : 0.72)
            : (hovered_ ? theme_.surfaceBorderHover : theme_.surfaceBorder);

        p.setBrush(fill);
        p.setPen(QPen(border, selected_ ? 1.5 : 1.0));
        p.drawRoundedRect(r, 10, 10);

        // Top row: switch badge + pill
        paintSwitchBadge(p, QRectF(r.left() + 10, r.top() + 8, 26, 26), pack_, theme_.dark);

        QFont bf = uiFont(9, QFont::DemiBold);
        QFontMetrics bfm(bf);
        const qreal pillW = std::min<qreal>(r.width() - 54.0, bfm.horizontalAdvance(pack_.badge) + 12.0);
        const qreal pillH = 16.0;
        const QRectF pill(r.right() - 10 - pillW, r.top() + 13, pillW, pillH);
        p.setPen(Qt::NoPen);
        p.setBrush(selected_ ? withAlpha(pack_.accent, theme_.dark ? 0.26 : 0.14) : theme_.pillBg);
        p.drawRoundedRect(pill, pillH / 2.0, pillH / 2.0);
        p.setFont(bf);
        QColor pillText = theme_.textSecondary;
        if (selected_) {
            pillText = pack_.accent;
            if (theme_.dark) {
                float h = 0, s = 0, l = 0, a = 1;
                pillText.getHslF(&h, &s, &l, &a);
                if (l < 0.62f) pillText = QColor::fromHslF(h < 0 ? 0.0f : h, std::min(1.0f, s * 1.12f), 0.62f, a);
            }
        }
        p.setPen(pillText);
        p.drawText(pill, Qt::AlignCenter, bfm.elidedText(pack_.badge, Qt::ElideRight, int(pillW - 8)));

        // Bottom text: name + subtitle
        const qreal textW = r.width() - 20.0;
        QFont nf = uiFont(12, QFont::DemiBold);
        QFontMetrics nfm(nf);
        p.setFont(nf);
        p.setPen(theme_.textPrimary);
        p.drawText(QRectF(r.left() + 10, r.top() + 41, textW, 16),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   nfm.elidedText(pack_.name, Qt::ElideRight, int(textW)));

        QFont sf = uiFont(10, QFont::Normal);
        QFontMetrics sfm(sf);
        p.setFont(sf);
        p.setPen(theme_.textSecondary);
        p.drawText(QRectF(r.left() + 10, r.top() + 57, textW, 14),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   sfm.elidedText(pack_.subtitle, Qt::ElideRight, int(textW)));
    }

private:
    PackItem pack_;
    bool selected_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    Theme theme_;
    std::function<void()> onSelect_;
    std::function<void()> onRemove_;
};

class AccentSlider final : public QSlider {
public:
    explicit AccentSlider(QWidget *parent = nullptr) : QSlider(Qt::Horizontal, parent) {
        setFixedHeight(18);
        setCursor(Qt::PointingHandCursor);
    }

    void setStyleColors(const QColor &accent, const QColor &track, bool dark) {
        accent_ = accent;
        track_ = track;
        dark_ = dark;
        update();
    }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && maximum() > minimum()) {
            const qreal pad = 7.0;
            const qreal span = std::max<qreal>(1.0, width() - pad * 2.0);
            const qreal frac = std::clamp((e->position().x() - pad) / span, 0.0, 1.0);
            setValue(minimum() + int(std::lround(frac * (maximum() - minimum()))));
            dragging_ = true;
            setSliderDown(true);
            e->accept();
            return;
        }
        QSlider::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent *e) override {
        if (dragging_ && maximum() > minimum()) {
            const qreal pad = 7.0;
            const qreal span = std::max<qreal>(1.0, width() - pad * 2.0);
            const qreal frac = std::clamp((e->position().x() - pad) / span, 0.0, 1.0);
            setValue(minimum() + int(std::lround(frac * (maximum() - minimum()))));
            e->accept();
            return;
        }
        QSlider::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent *e) override {
        if (dragging_ && e->button() == Qt::LeftButton) {
            dragging_ = false;
            setSliderDown(false);
            emit sliderReleased();
            e->accept();
            return;
        }
        QSlider::mouseReleaseEvent(e);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal pad = 7.0;
        const qreal cy = height() / 2.0;
        const qreal trackH = 4.0;
        const qreal span = std::max<qreal>(1.0, width() - pad * 2.0);
        const qreal frac = (maximum() > minimum())
            ? std::clamp(qreal(value() - minimum()) / qreal(maximum() - minimum()), 0.0, 1.0)
            : 0.0;
        const qreal kx = pad + frac * span;

        p.setPen(Qt::NoPen);
        p.setBrush(track_);
        p.drawRoundedRect(QRectF(pad, cy - trackH / 2.0, span, trackH), trackH / 2.0, trackH / 2.0);

        if (frac > 0.0) {
            p.setBrush(accent_);
            p.drawRoundedRect(QRectF(pad, cy - trackH / 2.0, std::max<qreal>(trackH, kx - pad), trackH),
                              trackH / 2.0, trackH / 2.0);
        }

        const qreal kr = 6.5;
        p.setBrush(QColor(0, 0, 0, dark_ ? 105 : 46));
        p.drawEllipse(QPointF(kx, cy + 0.9), kr, kr);
        p.setBrush(Qt::white);
        p.setPen(QPen(QColor(0, 0, 0, dark_ ? 50 : 32), 0.7));
        p.drawEllipse(QPointF(kx, cy), kr, kr);
    }

private:
    QColor accent_ = QColor::fromRgbF(0.23, 0.44, 0.67);
    QColor track_ = QColor(0, 0, 0, 28);
    bool dark_ = false;
    bool dragging_ = false;
};

class SpeakerIconButton final : public QWidget {
public:
    explicit SpeakerIconButton(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(18, 18);
        setCursor(Qt::PointingHandCursor);
    }

    void setState(bool muted, int volume, const QColor &color) {
        if (muted_ != muted || volume_ != volume || color_ != color) {
            muted_ = muted;
            volume_ = volume;
            color_ = color;
            update();
        }
    }

    void setOnClick(std::function<void()> cb) { onClick_ = std::move(cb); }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && onClick_) onClick_();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(color_);

        QPainterPath cone;
        cone.moveTo(2.0, 6.8);
        cone.lineTo(5.0, 6.8);
        cone.lineTo(8.8, 3.6);
        cone.lineTo(8.8, 14.4);
        cone.lineTo(5.0, 11.2);
        cone.lineTo(2.0, 11.2);
        cone.closeSubpath();
        p.drawPath(cone);

        if (muted_ || volume_ <= 0) {
            p.setPen(QPen(color_, 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(11.3, 6.5), QPointF(16.0, 11.2));
            p.drawLine(QPointF(16.0, 6.5), QPointF(11.3, 11.2));
            return;
        }

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(color_, 1.35, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(8.6, 6.0, 4.0, 6.0), -42 * 16, 84 * 16);
        if (volume_ >= 35) {
            p.drawArc(QRectF(9.4, 4.2, 5.8, 9.6), -45 * 16, 90 * 16);
        }
        if (volume_ >= 72) {
            p.drawArc(QRectF(10.0, 2.5, 7.2, 13.0), -48 * 16, 96 * 16);
        }
    }

private:
    bool muted_ = false;
    int volume_ = 78;
    QColor color_ = QColor(99, 99, 102);
    std::function<void()> onClick_;
};

class SculptedKeycapButton final : public QWidget {
public:
    enum class Role { Alpha, Modifier, Space, Accent };

    SculptedKeycapButton(const QString &label, uint16_t evdevCode, Role role, bool hasHomingBar, QWidget *parent = nullptr)
        : QWidget(parent), label_(label), code_(evdevCode), role_(role), hasHomingBar_(hasHomingBar) {
        setFixedHeight(33);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);

        anim_ = new QVariantAnimation(this);
        anim_->setDuration(42);
        anim_->setEasingCurve(QEasingCurve::OutQuad);
        connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            depth_ = v.toReal();
            update();
        });
    }

    uint16_t evdevCode() const { return code_; }

    void setVisuals(const QColor &accent, bool isRetroIBM, bool dark) {
        accent_ = accent;
        isRetroIBM_ = isRetroIBM;
        dark_ = dark;
        update();
    }

    void setExternallyPressed(bool down) {
        if (extDown_ != down) {
            extDown_ = down;
            syncAnim();
        }
    }

    void setCallbacks(std::function<void(uint16_t)> onPress, std::function<void(uint16_t)> onRelease) {
        onPress_ = std::move(onPress);
        onRelease_ = std::move(onRelease);
    }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && !ptrDown_) {
            ptrDown_ = true;
            syncAnim();
            if (onPress_) onPress_(code_);
        }
    }

    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && ptrDown_) {
            ptrDown_ = false;
            syncAnim();
            if (onRelease_) onRelease_(code_);
        }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        QColor topL, topD, skirt, legend;
        if (role_ == Role::Accent) {
            topL = withAlpha(accent_, 0.96);
            topD = withAlpha(accent_, 0.80);
            skirt = withAlpha(accent_, 0.55);
            legend = Qt::white;
        } else if (isRetroIBM_) {
            if (role_ == Role::Modifier) {
                topL = dark_ ? QColor::fromRgbF(0.56, 0.54, 0.50) : QColor::fromRgbF(0.78, 0.76, 0.71);
                topD = dark_ ? QColor::fromRgbF(0.49, 0.47, 0.43) : QColor::fromRgbF(0.72, 0.70, 0.65);
            } else {
                topL = dark_ ? QColor::fromRgbF(0.86, 0.84, 0.78) : QColor::fromRgbF(0.96, 0.94, 0.89);
                topD = dark_ ? QColor::fromRgbF(0.78, 0.76, 0.70) : QColor::fromRgbF(0.90, 0.88, 0.82);
            }
            skirt = dark_ ? QColor::fromRgbF(0.38, 0.36, 0.33) : QColor::fromRgbF(0.58, 0.56, 0.51);
            legend = (role_ == Role::Space) ? QColor(76, 76, 76, 166) : QColor(36, 36, 38);
        } else {
            if (dark_) {
                topL = (role_ == Role::Modifier) ? QColor(64, 64, 68) : QColor(80, 80, 84);
                topD = (role_ == Role::Modifier) ? QColor(51, 51, 54) : QColor(64, 64, 68);
                skirt = QColor(30, 30, 32);
                legend = (role_ == Role::Space) ? QColor(255, 255, 255, 108) : QColor(255, 255, 255, 230);
            } else {
                topL = (role_ == Role::Modifier) ? QColor(227, 227, 230) : QColor(252, 252, 253);
                topD = (role_ == Role::Modifier) ? QColor(212, 212, 216) : QColor(237, 237, 240);
                skirt = QColor(171, 171, 176);
                legend = (role_ == Role::Space) ? QColor(0, 0, 0, 108) : QColor(0, 0, 0, 200);
            }
        }

        const QRectF skirtRect(0, height() - 32.0, width(), 32.0);
        p.setPen(Qt::NoPen);
        p.setBrush(skirt);
        p.drawRoundedRect(skirtRect, 6.0, 6.0);

        const qreal lift = 4.2 - 3.2 * depth_;
        const QRectF faceRect(1.5, height() - 27.0 - lift, width() - 3.0, 27.0);
        QLinearGradient fg(faceRect.topLeft(), faceRect.bottomLeft());
        fg.setColorAt(0.0, topL);
        fg.setColorAt(1.0, topD);
        p.setBrush(fg);
        p.setPen(QPen(QColor(255, 255, 255, (dark_ && !isRetroIBM_) ? 32 : 116), 0.7));
        p.drawRoundedRect(faceRect.adjusted(0.3, 0.3, -0.3, -0.3), 5.0, 5.0);

        QFont f = uiFont(role_ == Role::Space ? 9 : 11, QFont::DemiBold);
        if (role_ == Role::Space) f.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
        p.setFont(f);
        p.setPen(legend);
        p.drawText(faceRect, Qt::AlignCenter, label_);

        if (hasHomingBar_) {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(legend, 0.45));
            p.drawRoundedRect(QRectF(faceRect.center().x() - 3.5, faceRect.bottom() - 5.0, 7.0, 1.5), 0.75, 0.75);
        }
    }

private:
    void syncAnim() {
        const qreal target = (ptrDown_ || extDown_) ? 1.0 : 0.0;
        if (isVisible()) {
            anim_->stop();
            anim_->setStartValue(depth_);
            anim_->setEndValue(target);
            anim_->start();
        } else {
            depth_ = target;
            update();
        }
    }

    QString label_;
    uint16_t code_;
    Role role_;
    bool hasHomingBar_;
    bool ptrDown_ = false;
    bool extDown_ = false;
    bool isRetroIBM_ = true;
    bool dark_ = false;
    qreal depth_ = 0.0;
    QColor accent_ = QColor::fromRgbF(0.23, 0.44, 0.67);
    QVariantAnimation *anim_ = nullptr;
    std::function<void(uint16_t)> onPress_;
    std::function<void(uint16_t)> onRelease_;
};

class PillButton final : public QWidget {
public:
    explicit PillButton(const QString &text, QWidget *parent = nullptr)
        : QWidget(parent), text_(text) {
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        updateGeometry();
    }

    void setText(const QString &t) {
        if (text_ != t) {
            text_ = t;
            updateGeometry();
            update();
        }
    }

    void setColors(const QColor &bg, const QColor &bgHover, const QColor &fg) {
        bg_ = bg;
        bgHover_ = bgHover;
        fg_ = fg;
        update();
    }

    void setOnClick(std::function<void()> cb) { onClick_ = std::move(cb); }

    QSize sizeHint() const override {
        QFontMetrics fm(uiFont(10, QFont::DemiBold));
        return QSize(fm.horizontalAdvance(text_) + 18, 22);
    }

protected:
    void enterEvent(QEnterEvent *) override { hovered_ = true; update(); }
    void leaveEvent(QEvent *) override { hovered_ = false; update(); }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && isEnabled() && onClick_) onClick_();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(hovered_ && isEnabled() ? bgHover_ : bg_);
        p.drawRoundedRect(rect(), height() / 2.0, height() / 2.0);
        p.setFont(uiFont(10, QFont::DemiBold));
        p.setPen(isEnabled() ? fg_ : withAlpha(fg_, 0.5));
        p.drawText(rect(), Qt::AlignCenter, text_);
    }

private:
    QString text_;
    bool hovered_ = false;
    QColor bg_ = QColor(0, 0, 0, 16);
    QColor bgHover_ = QColor(0, 0, 0, 28);
    QColor fg_ = QColor(99, 99, 102);
    std::function<void()> onClick_;
};

class RoundedCardFrame final : public QWidget {
public:
    explicit RoundedCardFrame(qreal radius = 10.0, QWidget *parent = nullptr)
        : QWidget(parent), radius_(radius) {}

    void setColors(const QColor &fill, const QColor &border) {
        fill_ = fill;
        border_ = border;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(fill_);
        p.setPen(QPen(border_, 1.0));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius_, radius_);
    }

private:
    qreal radius_;
    QColor fill_;
    QColor border_;
};

inline QIcon makeTrayIcon(bool active, bool warning, bool isMacTemplate) {
#ifdef __APPLE__
    const bool useTemplate = isMacTemplate;
#else
    (void)isMacTemplate;
    const bool useTemplate = false;
#endif
    if (useTemplate) {
        // 22x22 pt template icon rendered at 2x (44x44 px) for Retina sharpness.
        QPixmap pm(44, 44);
        pm.setDevicePixelRatio(2.0);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = active ? QColor(0, 0, 0, 255) : QColor(0, 0, 0, 130);
        p.setPen(QPen(ink, 1.65));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(2.5, 3.0, 17.0, 16.0), 3.6, 3.6);

        // Bold 'C' glyph on the keycap
        p.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(7.2, 6.8, 7.6, 7.6), 45 * 16, 270 * 16);

        // Bottom bevel lip
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawRoundedRect(QRectF(6.5, 16.2, 9.0, 1.3), 0.6, 0.6);

        if (!active) {
            p.setPen(QPen(QColor(0, 0, 0, 255), 1.9, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(3.5, 18.0), QPointF(18.5, 3.5));
        } else if (warning) {
            p.setBrush(QColor(0, 0, 0, 255));
            p.drawEllipse(QPointF(18.2, 4.0), 2.3, 2.3);
        }
        p.end();
        QIcon ic(pm);
        ic.setIsMask(true);
        return ic;
    }

    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor bg = active ? QColor(42, 50, 62) : QColor(80, 84, 92, 160);
    const QColor cap = active ? QColor(238, 232, 218) : QColor(180, 180, 180, 170);
    const QColor accent = warning ? QColor(235, 140, 30) : (active ? QColor(58, 112, 171) : QColor(130, 134, 142));

    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(4, 4, 56, 56), 14, 14);
    p.setBrush(cap);
    p.drawRoundedRect(QRectF(12, 11, 40, 38), 8, 8);
    p.setBrush(accent);
    p.drawRoundedRect(QRectF(22, 52, 20, 4), 2, 2);

    p.setPen(QPen(QColor(34, 38, 46), 5.0, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(21, 19, 22, 22), 45 * 16, 270 * 16);

    if (!active) {
        p.setPen(QPen(QColor(220, 70, 70), 5.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(12, 52, 52, 12);
    }
    return QIcon(pm);
}

} // namespace clackety
