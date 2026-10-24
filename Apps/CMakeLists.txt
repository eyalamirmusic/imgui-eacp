set(CMAKE_FOLDER Examples)

add_subdirectory(Demo)

# What a frame of the backend costs, against a load set by sliders rather than
# by whatever the demo window contains.
add_subdirectory(Bench)

# A glTF inspector: eacp's Mesh module draws the model, this backend's overlay
# reports it. The first consumer of everything the GPU plan's phases landed.
# eacp's targets are all defined by the time Apps/ is processed (find_package in
# the root runs first), so the check sees whether this eacp has the module.
if (TARGET eacp-mesh)
    add_subdirectory(Model)
endif ()

# The mixed example stacks an ImGui panel and a WebView in one window, so it
# only builds where eacp has a web engine to embed. The target rather than
# EACP_BUILD_WEBVIEW, which is only a request: eacp defines eacp-webview where
# it can honour it.
if (TARGET eacp-webview)
    add_subdirectory(MixedViews)
endif ()
