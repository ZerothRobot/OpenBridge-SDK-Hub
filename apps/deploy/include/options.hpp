#pragma once
#include "deploy_app/walk_model.hpp"
#include "open_bridge/sdk.hpp"
#include <array>
#include <string>
#include <vector>

struct AppOptions {
    std::string config;
    std::string topic_namespace;
    std::vector<std::string> interfaces;
    double duration{};
    std::string model;
    bool walk{};
    bool handover{};
    open_bridge::sdk::TargetInterpolation interpolation{open_bridge::sdk::TargetInterpolation::None};
    std::vector<std::string> walk_joints{open_bridge::deploy_app::WalkModel::default_joints()};
    open_bridge::sdk::JointVector default_position{
        open_bridge::deploy_app::WalkModel::default_positions()};
    std::array<double, 3> velocity_scale{-0.5, -0.3, 1.57};
    std::array<double, 6> velocity_limits{-0.4, 0.5, -0.3, 0.3, -1.0, 1.0};
    open_bridge::sdk::Mode mode{open_bridge::sdk::Mode::Development};

    static AppOptions parse(int argc, char** argv);
};
