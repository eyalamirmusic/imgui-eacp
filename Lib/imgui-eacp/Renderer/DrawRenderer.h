#pragma once

#include <eacp/Core/Utils/Containers.h>
#include <eacp/GPU/GPU.h>

#include <imgui.h>

#include <chrono>
#include <cstdint>

namespace eacp::Gui
{
// The vertex the pipeline consumes — the same 20 bytes ImDrawVert is, because
// GPU::UNorm8x4 keeps the colour the single RGBA8 word ImGui already packed it
// into. The shader still reads a Float4; the widening happens in the vertex
// fetch, where it is free.
struct DrawVertex
{
    float position[2];
    float uv[2];
    GPU::UNorm8x4 color;
};

static_assert(sizeof(DrawVertex) == 20, "the colour is meant to stay packed");

// How every ImGui texture is sampled. Sampling belongs to the shader rather
// than the texture on this backend (see GPU::TextureSampling), so the value the
// shader compiles with and the value each bind passes have to be this one.
//
// Linear because the atlas is rasterized at the display's own density and drawn
// 1:1: filtering only shows where a glyph lands off a texel centre, which is
// exactly where nearest would alias.
constexpr GPU::TextureSampling drawSampling {.filter = GPU::TextureFilter::Linear,
                                             .addressMode =
                                                 GPU::TextureAddressMode::Clamp};

// ImGui's shader written once in the eacp EDSL, so the same definition emits
// MSL and HLSL and the Metal and D3D12 backends cannot drift apart.
//
// Vertices arrive in ImGui's own space — logical points, y down, origin at
// ImDrawData::DisplayPos — and the fragment is the texture sample times the
// vertex tint, which is the whole of ImGui's shading model.
struct DrawShader final : GPU::ShaderProgram
{
    DrawShader();

    void define() override;

    GPU::Uniform<GPU::Float2> displayOrigin;
    GPU::Uniform<GPU::Float2> displaySize;
    GPU::Uniform<GPU::Texture2D> image;

    EACP_SHADER(displayOrigin, displaySize, image)
};

// What the pass these draws land in is made of.
//
// The pipeline is built once, in the constructor, and both backends reject a
// draw whose pipeline disagrees with its pass about any of these — so this is
// not a set of preferences, it is a description of somebody else's attachment.
//
// It exists for the UI drawn as an overlay, inside a host renderer's frame,
// where the target is whatever that renderer composes into rather than a pass
// this library opened. ImGuiView's own pass has none of these and takes the
// defaults.
struct DrawTarget
{
    // GPUView::sampleCount() for a drawable, and Texture::sampleCount() for a
    // texture target. A multisampled target is drawn into its multisampled twin
    // and resolved into the texture as the pass ends, so the count the pipeline
    // has to match is that one, not the single-sampled picture read afterwards.
    int sampleCount = 1;

    // Whether the pass carries a depth-stencil attachment. Not a request for
    // one: the UI neither tests nor writes depth, and with this set the pipeline
    // compares Always and writes nothing. It is the pipeline agreeing with a
    // pass that carries the planes for its own reasons, which is the ordinary
    // case inside a 3D renderer's frame.
    //
    // The two are separate because the pipeline declares them separately; a
    // target whose attachment has a stencil plane sets both.
    bool depth = false;
    bool stencil = false;

    // The colour attachment's format — a drawable's by default, and
    // GPU::pixelFormatFor(the texture's format) when the frame is composed into
    // one.
    GPU::PixelFormat colorFormat = GPU::PixelFormat::BGRA8Unorm;
};

// Turns one frame of ImDrawData into eacp GPU calls.
//
// Deliberately split in two. Creating a texture, uploading to one and rewriting
// a vertex buffer all want to happen with no encoder open, and a RenderPass is
// an open encoder for the whole of its lifetime — so prepare() does everything
// that touches a resource and encode() only records draws.
class DrawRenderer
{
public:
    // sampleCount must match the render target the draws land in
    // (GPUView::sampleCount()), since the pipeline is built here.
    explicit DrawRenderer(int sampleCount);

    // The same, for a pass this library did not open — see DrawTarget.
    explicit DrawRenderer(const DrawTarget& target);

    // Textures and geometry. Call before Frame::beginPass.
    void prepare(ImDrawData& drawData);

    // The draws, in the order ImGui listed them. Call inside the pass.
    void encode(GPU::RenderPass& pass);

    // Hands back every texture ImGui still owns a reference to. The view calls
    // this before destroying its context, which is the one moment ImGui cannot
    // ask for the destroys itself.
    void releaseTextures(ImVector<ImTextureData*>& atlasTextures);

    // Hands back every texture that has a GPU object and leaves ImGui to ask
    // for each again. For a device restore, where every one of them was made on
    // a device that is gone — so unlike releaseTextures, a texture another
    // context still references is no reason to keep it.
    void invalidateTextures(ImVector<ImTextureData*>& atlasTextures);

    // The ImTextureID this backend stores in ImDrawCmd, and therefore what
    // ImGui::Image() takes: a pointer to a GPU::Texture the caller keeps alive
    // for as long as the frame that draws it.
    static ImTextureID toTextureID(const GPU::Texture& texture);

    // What the last prepare() built. ImGui::GetDrawData() is null until Render()
    // has run, so a panel drawing itself cannot report its own geometry — these
    // are the previous frame's, which is the only answer there is mid-frame.
    int getVertexCount() const { return vertices.size(); }
    int getIndexCount() const { return indices.size(); }
    int getDrawCount() const { return commands.size(); }

    // What the last prepare() and encode() cost on the CPU, measured around the
    // whole call. encode() records draws rather than running them, so its
    // number is the cost of encoding commands and says nothing about how long
    // the GPU then took over them.
    //
    // Always on rather than behind a build switch: two clock reads a frame is
    // below the noise of everything they bracket, and a measurement that has to
    // be enabled is one nobody has running when the regression lands.
    std::chrono::nanoseconds getPrepareTime() const { return prepareTime; }
    std::chrono::nanoseconds getEncodeTime() const { return encodeTime; }

private:
    struct DrawCommand
    {
        Graphics::Rect scissor;
        const GPU::Texture* texture = nullptr;

        // A user callback recorded in place rather than run during prepare(),
        // so it lands between the draws that surround it instead of a whole
        // frame ahead of them. Both null for an ordinary draw.
        const ImDrawList* callbackList = nullptr;
        const ImDrawCmd* callbackCommand = nullptr;

        int firstIndex = 0;
        int indexCount = 0;

        // Where this list's vertices start in the shared vertex buffer, plus
        // whatever ImGui already split off as a VtxOffset. Handed to the draw
        // rather than added into the index values, which is what keeps them at
        // ImDrawIdx's own width.
        int baseVertex = 0;
    };

    void updateTexture(ImTextureData& texture);
    void createTexture(ImTextureData& texture);
    void uploadRegions(ImTextureData& texture);
    void destroyTexture(ImTextureData& texture);

    void appendList(const ImDrawList& list, ImVec2 origin, ImVec2 scale);
    void appendVertices(const ImDrawList& list);
    void appendIndices(const ImDrawList& list, const ImDrawCmd& command);

    void uploadGeometry();

    void bindState(GPU::RenderPass& pass);

    DrawShader shader;

    Vector<DrawVertex> vertices;
    Vector<ImDrawIdx> indices;
    Vector<DrawCommand> commands;

    // Owned rather than held by value: ImDrawCmd carries the address of one of
    // these, so the addresses have to survive the container growing.
    OwnedVector<GPU::Texture> textures;

    // The geometry is rewritten from scratch every tick, and writing into a
    // buffer a frame still on the GPU is reading tears the picture. The streams
    // hand back a slice of an arena no in-flight frame is reading, and recycle
    // the arena once that frame cannot be.
    GPU::StreamingBuffers vertexStream {GPU::BufferUsage::Vertex};
    GPU::StreamingBuffers indexStream {GPU::BufferUsage::Index};

    // What this frame's prepare() wrote, for its encode() to bind: the slices
    // the streams handed back. Invalid between a frame with no geometry and
    // the next upload.
    GPU::BufferRange vertexBuffer;
    GPU::BufferRange indexBuffer;

    std::chrono::nanoseconds prepareTime {};
    std::chrono::nanoseconds encodeTime {};
};
} // namespace eacp::Gui
