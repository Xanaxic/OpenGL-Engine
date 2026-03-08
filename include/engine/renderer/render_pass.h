#pragma once

#include <string>
#include <vector>

namespace engine::renderer {

class RenderContext;

struct PassIODeclaration {
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
};

struct PassDebugView {
    std::string name;
    unsigned int textureId = 0;
};

class IRenderPass {
public:
    virtual ~IRenderPass() = default;

    virtual const char* getName() const = 0;
    virtual void initialize(int width, int height) = 0;
    virtual void resize(int width, int height) = 0;
    virtual void execute(RenderContext& context) = 0;
    virtual const PassIODeclaration& getIODeclaration() const = 0;
    virtual const std::vector<PassDebugView>& getDebugViews() const = 0;
    virtual void shutdown() = 0;
};

}  // namespace engine::renderer
