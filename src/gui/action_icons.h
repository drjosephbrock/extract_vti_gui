// Copied from solver_set_bcs (src/gui/action_icons.h), 2026-12-12.
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

// Toolbar icons from resources/icons (compiled in as :/icons/...).
//
// Lookup for action id "topo.scale": ":/icons/topo.scale.svg", then the shared ":/icons/scale.svg".
// The SVGs draw with `currentColor`, which is replaced by `foreground` so the icons follow the
// light/dark theme. Returns a null icon when neither file exists (the toolbar then shows text).
QIcon actionIcon(const QString& id, const QColor& foreground);

// A small rounded square filled with `color`, for colour-picker buttons.
QIcon colorSwatch(const QColor& color);
