#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>

// Bridges client xdg maximize/minimize requests to Zoom and special:minimized on stock Hyprland.
namespace ClientState {
    void init(HANDLE handle);
    void exit();
    void minimize(PHLWINDOW window);
    void syncMaximized(PHLWINDOW window);
}
