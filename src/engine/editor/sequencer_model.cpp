#include "engine/editor/sequencer_model.h"

namespace engine::editor {

void SequencerModel::initialize() {
    if (!tracks_.empty()) {
        return;
    }

    tracks_ = {
        {"Actor: HeroBlock_01", 0, 120, 0, 0xFF6EB6FF},
        {"Actor: GlassPanel_A", 24, 160, 1, 0xFF89D199},
        {"Material: Exposure", 40, 180, 2, 0xFFF0B454},
        {"Camera: IntroCut", 0, 72, 3, 0xFFE48A8A},
    };
}

int SequencerModel::currentFrame() const {
    return currentFrame_;
}

int* SequencerModel::currentFramePtr() {
    return &currentFrame_;
}

bool* SequencerModel::expandedPtr() {
    return &expanded_;
}

int* SequencerModel::selectedEntryPtr() {
    return &selectedEntry_;
}

int* SequencerModel::firstFramePtr() {
    return &firstVisibleFrame_;
}

int SequencerModel::GetFrameMin() const {
    return frameMin_;
}

int SequencerModel::GetFrameMax() const {
    return frameMax_;
}

int SequencerModel::GetItemCount() const {
    return static_cast<int>(tracks_.size());
}

int SequencerModel::GetItemTypeCount() const {
    return static_cast<int>(trackTypes_.size());
}

const char* SequencerModel::GetItemTypeName(const int typeIndex) const {
    return typeIndex >= 0 && typeIndex < static_cast<int>(trackTypes_.size())
        ? trackTypes_[typeIndex].c_str()
        : "";
}

const char* SequencerModel::GetItemLabel(const int index) const {
    return index >= 0 && index < static_cast<int>(tracks_.size())
        ? tracks_[index].label.c_str()
        : "";
}

void SequencerModel::Get(int index, int** start, int** end, int* type, unsigned int* color) {
    if (index < 0 || index >= static_cast<int>(tracks_.size())) {
        return;
    }

    Track& track = tracks_[index];
    *start = &track.startFrame;
    *end = &track.endFrame;
    *type = track.type;
    *color = track.color;
}

void SequencerModel::Add(const int type) {
    tracks_.push_back(
        {
            "New Track",
            currentFrame_,
            currentFrame_ + 36,
            type,
            0xFF84C5FF,
        });
}

void SequencerModel::Del(const int index) {
    if (index < 0 || index >= static_cast<int>(tracks_.size())) {
        return;
    }

    tracks_.erase(tracks_.begin() + index);
    if (selectedEntry_ == index) {
        selectedEntry_ = -1;
    }
}

void SequencerModel::Duplicate(const int index) {
    if (index < 0 || index >= static_cast<int>(tracks_.size())) {
        return;
    }

    Track duplicate = tracks_[index];
    duplicate.label += " Copy";
    duplicate.startFrame += 8;
    duplicate.endFrame += 8;
    tracks_.push_back(duplicate);
}

}  // namespace engine::editor
