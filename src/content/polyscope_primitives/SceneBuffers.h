#ifndef SCENEBUFFERS_H
#define SCENEBUFFERS_H

#include "polyscope/render/engine.h"

namespace slope {

// The buffers polyscope draws the 3D scene in. Its engine keeps them protected.
struct SceneBuffers : polyscope::render::Engine {
    static polyscope::render::FrameBuffer* frame() { return get(&SceneBuffers::sceneBuffer).get(); }
    static const std::shared_ptr<polyscope::render::TextureBuffer>& color() { return get(&SceneBuffers::sceneColor); }
    static const std::shared_ptr<polyscope::render::TextureBuffer>& depth() { return get(&SceneBuffers::sceneDepth); }
    // Depth of the last transparent layer.
    static const std::shared_ptr<polyscope::render::TextureBuffer>& minDepth() { return get(&SceneBuffers::sceneDepthMin); }
    static polyscope::render::FrameBuffer* minDepthFrame() { return get(&SceneBuffers::sceneDepthMinFrame).get(); }

private:
    template <class T>
    static const T& get(T polyscope::render::Engine::*member) { return polyscope::render::engine->*member; }
};

} // namespace slope

#endif // SCENEBUFFERS_H
