#include "gui/preferences.h"

#include "gui/action_icons.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

const QString kCustom = QStringLiteral("Custom");

} // namespace

namespace preferences {

std::vector<Background> backgroundPresets()
{
    return {
        {QStringLiteral("Light Grey Gradient"), true, QColor(150, 150, 150), QColor(225, 225, 225)},
        {QStringLiteral("Dark Grey Gradient"), true, QColor(20, 20, 24), QColor(85, 87, 95)},
        {QStringLiteral("Blue-Grey Gradient"), true, QColor(32, 36, 60), QColor(118, 128, 160)},
        {QStringLiteral("Sky Gradient"), true, QColor(120, 160, 210), QColor(235, 240, 248)},
        {QStringLiteral("Slate"), false, QColor(82, 87, 110), QColor(82, 87, 110)},
        {QStringLiteral("Dark Grey"), false, QColor(50, 50, 55), QColor(50, 50, 55)},
        {QStringLiteral("White"), false, QColor(255, 255, 255), QColor(255, 255, 255)},
        {QStringLiteral("Black"), false, QColor(0, 0, 0), QColor(0, 0, 0)},
    };
}

Background loadBackground()
{
    const Background fallback = backgroundPresets().front();
    QSettings s;
    s.beginGroup(QStringLiteral("background"));
    Background b;
    b.preset = s.value("preset", fallback.preset).toString();
    b.gradient = s.value("gradient", fallback.gradient).toBool();
    b.top = QColor(s.value("top", fallback.top.name()).toString());
    b.bottom = QColor(s.value("bottom", fallback.bottom.name()).toString());
    if (!b.top.isValid() || !b.bottom.isValid())
        return fallback;
    return b;
}

void saveBackground(const Background& b)
{
    QSettings s;
    s.beginGroup(QStringLiteral("background"));
    s.setValue("preset", b.preset);
    s.setValue("gradient", b.gradient);
    s.setValue("top", b.top.name());
    s.setValue("bottom", b.bottom.name());
}

} // namespace preferences

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
    , m_background(preferences::loadBackground())
    , m_original(m_background)
{
    setWindowTitle(tr("Preferences"));
    m_preset = new QComboBox;
    m_preset->setObjectName(QStringLiteral("backgroundPreset"));
    for (const Background& p : preferences::backgroundPresets())
        m_preset->addItem(p.preset);
    m_preset->addItem(kCustom);
    m_gradient = new QCheckBox(tr("Gradient"));
    m_top = new QToolButton;
    m_bottom = new QToolButton;
    m_topLabel = new QLabel(tr("Top"));
    m_bottomLabel = new QLabel(tr("Bottom"));
    m_preview = new QLabel;
    m_preview->setFixedSize(220, 90);
    m_preview->setFrameShape(QFrame::StyledPanel);

    auto* colors = new QHBoxLayout;
    colors->addWidget(m_topLabel);
    colors->addWidget(m_top);
    colors->addSpacing(12);
    colors->addWidget(m_bottomLabel);
    colors->addWidget(m_bottom);
    colors->addStretch();
    auto* reset = new QPushButton(tr("Default"));
    auto* group = new QGroupBox(tr("Viewport Background"));
    auto* form = new QFormLayout(group);
    form->addRow(tr("Preset"), m_preset);
    form->addRow(QString(), m_gradient);
    form->addRow(tr("Colours"), colors);
    form->addRow(tr("Preview"), m_preview);
    form->addRow(QString(), reset);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(group);
    layout->addStretch();
    layout->addWidget(buttons);

    connect(m_preset, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        if (m_refreshing)
            return;
        for (const Background& p : preferences::backgroundPresets())
            if (p.preset == name)
                return setBackground(p);
        Background b = m_background; // Custom: keep the colours, start editing them
        b.preset = kCustom;
        setBackground(b);
    });
    connect(m_gradient, &QCheckBox::toggled, this, [this](bool on) {
        if (m_refreshing)
            return;
        Background b = m_background;
        b.gradient = on;
        b.preset = kCustom;
        setBackground(b);
    });
    const auto pick = [this](bool top) {
        Background b = m_background;
        QColor& c = top ? b.top : b.bottom;
        const QColor chosen = QColorDialog::getColor(c, this, top ? tr("Top colour") : tr("Background colour"));
        if (!chosen.isValid())
            return;
        c = chosen;
        b.preset = kCustom;
        setBackground(b);
    };
    connect(m_top, &QToolButton::clicked, this, [pick] { pick(true); });
    connect(m_bottom, &QToolButton::clicked, this, [pick] { pick(false); });
    connect(reset, &QPushButton::clicked, this, [this] { setBackground(preferences::backgroundPresets().front()); });
    refresh();
}

void PreferencesDialog::setBackground(const Background& b)
{
    m_background = b;
    refresh();
    emit backgroundChanged(b);
}

void PreferencesDialog::refresh()
{
    m_refreshing = true;
    const Background& b = m_background;
    m_preset->setCurrentText(b.preset);
    m_gradient->setChecked(b.gradient);
    m_top->setIcon(colorSwatch(b.top));
    m_bottom->setIcon(colorSwatch(b.bottom));
    m_top->setVisible(b.gradient);
    m_topLabel->setVisible(b.gradient);
    m_bottomLabel->setText(b.gradient ? tr("Bottom") : tr("Colour"));
    QPixmap preview(m_preview->size() * devicePixelRatioF());
    preview.setDevicePixelRatio(devicePixelRatioF());
    QPainter p(&preview);
    const QRectF r(QPointF(0, 0), QSizeF(m_preview->size()));
    if (b.gradient) {
        QLinearGradient g(r.topLeft(), r.bottomLeft());
        g.setColorAt(0.0, b.top);
        g.setColorAt(1.0, b.bottom);
        p.fillRect(r, g);
    } else {
        p.fillRect(r, b.bottom);
    }
    p.end();
    m_preview->setPixmap(preview);
    m_refreshing = false;
}

void PreferencesDialog::accept()
{
    preferences::saveBackground(m_background);
    QDialog::accept();
}

void PreferencesDialog::reject()
{
    if (m_background.top != m_original.top || m_background.bottom != m_original.bottom ||
        m_background.gradient != m_original.gradient)
        emit backgroundChanged(m_original);
    QDialog::reject();
}
