#pragma once

#include <QColor>
#include <QDialog>
#include <QString>

#include <functional>
#include <vector>

class QComboBox;
class QToolButton;

// Application preferences, kept in QSettings (not in sessions: they belong to the user, not the
// case). The look follows L3Dv2's Edit > Preferences > Colors: the same themes, gradient styles,
// defaults and keys ("preferences/colors/...").

// Background gradient: the first colour sits at the start edge or corner, the second at the opposite one.
enum class GradientStyle { Vertical, Horizontal, DiagonalDown, DiagonalUp, TopLeft, TopRight, BottomLeft, BottomRight };

struct Preferences {
    QString theme = QStringLiteral("Gray"); // a theme's name, or "Custom"
    GradientStyle gradient = GradientStyle::Vertical;
    QColor background1{150, 150, 150};
    QColor background2{225, 225, 225};
    QColor hovered{0, 210, 255};  // the box under the cursor (cyan, as L3Dv2)
    QColor selected{255, 255, 0}; // the selected box (yellow, as L3Dv2)

    static Preferences load(); // missing or unreadable keys keep their defaults
    void save() const;
    bool operator==(const Preferences&) const = default;
};

namespace preferences {

struct Theme {
    QString name;
    GradientStyle gradient;
    QColor first, second;
};
const std::vector<Theme>& themes(); // L3Dv2's: Gray (the default), Dark, Sky, Paper
QStringList gradientNames();        // in GradientStyle order

} // namespace preferences

// Edit > Preferences (Cmd+, / Ctrl+,), laid out as L3Dv2's: a Colours tab, then OK, Cancel,
// Apply and Reset (back to the defaults, applied with Apply or OK). Apply and OK emit applied();
// whoever opened the dialog shows and saves the preferences.
class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(const Preferences& current, QWidget* parent = nullptr);
    const Preferences& preferences() const { return m_work; }

    // For tests: pick a theme by name as the Theme box does.
    void chooseTheme(const QString& name);
    void apply();

signals:
    void applied(const Preferences& preferences);

private:
    void refresh();
    QToolButton* colorButton(QColor Preferences::* member);

    Preferences m_work;
    QComboBox* m_theme = nullptr;
    std::vector<std::function<void()>> m_refreshers;
};
