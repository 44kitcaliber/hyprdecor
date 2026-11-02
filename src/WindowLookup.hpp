#pragma once

#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <lua.hpp>

#include <charconv>
#include <cstdint>
#include <string_view>

inline PHLWINDOW windowFromArg(lua_State* L) {
    const char* id = lua_type(L, 1) == LUA_TSTRING ? lua_tostring(L, 1) : nullptr;
    if (!id || !*id)
        return Desktop::focusState()->window();
    std::string_view text{id};
    if (text.starts_with("0x"))
        text.remove_prefix(2);
    std::uintptr_t address = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), address, 16);
    if (error != std::errc{} || end != text.data() + text.size())
        return Desktop::focusState()->window();
    for (const auto& candidate : Desktop::windowState()->windows())
        if (reinterpret_cast<std::uintptr_t>(candidate.get()) == address)
            return candidate;
    return nullptr;
}
