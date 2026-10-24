# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Git Rules

Claude must never commit or push without explicit permission from the user in
the current conversation.

## Project Overview

imgui-eacp integrates [Dear ImGui](https://github.com/ocornut/imgui) with
[eacp](https://github.com/eyalamirmusic/eacp): `eacp::Gui::ImGuiView` is a
`GPU::GPUView` subclass that runs an ImGui context and draws its output through
eacp's GPU module — Metal on Apple platforms, D3D12 on Windows.

Both dependencies come from CPM at configure time (`CMake/FindEACP.cmake`,
`CMake/FindImGui.cmake`). ImGui ships no CMakeLists of its own, so
`FindImGui.cmake` fetches it `DOWNLOAD_ONLY` and builds the `imgui` target here.

## Build Commands

```bash
# Configure (always pass -DEACP_UNITY_BUILD=OFF for working LSP)
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF

# Build everything
cmake --build build

# Run the tests (NanoTest, same pattern as eacp's own suites)
ctest --test-dir build --output-on-failure
./build/Tests/ImGuiEacpTests            # or the binary directly, for --filter

# Build one app
cmake --build build --target Demo
cmake --build build --target MixedViews
cmake --build build --target Bench
cmake --build build --target Model       # only where eacp-mesh exists, below
```

Output:
- `build/Apps/Demo/Demo.app` (macOS bundle)
- `build/Apps/MixedViews/MixedViews.app`
- `build/Apps/Bench/Bench.app`
- `build/Apps/Model/Model.app` (not currently built — see below)

`Bench` reports what a frame costs. Build it `RelWithDebInfo` or the numbers are
meaningless: `prepare()` is a per-vertex loop and reads 13× slower in a Debug
build, while `encode()` is API calls and reads the same in both.

`Model` is a glTF inspector over eacp's `Mesh` module, and `Apps/CMakeLists.txt`
adds it only `if (TARGET eacp-mesh)`. No eacp branch has that module today —
the eacp side of `mesh-gltf` never landed — so `Model` is silently skipped and
its target and bundle do not exist. EACP_GPU_PLAN.md §5 is what the app is.

### Local eacp checkout

eacp is fetched from GitHub `develop` by default (`GIT_TAG develop` in
`CMake/FindEACP.cmake`). When co-developing both repos, override the CPM source
at configure time:

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF \
      -DCPM_EACP_SOURCE=$HOME/Code/eacp
```

Use `$HOME` (not `~`). CMake does not expand `~`, and shell tilde expansion is
suppressed inside quotes — `-DCPM_EACP_SOURCE="~/Code/eacp"` silently
configures against a non-existent path and fails later with an unrelated error.

## Architecture

```
imgui-eacp/
  Lib/imgui-eacp/        The integration library (target: imgui-eacp)
    View/ImGuiView       GPUView subclass: context, frame timing, input
    Renderer/DrawRenderer  ImDrawData -> eacp GPU calls, plus the shader
    Input/KeyMap         eacp key codes / buttons / cursors -> ImGui's
    ImGuiEacp.h          Umbrella header, the only one apps include
  Apps/                  Example applications (one subdir per app)
  Tests/                 NanoTest suite (target: ImGuiEacpTests)
  CMake/                 CPM.cmake + Find modules + warnings interface
```

Tests follow eacp's own pattern exactly: `nano_add_executable` with `NO_MAIN`,
a `TestMain.cpp` that runs the suite inside `eacp::Apps::run` because a view
needs the platform app object, and a split between cases that need no GPU
(`KeyMapTests`) and rendered ones gated on `APPLE OR WIN32` that drive a real
`ImGuiView` through `View::renderToImage` and read pixels back. New test files
go in the list in `Tests/CMakeLists.txt`.

Every case is checked against the failure it exists for by breaking the thing
deliberately — the convention eacp's GPU work uses throughout, and the one that
found both bugs this suite has caught so far.

New source files are added directly to `Lib/imgui-eacp/CMakeLists.txt` under
`target_sources(...)`. New apps go under `Apps/<Name>/` with their own
`CMakeLists.txt` and an `add_subdirectory` call in `Apps/CMakeLists.txt`.

### Namespace

Everything lives in `eacp::Gui`, nested inside eacp's own namespace the way
`eacp::Sprites` and `eacp::Cameras` are — so `GPU::`, `Graphics::` and
`Threads::` resolve unqualified inside this library, exactly as they do in
eacp's own modules. Deliberately not `eacp::ImGui`, which would shadow the
global `ImGui` namespace for every call inside it.

### Things that are the way they are for a reason

- **prepare() / encode() are separate.** Both GPU backends want texture creates,
  texture uploads and buffer rewrites to happen with no encoder open, and a
  `RenderPass` is an open encoder for its whole lifetime. `prepare()` runs
  before `Frame::beginPass`; `encode()` runs inside the pass.
- **Geometry goes through `GPU::StreamingBuffers`.** It is rewritten every frame,
  and writing into a buffer a frame still on the GPU is reading tears the
  picture — `Buffer::update` does not synchronise against frames in flight. The
  stream hands back a `GPU::BufferRange`, a slice of an arena no in-flight frame
  is reading, and reclaims the arena once that frame cannot be, so steady state
  allocates nothing. `DrawRenderer` used to roll its own rotation; don't bring
  it back.
- **`ImDrawIdx`-width indices, copied verbatim.** One vertex buffer serves every
  draw list, and `RenderPass::drawIndexed`'s `baseVertex` says where each list
  starts in it — so nothing is added into the index values and they stay 16-bit.
  That is also why `ImGuiBackendFlags_RendererHasVtxOffset` can be set. Don't
  reintroduce rebasing: it doubles the index buffer and costs a pass over every
  index in the frame.
- **The colour stays packed.** `DrawVertex::color` is a `GPU::UNorm8x4`, the same
  four bytes `ImDrawVert` holds, and the vertex is 20 bytes rather than 32.
  `define()` still reads a `Float4` — both backends widen the attribute during
  the vertex fetch, in hardware. Expanding it to four floats on the CPU costs
  1.6× the vertex bandwidth to say nothing new.
- **Sampling is on the shader, not the texture.** `GPU::TextureSampling` is
  baked in at compile time (a Windows driver bug — see eacp's `SAMPLERS.md`), so
  `drawSampling` is one constant used both by `DrawShader`'s constructor and by
  every `setFragmentTexture` call. Changing one without the other makes the two
  backends draw differently.
- **The view's pass is unlabelled by default.** `ViewOptions::passLabel` is what
  asks eacp's GPU timer to measure the pass, and timing costs hardware counter
  samples — two per pass on D3D12, four on Metal, which samples the vertex and
  fragment stages apart — so an app that never reads
  `GPU::Device::lastFrameTimings()` should not be paying for it. `Apps/Bench`
  sets it; `Demo` does not.
- **The renderer times itself.** `getPrepareTime()` / `getEncodeTime()` are two
  clock reads a frame, below the noise of everything they bracket, and they are
  what `Apps/Bench` reports percentiles of. They are not behind a build switch
  on purpose: a measurement that has to be turned on is one nobody has running
  when the regression lands.
- **`onBeforePass` runs *before* the UI's pass, not inside it.** An app wanting
  3D content behind the UI cannot draw it in the same pass: the UI's pipeline has
  no depth attachment, and both backends reject a draw whose pipeline disagrees
  with its pass about that. So the hook hands over the `Frame` while no encoder
  is open, and content that needs its own state renders into a texture the UI
  then shows — which is what `Apps/Model` does. Overriding `render()` instead
  forks this view's frame logic into the app, for the same reason `DrawRenderer`
  times itself rather than letting `Bench` wrap the calls.
- **The destructor clears `io.Backend*`.** `ImGui::Shutdown` asserts that a
  backend unregistered itself, and the assert fires on every debug-build exit
  if it doesn't.
- **`ContextScope` on every entry point.** Each view owns a context; a public
  method that does not make its own current will read or write another view's.
- **Window activation is polled, not subscribed.** `updateFocus` asks
  `WindowEvents::input.isActive()` each frame, alongside the view's own
  `hasFocus()` — which alone still says yes after a Cmd+Tab away on macOS, and
  a key held through it never gets its key-up. A `WindowInputListener` would be
  the event-driven version, but a listener must remove itself before the window
  goes, and apps routinely destroy the window before the view — a struct
  declares the view first. Polling holds no reference to outlive. Don't assign
  `onActivationChanged` either: it is a single `std::function`, and the view
  would replace the app's handler.
- **Size and scale come from the `Frame`, not the view.** `beginFrame` reads
  `Frame::logicalSize()` / `backingScale()`, which describe the target actually
  being rendered — the snapshot's scale under `renderToImage`, the new drawable
  during a live resize. The view's bounds lag that drawable for a frame, and
  every scissor of that frame lands wrong. (`GPUView::backingScale()` does
  report a snapshot's scale while it renders, so snapshots alone would not tell
  the two apart.)
- **`deviceRestored()` rebuilds the renderer.** After a Windows device loss every
  buffer, pipeline and texture made on the old device renders nothing. The
  override first has the old renderer invalidate ImGui's textures — ImGui reads
  that as a request to create them again from the pixels it still holds — then
  emplaces a fresh `DrawRenderer`, which is the only reason `renderer` is a
  `std::optional`. It is the subclass hook rather than `onDeviceRestored`, which
  stays free for the app.
- **A system font is loaded by default.** ImGui's built-in ProggyClean is a
  bitmap-style font baked for exactly 13px with no antialiasing, so at any other
  size — and on a Retina panel especially — the whole UI reads as low
  resolution. `ViewOptions::fontPath` defaults to SF Pro / Segoe UI, with
  `ImFontFlags_NoLoadError` so a machine missing the file falls back rather than
  asserting. Don't "simplify" this back to the default font.

## Code Style

- Modern C++20, RAII everywhere.
- Use `auto` for variables whenever possible. Use explicit return types for
  functions and member functions.
- Don't write comments unless absolutely needed — prefer self-documenting names.
  Where a comment is warranted, it explains *why*, not what.
- struct/class members go last, below methods.
- No `m_` or `_` prefixes. Use `xToUse` for input variables that shadow members.
- Give `std::function` members a non-null default — a no-op lambda — so call
  sites invoke them directly without null checks.
- Allman braces, 4-space indent, 85-column limit, left-aligned pointers —
  enforced by `.clang-format` / `.clang-tidy` (both copied from eacp).
- Always run clang-format on edited source files.

ImGui's own headers are included as SYSTEM so they don't trip this project's
`-Wall -Wextra -Wpedantic`; don't relax the warning level to accommodate them.
