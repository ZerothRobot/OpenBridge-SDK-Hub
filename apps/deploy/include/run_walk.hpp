#pragma once
#include "open_bridge/sdk.hpp"
#include "options.hpp"
#include <functional>

void start_walk(open_bridge::sdk::Robot& robot, open_bridge::deploy_app::WalkModel& walk,
                const AppOptions& options);

// The application owns this sequence. Replace it with your own business logic.
void run_walk(open_bridge::sdk::Robot& robot, const AppOptions& options,
              const std::function<void()>& wait);
