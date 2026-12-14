#pragma once

#include "gui/viewport.h"

#include <QWidget>

#include <map>
#include <vector>

class QPushButton;
class QTableWidget;

// The grid's boundary zones (ADR 0009): show/hide, opacity and colour per zone. Selected rows are
// what New Box > "Around the selected zones" uses (ADR 0014).
//
// By default the zones named like walls ("wall" in the name) are shown and the rest hidden, so the
// far field doesn't box the body in; with no such name, every zone is shown.
class ZonePanel : public QWidget {
    Q_OBJECT
public:
    explicit ZonePanel(QWidget* parent = nullptr);

    void setZones(const std::vector<us3d::Zone>& zones); // resets the styles
    const std::map<int, Viewport::ZoneStyle>& styles() const { return m_styles; }
    void setStyle(int zoneId, const Viewport::ZoneStyle& style); // e.g. from a session
    std::vector<int> selectedZones() const;
    std::vector<int> visibleZones() const;

public slots:
    // Shows the selected zones and hides the rest (also on the table's right-click menu).
    void showSelectedOnly();
    void showAll();

signals:
    void zoneStyleChanged(int zoneId, const Viewport::ZoneStyle& style);

private:
    void rebuild();
    void showZones(const std::vector<int>& ids); // these shown, the rest hidden

    QTableWidget* m_table = nullptr;
    QPushButton* m_showSelected = nullptr;
    std::vector<us3d::Zone> m_zones;
    std::map<int, Viewport::ZoneStyle> m_styles;
    bool m_building = false;
};
