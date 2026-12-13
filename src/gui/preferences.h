#pragma once

#include <QColor>
#include <QDialog>
#include <QString>

#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QToolButton;

// Application preferences, kept in QSettings (not in sessions: they belong to the user, not the
// case). For now: the viewport background.

struct Background {
    QString preset;     // a preset's name, or "Custom"
    bool gradient = true;
    QColor top;         // gradient only
    QColor bottom;      // the colour when solid
};

namespace preferences {

std::vector<Background> backgroundPresets(); // the first is the default
Background loadBackground();
void saveBackground(const Background& background);

} // namespace preferences

// Preferences (Cmd+, / Ctrl+,). Changes show in the viewport as they're made; Cancel puts back
// what was there.
class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(QWidget* parent = nullptr);
    Background background() const { return m_background; }

    void accept() override;
    void reject() override;

signals:
    void backgroundChanged(const Background& background);

private:
    void setBackground(const Background& background); // updates the controls and emits
    void refresh();

    Background m_background, m_original;
    QComboBox* m_preset = nullptr;
    QCheckBox* m_gradient = nullptr;
    QLabel* m_topLabel = nullptr;
    QLabel* m_bottomLabel = nullptr;
    QToolButton* m_top = nullptr;
    QToolButton* m_bottom = nullptr;
    QLabel* m_preview = nullptr;
    bool m_refreshing = false;
};
