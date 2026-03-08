#include "engine/core/application.h"

int main() {
    engine::core::Application application;
    application.initialize();
    application.run();
    application.shutdown();
    return 0;
}
