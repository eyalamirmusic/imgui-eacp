#pragma once

#include <eacp/Graphics/Graphics.h>

#include <imgui.h>

#include <cstdint>

namespace eacp::Gui
{
// eacp reports the same key code table on every platform — the Windows backend
// translates its virtual keys into it — so one mapping serves both backends,
// and a shortcut bound here works on a layout that produces other characters.
ImGuiKey toImGuiKey(std::uint16_t keyCode);

ImGuiMouseButton toImGuiButton(Graphics::MouseButton button);

// The pointer shape ImGui is asking for. eacp names the shapes every platform
// agrees on, which is a smaller set than ImGui's: the two diagonal resize
// grips have no portable spelling and come back as the arrow.
Graphics::MouseCursor toMouseCursor(ImGuiMouseCursor cursor);

void addModifiers(ImGuiIO& io, const Graphics::ModifierKeys& modifiers);

/*
    Feeding an ImGuiIO from eacp's own events.

    ImGuiView calls these and is not the only thing that can: a host with its own
    view hierarchy and its own renderer — a game drawing this UI as an overlay
    inside its frame — receives the same Graphics::MouseEvent and
    Graphics::KeyEvent and has to turn them into the same ImGuiIO calls. Free
    functions taking an ImGuiIO rather than methods, so that there is one
    implementation of each rule — and the rules are the part worth sharing: which
    wheel delta is one ImGui notch, and which of a key's characters count as
    typing.

    None of them makes a context current. The caller has one — a view scopes to
    its own, a host has a single global one — and doing it here would mean doing
    it twice on every event.
*/

void sendMousePosition(ImGuiIO& io, const Graphics::MouseEvent& event);
void sendMouseButton(ImGuiIO& io, const Graphics::MouseEvent& event, bool down);

// The pointer nowhere, which is what ImGui reads a coordinate off the end of the
// world as. Anything else leaves a widget hovered forever.
void sendMouseExited(ImGuiIO& io);

// fontSize is ImGuiStyle::FontSizeBase, which is what says how far one wheel
// notch scrolls and therefore what a trackpad's points have to be divided by for
// the content to follow the fingers 1:1.
void sendMouseWheel(ImGuiIO& io, const Graphics::MouseEvent& event, float fontSize);

// The modifiers, the key itself, and — on a key going down that is not part of a
// shortcut — whatever it typed.
void sendKey(ImGuiIO& io, const Graphics::KeyEvent& event, bool down);
} // namespace eacp::Gui
