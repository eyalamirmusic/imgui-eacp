#include "Common.h"

// What ImGui is told about keyboard focus.
//
// A view on macOS stays its window's first responder when the window stops
// being key, so the view's own hasFocus() never notices a Cmd+Tab away. ImGui
// clears its held keys on a focus loss and only on one — so without the
// window's activation in the answer, a key held through the switch stays down
// in ImGui until it is pressed and released again.
//
// The window here is never shown key by the platform; the case drives its
// input tap directly, which is the same call the platform layer makes.

using namespace nano;
using namespace eacp;
using namespace eacp::Gui;
using namespace eacp::Gui::Tests;

namespace
{
class KeyWatchView final : public ImGuiView
{
public:
    KeyWatchView()
        : ImGuiView(options())
    {
    }

    bool keyIsDown = false;

protected:
    void draw() override { keyIsDown = ImGui::IsKeyDown(ImGuiKey_A); }

private:
    static ViewOptions options()
    {
        auto result = ViewOptions {};
        result.fontPath = "none";
        return result;
    }
};

Graphics::KeyEvent pressOfA()
{
    auto event = Graphics::KeyEvent {};
    event.keyCode = Graphics::KeyCode::A;
    event.type = Graphics::KeyEventType::Down;
    return event;
}
} // namespace

auto tWindowDeactivationReleasesHeldKeys =
    test("Focus/windowDeactivationReleasesHeldKeys") = []
{
    if (!hasDevice())
        return;

    // The view before the window, as an app declares them, so the window goes
    // first — the order the polling in updateFocus exists for.
    auto view = KeyWatchView {};
    auto window = Graphics::Window {};
    window.setContentView(view);
    view.setBounds({0.0f, 0.0f, 32.0f, 32.0f});

    view.focus();
    window.events.input.activationChanged(true);
    check(view.hasFocus());

    view.renderToImage(1.0f);

    view.keyDown(pressOfA());
    view.renderToImage(1.0f);
    check(view.keyIsDown);

    // The window stops being key while the view keeps its focus inside it,
    // which is exactly what a Cmd+Tab does on macOS.
    window.events.input.activationChanged(false);
    check(view.hasFocus());

    view.renderToImage(1.0f);
    check(!view.keyIsDown);

    // And coming back does not resurrect the key; a fresh press still lands.
    window.events.input.activationChanged(true);
    view.renderToImage(1.0f);
    check(!view.keyIsDown);

    view.keyDown(pressOfA());
    view.renderToImage(1.0f);
    check(view.keyIsDown);
};
