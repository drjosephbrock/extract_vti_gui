#include "gui/preferences.h"

#include "gui/action_icons.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

const QString kCustom = QStringLiteral("Custom");

// L3Dv2's keys (src/core/preferences.cpp), so the two programs read alike.
constexpr auto kTheme = "preferences/colors/theme";
constexpr auto kGradient = "preferences/colors/gradient";
constexpr auto kBackground1 = "preferences/colors/background1";
constexpr auto kBackground2 = "preferences/colors/background2";
constexpr auto kHovered = "preferences/colors/hovered";
constexpr auto kSelected = "preferences/colors/selected";

QColor readColor(const QSettings& s, const char* key, const QColor& fallback)
{
    const QColor c(s.value(key).toString());
    return c.isValid() ? c : fallback;
}

} // namespace

namespace preferences {

const std::vector<Theme>& themes()
{
    static const std::vector<Theme> list = {
        {QStringLiteral("Gray"), GradientStyle::Vertical, {150, 150, 150}, {225, 225, 225}},
        {QStringLiteral("Dark"), GradientStyle::Vertical, {25, 25, 30}, {85, 85, 95}},
        {QStringLiteral("Sky"), GradientStyle::Vertical, {70, 110, 170}, {220, 230, 245}},
        {QStringLiteral("Paper"), GradientStyle::Vertical, {255, 255, 255}, {255, 255, 255}},
    };
    return list;
}

QStringList gradientNames()
{
    return {QObject::tr("Top to bottom"),         QObject::tr("Left to right"),
            QObject::tr("Top-left to bottom-right"), QObject::tr("Bottom-left to top-right"),
            QObject::tr("From top-left corner"),  QObject::tr("From top-right corner"),
            QObject::tr("From bottom-left corner"), QObject::tr("From bottom-right corner")};
}

} // namespace preferences

Preferences Preferences::load()
{
    Preferences p;
    const QSettings s;
    p.theme = s.value(kTheme, p.theme).toString();
    bool ok = false;
    const int g = s.value(kGradient, static_cast<int>(p.gradient)).toInt(&ok);
    if (ok && g >= 0 && g <= static_cast<int>(GradientStyle::BottomRight))
        p.gradient = static_cast<GradientStyle>(g);
    p.background1 = readColor(s, kBackground1, p.background1);
    p.background2 = readColor(s, kBackground2, p.background2);
    p.hovered = readColor(s, kHovered, p.hovered);
    p.selected = readColor(s, kSelected, p.selected);
    return p;
}

void Preferences::save() const
{
    QSettings s;
    s.setValue(kTheme, theme);
    s.setValue(kGradient, static_cast<int>(gradient));
    s.setValue(kBackground1, background1.name());
    s.setValue(kBackground2, background2.name());
    s.setValue(kHovered, hovered.name());
    s.setValue(kSelected, selected.name());
}

PreferencesDialog::PreferencesDialog(const Preferences& current, QWidget* parent)
    : QDialog(parent)
    , m_work(current)
{
    setWindowTitle(tr("Preferences"));
    auto* tabs = new QTabWidget(this);

    // ---- Colours ----
    auto* colors = new QWidget;
    auto* form = new QFormLayout(colors);
    m_theme = new QComboBox;
    m_theme->setObjectName(QStringLiteral("theme"));
    m_theme->addItem(kCustom);
    for (const preferences::Theme& t : preferences::themes())
        m_theme->addItem(t.name);
    connect(m_theme, &QComboBox::activated, this, [this](int index) { chooseTheme(m_theme->itemText(index)); });
    m_refreshers.push_back([this] { m_theme->setCurrentText(m_work.theme); });
    form->addRow(tr("Theme:"), m_theme);

    auto* gradient = new QComboBox;
    gradient->setObjectName(QStringLiteral("gradient"));
    gradient->addItems(preferences::gradientNames());
    connect(gradient, &QComboBox::activated, this, [this](int index) {
        m_work.gradient = static_cast<GradientStyle>(index);
        m_work.theme = kCustom;
        refresh();
    });
    m_refreshers.push_back([this, gradient] { gradient->setCurrentIndex(static_cast<int>(m_work.gradient)); });
    form->addRow(tr("Background gradient:"), gradient);

    auto* pair = new QWidget;
    auto* pairLayout = new QHBoxLayout(pair);
    pairLayout->setContentsMargins(0, 0, 0, 0);
    pairLayout->addWidget(colorButton(&Preferences::background1));
    pairLayout->addWidget(colorButton(&Preferences::background2));
    pairLayout->addStretch();
    form->addRow(tr("Background colours:"), pair);
    form->addRow(tr("Under the cursor:"), colorButton(&Preferences::hovered));
    form->addRow(tr("Selected:"), colorButton(&Preferences::selected));
    auto* note = new QLabel(tr("For a plain background, give both background colours the same value (as Paper does)."));
    note->setWordWrap(true);
    form->addRow(note);
    tabs->addTab(colors, tr("Colours"));

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply | QDialogButtonBox::Reset, this);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &PreferencesDialog::apply);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, this, [this] {
        m_work = Preferences{};
        refresh();
    });
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
    refresh();
}

void PreferencesDialog::chooseTheme(const QString& name)
{
    m_work.theme = name;
    for (const preferences::Theme& t : preferences::themes()) {
        if (t.name == name) {
            m_work.gradient = t.gradient;
            m_work.background1 = t.first;
            m_work.background2 = t.second;
        }
    }
    refresh();
}

void PreferencesDialog::apply()
{
    emit applied(m_work);
}

void PreferencesDialog::refresh()
{
    for (const auto& refresher : m_refreshers)
        refresher();
}

QToolButton* PreferencesDialog::colorButton(QColor Preferences::* member)
{
    auto* button = new QToolButton;
    button->setAccessibleName(tr("Choose colour"));
    connect(button, &QToolButton::clicked, this, [this, member] {
        const QColor chosen = QColorDialog::getColor(m_work.*member, this, tr("Choose Colour"));
        if (!chosen.isValid())
            return;
        m_work.*member = chosen;
        m_work.theme = kCustom;
        refresh();
    });
    m_refreshers.push_back([this, button, member] { button->setIcon(colorSwatch(m_work.*member)); });
    return button;
}
