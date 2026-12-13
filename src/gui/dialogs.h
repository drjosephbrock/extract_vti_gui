#pragma once

#include "app/project.h"

#include <QDialog>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;

// New Box (ADR 0014): around the zones selected in the zone list, around every visible zone, or
// from a typed centre and size. Margin and voxel size are worked out by the caller.
class NewBoxDialog : public QDialog {
    Q_OBJECT
public:
    enum class Mode { SelectedZones, VisibleZones, Typed };
    NewBoxDialog(bool haveSelectedZones, QWidget* parent = nullptr);

    Mode mode() const;
    double marginFraction() const; // of the zones' largest extent
    ExtractionBox::Vec3 center() const;
    ExtractionBox::Vec3 size() const;

private:
    QButtonGroup* m_mode = nullptr;
    QDoubleSpinBox* m_margin = nullptr;
    QDoubleSpinBox* m_center[3] = {};
    QDoubleSpinBox* m_size[3] = {};
};

// Export (ADR 0005, 0010): folder, file name pattern, boxes, variables, precision, velocity.
class ExportDialog : public QDialog {
    Q_OBJECT
public:
    ExportDialog(const Project& project, QWidget* parent = nullptr);

    Project::ExportSettings settings() const;
    std::vector<int> boxes() const;

private:
    void accept() override;

    const Project& m_project;
    QLineEdit* m_folder = nullptr;
    QLineEdit* m_pattern = nullptr;
    QListWidget* m_boxes = nullptr;
    QListWidget* m_variables = nullptr;
    QComboBox* m_precision = nullptr;
    QCheckBox* m_velocity = nullptr;
};
