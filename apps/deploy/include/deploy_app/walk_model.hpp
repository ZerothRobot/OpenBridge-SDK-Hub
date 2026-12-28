#pragma once
#include "open_bridge/model.hpp"
#include <memory>
#include <string>
#include <vector>

namespace open_bridge::deploy_app {

class WalkModel : public open_bridge::sdk::Model {
public:
    static constexpr std::size_t kActionDim = 21;

    static const std::vector<std::string>& default_joints();
    static const open_bridge::sdk::JointVector& default_positions();

    WalkModel(open_bridge::sdk::Robot& robot, const std::string& onnx_path,
              const std::vector<std::string>& model_joints = default_joints(),
              const open_bridge::sdk::JointVector& model_default_position = default_positions());
    ~WalkModel() override;

    void set_velocity(double forward, double lateral, double yaw_rate);

protected:
    void set_input(const open_bridge::sdk::Feedback& feedback) override;
    void set_output() override;

    std::vector<float> input_ = std::vector<float>(720);
    std::vector<float> output_ = std::vector<float>(kActionDim);

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace open_bridge::deploy_app
