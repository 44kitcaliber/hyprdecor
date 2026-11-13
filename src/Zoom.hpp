#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>

// Hyprland keeps only one floating maximized window per workspace. When a
// second one takes that slot, preserve the first one's full work-area geometry
// as a regular floating window, together with its original restore geometry.
namespace Zoom {
    void init(HANDLE handle);
    void exit();
    void onFullscreen(PHLWINDOW window);
    void onClose(PHLWINDOW window);
    void onMove(PHLWINDOW window);
    bool isSoft(PHLWINDOW window);
    bool originallyFloating(PHLWINDOW window);
    bool restore(PHLWINDOW window, bool keepFloating = false);
    void prepareForWorkspaceToggle(PHLWINDOW window);
    void toggle(PHLWINDOW window);
    void reflowAll();
}
