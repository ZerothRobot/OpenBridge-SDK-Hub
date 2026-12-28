#include "deploy_app/walk_model.hpp"
#include "deploy_app/walk_policy.hpp"
#include <stdexcept>

namespace open_bridge::deploy_app {

const std::vector<std::string>& WalkModel::default_joints() {
    static const std::vector<std::string> kJoints{
        "left_hip_pitch_joint",      "right_hip_pitch_joint",     "waist_yaw_joint",
        "left_hip_roll_joint",       "right_hip_roll_joint",      "left_shoulder_pitch_joint",
        "right_shoulder_pitch_joint","left_hip_yaw_joint",        "right_hip_yaw_joint",
        "left_shoulder_roll_joint",  "right_shoulder_roll_joint", "left_knee_pitch_joint",
        "right_knee_pitch_joint",    "left_shoulder_yaw_joint",   "right_shoulder_yaw_joint",
        "left_ankle_pitch_joint",    "right_ankle_pitch_joint",   "left_elbow_pitch_joint",
        "right_elbow_pitch_joint",   "left_ankle_roll_joint",     "right_ankle_roll_joint",
    };
    return kJoints;
}

const open_bridge::sdk::JointVector& WalkModel::default_positions() {
    static const open_bridge::sdk::JointVector kPositions{
        -0.4, -0.4, 0.0,
         0.0,  0.0, 0.0,  0.0,
         0.0,  0.0, 0.25, -0.25,
         0.8,  0.8, 0.0,  0.0,
        -0.4, -0.4, 1.0,  1.0,
         0.0,  0.0,
    };
    return kPositions;
}

struct WalkModel::State {
    State(std::size_t active_count, std::vector<std::size_t> model_to_active,
          open_bridge::sdk::JointVector model_default,
          open_bridge::sdk::JointVector stand_pose)
        : policy(active_count, std::move(model_to_active), std::move(model_default),
                 std::move(stand_pose)) {}
    WalkPolicy policy;
};

WalkModel::WalkModel(open_bridge::sdk::Robot& robot, const std::string& path,
                     const std::vector<std::string>& model_joints,
                     const open_bridge::sdk::JointVector& model_default_position)
    : Model(robot, path, 50.0) {
    if (model_joints.size() != kActionDim) {
        throw std::invalid_argument("WalkModel requires 21 model joint names");
    }
    auto mapping = open_bridge::sdk::resolve_model_joints(robot_model(), model_joints);
    state_ = std::make_unique<State>(robot.joint_count(), std::move(mapping),
                                     model_default_position, robot.stand_position());
    bind_input("obs", input_, {1, 720});
    bind_output("actions", output_, {1, static_cast<std::int64_t>(kActionDim)});
}

WalkModel::~WalkModel() { stop(); }

void WalkModel::set_velocity(double forward, double lateral, double yaw_rate) {
    state_->policy.set_velocity(forward, lateral, yaw_rate);
}

void WalkModel::set_input(const open_bridge::sdk::Feedback& feedback) {
    if (!feedback.imu.sample.fresh || !feedback.joints.sample.fresh) {
        throw std::runtime_error("model requires fresh IMU and joint feedback");
    }
    const bool first = first_step();
    if (first) state_->policy.reset(output_);
    state_->policy.set_input(feedback.imu.orientation, feedback.imu.angular_velocity,
                             feedback.joints.position, feedback.joints.velocity,
                             input_, output_, first);
}

void WalkModel::set_output() {
    update_target(state_->policy.target(output_));
}

}  // namespace open_bridge::deploy_app
