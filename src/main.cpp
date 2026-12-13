#include "gui/main_window.h"
#include "gui/self_test.h"

#include <QApplication>
#include <QSurfaceFormat>
#include <QTimer>
#include <QVTKOpenGLNativeWidget.h>

// extract_vti_gui [grid.h5 [data.h5] | session.evti]: opened once the window is up.
// extract_vti_gui --selftest grid.h5 data.h5 out_dir: see gui/self_test.h.
int main(int argc, char** argv)
{
    // Before the QApplication: VTK's OpenGL context settings for every GL widget.
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("extract_vti"));
    QApplication::setApplicationName(QStringLiteral("Extract VTI"));

    MainWindow window;
    window.show();
    const QStringList args = QApplication::arguments();
    if (args.size() > 1 && args[1] == QStringLiteral("--selftest")) {
        QTimer::singleShot(0, &window, [&window, args] { QApplication::exit(runSelfTest(window, args)); });
        return QApplication::exec();
    }
    if (args.size() == 2 && args[1].endsWith(QStringLiteral(".evti"), Qt::CaseInsensitive))
        QTimer::singleShot(0, &window, [&window, args] { window.openSession(args[1]); });
    else if (args.size() > 1)
        QTimer::singleShot(0, &window, [&window, args] {
            window.openGrid(args[1], [&window, args](bool ok) {
                if (ok && args.size() > 2)
                    window.openDatafile(args[2]);
            });
        });
    return QApplication::exec();
}
