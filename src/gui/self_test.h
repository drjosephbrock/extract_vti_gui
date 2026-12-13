#pragma once

#include <QStringList>

class MainWindow;

// extract_vti_gui --selftest grid.h5 data.h5 out_dir: drives the real window through the main
// workflow (open, new box, rotate, compute, slices, volume, undo, export), saves a screenshot of
// each view in out_dir and checks what it can. Returns the process exit code (0: all passed).
int runSelfTest(MainWindow& window, const QStringList& args);
