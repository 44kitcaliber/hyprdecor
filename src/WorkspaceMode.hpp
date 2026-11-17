#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

#include <optional>

namespace WorkspaceMode {
    void init(HANDLE handle);
    void exit();
    void applyAll();
    void onOpen(PHLWINDOW window);
    void onMove(PHLWINDOW window, PHLWORKSPACE workspace);
    void onFullscreen(PHLWINDOW window);
    std::optional<bool> mode(PHLWORKSPACE workspace);
    void toggle();
}
