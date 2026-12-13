#include "gui/main_window.h"

#include "app/jobs.h"
#include "gui/action_icons.h"
#include "gui/box_panel.h"
#include "gui/dialogs.h"
#include "gui/preferences.h"
#include "gui/transfer_function_panel.h"
#include "gui/viewport.h"
#include "gui/zone_panel.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QSettings>
#include <QShortcut>
#include <QStatusBar>
#include <QToolBar>
#include <QVTKOpenGLNativeWidget.h>
#include <QtConcurrent/QtConcurrentRun>

#include <cmath>

namespace {

QString boxes(size_t n)
{
    return n == 1 ? QObject::tr("1 box") : QObject::tr("%1 boxes").arg(n);
}

QString cellsText(int64_t n)
{
    return QLocale().toString(static_cast<qlonglong>(n));
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("Extract VTI"));
    m_viewport = new Viewport(this);
    setCentralWidget(m_viewport->widget());
    m_zones = new ZonePanel;
    m_boxes = new BoxPanel(&m_project);
    m_tf = new TransferFunctionPanel(&m_project);
    buildActions();
    buildLayout();
    connectProject();

    connect(&m_job, &QFutureWatcher<QString>::finished, this, [this] {
        const QString error = m_job.result();
        const bool cancelled = m_cancelFlag && *m_cancelFlag;
        m_jobOk = error.isEmpty() && !cancelled;
        m_jobPending = false; // before `done`, which may start the next job
        m_progress->hide();
        m_cancel->setEnabled(false);
        auto done = std::move(m_jobDone);
        m_jobDone = {};
        if (done)
            done(error);
        if (cancelled)
            statusBar()->showMessage(tr("Cancelled"), 4000);
        updateActions();
    });

    connect(m_viewport, &Viewport::boxPicked, &m_project, &Project::setSelectedBox);
    connect(m_viewport, &Viewport::gizmoDragStarted, this, &MainWindow::onGizmoDragStarted);
    connect(m_viewport, &Viewport::gizmoDragged, this, &MainWindow::onGizmoDragged);
    connect(m_viewport, &Viewport::gizmoDragFinished, this, &MainWindow::onGizmoDragFinished);
    connect(m_zones, &ZonePanel::zoneStyleChanged, m_viewport, &Viewport::setZoneStyle);
    connect(m_zones, &ZonePanel::zoneStyleChanged, this, [this] { setModified(true); });
    connect(m_boxes, &BoxPanel::newBoxRequested, this, &MainWindow::newBox);

    QSettings settings;
    restoreGeometry(settings.value("window/geometry").toByteArray());
    restoreState(settings.value("window/state").toByteArray());
    if (!settings.contains("window/geometry"))
        resize(1400, 860);
    applyPreferences(Preferences::load());
    m_outlines->setChecked(settings.value("view/outlines", true).toBool());
    updateTitle();
    updateActions();
}

MainWindow::~MainWindow() = default;

// ---------------------------------------------------------------------------------------------
// Layout

void MainWindow::buildActions()
{
    const QColor fg = palette().color(QPalette::ButtonText);
    const auto action = [&](const QString& text, const QString& icon, const QKeySequence& key, auto slot) {
        auto* a = new QAction(actionIcon(icon, fg), text, this);
        a->setProperty("iconId", icon); // re-tinted on a light/dark switch (updateIcons)
        if (!key.isEmpty())
            a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    QAction* openSessionAction = action(tr("Open Session..."), QStringLiteral("open_session"), QKeySequence::Open,
                                  &MainWindow::openSessionDialog);
    m_saveSession = action(tr("Save Session"), QStringLiteral("save_session"), QKeySequence::Save, &MainWindow::save);
    QAction* saveAs = action(tr("Save Session As..."), QStringLiteral("save_session_as"), QKeySequence::SaveAs,
                             &MainWindow::saveSessionAs);
    QAction* importBoxes = action(tr("Import Boxes..."), QStringLiteral("import_boxes"), QKeySequence(),
                                  &MainWindow::importBoxesDialog);
    importBoxes->setToolTip(tr("Add the boxes from another session"));
    m_openGrid = action(tr("Open Grid..."), QStringLiteral("open_grid"), QKeySequence(tr("Ctrl+Shift+G")),
                        &MainWindow::openGridDialog);
    m_openData = action(tr("Open Datafile..."), QStringLiteral("open_data"), QKeySequence(tr("Ctrl+Shift+O")),
                        &MainWindow::openDatafileDialog);
    m_export = action(tr("Export VTI..."), QStringLiteral("export"), QKeySequence(tr("Ctrl+E")), &MainWindow::exportDialog);
    m_newBox = action(tr("New Box..."), QStringLiteral("new_box"), QKeySequence(tr("Ctrl+B")), &MainWindow::newBox);
    m_deleteBox = action(tr("Delete Box"), QStringLiteral("delete_box"), QKeySequence::Delete,
                         [this] { m_project.deleteBox(m_project.selectedBox()); });
    m_compute = action(tr("Compute"), QStringLiteral("compute"), QKeySequence(tr("Ctrl+R")), [this] { compute(false); });
    m_compute->setToolTip(tr("Compute the previews of every visible stale box"));
    m_computeSelected = action(tr("Compute Selected"), QStringLiteral("compute_selected"), QKeySequence(tr("Ctrl+Shift+R")),
                               [this] { compute(true); });
    m_cancel = action(tr("Cancel"), QStringLiteral("cancel"), QKeySequence(), &MainWindow::cancelJob);
    m_cancel->setEnabled(false);
    // Delete or Backspace (the Mac's delete key); text fields keep theirs.
    m_deleteBox->setShortcuts({QKeySequence::Delete, QKeySequence(Qt::Key_Backspace)});

    QAction* undo = m_project.undoStack()->createUndoAction(this, tr("Undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction* redo = m_project.undoStack()->createRedoAction(this, tr("Redo"));
    redo->setShortcut(QKeySequence::Redo);

    // Ctrl is Cmd on macOS: Cmd+F / Ctrl+F, Cmd+A / Ctrl+A.
    QAction* fit = action(tr("Fit All"), QStringLiteral("fit_all"), QKeySequence(Qt::CTRL | Qt::Key_F),
                          [this] { m_viewport->fitAll(); });
    QAction* align = action(tr("Align to Closest Axis"), QStringLiteral("align_axis"), QKeySequence(Qt::CTRL | Qt::Key_A),
                            [this] { m_viewport->alignToClosestAxis(); });
    align->setToolTip(tr("Look along the world axis nearest the view direction"));
    QAction* reset = action(tr("Reset View"), QStringLiteral("reset_view"), QKeySequence(tr("Ctrl+0")),
                            [this] { m_viewport->resetCamera(); });
    m_outlines = action(tr("Box Outlines"), QStringLiteral("box_outlines"), QKeySequence(tr("O")), [this](bool on) {
        m_viewport->setOutlinesVisible(on);
        updateGizmo();
        QSettings().setValue("view/outlines", on);
    });
    m_outlines->setCheckable(true);
    m_outlines->setIconText(tr("Outlines")); // toolbar label; the menu keeps the full name
    align->setIconText(tr("Align"));
    m_outlines->setChecked(true);
    m_outlines->setToolTip(tr("Show or hide every box's outline and the gizmo"));
    QAction* prefs = action(tr("Preferences..."), QStringLiteral("preferences"), QKeySequence::Preferences,
                            &MainWindow::preferencesDialog);
    prefs->setMenuRole(QAction::PreferencesRole);
    if (QKeySequence::keyBindings(QKeySequence::Preferences).isEmpty())
        prefs->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma)); // Linux has no standard one
    m_perspective = action(tr("Perspective"), QStringLiteral("perspective"), QKeySequence(tr("P")),
                           [this](bool on) { m_viewport->setPerspective(on); });
    m_perspective->setCheckable(true);

    // ---- Menus ----
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(openSessionAction);
    m_recent = file->addMenu(tr("Open Recent"));
    connect(m_recent, &QMenu::aboutToShow, this, [this] {
        m_recent->clear();
        const QStringList files = QSettings().value("recentSessions").toStringList();
        for (const QString& f : files) {
            QAction* a = m_recent->addAction(QFileInfo(f).fileName());
            a->setToolTip(f);
            connect(a, &QAction::triggered, this, [this, f] {
                if (maybeSave())
                    openSession(f);
            });
        }
        if (files.isEmpty())
            m_recent->addAction(tr("No Recent Sessions"))->setEnabled(false);
    });
    file->addAction(m_saveSession);
    file->addAction(saveAs);
    file->addSeparator();
    file->addAction(m_openGrid);
    file->addAction(m_openData);
    file->addAction(importBoxes);
    file->addSeparator();
    file->addAction(m_export);
    file->addSeparator();
    QAction* quit = file->addAction(tr("Quit"));
    quit->setShortcut(QKeySequence::Quit);
    quit->setMenuRole(QAction::QuitRole);
    connect(quit, &QAction::triggered, this, &QWidget::close);
    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(undo);
    edit->addAction(redo);
    edit->addSeparator();
    edit->addAction(prefs); // on macOS Qt moves it to the application menu
    QMenu* box = menuBar()->addMenu(tr("&Box"));
    box->addAction(m_newBox);
    box->addAction(m_deleteBox);
    box->addSeparator();
    box->addAction(m_compute);
    box->addAction(m_computeSelected);
    box->addAction(m_cancel);
    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->addAction(fit);
    view->addAction(align);
    view->addAction(reset);
    view->addAction(m_perspective);
    view->addAction(m_outlines);
    view->addSeparator();
    for (int a = 0; a < 3; ++a)
        for (const int sign : {+1, -1}) {
            const QString name = QStringLiteral("%1%2").arg(sign > 0 ? '+' : '-').arg(QChar('X' + a));
            QAction* look = view->addAction(tr("Look Along %1").arg(name));
            connect(look, &QAction::triggered, this, [this, a, sign] { m_viewport->viewAlong(a, sign); });
        }

    // ---- Toolbar ----
    QToolBar* tools = addToolBar(tr("Tools"));
    tools->setObjectName(QStringLiteral("tools"));
    // As L3Dv2's main toolbar: fixed, icons only at 24 px; the tooltips name the action and its key.
    tools->setMovable(false);
    tools->setToolButtonStyle(Qt::ToolButtonIconOnly);
    tools->setIconSize(QSize(24, 24));
    tools->addAction(m_openGrid);
    tools->addAction(m_openData);
    tools->addSeparator();
    tools->addWidget(new QLabel(tr(" Run ")));
    m_runCombo = new QComboBox;
    m_runCombo->setObjectName(QStringLiteral("run"));
    m_runCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    tools->addWidget(m_runCombo);
    tools->addWidget(new QLabel(tr("  Colour by ")));
    m_variableCombo = new QComboBox;
    m_variableCombo->setObjectName(QStringLiteral("variable"));
    m_variableCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    tools->addWidget(m_variableCombo);
    tools->addSeparator();
    tools->addAction(m_newBox);
    tools->addAction(m_compute);
    tools->addAction(m_computeSelected);
    tools->addAction(m_cancel);
    tools->addSeparator();
    tools->addAction(m_export);
    tools->addSeparator(); // Undo/Redo: Edit menu and shortcuts (their changing text crowds the toolbar)
    tools->addAction(fit);
    tools->addAction(align);
    tools->addAction(m_outlines);
    for (QAction* a : tools->actions()) {
        // L3Dv2's tooltips: "What it does (key)".
        QString tip = a->toolTip();
        if (tip.isEmpty() || tip == a->text())
            tip = QString(a->text()).remove(QStringLiteral("..."));
        if (!a->shortcut().isEmpty())
            tip = QStringLiteral("%1 (%2)").arg(tip, a->shortcut().toString(QKeySequence::NativeText));
        a->setToolTip(tip);
    }

    connect(m_runCombo, &QComboBox::currentTextChanged, this, [this](const QString& run) {
        if (!m_updatingCombos && !run.isEmpty())
            m_project.setRun(run);
    });
    connect(m_variableCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!m_updatingCombos && i >= 0)
            m_project.setColoredVariable(i);
    });

    // Esc cancels a gizmo drag (the box goes back to where the drag started).
    auto* esc = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(esc, &QShortcut::activated, m_viewport, &Viewport::cancelDrag);
}

void MainWindow::buildLayout()
{
    const auto dock = [&](const QString& title, const QString& name, QWidget* w, Qt::DockWidgetArea area) {
        auto* d = new QDockWidget(title, this);
        d->setObjectName(name);
        d->setWidget(w);
        d->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
        addDockWidget(area, d);
        return d;
    };
    QDockWidget* zones = dock(tr("Zones"), QStringLiteral("zonesDock"), m_zones, Qt::LeftDockWidgetArea);
    QDockWidget* boxes = dock(tr("Boxes"), QStringLiteral("boxesDock"), m_boxes, Qt::LeftDockWidgetArea);
    dock(tr("Transfer Function"), QStringLiteral("tfDock"), m_tf, Qt::RightDockWidgetArea);
    splitDockWidget(zones, boxes, Qt::Vertical);
    resizeDocks({zones, boxes}, {220, 520}, Qt::Vertical);

    m_status = new QLabel(tr("Open a grid to start."));
    statusBar()->addWidget(m_status, 1);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setMaximumWidth(240);
    m_progress->hide();
    statusBar()->addPermanentWidget(m_progress);
}

void MainWindow::connectProject()
{
    connect(&m_project, &Project::gridChanged, this, [this] {
        m_viewport->setBoundary(m_project.grid());
        m_zones->setZones(m_project.grid() ? m_project.grid()->zones : std::vector<us3d::Zone>{});
        m_shown.clear();
        if (const us3d::Grid* g = m_project.grid())
            m_status->setText(tr("%1: %2 cells, %3 boundary faces in %4 zones%5")
                                  .arg(QFileInfo(m_project.gridPath()).fileName(), cellsText(g->numCells),
                                       cellsText(g->boundary.numFaces()))
                                  .arg(g->zones.size())
                                  .arg(g->centroidsFromFile ? QString() : tr(" (centroids from face centres)")));
        updateActions();
    });
    connect(&m_project, &Project::datafileChanged, this, [this] {
        updateRunAndVariableCombos();
        updateTitle();
        updateActions();
    });
    connect(&m_project, &Project::runChanged, this, &MainWindow::updateRunAndVariableCombos);
    connect(&m_project, &Project::coloredVariableChanged, this, [this] {
        updateRunAndVariableCombos();
        const int v = m_project.coloredVariable();
        m_viewport->setTransferFunction(m_project.transferFunction(v), m_project.variableName(v));
    });
    connect(&m_project, &Project::transferFunctionChanged, this, [this](int v) {
        if (v == m_project.coloredVariable())
            m_viewport->setTransferFunction(m_project.transferFunction(v), m_project.variableName(v));
    });
    connect(&m_project, &Project::boxesChanged, this, [this] {
        m_viewport->setBoxes(m_project.boxes(), m_project.selectedBox());
        for (const BoxItem& b : m_project.boxes())
            if (!m_shown.contains(b.id))
                refreshPreview(b.id);
        updateGizmo();
        updateActions();
    });
    connect(&m_project, &Project::boxChanged, this, [this](int id) {
        m_viewport->setBoxes(m_project.boxes(), m_project.selectedBox());
        const BoxItem* b = m_project.box(id);
        const auto shown = m_shown.find(id);
        if (b && shown != m_shown.end() && (shown->second.mode != b->mode || shown->second.slices != b->slices))
            refreshPreview(id);
        if (id == m_project.selectedBox())
            updateGizmo();
    });
    connect(&m_project, &Project::selectionChanged, this, [this](int id) {
        m_viewport->setBoxes(m_project.boxes(), id);
        updateGizmo();
        updateActions();
    });
    connect(&m_project, &Project::previewChanged, this, &MainWindow::refreshPreview);

    // What a session saves: any change to it marks the window modified.
    for (const auto signal : {&Project::gridChanged, &Project::datafileChanged, &Project::runChanged,
                              &Project::coloredVariableChanged, &Project::boxesChanged})
        connect(&m_project, signal, this, [this] { setModified(true); });
    connect(&m_project, &Project::boxChanged, this, [this] { setModified(true); });
    connect(&m_project, &Project::transferFunctionChanged, this, [this] { setModified(true); });
}

void MainWindow::setModified(bool modified)
{
    if (m_loadingSession)
        return;
    if (modified && !m_project.grid())
        modified = false; // nothing worth saving yet
    m_modified = modified;
    setWindowModified(modified);
}

void MainWindow::updateTitle()
{
    QString name;
    if (!m_sessionPath.isEmpty())
        name = QFileInfo(m_sessionPath).fileName();
    else if (const us3d::DataFile* d = m_project.datafile())
        name = QString::fromStdString(d->path().filename().string());
    else if (m_project.grid())
        name = QFileInfo(m_project.gridPath()).fileName();
    setWindowTitle(name.isEmpty() ? tr("Extract VTI[*]") : tr("%1[*] - Extract VTI").arg(name));
    setWindowFilePath(m_sessionPath);
    setWindowModified(m_modified);
}

void MainWindow::refreshPreview(int id)
{
    const BoxItem* b = m_project.box(id);
    if (!b) {
        m_viewport->removePreview(id);
        m_shown.erase(id);
        return;
    }
    m_viewport->setPreview(*b, m_project.preview(id), m_project.transferFunction(m_project.coloredVariable()));
    m_shown[id] = {b->mode, b->slices};
    updateActions();
}

void MainWindow::updateRunAndVariableCombos()
{
    m_updatingCombos = true;
    m_runCombo->clear();
    m_variableCombo->clear();
    if (const us3d::DataFile* d = m_project.datafile()) {
        for (const std::string& r : d->runs())
            m_runCombo->addItem(QString::fromStdString(r));
        for (const std::string& v : d->variables())
            m_variableCombo->addItem(QString::fromStdString(v));
        m_runCombo->setCurrentText(m_project.run());
        m_variableCombo->setCurrentIndex(m_project.coloredVariable());
    }
    m_updatingCombos = false;
}

void MainWindow::changeEvent(QEvent* event)
{
    // The icons are tinted with the palette's text colour; re-tint on a light/dark switch (as L3Dv2).
    if (event->type() == QEvent::PaletteChange)
        updateIcons();
    QMainWindow::changeEvent(event);
}

void MainWindow::updateIcons()
{
    const QColor fg = palette().color(QPalette::ButtonText);
    for (QAction* a : findChildren<QAction*>()) {
        const QString id = a->property("iconId").toString();
        if (!id.isEmpty())
            a->setIcon(actionIcon(id, fg));
    }
}

void MainWindow::updateGizmo()
{
    const BoxItem* b = m_project.box(m_project.selectedBox());
    if (b && b->visible && b->outline && m_viewport->outlinesVisible())
        m_viewport->showGizmo(b->geometry);
    else
        m_viewport->hideGizmo();
}

void MainWindow::updateActions()
{
    const bool busy = m_jobPending;
    const bool grid = m_project.grid() != nullptr;
    const bool data = m_project.datafile() != nullptr;
    const bool selected = m_project.box(m_project.selectedBox()) != nullptr;
    m_openGrid->setEnabled(!busy);
    m_openData->setEnabled(!busy && grid);
    m_newBox->setEnabled(grid);
    m_deleteBox->setEnabled(selected);
    m_compute->setEnabled(!busy && data && !m_project.staleBoxes(true).empty());
    m_computeSelected->setEnabled(!busy && data && selected);
    m_export->setEnabled(!busy && data && !m_project.boxes().empty());
    m_runCombo->setEnabled(!busy && data);
    m_variableCombo->setEnabled(!busy && data);
}

// ---------------------------------------------------------------------------------------------
// Jobs

bool MainWindow::startJob(const QString& what, Work work, std::function<void(const QString&)> done)
{
    if (m_jobPending)
        return false;
    m_jobPending = true;
    m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
    m_jobDone = std::move(done);
    m_progress->setValue(0);
    m_progress->setFormat(what + QStringLiteral("  %p%"));
    m_progress->show();
    m_cancel->setEnabled(true);
    statusBar()->clearMessage();
    // Progress arrives on the worker; forward at most every 0.5% to the GUI thread.
    auto last = std::make_shared<std::atomic<int>>(-1);
    const auto progress = [this, last](double f) {
        const int step = static_cast<int>(std::clamp(f, 0.0, 1.0) * 200);
        if (last->exchange(step) == step)
            return;
        QMetaObject::invokeMethod(this, [this, f] { setProgress(f); }, Qt::QueuedConnection);
    };
    m_job.setFuture(QtConcurrent::run([work = std::move(work), progress, cancel = m_cancelFlag]() -> QString {
        try {
            work(progress, *cancel);
            return {};
        } catch (const std::exception& e) {
            return QString::fromUtf8(e.what());
        }
    }));
    updateActions();
    return true;
}

void MainWindow::setProgress(double fraction)
{
    m_progress->setValue(static_cast<int>(std::lround(fraction * 1000)));
}

void MainWindow::cancelJob()
{
    if (m_cancelFlag)
        *m_cancelFlag = true;
}

bool MainWindow::waitForJob()
{
    // A job's completion may start the next (opening a session: grid, then datafile).
    while (m_jobPending) {
        QEventLoop loop;
        connect(&m_job, &QFutureWatcher<QString>::finished, &loop, &QEventLoop::quit);
        loop.exec(); // the constructor's finished handler runs first: it was connected first
    }
    return m_jobOk;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!maybeSave()) {
        event->ignore();
        return;
    }
    if (m_job.isRunning()) {
        cancelJob();
        m_job.waitForFinished();
    }
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/state", saveState());
    event->accept();
}

// ---------------------------------------------------------------------------------------------
// Files

void MainWindow::openGridDialog()
{
    QSettings settings;
    const QString file = QFileDialog::getOpenFileName(this, tr("Open US3D Grid"), settings.value("dirs/grid").toString(),
                                                      tr("US3D grid (*.h5);;All files (*)"));
    if (file.isEmpty())
        return;
    settings.setValue("dirs/grid", QFileInfo(file).absolutePath());
    if (!maybeSave())
        return;
    m_sessionPath.clear(); // a new grid starts a new session
    openGrid(file);
}

bool MainWindow::openGrid(const QString& file, std::function<void(bool)> then)
{
    auto loaded = std::make_shared<Project::LoadedGrid>();
    loaded->path = file;
    const bool started = startJob(
        tr("Reading %1").arg(QFileInfo(file).fileName()),
        [loaded, path = file.toStdString()](const auto& progress, const auto&) {
            auto grid = std::make_shared<us3d::Grid>(us3d::readGrid(path, [&](double f) { progress(0.9 * f); }));
            loaded->outside = std::make_shared<const OutsideTest>(grid->boundary.xyz, grid->boundary.nodes, grid->boundary.normal);
            loaded->grid = std::move(grid);
            progress(1.0);
        },
        [this, loaded, then = std::move(then)](const QString& error) {
            if (!error.isEmpty())
                QMessageBox::critical(this, tr("Open Grid"), tr("Couldn't read %1:\n%2").arg(loaded->path, error));
            const bool ok = error.isEmpty() && loaded->grid; // no grid: cancelled
            if (ok) {
                m_project.setGrid(*loaded);
                updateTitle();
            }
            if (then)
                then(ok);
        });
    return started;
}

void MainWindow::openDatafileDialog()
{
    QSettings settings;
    QString dir = settings.value("dirs/data").toString();
    if (dir.isEmpty())
        dir = QFileInfo(m_project.gridPath()).absolutePath();
    const QString file = QFileDialog::getOpenFileName(this, tr("Open US3D Datafile"), dir, tr("US3D datafile (*.h5);;All files (*)"));
    if (file.isEmpty())
        return;
    settings.setValue("dirs/data", QFileInfo(file).absolutePath());
    openDatafile(file);
}

bool MainWindow::openDatafile(const QString& file, std::function<void(bool)> then)
{
    auto data = std::make_shared<std::shared_ptr<const us3d::DataFile>>();
    return startJob(
        tr("Reading %1").arg(QFileInfo(file).fileName()),
        [data, path = file.toStdString()](const auto&, const auto&) { *data = std::make_shared<const us3d::DataFile>(path); },
        [this, data, file, then = std::move(then)](const QString& error) {
            QString message = error;
            if (message.isEmpty() && *data) {
                try {
                    m_project.setDatafile(*data); // checks it against the grid
                } catch (const std::exception& e) {
                    message = QString::fromUtf8(e.what());
                }
            }
            if (!message.isEmpty()) {
                m_jobOk = false;
                QMessageBox::critical(this, tr("Open Datafile"), tr("Couldn't use %1:\n%2").arg(file, message));
            }
            if (then)
                then(message.isEmpty() && *data);
        });
}

// ---------------------------------------------------------------------------------------------
// Boxes

std::optional<std::pair<ExtractionBox::Vec3, ExtractionBox::Vec3>> MainWindow::boundsOfZones(const std::vector<int>& zoneIds) const
{
    const us3d::Grid* g = m_project.grid();
    if (!g || zoneIds.empty())
        return std::nullopt;
    const us3d::BoundaryFaces& b = g->boundary;
    ExtractionBox::Vec3 lo{HUGE_VAL, HUGE_VAL, HUGE_VAL}, hi{-HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
    for (size_t f = 0; f < b.zone.size(); ++f) {
        if (std::find(zoneIds.begin(), zoneIds.end(), b.zone[f]) == zoneIds.end())
            continue;
        for (size_t k = 0; k < 4; ++k) {
            const int32_t n = b.nodes[4 * f + k];
            if (n < 0)
                continue;
            for (size_t a = 0; a < 3; ++a) {
                lo[a] = std::min(lo[a], b.xyz[3 * static_cast<size_t>(n) + a]);
                hi[a] = std::max(hi[a], b.xyz[3 * static_cast<size_t>(n) + a]);
            }
        }
    }
    if (lo[0] > hi[0])
        return std::nullopt;
    return std::pair{ExtractionBox::Vec3{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2},
                     ExtractionBox::Vec3{hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}};
}

void MainWindow::newBox()
{
    if (!m_project.grid())
        return;
    const std::vector<int> selectedZones = m_zones->selectedZones();
    NewBoxDialog dialog(!selectedZones.empty(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    ExtractionBox::Vec3 center{}, size{};
    if (dialog.mode() == NewBoxDialog::Mode::Typed) {
        center = dialog.center();
        size = dialog.size();
    } else {
        const auto bounds = boundsOfZones(dialog.mode() == NewBoxDialog::Mode::SelectedZones ? selectedZones : m_zones->visibleZones());
        if (!bounds) {
            QMessageBox::warning(this, tr("New Box"), tr("No zones to put a box around: show or select some."));
            return;
        }
        std::tie(center, size) = *bounds;
        const double margin = dialog.marginFraction() * std::max({size[0], size[1], size[2]});
        for (double& s : size)
            s += 2 * margin;
    }
    if (!(std::max({size[0], size[1], size[2]}) > 0.0)) {
        QMessageBox::warning(this, tr("New Box"), tr("The box needs a size above zero."));
        return;
    }
    createBox(center, size);
}

int MainWindow::createBox(ExtractionBox::Vec3 center, ExtractionBox::Vec3 size)
{
    const double largest = std::max({size[0], size[1], size[2]});
    for (double& s : size)
        s = std::max(s, largest * 1e-3); // a flat zone still gets a box with some depth
    // Voxel size: Suggest (ADR 0007), or 1/64 of the largest side if no centroid is inside.
    const ExtractionBox probe = ExtractionBox::around(center, size, largest / 64);
    double h = suggestVoxelSize(size[0] * size[1] * size[2], countInside(probe, m_project.grid()->centroids));
    if (!(h > 0.0))
        h = largest / 64;

    BoxItem item;
    item.id = m_project.newBoxId();
    item.name = m_project.nextBoxName();
    item.color = m_project.nextBoxColor();
    item.geometry = ExtractionBox::around(center, size, h);
    m_project.addBox(item);
    m_project.setSelectedBox(item.id);
    return item.id;
}

void MainWindow::onGizmoDragStarted()
{
    if (const BoxItem* b = m_project.box(m_project.selectedBox()))
        m_dragStart = *b;
}

void MainWindow::onGizmoDragged(TransformGizmo::Part part, double amount, bool)
{
    if (!m_dragStart)
        return;
    BoxItem live = *m_dragStart;
    ExtractionBox& g = live.geometry;
    const int a = TransformGizmo::axisOf(part);
    if (a < 0)
        return;
    if (TransformGizmo::isRotation(part)) {
        Quaternion::Vec3 axis{};
        axis[static_cast<size_t>(a)] = 1.0;
        g.orientation = Quaternion::fromAxisAngle(axis, amount) * m_dragStart->geometry.orientation;
    } else if (TransformGizmo::isResize(part)) {
        // Whole voxels, the opposite face staying put (ADR 0007, 0014).
        const int64_t before = g.voxels[static_cast<size_t>(a)];
        const int64_t after = std::max<int64_t>(1, before + std::llround(amount / g.voxelSize));
        g.voxels[static_cast<size_t>(a)] = after;
        const double shift = double(after - before) * g.voxelSize / 2 * TransformGizmo::sideOf(part);
        const Quaternion::Matrix3 r = g.axes();
        for (int row = 0; row < 3; ++row)
            g.center[static_cast<size_t>(row)] += r[static_cast<size_t>(row)][static_cast<size_t>(a)] * shift;
    } else {
        g.center[static_cast<size_t>(a)] += amount;
    }
    const BoxItem* now = m_project.box(live.id);
    if (now && !sameGeometry(now->geometry, g))
        m_project.previewEdit(live);
}

void MainWindow::onGizmoDragFinished(bool cancelled)
{
    if (!m_dragStart)
        return;
    const BoxItem start = *m_dragStart;
    m_dragStart.reset();
    const BoxItem* now = m_project.box(start.id);
    if (!now)
        return;
    if (cancelled) {
        m_project.previewEdit(start);
        return;
    }
    if (sameGeometry(now->geometry, start.geometry))
        return;
    const auto part = [&] {
        if (now->geometry.orientation.toMatrix() != start.geometry.orientation.toMatrix())
            return tr("Rotate box");
        if (now->geometry.voxels != start.geometry.voxels)
            return tr("Resize box");
        return tr("Move box");
    }();
    m_project.finishLiveEdit(start, part);
}

// ---------------------------------------------------------------------------------------------
// Compute and export

void MainWindow::compute(bool selectedOnly)
{
    if (!m_project.datafile() || m_project.coloredVariable() < 0)
        return;
    std::vector<int> ids;
    if (selectedOnly) {
        if (m_project.box(m_project.selectedBox()))
            ids.push_back(m_project.selectedBox());
    } else {
        ids = m_project.staleBoxes(true);
    }
    if (ids.empty()) {
        statusBar()->showMessage(tr("Every visible box is up to date."), 4000);
        return;
    }
    std::vector<jobs::ComputeInput> inputs;
    for (const int id : ids) {
        jobs::ComputeInput in;
        in.id = id;
        in.geometry = m_project.box(id)->geometry;
        if (const BoxPreview* p = m_project.preview(id))
            in.extraction = p->extraction;
        inputs.push_back(std::move(in));
    }
    const auto grid = m_project.sharedGrid();
    const auto outside = m_project.outside();
    const auto data = m_project.sharedDatafile();
    const QString run = m_project.run();
    const int variable = m_project.coloredVariable();
    const auto outputs = std::make_shared<std::vector<jobs::ComputeOutput>>();
    startJob(
        tr("Computing %1").arg(boxes(ids.size())),
        [=](const auto& progress, const auto& cancel) {
            *outputs = jobs::computePreviews(inputs, *grid, *outside, *data, run.toStdString(), variable, cancel, progress);
        },
        [=, this](const QString& error) {
            // Keep what finished. A result for a box that has since moved, or for another run or
            // variable, is still shown but stays stale.
            for (jobs::ComputeOutput& o : *outputs) {
                const BoxItem* b = m_project.box(o.id);
                if (!b)
                    continue;
                o.preview.stale = !sameGeometry(b->geometry, o.geometry) || m_project.run() != run ||
                                  m_project.coloredVariable() != variable || m_project.datafile() != data.get();
                m_project.setPreview(o.id, std::move(o.preview));
            }
            if (!error.isEmpty())
                QMessageBox::critical(this, tr("Compute"), error);
            else if (!outputs->empty())
                statusBar()->showMessage(tr("Computed %1.").arg(boxes(outputs->size())), 4000);
        });
}

void MainWindow::exportDialog()
{
    if (!m_project.datafile() || m_project.boxes().empty())
        return;
    ExportDialog dialog(m_project, this);
    if (dialog.exec() == QDialog::Accepted)
        exportBoxes(dialog.boxes(), dialog.settings());
}

bool MainWindow::exportBoxes(const std::vector<int>& ids, const Project::ExportSettings& settings)
{
    if (!m_project.datafile())
        return false;
    m_project.exportSettings = settings;
    const Project::ExportSettings s = settings;
    std::vector<jobs::ExportInput> inputs;
    QStringList big;
    for (const int id : ids) {
        if (!m_project.box(id))
            continue;
        const BoxItem* b = m_project.box(id);
        jobs::ExportInput in;
        in.file = QDir(s.folder).filePath(jobs::exportFileName(
            s.pattern, b->name, QString::fromStdString(m_project.datafile()->path().string()), m_project.run()));
        in.geometry = b->geometry;
        if (const BoxPreview* p = m_project.preview(id))
            in.extraction = p->extraction;
        inputs.push_back(in);
        if (b->geometry.numVoxels() > jobs::kVoxelBudget)
            big << tr("%1: %L2 voxels").arg(b->name).arg(b->geometry.numVoxels());
    }
    if (!big.isEmpty() &&
        QMessageBox::question(this, tr("Export VTI"),
                              tr("These boxes are over %L1 voxels, so exporting them takes memory and time:\n\n%2\n\nExport anyway?")
                                  .arg(jobs::kVoxelBudget)
                                  .arg(big.join('\n'))) != QMessageBox::Yes)
        return false;

    const auto grid = m_project.sharedGrid();
    const auto outside = m_project.outside();
    const auto data = m_project.sharedDatafile();
    const std::string run = m_project.run().toStdString();
    std::vector<int> variables = s.variables;
    const size_t count = inputs.size();
    return startJob(
        tr("Exporting %1").arg(boxes(count)),
        [=](const auto& progress, const auto& cancel) {
            jobs::exportBoxes(inputs, *grid, *outside, *data, run, variables, s.float64, s.velocity, cancel, progress);
        },
        [=, this](const QString& error) {
            if (!error.isEmpty())
                QMessageBox::critical(this, tr("Export VTI"), error);
            else if (m_jobOk)
                statusBar()->showMessage((count == 1 ? tr("Wrote 1 file to %1").arg(s.folder) : tr("Wrote %1 files to %2").arg(count).arg(s.folder)), 8000);
        });
}

// ---------------------------------------------------------------------------------------------
// Sessions (ADR 0011)

Session MainWindow::currentSession() const
{
    Session s;
    s.gridPath = m_project.gridPath();
    if (const us3d::DataFile* d = m_project.datafile()) {
        s.dataPath = QString::fromStdString(d->path().string());
        s.run = m_project.run();
        s.coloredVariable = m_project.variableName(m_project.coloredVariable());
        for (const int v : m_project.exportSettings.variables)
            s.exportVariables.push_back(m_project.variableName(v));
    }
    s.boxes = m_project.boxes();
    for (size_t i = 0; i < s.boxes.size(); ++i)
        if (s.boxes[i].id == m_project.selectedBox())
            s.selectedBox = static_cast<int>(i);
    s.transferFunctions = m_project.transferFunctions();
    s.exportFolder = m_project.exportSettings.folder;
    s.exportPattern = m_project.exportSettings.pattern;
    s.exportFloat64 = m_project.exportSettings.float64;
    s.exportVelocity = m_project.exportSettings.velocity;
    s.zones = m_zones->styles();
    s.camera = m_viewport->camera();
    return s;
}

bool MainWindow::saveSession(const QString& file)
{
    if (!m_project.grid())
        return false;
    QString path = file;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".") + kSessionSuffix;
    const QString error = ::saveSession(currentSession(), path);
    if (!error.isEmpty()) {
        QMessageBox::critical(this, tr("Save Session"), tr("Couldn't write %1:\n%2").arg(path, error));
        return false;
    }
    m_sessionPath = QFileInfo(path).absoluteFilePath();
    addRecentSession(m_sessionPath);
    setModified(false);
    updateTitle();
    statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()), 4000);
    return true;
}

bool MainWindow::save()
{
    return m_sessionPath.isEmpty() ? saveSessionAs() : saveSession(m_sessionPath);
}

bool MainWindow::saveSessionAs()
{
    if (!m_project.grid())
        return false;
    QSettings settings;
    QString start = m_sessionPath;
    if (start.isEmpty()) {
        const QString base = m_project.datafile() ? QString::fromStdString(m_project.datafile()->path().string())
                                                  : m_project.gridPath();
        start = QFileInfo(base).absoluteDir().filePath(QFileInfo(base).completeBaseName() + QStringLiteral(".") + kSessionSuffix);
    }
    const QString file = QFileDialog::getSaveFileName(this, tr("Save Session"), start, tr("Extract VTI session (*.evti)"));
    return !file.isEmpty() && saveSession(file);
}

bool MainWindow::maybeSave()
{
    if (!m_modified || !m_project.grid())
        return true;
    const auto answer = QMessageBox::question(this, tr("Extract VTI"), tr("Save the changes to this session?"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::addRecentSession(const QString& file)
{
    QSettings settings;
    QStringList files = settings.value("recentSessions").toStringList();
    files.removeAll(file);
    files.prepend(file);
    while (files.size() > 8)
        files.removeLast();
    settings.setValue("recentSessions", files);
}

void MainWindow::openSessionDialog()
{
    if (!maybeSave())
        return;
    QSettings settings;
    const QString file = QFileDialog::getOpenFileName(this, tr("Open Session"), settings.value("dirs/session").toString(),
                                                      tr("Extract VTI session (*.evti);;All files (*)"));
    if (file.isEmpty())
        return;
    settings.setValue("dirs/session", QFileInfo(file).absolutePath());
    openSession(file);
}

QString MainWindow::locate(const QString& path, const QString& what, const QString& filter)
{
    if (QFileInfo::exists(path))
        return path;
    if (QMessageBox::warning(this, tr("Open Session"), tr("The %1 %2 isn't there any more. Find it?").arg(what, path),
                             QMessageBox::Open | QMessageBox::Cancel) != QMessageBox::Open)
        return {};
    return QFileDialog::getOpenFileName(this, tr("Find the %1").arg(what), QFileInfo(path).absolutePath(), filter);
}

bool MainWindow::openSession(const QString& file)
{
    QString error;
    std::optional<Session> session = loadSession(file, &error);
    if (!session) {
        QMessageBox::critical(this, tr("Open Session"), tr("Couldn't read %1:\n%2").arg(file, error));
        return false;
    }
    session->gridPath = locate(session->gridPath, tr("grid"), tr("US3D grid (*.h5);;All files (*)"));
    if (session->gridPath.isEmpty())
        return false;
    if (!session->dataPath.isEmpty())
        session->dataPath = locate(session->dataPath, tr("datafile"), tr("US3D datafile (*.h5);;All files (*)"));

    const QString path = QFileInfo(file).absoluteFilePath();
    const auto s = std::make_shared<Session>(std::move(*session));
    return openGrid(s->gridPath, [this, s, path](bool ok) {
        if (!ok)
            return;
        if (s->dataPath.isEmpty())
            return applySession(*s, path);
        // A datafile that can't be used (an error was shown): keep the grid and boxes anyway.
        openDatafile(s->dataPath, [this, s, path](bool) { applySession(*s, path); });
    });
}

void MainWindow::applySession(const Session& s, const QString& file)
{
    m_loadingSession = true;
    for (const auto& [id, style] : s.zones)
        m_zones->setStyle(id, style);
    m_project.setTransferFunctions(s.transferFunctions);
    if (const us3d::DataFile* d = m_project.datafile()) {
        const auto& runs = d->runs();
        if (std::find(runs.begin(), runs.end(), s.run.toStdString()) != runs.end())
            m_project.setRun(s.run);
        const auto& names = d->variables();
        const auto index = [&](const QString& name) {
            const auto it = std::find(names.begin(), names.end(), name.toStdString());
            return it == names.end() ? -1 : static_cast<int>(it - names.begin());
        };
        if (index(s.coloredVariable) >= 0)
            m_project.setColoredVariable(index(s.coloredVariable));
        m_project.exportSettings.variables.clear();
        for (const QString& v : s.exportVariables)
            if (index(v) >= 0)
                m_project.exportSettings.variables.push_back(index(v));
    }
    m_project.exportSettings.folder = s.exportFolder;
    if (!s.exportPattern.isEmpty())
        m_project.exportSettings.pattern = s.exportPattern;
    m_project.exportSettings.float64 = s.exportFloat64;
    m_project.exportSettings.velocity = s.exportVelocity;
    m_project.restoreBoxes(s.boxes, s.selectedBox);
    if (s.camera) {
        m_viewport->setCamera(*s.camera);
        m_perspective->setChecked(!s.camera->parallel);
    }
    m_loadingSession = false;
    m_sessionPath = file;
    addRecentSession(file);
    setModified(false);
    updateTitle();
    updateActions();
    statusBar()->showMessage(tr("Opened %1: press Compute to preview the boxes.").arg(QFileInfo(file).fileName()), 8000);
}

void MainWindow::importBoxesDialog()
{
    if (!m_project.grid())
        return;
    QSettings settings;
    const QString file = QFileDialog::getOpenFileName(this, tr("Import Boxes"), settings.value("dirs/session").toString(),
                                                      tr("Extract VTI session (*.evti);;All files (*)"));
    if (file.isEmpty())
        return;
    QString error;
    const std::optional<Session> s = loadSession(file, &error);
    if (!s) {
        QMessageBox::critical(this, tr("Import Boxes"), tr("Couldn't read %1:\n%2").arg(file, error));
        return;
    }
    if (s->boxes.empty()) {
        statusBar()->showMessage(tr("%1 has no boxes.").arg(QFileInfo(file).fileName()), 4000);
        return;
    }
    m_project.undoStack()->beginMacro(tr("Import %1").arg(boxes(s->boxes.size())));
    for (BoxItem b : s->boxes) {
        b.id = m_project.newBoxId();
        m_project.addBox(b);
    }
    m_project.undoStack()->endMacro();
}

void MainWindow::preferencesDialog()
{
    PreferencesDialog dialog(m_preferences, this);
    connect(&dialog, &PreferencesDialog::applied, this, [this](const Preferences& p) {
        applyPreferences(p);
        p.save();
    });
    dialog.exec();
}

void MainWindow::applyPreferences(const Preferences& p)
{
    m_preferences = p;
    m_viewport->setBackground(p.gradient, p.background1, p.background2);
    m_viewport->setHighlightColors(p.hovered, p.selected);
}
