#ifndef TOGGLESWITCH_H
#define TOGGLESWITCH_H

#include <QWidget>
#include <QPropertyAnimation>
#include <QPainter>
#include <QMouseEvent>

class ToggleSwitch : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(int offset READ offset WRITE setOffset)

public:
    explicit ToggleSwitch(const QString &labelText = "Repetition",
                          QWidget *parent = nullptr)
        : QWidget(parent),
          m_checked(false),
          m_offset(4),          // ← start offset (OFF position)
          m_label(labelText)
    {
        setFixedSize(160, 36);
        setCursor(Qt::PointingHandCursor);
        setToolTip("Toggle Repetition ON/OFF");

        m_animation = new QPropertyAnimation(this, "offset", this);
        m_animation->setDuration(200);
        m_animation->setEasingCurve(QEasingCurve::InOutCubic);
    }

    // ── State ───────────────────────────────────────────────
    bool isChecked() const { return m_checked; }

    void setChecked(bool checked)
    {
        if (m_checked == checked) return;
        m_checked = checked;
        animateTo(checked);
        update();
        emit toggled(m_checked);
    }

    // ── Property for animation ──────────────────────────────
    int offset() const { return m_offset; }
    void setOffset(int o) { m_offset = o; update(); }

    // ── Label text ──────────────────────────────────────────
    void setLabel(const QString &text)
    {
        m_label = text;
        update();
    }

signals:
    void toggled(bool checked);

protected:
    // ── Paint ───────────────────────────────────────────────
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        // ── Dimensions ──────────────────────────────────────
        const int trackW  = 56;
        const int trackH  = 26;
        const int trackX  = 0;
        const int trackY  = (height() - trackH) / 2;
        const int thumbSz = 20;
        const int thumbY  = trackY + (trackH - thumbSz) / 2;

        // ── Track ───────────────────────────────────────────
        QColor trackColor = m_checked
                ? QColor("#00b894")   // ON  – green
                : QColor("#2a2a4a");  // OFF – dark

        // Glow under track when ON
        if (m_checked) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 184, 148, 40));
            p.drawRoundedRect(trackX - 2, trackY - 2,
                              trackW + 4, trackH + 4,
                              (trackH + 4) / 2.0,
                              (trackH + 4) / 2.0);
        }

        p.setPen(QPen(m_checked
                      ? QColor("#00cec9")
                      : QColor("#533483"), 1.5));
        p.setBrush(trackColor);
        p.drawRoundedRect(trackX, trackY,
                          trackW, trackH,
                          trackH / 2.0, trackH / 2.0);

        // ── Track label  ON / OFF ────────────────────────────
        QFont trackFont = p.font();
        trackFont.setPointSize(7);
        trackFont.setBold(true);
        p.setFont(trackFont);

        if (m_checked) {
            p.setPen(QColor("#ffffff"));
            p.drawText(QRect(trackX + 5, trackY,
                             trackW / 2, trackH),
                       Qt::AlignVCenter | Qt::AlignLeft,
                       "ON");
        } else {
            p.setPen(QColor("#888888"));
            p.drawText(QRect(trackX + trackW / 2, trackY,
                             trackW / 2 - 4, trackH),
                       Qt::AlignVCenter | Qt::AlignRight,
                       "OFF");
        }

        // ── Thumb ───────────────────────────────────────────
        // Shadow
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawEllipse(trackX + m_offset + 1,
                      thumbY + 2,
                      thumbSz, thumbSz);

        // Thumb body
        QRadialGradient thumbGrad(
            trackX + m_offset + thumbSz / 2.0,
            thumbY  + thumbSz / 2.0,
            thumbSz / 2.0);
        thumbGrad.setColorAt(0.0, QColor("#ffffff"));
        thumbGrad.setColorAt(1.0, m_checked
                             ? QColor("#d0f5ee")
                             : QColor("#cccccc"));

        p.setPen(QPen(m_checked
                      ? QColor("#00b894")
                      : QColor("#444466"), 1));
        p.setBrush(thumbGrad);
        p.drawEllipse(trackX + m_offset,
                      thumbY,
                      thumbSz, thumbSz);

        // ── Label text to the right of switch ───────────────
        QFont labelFont = p.font();
        labelFont.setPointSize(10);
        labelFont.setBold(true);
        p.setFont(labelFont);
        p.setPen(m_checked ? QColor("#00b894") : QColor("#b0b0b0"));
        p.drawText(QRect(trackW + 10, 0,
                         width() - trackW - 10, height()),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   m_label);
    }

    // ── Click ───────────────────────────────────────────────
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            setChecked(!m_checked);
    }

private:
    void animateTo(bool checked)
    {
        // Thumb travels from x=4 (OFF) to x=32 (ON)
        // trackW=56, thumbSz=20 → max offset = 56-20-4 = 32
        m_animation->stop();
        m_animation->setStartValue(m_offset);
        m_animation->setEndValue(checked ? 32 : 4);
        m_animation->start();
    }

    bool                 m_checked;
    int                  m_offset;
    QString              m_label;
    QPropertyAnimation  *m_animation;
};

#endif // TOGGLESWITCH_H
