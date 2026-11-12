#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>

// Remembers per-app floating/tiled mode and size across sessions for default-placed windows.
namespace Placement {
    inline constexpr const char* DEFAULT_RULE = "float-by-default";

    void load();
    bool managed(PHLWINDOW window);
    void place(PHLWINDOW window);
    void floatingChanged(PHLWINDOW window);
    void remember(PHLWINDOW window);
    void rememberAll();
}
