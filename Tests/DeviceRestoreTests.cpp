#include "Common.h"

// The view's half of a device restore.
//
// A real device loss happens on Windows only, and cannot be caused from a
// test. What can be checked anywhere is the hook itself: GPUView calls the
// protected deviceRestored() after rebuilding its own targets, and that call
// is reached here directly. The device has not actually gone, so the case
// asserts on what the restore has to leave behind — every texture back in
// ImGui's hands to be created again, a renderer built afresh — and on the
// next frame still drawing from it.

using namespace nano;
using namespace eacp;
using namespace eacp::Gui;
using namespace eacp::Gui::Tests;

namespace
{
class RestorableView final : public ImGuiView
{
public:
    RestorableView()
        : ImGuiView(options())
    {
    }

    void simulateDeviceRestore() { deviceRestored(); }

    // The font atlas, which every draw samples — even a plain filled rect
    // reads its white texel.
    const ImTextureData& atlas() const
    {
        auto* previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(getContext());

        const auto& result = *ImGui::GetIO().Fonts->TexData;

        ImGui::SetCurrentContext(previous);
        return result;
    }

protected:
    void draw() override
    {
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2 {0, 0}, ImVec2 {32, 32}, IM_COL32(0, 255, 0, 255));
    }

private:
    static ViewOptions options()
    {
        auto result = ViewOptions {};
        result.clearColor = {0.0f, 0.0f, 1.0f};
        result.fontPath = "none";
        return result;
    }
};
} // namespace

auto tRestoreRebuildsAndKeepsDrawing =
    test("DeviceRestore/restoreRebuildsAndKeepsDrawing") = []
{
    if (!hasDevice())
        return;

    auto view = RestorableView {};
    view.setBounds({0.0f, 0.0f, 64.0f, 64.0f});

    auto before = view.renderToImage(1.0f);
    check(near(before.at(16, 16), 0, 255, 0));
    check(view.atlas().Status == ImTextureStatus_OK);
    check(view.getRenderer().getVertexCount() > 0);

    view.simulateDeviceRestore();

    // Handed back rather than kept: a texture still holding its GPU object
    // after a restore is one made on the lost device.
    check(view.atlas().Status == ImTextureStatus_WantCreate);
    check(view.atlas().TexID == ImTextureID_Invalid);
    check(view.atlas().BackendUserData == nullptr);

    // A renderer built afresh has prepared nothing yet. One that survived the
    // restore still reports the last frame's geometry — and still holds the
    // pipeline and streams of the device that is gone.
    check(view.getRenderer().getVertexCount() == 0);

    auto after = view.renderToImage(1.0f);
    check(after.isValid());
    check(near(after.at(16, 16), 0, 255, 0));
    check(near(after.at(48, 48), 0, 0, 255));
    check(view.atlas().Status == ImTextureStatus_OK);
};
