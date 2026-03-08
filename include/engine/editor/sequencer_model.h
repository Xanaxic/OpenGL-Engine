#pragma once

#include <vendor/ImGuizmo/ImSequencer.h>

#include <string>
#include <vector>

namespace engine::editor {

class SequencerModel : public ImSequencer::SequenceInterface {
public:
    void initialize();

    int currentFrame() const;
    int* currentFramePtr();
    bool* expandedPtr();
    int* selectedEntryPtr();
    int* firstFramePtr();

    int GetFrameMin() const override;
    int GetFrameMax() const override;
    int GetItemCount() const override;
    int GetItemTypeCount() const override;
    const char* GetItemTypeName(int typeIndex) const override;
    const char* GetItemLabel(int index) const override;
    void Get(int index, int** start, int** end, int* type, unsigned int* color) override;
    void Add(int type) override;
    void Del(int index) override;
    void Duplicate(int index) override;

private:
    struct Track {
        std::string label;
        int startFrame = 0;
        int endFrame = 0;
        int type = 0;
        unsigned int color = 0;
    };

    int currentFrame_ = 48;
    int firstVisibleFrame_ = 0;
    bool expanded_ = true;
    int selectedEntry_ = -1;
    int frameMin_ = 0;
    int frameMax_ = 240;
    std::vector<std::string> trackTypes_{"Transform", "Visibility", "Material", "Camera Cut"};
    std::vector<Track> tracks_;
};

}  // namespace engine::editor
