#include "engine/core/time.h"

namespace engine::core {

void Time::reset() {
    lastTick_ = 0.0;
    totalTime_ = 0.0;
    deltaTime_ = 0.0f;
    initialized_ = false;
}

void Time::update(const double absoluteSeconds) {
    totalTime_ = absoluteSeconds;
    if (!initialized_) {
        lastTick_ = absoluteSeconds;
        deltaTime_ = 0.0f;
        initialized_ = true;
        return;
    }

    deltaTime_ = static_cast<float>(absoluteSeconds - lastTick_);
    lastTick_ = absoluteSeconds;
}

float Time::deltaTime() const {
    return deltaTime_;
}

double Time::totalTime() const {
    return totalTime_;
}

}  // namespace engine::core
