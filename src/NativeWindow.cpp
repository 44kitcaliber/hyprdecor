#include "NativeWindow.hpp"
#include "WindowLookup.hpp"

#include <hyprland/src/config/shared/actions/ConfigActions.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>

#include <stdexcept>

void NativeWindow::toggleMaximize(PHLWINDOW window) {
    if (!window)
        return;
    (void)Config::Actions::fullscreenWindow(Fullscreen::FSMODE_MAXIMIZED, true, window);
}

void NativeWindow::minimize(PHLWINDOW window) {
    if (!window)
        return;
    (void)Config::Actions::minimizeWindow(Config::Actions::TOGGLE_ACTION_ENABLE, window);
}

void NativeWindow::init(HANDLE handle) {
    if (!HyprlandAPI::addLuaFunction(handle, "hyprdecor", "toggle_maximize", [](lua_State* L) {
            toggleMaximize(windowFromArg(L));
            return 0;
        }))
        throw std::runtime_error("[hyprdecor] could not register toggle_maximize");
}
