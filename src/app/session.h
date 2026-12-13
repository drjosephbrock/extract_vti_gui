#pragma once

#include "app/project.h"

#include <QString>

#include <array>
#include <map>
#include <optional>
#include <vector>

// Session files (.evti, JSON; ADR 0011): what's needed to get back to where the user was. That
// means the files, run, boxes, transfer functions, export settings, zone styles and camera.
// Previews aren't saved: a loaded session's boxes are all stale until Compute (ADR 0008).

struct CameraState {
    std::array<double, 3> position{}, focalPoint{}, viewUp{0.0, 0.0, 1.0};
    bool parallel = true;
    double parallelScale = 1.0;
    double viewAngle = 30.0;
};

struct Session {
    // Paths are stored relative to the session file and absolute. Loading picks the relative
    // one if it exists (the folder was moved), else the absolute one, even if missing.
    QString gridPath;
    QString dataPath; // empty: no datafile
    QString run;
    QString coloredVariable;
    std::vector<BoxItem> boxes; // ids are reassigned on loading
    int selectedBox = -1;       // index into boxes
    std::map<QString, TransferFunction> transferFunctions; // by variable name
    // Export settings with variables by name (indices depend on the datafile).
    QString exportFolder;
    QString exportPattern;
    std::vector<QString> exportVariables; // empty: all
    bool exportFloat64 = false;
    bool exportVelocity = true;
    std::map<int, ZoneStyle> zones; // by zone id
    std::optional<CameraState> camera;
};

constexpr const char* kSessionSuffix = "evti";

// Writes `session` to `file`, replacing it atomically. Returns "" or an error message.
QString saveSession(const Session& session, const QString& file);
// Reads `file`. Unknown keys are ignored; missing ones keep their defaults.
std::optional<Session> loadSession(const QString& file, QString* error = nullptr);
