#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/Color.hpp>

#include <optional>

// Samples the dominant colour along a window's top edge (call with current GL context).
namespace AppColor {
    std::optional<CHyprColor> top(PHLWINDOW window);
}
