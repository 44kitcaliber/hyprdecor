#include "Genie.hpp"

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprutils/animation/BezierCurve.hpp>

#include <algorithm>
#include <cmath>

namespace {
    double smoothstep(double from, double to, double value) {
        const double t = std::clamp((value - from) / (to - from), 0.0, 1.0);
        return t * t * (3 - 2 * t);
    }

    // Lower edge necks toward the icon first, then the upper edge follows; UVs stay on the snapshot.
    std::vector<SMeshRenderVertex> mesh(const CBox& source, const CBox& frame, const CBox& target, const Vector2D& output, double progress) {
        constexpr int STRIPS = 64;
        const double NECK = smoothstep(0, 0.4, progress);
        const double FALL = smoothstep(0.35, 1, progress);
        const double END = target.y + target.h / 2;
        const double TOP = std::lerp(frame.y, END, FALL);
        const double BOTTOM = std::lerp(frame.y + frame.h, END, NECK);
        const auto VERTEX = [&](double u, double v) -> SMeshRenderVertex {
            const double X = source.x + source.w * u, Y = source.y + source.h * v;
            const double V = (Y - frame.y) / frame.h;
            const double PULL = FALL + (1 - FALL) * NECK * smoothstep(0, 1, V);
            const double LEFT = std::lerp(frame.x, target.x, PULL);
            const double RIGHT = std::lerp(frame.x + frame.w, target.x + target.w, PULL);
            // Deform relative to the window frame so shadow padding does not delay the neck.
            return {sc<float>(std::lerp(LEFT, RIGHT, (X - frame.x) / frame.w) / output.x), sc<float>(std::lerp(TOP, BOTTOM, V) / output.y),
                sc<float>(X / output.x), sc<float>(Y / output.y)};
        };
        std::vector<SMeshRenderVertex> out;
        out.reserve(STRIPS * 6);
        for (int i = 0; i < STRIPS; ++i) {
            const double A = sc<double>(i) / STRIPS, B = sc<double>(i + 1) / STRIPS;
            for (const auto& point : {VERTEX(0, A), VERTEX(0, B), VERTEX(1, A), VERTEX(1, A), VERTEX(0, B), VERTEX(1, B)})
                out.push_back(point);
        }
        return out;
    }

    class CGeniePass : public IPassElement {
      public:
        CGeniePass(SP<Render::IFramebuffer> snapshot, SP<Render::IFramebuffer> blur, const CBox& source, const CBox& frame, const CBox& target,
            const Vector2D& output, const std::vector<float>& poses, bool privateContent) :
            m_snapshot(snapshot), m_blur(blur), m_output(output), m_private(privateContent) {
            for (float pose : poses) m_meshes.push_back(mesh(source, frame, target, output, pose));
        }

        std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override {
            const auto GL = g_pHyprRenderer->glBackend();
            const auto MONITOR = ctx.m_data.pMonitor.lock();
            if (!GL || !MONITOR || !ctx.shouldRenderContent(m_private)) return {};
            const CBox BOX{0, 0, MONITOR->m_transformedSize.x, MONITOR->m_transformedSize.y};
            if (m_blur && m_meshes.size() > 1) {
                {
                    auto state = ctx.saveDrawState();
                    auto framebuffer = g_pHyprRenderer->bindTempFB(ctx, m_blur);
                    // Accumulate premultiplied poses additively, then composite once to avoid seam darkening.
                    ctx.m_data.renderModif = {};
                    ctx.m_data.clipBox = {};
                    CRegion damage{BOX};
                    g_pHyprRenderer->draw(ctx, CClearPassElement::SClearData{CHyprColor{0, 0, 0, 0}}, damage);
                    const bool BLEND = GL->blendEnabled();
                    const Render::CScopeGuard restoreBlend([GL, BLEND] {
                        GL->blendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                        GL->blend(BLEND);
                    });
                    GL->blend(true);
                    GL->blendFunc(GL_ONE, GL_ONE);
                    for (const auto& vertices : m_meshes)
                        GL->renderTextureMesh(ctx, m_snapshot->getTexture(), BOX, vertices,
                            {.damage = &damage, .a = 1.F / m_meshes.size(), .allowDim = false});
                }
                GL->renderTexture(ctx, m_blur->getTexture(), BOX, {.damage = &ctx.m_data.damage, .allowDim = false});
            } else {
                GL->renderTextureMesh(ctx, m_snapshot->getTexture(), BOX, m_meshes.front(), {.damage = &ctx.m_data.damage, .allowDim = false});
            }
            return {};
        }
        bool needsLiveBlur(Render::CRenderContext&) override { return false; }
        bool needsPrecomputeBlur(Render::CRenderContext&) override { return false; }
        const char* passName() override { return "CGeniePass"; }
        ePassElementType type() override { return EK_CUSTOM; }
        std::optional<CBox> boundingBox(Render::CRenderContext&) override { return CBox{0, 0, m_output.x, m_output.y}; }

      private:
        SP<Render::IFramebuffer> m_snapshot, m_blur;
        Vector2D m_output;
        std::vector<std::vector<SMeshRenderVertex>> m_meshes;
        bool m_private;
    };
}

UP<CGenie> CGenie::capture(PHLWINDOW window, const CBox& target, float from, SP<Render::IFramebuffer> provided) {
    const auto MONITOR = window->m_monitor.lock();
    const char* WHY = !MONITOR ? "window has no monitor" :
        !Style::motionEnabled()                       ? "window motion is off" :
        !g_pHyprRenderer->glBackend()                 ? "no GL backend" :
        window->m_ruleApplicator->noAnim().valueOrDefault() ? "noanim rule" : nullptr;
    if (WHY) {
        LOG(Log::DEBUG, "[hyprdecor] genie capture refused: {}", WHY);
        return nullptr;
    }
    const auto BOX = target.intersection({0, 0, MONITOR->m_size.x, MONITOR->m_size.y});
    if (BOX.empty()) {
        LOG(Log::DEBUG, "[hyprdecor] genie capture refused: target box {}x{}+{}+{} is outside the monitor", target.w, target.h, target.x, target.y);
        return nullptr;
    }
    const auto SNAPSHOT = provided ? provided : g_pHyprRenderer->makeSnapshotFB(window);
    if (!SNAPSHOT || !SNAPSHOT->isAllocated()) {
        LOG(Log::DEBUG, "[hyprdecor] genie capture refused: snapshot not allocated");
        return nullptr;
    }
    auto effect = UP<CGenie>(new CGenie(window, BOX, SNAPSHOT, from));
    // Minimize can race first-frame map before source or frame extents exist.
    if (effect->m_source.empty() || effect->m_frame.empty()) {
        LOG(Log::DEBUG, "[hyprdecor] genie capture refused: empty {} (source {}x{}, frame {}x{})", effect->m_source.empty() ? "source" : "frame", effect->m_source.w,
            effect->m_source.h, effect->m_frame.w, effect->m_frame.h);
        return nullptr;
    }
    if (Style::minimizeExposure() > 0 && g_pHyprRenderer->fp16Supported()) {
        auto buffer = g_pHyprRenderer->createFB("Genie motion exposure");
        if (buffer->alloc(SNAPSHOT->m_size.x, SNAPSHOT->m_size.y, DRM_FORMAT_ABGR16161616F)) {
            buffer->setImageDescription(SNAPSHOT->imageDescription());
            effect->m_blur = buffer;
        }
    }
    return effect;
}

CGenie::CGenie(PHLWINDOW window, const CBox& target, SP<Render::IFramebuffer> snapshot, float from) :
    m_window(window), m_monitor(window->m_monitor), m_workspace(window->m_workspace), m_target(target),
    m_windowBox(window->geometricBox(Desktop::View::IGeometric::GEOMETRIC_CURRENT)), m_snapshot(snapshot),
    m_private(window->m_ruleApplicator->noScreenShare().valueOrDefault()) {
    const auto MONITOR = monitor();
    m_source = window->getFullWindowBoundingBox().translate(-MONITOR->m_position).intersection({0, 0, MONITOR->m_size.x, MONITOR->m_size.y});
    m_frame = window->getWindowBoxUnified(Desktop::View::RESERVED_EXTENTS).translate(-MONITOR->m_position);
    Animation::mgr()->createAnimation(from, m_progress, Style::minimize(), AVARDAMAGE_NONE);
    const PHLMONITORREF WEAK = MONITOR;
    m_progress->setUpdateCallback([WEAK](auto) {
        if (const auto M = WEAK.lock()) g_pHyprRenderer->damageMonitor(M);
    });
}

CGenie::~CGenie() {
    m_progress->resetAllCallbacks();
    damage();
}

void CGenie::toward(bool minimized) {
    const float GOAL = minimized ? 1.F : 0.F;
    m_from = m_progress->value();
    // Zero-length transitions stay stuck in isBeingAnimated(); warp to finish immediately.
    if (std::abs(m_from - GOAL) < 0.001F) {
        m_progress->setValueAndWarp(GOAL);
        damage();
        return;
    }
    m_config = makeShared<Style::Config>(*Style::minimize());
    m_config->pValues = m_config;
    m_config->internalSpeed *= std::abs(GOAL - m_from);
    m_config->internalSpeed = std::max(0.1F, m_config->internalSpeed);
    m_progress->setConfig(m_config);
    *m_progress = GOAL;
    damage();
}

void CGenie::paint(Render::CRenderContext& ctx) const {
    const auto MONITOR = monitor();
    if (!MONITOR) return;
    const auto W = m_window.lock();
    const float CURRENT = m_progress->value();
    std::vector<float> poses{CURRENT};
    if (m_blur && Style::minimizeExposure() > 0) {
        // Clamp motion-blur samples to [m_from, CURRENT] so reversals drop stale trails.
        constexpr int SAMPLES = 16;
        const auto CURVE = Animation::mgr()->getBezier(m_progress->getBezierName());
        const float PHASE = m_progress->getPercent();
        const float SHUTTER = Style::minimizeExposure() / (m_config->internalSpeed * 100.F);
        for (int i = 1; i < SAMPLES; ++i) {
            const float T = std::clamp(PHASE - SHUTTER * i / (SAMPLES - 1), 0.F, 1.F);
            const float VALUE = std::lerp(m_from, m_progress->goal(), CURVE ? CURVE->getYForPoint(T) : T);
            poses.push_back(std::clamp(VALUE, std::min(m_from, CURRENT), std::max(m_from, CURRENT)));
        }
    }
    Render::IHyprRenderer::addPassElement(ctx, makeUnique<CGeniePass>(m_snapshot, m_blur, m_source, m_frame, m_target, MONITOR->m_size, poses,
        m_private || (W && W->m_ruleApplicator->noScreenShare().valueOrDefault())));
}

bool CGenie::finished() const {
    // Treat reached goals as finished even if still listed in the animation manager.
    return !m_progress || !m_progress->isBeingAnimated() || std::abs(m_progress->value() - m_progress->goal()) < 0.001F;
}
void CGenie::close() {
    if (const auto W = m_window.lock()) m_private |= W->m_ruleApplicator->noScreenShare().valueOrDefault();
    m_closing = true;
    m_window.reset();
    toward(true);
}
bool CGenie::valid() const {
    const auto W = m_window.lock();
    const auto WORKSPACE = m_workspace.lock();
    return (m_closing || validMapped(W)) && monitor() && WORKSPACE && WORKSPACE->visible();
}
bool CGenie::sameDestination(PHLWINDOW window) const {
    return window->m_monitor == m_monitor && window->m_workspace == m_workspace &&
        window->geometricBox(Desktop::View::IGeometric::GEOMETRIC_GOAL) == m_windowBox;
}
PHLMONITOR CGenie::monitor() const { return m_monitor.lock(); }
void CGenie::damage() const { if (const auto M = monitor()) g_pHyprRenderer->damageMonitor(M); }

void CGenie::clearPass() {
    auto& ctx = g_pHyprRenderer->context();
    ctx.m_pass.removeAllOfType("CGeniePass");
    if (ctx.m_currentPass && ctx.m_currentPass != &ctx.m_pass)
        ctx.m_currentPass->removeAllOfType("CGeniePass");
}
