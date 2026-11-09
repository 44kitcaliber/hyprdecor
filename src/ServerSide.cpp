#include "TitleBar.hpp"

#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/X11Backend.hpp>
#include <hyprland/src/protocols/ServerDecorationKDE.hpp>
#include <hyprland/src/protocols/XDGDecoration.hpp>
#include <hyprland/src/protocols/XDGShell.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/xwayland/XSurface.hpp>
#include <hyprland/src/xwayland/XWayland.hpp>

#include <algorithm>

namespace {
    using CX11Backend  = Desktop::View::CX11Backend;
    using CDecorations = std::unordered_map<wl_resource*, UP<CXDGDecoration>>;
    using CKdeDecos    = std::vector<UP<CServerDecorationKDE>>;

    // Explicit template instantiations legally access private protocol members ([temp.spec.general]).
    template <typename Tag, typename Ptr, Ptr Member>
    struct MemberAccess {
        friend Ptr getMember(Tag) { return Member; }
    };

    struct X11SurfaceTag {};
    WP<CXWaylandSurface> CX11Backend::* getMember(X11SurfaceTag);
    template struct MemberAccess<X11SurfaceTag, WP<CXWaylandSurface> CX11Backend::*, &CX11Backend::m_xwaylandSurface>;

    struct XdgDecosTag {};
    CDecorations CXDGDecorationProtocol::* getMember(XdgDecosTag);
    template struct MemberAccess<XdgDecosTag, CDecorations CXDGDecorationProtocol::*, &CXDGDecorationProtocol::m_decorations>;

    struct KdeDecosTag {};
    CKdeDecos CServerDecorationKDEProtocol::* getMember(KdeDecosTag);
    template struct MemberAccess<KdeDecosTag, CKdeDecos CServerDecorationKDEProtocol::*, &CServerDecorationKDEProtocol::m_decos>;
}

int CTitleBar::decorationMode(PHLWINDOW window) {
    if (window->backend().isX11())
        return MODE_X11;
    const auto surface  = window->resource();
    const auto role     = surface ? dynamicPointerCast<CXDGSurfaceRole>(surface->m_role) : nullptr;
    const auto xdg      = role ? role->m_xdgSurface.lock() : nullptr;
    const auto toplevel = xdg ? xdg->m_toplevel.lock() : nullptr;
    if (!toplevel)
        return MODE_NOT_TOPLEVEL;

    if (PROTO::xdgDecoration) {
        for (const auto& [resource, decoration] : (*PROTO::xdgDecoration).*getMember(XdgDecosTag{}))
            if (CXDGToplevelResource::fromResource(resource) == toplevel)
                return decoration->mostRecentlyRequested;
    }
    if (PROTO::serverDecorationKDE) {
        for (const auto& deco : (*PROTO::serverDecorationKDE).*getMember(KdeDecosTag{})) {
            if (!deco || deco->m_surf != surface)
                continue;
            return deco->m_mostRecentlyRequested == ORG_KDE_KWIN_SERVER_DECORATION_MANAGER_MODE_SERVER
                       ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE
                       : ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
        }
    }
    return PROTO::xdgDecoration ? MODE_NO_OBJECT : MODE_NO_PROTOCOL;
}

bool CTitleBar::wanted(PHLWINDOW window) {
    if (forcedFor(window))
        return true;
    const int mode = decorationMode(window);
    switch (mode) {
        case MODE_X11: {
            const auto surface = (static_cast<CX11Backend&>(window->backend()).*getMember(X11SurfaceTag{})).lock();
            if (!surface || window->backend().traits().overrideRedirect || window->backend().traits().suggestsNoBorder)
                return false;
            const auto& types = surface->m_atoms;
            return types.empty() || std::ranges::contains(types, HYPRATOMS["_NET_WM_WINDOW_TYPE_NORMAL"]) ||
                std::ranges::contains(types, HYPRATOMS["_NET_WM_WINDOW_TYPE_DIALOG"]);
        }
        case MODE_NO_PROTOCOL:
        case MODE_NOT_TOPLEVEL:
            return true;
        case MODE_NO_OBJECT:
            // xdg-decoration defaults to client-side when no decoration object was created.
            return false;
        default:
            return mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
    }
}

bool CTitleBar::hiddenFor(PHLWINDOW window) {
    return std::ranges::contains(g_state->hiddenFor, window->metadata().appID());
}

bool CTitleBar::forcedFor(PHLWINDOW window) {
    return std::ranges::contains(g_state->forcedFor, window->metadata().appID());
}
