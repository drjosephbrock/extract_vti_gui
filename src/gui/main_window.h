#pragma once

#include "app/project.h"
#include "app/session.h"
#include "gui/preferences.h"
#include "gui/transform_gizmo.h"

#include <QFutureWatcher>
#include <QMainWindow>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class BoxPanel;
class QAction;
class QComboBox;
class QLabel;
class QProgressBar;
class TransferFunctionPanel;
class Viewport;
class ZonePanel;

// The main window (ADR 0013, the solver_set_bcs layout): toolbar, viewport in the middle, zones
// and boxes on the left, the transfer function on the right, progress in the status bar.
// Loading, Compute and Export run on a worker thread, one job at a time; Cancel stops the
// current Compute or Export between boxes.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    Project& project() { return m_project; }
    Viewport* viewport() const { return m_viewport; }

    // The toolbar commands without their file dialogs: start the job, false if one is running.
    // `then` runs on the GUI thread when the job is over: true if the file is now in use.
    bool openGrid(const QString& file, std::function<void(bool ok)> then = {});
    bool openDatafile(const QString& file, std::function<void(bool ok)> then = {});
    // Sessions (ADR 0011). Opening reads the grid and datafile again (two jobs; waitForJob
    // waits for both) and leaves every box stale. No "save changes?" prompt here: the menu
    // commands ask first.
    bool openSession(const QString& file);
    bool saveSession(const QString& file);
    Session currentSession() const;
    const QString& sessionPath() const { return m_sessionPath; }
    // Waits for the running job (for the test driver): true unless it failed or was cancelled.
    bool waitForJob();
    // Adds and selects an axis-aligned box with the suggested voxel size; returns its id.
    int createBox(ExtractionBox::Vec3 center, ExtractionBox::Vec3 size);
    // Starts exporting `boxes` with `settings` (stored as the project's export settings).
    bool exportBoxes(const std::vector<int>& boxes, const Project::ExportSettings& settings);

public slots:
    void openGridDialog();
    void openDatafileDialog();
    void newBox();
    void compute(bool selectedOnly);
    void cancelJob();
    void exportDialog();
    void openSessionDialog();
    bool saveSessionAs();
    bool save();
    void importBoxesDialog();
    void preferencesDialog();
    void applyPreferences(const Preferences& p); // viewport background and highlight colours
    const Preferences& preferences() const { return m_preferences; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void buildActions();
    void buildLayout();
    void connectProject();
    void updateActions();
    // Gizmo on the selected box, but only while that box is drawn (visible, outlines on).
    void updateGizmo();
    void updateIcons(); // re-tint the toolbar icons for the palette
    void updateRunAndVariableCombos();
    void refreshPreview(int id);
    void setModified(bool modified);
    bool maybeSave(); // false: the user cancelled
    void updateTitle();
    void addRecentSession(const QString& file);
    void applySession(const Session& session, const QString& file);
    QString locate(const QString& path, const QString& what, const QString& filter); // "" if skipped

    // Starts `work` on a worker thread; `done` runs on the GUI thread with its error ("" on success).
    using Work = std::function<void(const std::function<void(double)>& progress, const std::atomic<bool>& cancel)>;
    bool startJob(const QString& what, Work work, std::function<void(const QString& error)> done);
    void setProgress(double fraction);

    void onGizmoDragStarted();
    void onGizmoDragged(TransformGizmo::Part part, double amount, bool coarse);
    void onGizmoDragFinished(bool cancelled);
    // The axis-aligned bounds of the zones' faces: centre and size.
    std::optional<std::pair<ExtractionBox::Vec3, ExtractionBox::Vec3>> boundsOfZones(const std::vector<int>& zoneIds) const;

    Project m_project;
    Viewport* m_viewport = nullptr;
    ZonePanel* m_zones = nullptr;
    BoxPanel* m_boxes = nullptr;
    TransferFunctionPanel* m_tf = nullptr;
    QComboBox* m_runCombo = nullptr;
    QComboBox* m_variableCombo = nullptr;
    QLabel* m_status = nullptr;
    QProgressBar* m_progress = nullptr;

    QAction* m_openGrid = nullptr;
    QAction* m_openData = nullptr;
    QAction* m_newBox = nullptr;
    QAction* m_deleteBox = nullptr;
    QAction* m_compute = nullptr;
    QAction* m_computeSelected = nullptr;
    QAction* m_cancel = nullptr;
    QAction* m_export = nullptr;
    QAction* m_perspective = nullptr;
    QAction* m_outlines = nullptr;
    Preferences m_preferences;
    QAction* m_saveSession = nullptr;
    QMenu* m_recent = nullptr;

    QString m_sessionPath;
    bool m_modified = false;
    bool m_loadingSession = false;

    // The running job.
    QFutureWatcher<QString> m_job;
    std::shared_ptr<std::atomic<bool>> m_cancelFlag;
    std::function<void(const QString&)> m_jobDone;
    bool m_jobOk = true;
    bool m_jobPending = false; // from startJob until its `done` has run (the worker may finish first)

    // A gizmo drag: the box at the press (the drag is one undo step from it).
    std::optional<BoxItem> m_dragStart;
    // What each box's preview was last drawn with, to redraw only when that changes.
    struct Shown {
        DisplayMode mode;
        std::array<double, 3> slices;
    };
    std::map<int, Shown> m_shown;
    bool m_updatingCombos = false;
};
