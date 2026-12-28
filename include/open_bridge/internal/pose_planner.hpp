#pragma once
#include "open_bridge/kinematics.hpp"

namespace open_bridge::sdk {
class Robot;
class MotionTask;

namespace internal {
struct PoseGeometry;

// One owner per motion. Search only before admission; execution reuses FK scratch.
class PosePlanner {
public:
    static constexpr double via_tolerance = 0.017453292519943295;  // one degree
    enum class Use { Stand, AlignMotors, Jog };
    PosePlanner(const RobotModel& model, const std::string& description);
    const char* plan(const JointVector& start, const JointVector& goal, Use use);
    const JointVector& via() const { return via_; }
    const char* posture(const JointVector& joints, bool allow_uncross = false);
    const char* check(const double* values, bool first_segment = false);
    bool matches_start(const double* values) const;

private:
    struct Ankle {
        std::size_t pitch, roll;
        ParallelAnkle solver;
    };
    const char* evaluate(const double* values, bool motor, bool limits, bool allow_uncross = false);
    const char* sweep(const JointVector& a, const JointVector& b, bool first_segment = false);
    std::shared_ptr<PoseGeometry> geometry_;
    RobotModel model_;
    std::vector<Ankle> ankles_;
    JointVector joints_, sample_, start_, via_;
    bool motors_{}, uncross_{};
};

// Standard mode can check admission before handing off a running policy.
std::shared_ptr<PosePlanner> plan_reset(Robot& robot);
MotionTask reset_with_path(Robot& robot, std::shared_ptr<PosePlanner> path);

}  // namespace internal
}  // namespace open_bridge::sdk
