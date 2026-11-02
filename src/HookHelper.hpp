#pragma once

#include <hyprland/src/plugins/HookSystem.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

#include <initializer_list>
#include <string>
#include <string_view>

namespace HookHelper {
    struct Spec {
        const char*      name;
        std::string_view prefix;
        void*            detour;
        CFunctionHook**  out;
        std::string_view suffix = {};
    };

    inline void* find(HANDLE handle, const std::string& name, std::string_view prefix, std::string_view suffix = {}) {
        for (const auto& fn : HyprlandAPI::findFunctionsByName(handle, name))
            if (fn.demangled.starts_with(prefix) && fn.demangled.ends_with(suffix))
                return fn.address;
        return nullptr;
    }

    inline CFunctionHook* install(HANDLE handle, const std::string& name, std::string_view prefix, void* detour, std::string_view suffix = {}) {
        void* addr = find(handle, name, prefix, suffix);
        if (!addr)
            return nullptr;
        auto* hook = HyprlandAPI::createFunctionHook(handle, addr, detour);
        if (!hook->hook()) {
            HyprlandAPI::removeFunctionHook(handle, hook);
            return nullptr;
        }
        return hook;
    }

    inline void remove(HANDLE handle, CFunctionHook*& hook) {
        if (hook && handle)
            HyprlandAPI::removeFunctionHook(handle, hook);
        hook = nullptr;
    }

    inline void removeAll(HANDLE handle, std::initializer_list<CFunctionHook**> hooks) {
        for (auto* hook : hooks)
            remove(handle, *hook);
    }

    inline bool installAll(HANDLE handle, std::initializer_list<Spec> specs) {
        for (const auto& spec : specs)
            *spec.out = nullptr;
        for (const auto& spec : specs) {
            *spec.out = install(handle, spec.name, spec.prefix, spec.detour, spec.suffix);
            if (!*spec.out) {
                for (const auto& s : specs)
                    remove(handle, *s.out);
                return false;
            }
        }
        return true;
    }

    template <typename Fn>
    inline Fn original(CFunctionHook* hook) {
        return reinterpret_cast<Fn>(hook->m_original);
    }
}
