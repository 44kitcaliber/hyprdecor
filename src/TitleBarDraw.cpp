#include "TitleBar.hpp"
#include "ClippedPass.hpp"
#include "AppColor.hpp"
#include "HugeiconsGlyphs.hpp"
#include "Style.hpp"

#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/RectPassElement.hpp>
#include <hyprland/src/render/pass/TexPassElement.hpp>
#include <hyprland/src/debug/log/Logger.hpp>

#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <functional>
#include <hyprgraphics/image/Image.hpp>

namespace {
    // Sample during initial map settle only, then detach commit listeners to avoid periodic glReadPixels stalls.
    constexpr auto SAMPLE_EVERY  = std::chrono::milliseconds(350);
    constexpr auto SETTLE_WINDOW = std::chrono::milliseconds(1500);

    CHyprColor withAlpha(CHyprColor color, float a) {
        color.a *= a;
        return color;
    }

    CHyprColor mix(const CHyprColor& from, const CHyprColor& to, float t) {
        return {
            sc<float>(from.r + (to.r - from.r) * t),
            sc<float>(from.g + (to.g - from.g) * t),
            sc<float>(from.b + (to.b - from.b) * t),
            sc<float>(from.a + (to.a - from.a) * t),
        };
    }

    std::string key(const CHyprColor& color) {
        return std::format("{:.3f},{:.3f},{:.3f}", color.r, color.g, color.b);
    }

    void glassDisc(Render::CRenderContext& ctx, const CBox& box, const CBox& clip, const CHyprColor& tint, bool active, float alpha) {
        if (alpha <= 0)
            return;
        const int size = std::max(1, sc<int>(std::round(box.w)));
        const int pad  = std::max(2, size / 5);
        const int dim  = size + 2 * pad;
        auto [entry, inserted] = g_state->glyphs.try_emplace(std::format("glass:{}:{}:{}", size, active, key(tint)));
        auto& texture = entry->second;
        if (inserted) {
            auto*        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dim, dim);
            auto*        cr      = cairo_create(surface);
            const double center  = dim / 2.0, radius = size / 2.0 - 0.65;

            auto* shadow = cairo_pattern_create_radial(center, center + 0.9, radius * 0.65, center, center + 0.9, radius + pad);
            cairo_pattern_add_color_stop_rgba(shadow, 0, 0, 0, 0, active ? 0.23 : 0.13);
            cairo_pattern_add_color_stop_rgba(shadow, 1, 0, 0, 0, 0);
            cairo_set_source(cr, shadow);
            cairo_arc(cr, center, center + 0.9, radius + pad, 0, 2 * M_PI);
            cairo_fill(cr);
            cairo_pattern_destroy(shadow);

            cairo_arc(cr, center, center, radius, 0, 2 * M_PI);
            cairo_clip(cr);
            auto* face = cairo_pattern_create_linear(0, center - radius, 0, center + radius);
            cairo_pattern_add_color_stop_rgba(face, 0, std::min(1.0, tint.r * 0.64 + 0.36), std::min(1.0, tint.g * 0.64 + 0.36),
                                              std::min(1.0, tint.b * 0.64 + 0.36), active ? 0.96 : 0.62);
            cairo_pattern_add_color_stop_rgba(face, 0.48, tint.r, tint.g, tint.b, active ? 0.94 : 0.48);
            cairo_pattern_add_color_stop_rgba(face, 1, tint.r * 0.78, tint.g * 0.78, tint.b * 0.78, active ? 0.96 : 0.55);
            cairo_rectangle(cr, 0, 0, dim, dim);
            cairo_set_source(cr, face);
            cairo_fill(cr);
            cairo_pattern_destroy(face);
            cairo_reset_clip(cr);

            cairo_arc(cr, center, center, radius, 0, 2 * M_PI);
            cairo_set_line_width(cr, std::max(0.8, size * 0.065));
            cairo_set_source_rgba(cr, active ? tint.r * 0.52 : 0.57, active ? tint.g * 0.52 : 0.57,
                                  active ? tint.b * 0.52 : 0.60, active ? 0.49 : 0.26);
            cairo_stroke(cr);
            cairo_surface_flush(surface);
            texture = g_pHyprRenderer->createTexture(surface);
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
        }
        if (!texture)
            return;
        CTexPassElement::SRenderData disc;
        disc.tex     = texture;
        disc.box     = {box.x - pad, box.y - pad, sc<double>(dim), sc<double>(dim)};
        disc.clipBox = clip;
        disc.a       = alpha;
        g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, disc));
    }

    void liquidButton(Render::CRenderContext& ctx, const CBox& box, const CBox& clip, const CHyprColor& bar, const CHyprColor& button, float alpha, float lit) {
        const CHyprColor inactive = Style::isLight(bar) ? CHyprColor{0.96, 0.96, 0.98, 1} : CHyprColor{0.43, 0.43, 0.46, 1};
        glassDisc(ctx, box, clip, inactive, false, alpha * (1 - lit));
        glassDisc(ctx, box, clip, button, true, alpha * lit);
    }

    void flatButton(Render::CRenderContext& ctx, const CBox& box, const CBox& clip, const CHyprColor& ink, const CHyprColor& button, float scale, float alpha, float lit) {
        CRectPassElement::SRectData data;
        data.box     = box;
        data.clipBox = clip;
        data.color   = withAlpha(mix(withAlpha(ink, 0.2F), button, lit), alpha);
        data.round   = std::round(Style::button() * scale / 2);
        g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, data));
    }

    SP<Render::ITexture> paintTexture(int size, const std::function<void(cairo_t*)>& paint) {
        auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
        auto* cr      = cairo_create(surface);
        paint(cr);
        const auto status = cairo_status(cr);
        cairo_surface_flush(surface);
        SP<Render::ITexture> texture;
        if (status == CAIRO_STATUS_SUCCESS)
            texture = g_pHyprRenderer->createTexture(surface);
        else
            LOG(Log::ERR, "[hyprdecor] Could not paint a title-bar button: {}", cairo_status_to_string(status));
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return texture;
    }

    // The compositor's renderText takes the session's font options; this one pins hinting and antialiasing.
    SP<Render::ITexture> titleText(const std::string& text, const CHyprColor& color, int px, const Style::SFont& font, int room, int hinting) {
        auto* context = pango_font_map_create_context(pango_cairo_font_map_get_default());
        auto* options = cairo_font_options_create();
        static constexpr std::array HINTS = {CAIRO_HINT_STYLE_NONE, CAIRO_HINT_STYLE_SLIGHT, CAIRO_HINT_STYLE_MEDIUM, CAIRO_HINT_STYLE_FULL};
        cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
        cairo_font_options_set_hint_style(options, HINTS[std::clamp(hinting, 0, 3)]);
        cairo_font_options_set_hint_metrics(options, hinting == 0 ? CAIRO_HINT_METRICS_OFF : CAIRO_HINT_METRICS_ON);
        pango_cairo_context_set_font_options(context, options);
        cairo_font_options_destroy(options);
        // Unhinted text keeps fractional advances, as macOS lays it out.
        pango_context_set_round_glyph_positions(context, hinting != 0);
        auto* layout = pango_layout_new(context);
        g_object_unref(context);
        auto* desc = pango_font_description_new();
        pango_font_description_set_family(desc, font.family.c_str());
        pango_font_description_set_absolute_size(desc, px * PANGO_SCALE);
        pango_font_description_set_weight(desc, sc<PangoWeight>(font.weight));
        pango_layout_set_font_description(layout, desc);
        pango_font_description_free(desc);
        pango_layout_set_text(layout, text.c_str(), -1);
        pango_layout_set_width(layout, room * PANGO_SCALE);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        PangoRectangle ink = {}, logical = {};
        pango_layout_get_pixel_extents(layout, &ink, &logical);
        const int w = std::max(logical.width, ink.x + ink.width), h = std::max(logical.height, ink.y + ink.height);
        SP<Render::ITexture> texture;
        if (w > 0 && h > 0) {
            auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
            auto* cr      = cairo_create(surface);
            cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
            pango_cairo_show_layout(cr, layout);
            cairo_surface_flush(surface);
            if (cairo_status(cr) == CAIRO_STATUS_SUCCESS)
                texture = g_pHyprRenderer->createTexture(surface);
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
        }
        g_object_unref(layout);
        return texture;
    }

    void ringedDisc(Render::CRenderContext& ctx, const CBox& box, const CBox& clip, const CHyprColor& fill, float scale, float alpha) {
        if (alpha <= 0)
            return;
        const int size = std::max(1, sc<int>(std::round(box.w)));
        // AppKit rings each button in a ~0.5 pt darker shade; keep a whole device pixel so it survives 1x.
        const double ring = std::max(1.0, 0.5 * scale);
        auto [entry, inserted] = g_state->glyphs.try_emplace(std::format("ring:{}:{:.2f}:{}", size, ring, key(fill)));
        auto& texture = entry->second;
        if (inserted)
            texture = paintTexture(size, [&](cairo_t* cr) {
                const double c    = size / 2.0;
                const auto   edge = mix(fill, CHyprColor{0, 0, 0, sc<float>(fill.a)}, 0.2F);
                cairo_arc(cr, c, c, c, 0, 2 * M_PI);
                cairo_set_source_rgba(cr, edge.r, edge.g, edge.b, edge.a);
                cairo_fill(cr);
                cairo_arc(cr, c, c, c - ring, 0, 2 * M_PI);
                cairo_set_source_rgba(cr, fill.r, fill.g, fill.b, fill.a);
                cairo_fill(cr);
            });
        if (!texture)
            return;
        CTexPassElement::SRenderData disc;
        disc.tex     = texture;
        disc.box     = {box.pos(), {sc<double>(size), sc<double>(size)}};
        disc.clipBox = clip;
        disc.a       = alpha;
        g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, disc));
    }

    void sequoiaButton(Render::CRenderContext& ctx, const CBox& box, const CBox& clip, const CHyprColor& bar, const CHyprColor& button, float scale, float alpha, float lit) {
        // Unfocused AppKit buttons go flat grey; paint the colour over it so a fade never shows the bar through.
        const CHyprColor idle = Style::isLight(bar) ? CHyprColor{0.867, 0.867, 0.867, 1} : CHyprColor{0.302, 0.302, 0.302, 1};
        if (lit < 1)
            ringedDisc(ctx, box, clip, idle, scale, alpha);
        ringedDisc(ctx, box, clip, button, scale, alpha * lit);
    }

    // Close cross, minimize bar, and the two full-screen corner wedges, in points on a 12 pt button.
    void appKitGlyph(cairo_t* cr, int button, double size) {
        const double u = size / 12.0, c = size / 2.0;
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_width(cr, u);
        switch (button) {
            case 0:
                cairo_move_to(cr, c - 2.2 * u, c - 2.2 * u);
                cairo_line_to(cr, c + 2.2 * u, c + 2.2 * u);
                cairo_move_to(cr, c + 2.2 * u, c - 2.2 * u);
                cairo_line_to(cr, c - 2.2 * u, c + 2.2 * u);
                cairo_stroke(cr);
                break;
            case 1:
                cairo_move_to(cr, c - 2.9 * u, c);
                cairo_line_to(cr, c + 2.9 * u, c);
                cairo_stroke(cr);
                break;
            default:
                for (const double s : {-1.0, 1.0}) {
                    cairo_move_to(cr, c + s * 2.6 * u, c + s * 2.6 * u);
                    cairo_line_to(cr, c + s * 2.6 * u, c - s * 0.9 * u);
                    cairo_line_to(cr, c - s * 0.9 * u, c + s * 2.6 * u);
                    cairo_close_path(cr);
                }
                cairo_fill(cr);
                break;
        }
    }

    SP<Render::ITexture> hugeiconsGlyph(int button, int size, const CHyprColor& color) {
        const int  glyph = std::max(1, sc<int>(std::round(size * Style::glyphScale())));
        const auto svg   = Hugeicons::windowGlyphs[button];
        Hyprgraphics::CImage image(std::span<const uint8_t>{reinterpret_cast<const uint8_t*>(svg.data()), svg.size()},
                                   Hyprgraphics::IMAGE_FORMAT_SVG, {glyph, glyph});
        const auto mask = image.cairoSurface();
        if (!image.success() || !mask || mask->status() != CAIRO_STATUS_SUCCESS) {
            LOG(Log::ERR, "[hyprdecor] Could not draw Hugeicons glyph {}: {}", button, image.getError());
            return nullptr;
        }
        return paintTexture(size, [&](cairo_t* cr) {
            cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
            const double inset = (size - glyph) / 2.0;
            cairo_mask_surface(cr, mask->cairo(), inset, inset);
        });
    }
}

void CTitleBar::resample() {
    m_sampleDue = true;
}

void CTitleBar::retry() {
    if (m_sampleDue)
        damageEntire();
}

void CTitleBar::sample(bool opening) {
    if (!m_sampleDue)
        return;
    const auto now   = std::chrono::steady_clock::now();
    const auto since = now - m_sampled;
    if (!opening && since < SAMPLE_EVERY) {
        if (!g_state->resample->armed())
            g_state->resample->updateTimeout(std::chrono::duration_cast<Time::steady_dur>(SAMPLE_EVERY - since));
        return;
    }
    m_sampleDue = false;
    m_sampled   = now;
    if (const auto read = AppColor::top(m_window.lock()))
        m_appColor = read;
    if ((now - m_created) < SETTLE_WINDOW)
        listen();
    else
        m_commits.clear();
}

void CTitleBar::listen() {
    m_commits.clear();
    const auto w = m_window.lock();
    if (!w || !w->resource())
        return;
    w->resource()->breadthfirst(
        [this](SP<CWLSurfaceResource> surface, const Vector2D&, void*) {
            m_commits.emplace_back(surface->m_events.commit.listen([this] { resample(); }));
        },
        nullptr);
}

// Fullscreen bars are painted from the render stage because Hyprland skips window decorations there.
void CTitleBar::draw(Render::CRenderContext& ctx, PHLMONITOR monitor, float const& a, const Render::SWindowRenderPresentation& presentation) {
    if (!Style::bars())
        return;
    const auto w = m_window.lock();
    if (w && Fullscreen::controller()->getFullscreenModes(w).internal != Fullscreen::FSMODE_FULLSCREEN)
        paint(ctx, monitor, a, presentation);
}

bool CTitleBar::overFullscreen(PHLMONITOR monitor) const {
    if (!Style::bars())
        return false;
    const auto w = m_window.lock();
    return validMapped(w) && Fullscreen::controller()->getFullscreenModes(w).internal == Fullscreen::FSMODE_FULLSCREEN &&
        w->m_monitor == monitor && w->m_workspace && w->m_workspace->visible() && (m_reveal->value() > 0 || m_reveal->goal() > 0);
}

void CTitleBar::paint(Render::CRenderContext& ctx, PHLMONITOR monitor, float a, const Render::SWindowRenderPresentation& presentation) {
    const auto w    = m_window.lock();
    const bool away = !above() && m_reveal->value() <= 0;
    if (!validMapped(w) || !decorated())
        return;
    const bool opening = w->presentation().animatingIn();
    sample(opening);

    const auto color = m_appColor.value_or(Style::system());
    if (!(m_color->goal() == color)) {
        if (away || opening)
            m_color->setValueAndWarp(color);
        else {
            m_color->setConfig(Style::fade());
            *m_color = color;
        }
    }

    if (away)
        return;

    const float scale   = monitor->m_scale;
    const float alpha   = a * (above() ? 1.F : m_reveal->value());
    const auto  bar     = barBox();
    const auto  round   = w->presentation().rounding();
    const auto  toLocal = [&](CBox box) {
        return box
            .translate(-monitor->m_position + presentation.floatingOffset + presentation.workspaceOffset -
                       w->presentation().renderPresentation().workspaceOffset)
            .scale(scale)
            .round();
    };
    const auto clip = toLocal(bar);

    // Oversize the rounded rect so its bottom corners stay below the clip; the compositor rounds
    // the client surface against the combined frame so no corner-filler patches are needed below.
    const auto shape = toLocal({bar.x, bar.y, bar.w, Style::height() + 2 * round});
    {
        CRectPassElement::SRectData data;
        data.box           = shape;
        data.clipBox       = clip;
        data.color         = withAlpha(m_color->value(), alpha);
        data.round         = std::round(round * scale);
        data.roundingPower = w->presentation().roundingPower();
        if (above() && data.color.a < 0.999F && w->shouldBlur(presentation)) {
            data.blur                  = true;
            data.blurA                 = alpha;
            data.blurOwner             = w;
            data.workspacePresentation = presentation;
        }
        g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, data));
    }

    const auto  ink = Style::inkOn(color);
    const float lit = std::max(m_focus->value(), m_hover->value());
    for (int i = 0; i < Style::BUTTONS; ++i) {
        const auto box = toLocal(buttonBox(i));
        switch (Style::buttons()) {
            case Style::Buttons::LIQUID: liquidButton(ctx, box, clip, color, ink.buttons[i], alpha, lit); break;
            case Style::Buttons::FLAT: flatButton(ctx, box, clip, ink.text, ink.buttons[i], scale, alpha, lit); break;
            case Style::Buttons::SEQUOIA: sequoiaButton(ctx, box, clip, color, ink.buttons[i], scale, alpha, lit); break;
        }
        if (m_glyph[i]->value() > 0)
            drawGlyph(ctx, i, box, clip, mix(ink.buttons[i], CHyprColor{0, 0, 0, 1}, 0.72F), alpha * m_glyph[i]->value());
    }

    const double margin = Style::titleMargin() > 0 ? Style::titleMargin() : Style::inset() + Style::BUTTONS * (Style::button() + Style::gap());
    const int    room   = std::floor((bar.w - 2 * margin) * scale);
    if (w->metadata().title().empty() || room <= 0)
        return;
    const auto font    = Style::font();
    const int  hinting = Style::titleHinting();
    const auto k = std::format("{}\n{}\n{}\n{}\n{}\n{}\n{}\n{}", w->metadata().title(), scale, room, key(ink.text), font.family, font.points, font.weight, hinting);
    if (!m_title || k != m_titleKey) {
        const int px = std::round(font.points * scale);
        m_title      = hinting < 0 ? g_pHyprRenderer->renderText(w->metadata().title(), ink.text, px, false, font.family, room, font.weight) :
                                     titleText(w->metadata().title(), ink.text, px, font, room, hinting);
        m_titleKey   = k;
    }
    if (!m_title)
        return;
    const auto local = toLocal({bar.x, bar.y + Style::titleOffset(), bar.w, Style::height()});
    auto       pos   = local.middle() - m_title->m_size / 2;
    if (Style::titleAlign() == Style::TitleAlign::LEFT)
        pos.x = local.x + std::round(margin * scale);
    CTexPassElement::SRenderData title;
    title.tex     = m_title;
    title.box     = CBox{pos, m_title->m_size}.round();
    title.clipBox = clip;
    title.a       = alpha * (0.5F + 0.5F * m_focus->value());
    g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, title));
}

void CTitleBar::drawGlyph(Render::CRenderContext& ctx, int button, const CBox& box, const CBox& clip, const CHyprColor& color, float alpha) {
    const int  size   = std::max(1, sc<int>(std::round(box.w)));
    const bool appKit = Style::buttons() == Style::Buttons::SEQUOIA;
    auto [cached, inserted] =
        g_state->glyphs.try_emplace(std::format("{}:{}:{}:{}:{}", appKit ? "appkit" : "hugeicons", button, size, Style::glyphScale(), key(color)));
    auto& tex = cached->second;
    if (inserted) {
        if (appKit)
            tex = paintTexture(size, [&](cairo_t* cr) {
                cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
                appKitGlyph(cr, button, size);
            });
        else
            tex = hugeiconsGlyph(button, size, color);
    }
    if (!tex)
        return;
    CTexPassElement::SRenderData data;
    data.tex     = tex;
    data.box     = CBox{box.pos(), {sc<double>(size), sc<double>(size)}};
    data.clipBox = clip;
    data.a       = alpha;
    g_pHyprRenderer->addPassElement(ctx, clippedPass(ctx, data));
}
