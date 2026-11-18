// Gate interactive floating resizes on surface commit so the frame box stays in step with content.
#include "ResizeSync.hpp"
#include "HookHelper.hpp"

#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/helpers/time/Time.hpp>
#include <hyprland/src/layout/LayoutManager.hpp>
#include <hyprland/src/layout/supplementary/DragController.hpp>
#include <hyprland/src/layout/target/Target.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>

#include <iostream>
#include <memory>

namespace {
    // Reopen the gate if a client rejects or stalls on a size (e.g. min-size, cell-snapped terminals).
    constexpr auto TIMEOUT = std::chrono::milliseconds(100);

    HANDLE                           handle   = nullptr;
    CFunctionHook*                   moveHook = nullptr;
    CFunctionHook*                   endHook  = nullptr;
    std::vector<CHyprSignalListener> listeners;

    using MouseMove = void (*)(void*, const Vector2D&);
    using DragEnd   = bool (*)(void*);

    struct Gate {
        PHLWINDOWREF        window;
        CHyprSignalListener commit;
        bool                pending         = false;
        bool                havePos         = false;
        bool                replayScheduled = false;
        Vector2D            lastPos;
        Time::steady_tp     appliedAt;
    };
    std::unique_ptr<Gate> gate;

    void hkMouseMove(void* self, const Vector2D& pos);
    void replay();

    PHLWINDOW gatedWindow() {
        const auto& drag = g_layoutManager->dragController();
        const auto  mode = drag->mode();
        if (mode != MBIND_RESIZE && mode != MBIND_RESIZE_FORCE_RATIO && mode != MBIND_RESIZE_BLOCK_RATIO)
            return nullptr;
        const auto target = drag->target();
        const auto w      = target ? target->window() : nullptr;
        if (!validMapped(w) || !w->isFloating())
            return nullptr;
        return w;
    }

    void attach(PHLWINDOW w) {
        gate         = std::make_unique<Gate>();
        gate->window = w;
        if (const auto surface = w->resource())
            gate->commit = surface->m_events.commit.listen([] {
                if (!gate || !gate->pending)
                    return;
                gate->pending = false;
                if (gate->havePos)
                    replay();
            });
    }

    void replay() {
        if (!gate || gate->replayScheduled)
            return;
        gate->replayScheduled = true;
        g_pEventLoopManager->doLater([] {
            if (!gate)
                return;
            gate->replayScheduled = false;
            if (gate->pending || !gate->havePos)
                return;
            const auto w = gatedWindow();
            if (!w || w != gate->window.lock())
                return;
            hkMouseMove(g_layoutManager->dragController().get(), gate->lastPos);
        });
    }

    void hkMouseMove(void* self, const Vector2D& pos) {
        const auto original = HookHelper::original<MouseMove>(moveHook);
        const auto w        = gatedWindow();
        if (!w) {
            original(self, pos);
            return;
        }
        if (!gate || gate->window.lock() != w)
            attach(w);

        const auto now = Time::steadyNow();
        gate->lastPos  = pos;
        gate->havePos  = true;
        if (gate->pending && now - gate->appliedAt < TIMEOUT) {
            Animation::mgr()->requestTick();
            return;
        }

        const auto prevTarget = g_layoutManager->dragController()->target();
        const CBox before     = prevTarget ? prevTarget->position() : CBox{};
        original(self, pos);
        // dragEnd may have run inside original and cleared gate.
        if (!gate || gate->window.lock() != w)
            return;
        const auto target = g_layoutManager->dragController()->target();
        if (!target)
            return;
        if (target->position() != before) {
            gate->pending   = true;
            gate->havePos   = false;
            gate->appliedAt = now;
            Animation::mgr()->requestTick();
        }
    }

    void tick() {
        if (!gate || !gate->pending)
            return;
        if (Time::steadyNow() - gate->appliedAt < TIMEOUT) {
            Animation::mgr()->requestTick();
            return;
        }
        gate->pending = false;
        if (gate->havePos)
            replay();
    }

    // Flush any queued position before dragEnd clears the drag target.
    bool hkDragEnd(void* self) {
        const bool flush = gate && gate->havePos;
        const auto pos   = gate ? gate->lastPos : Vector2D{};
        gate.reset();
        if (flush)
            HookHelper::original<MouseMove>(moveHook)(self, pos);
        return HookHelper::original<DragEnd>(endHook)(self);
    }
}

void ResizeSync::init(HANDLE plugin) {
    handle = plugin;
    if (!HookHelper::installAll(handle, {
            {"mouseMove", "Layout::Supplementary::CDragStateController::mouseMove(", (void*)hkMouseMove, &moveHook},
            {"dragEnd", "Layout::Supplementary::CDragStateController::dragEnd(", (void*)hkDragEnd, &endHook},
        })) {
        std::cerr << "[hyprdecor] Resize sync hook unavailable; interactive resize is not synchronised\n";
        return;
    }
    listeners.emplace_back(Event::bus()->m_events.tick.listen(tick));
}

void ResizeSync::exit() {
    gate.reset();
    listeners.clear();
    HookHelper::removeAll(handle, {&moveHook, &endHook});
}
