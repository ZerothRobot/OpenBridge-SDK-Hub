#include "run_walk.hpp"
#include "deploy_app/walk_model.hpp"
#include <iostream>

using namespace std::chrono_literals;

void start_walk(open_bridge::sdk::Robot& robot, open_bridge::deploy_app::WalkModel& walk,
                const AppOptions& options) {
    const auto d = robot.diagnostics();
    std::cout << "Walk entry: " << d.control_mode << " feedback=" << d.feedback_sequence
              << " mask=0x" << std::hex << d.feedback_mask << std::dec << std::endl;
    walk.set_velocity(0.0, 0.0, 0.0);
    if (options.handover) robot.begin_handover(200ms);
    robot.start_control(true);
    walk.start(50.0, options.interpolation);
}

void run_walk(open_bridge::sdk::Robot& robot, const AppOptions& options,
              const std::function<void()>& wait) {
    auto walk = robot.make_model<open_bridge::deploy_app::WalkModel>(
        options.model, options.walk_joints, options.default_position);
    try {
        robot.enable_motors();
        open_bridge::sdk::Feedback frame;
        if (!robot.wait_feedback(frame, 200ms) || !frame.joints.sample.fresh)
            throw std::runtime_error("no fresh joint feedback after enable");
        robot.reset_joints();
        start_walk(robot, *walk, options);
        wait();
    } catch (...) {
        walk->stop();
        try {
            robot.stop_control();
            robot.disable_motors();
        } catch (const std::exception& e) {
            std::cerr << "stop/disable failed: " << e.what() << '\n';
        }
        throw;
    }
    walk->stop();
    robot.stop_control();
    robot.disable_motors();
}
