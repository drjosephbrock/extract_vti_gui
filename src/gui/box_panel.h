#pragma once

#include "app/project.h"

#include <QWidget>

#include <map>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QToolButton;

// The box editor (ADR 0014): the boxes in a list (stale ones marked), the selected one's
// properties beside it. Live, not modal: every committed field is one undoable edit, so the
// editor, the gizmo and undo stay in step.
class BoxPanel : public QWidget {
    Q_OBJECT
public:
    explicit BoxPanel(Project* project, QWidget* parent = nullptr);

signals:
    void newBoxRequested();

private:
    void rebuildList();
    void refreshForm();
    void commit(const QString& text, const std::function<void(BoxItem&)>& change);
    QString infoText(const BoxItem& box) const;

    Project* m_project;
    QListWidget* m_list = nullptr;
    QPushButton* m_duplicate = nullptr;
    QPushButton* m_delete = nullptr;
    QGroupBox* m_form = nullptr;
    QLineEdit* m_name = nullptr;
    QDoubleSpinBox* m_center[3] = {};
    QDoubleSpinBox* m_size[3] = {};
    QDoubleSpinBox* m_rotation[3] = {};
    QDoubleSpinBox* m_voxel = nullptr;
    QPushButton* m_suggest = nullptr;
    QLabel* m_info = nullptr;
    QComboBox* m_mode = nullptr;
    QSlider* m_slice[3] = {};
    QCheckBox* m_visible = nullptr;
    QCheckBox* m_outline = nullptr;
    QToolButton* m_color = nullptr;
    std::map<int, Quaternion::Vec3> m_euler; // last Euler angles shown per box (continuity)
    std::optional<BoxItem> m_sliderStart;    // the box when a slice slider was pressed
    bool m_refreshing = false;
};
