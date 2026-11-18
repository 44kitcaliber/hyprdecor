#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>

// Interactive resize sync for floating windows. See ResizeSync.cpp.
namespace ResizeSync {
    void init(HANDLE handle);
    void exit();
}
