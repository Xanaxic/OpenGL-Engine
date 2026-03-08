#pragma once

namespace engine::core {

class Time {
public:
    void reset();
    void update(double absoluteSeconds);

    float deltaTime() const;
    double totalTime() const;

private:
    double lastTick_ = 0.0;
    double totalTime_ = 0.0;
    float deltaTime_ = 0.0f;
    bool initialized_ = false;
};

}  // namespace engine::core
