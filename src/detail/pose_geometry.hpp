#pragma once
#include "open_bridge/kinematics.hpp"
#include <Eigen/Geometry>

namespace open_bridge::sdk::internal {

// Geometry and world-space scratch belong to one motion, never shared across threads.
struct PoseGeometry {
    using V = Eigen::Vector3d;
    using Transform = Eigen::Isometry3d;
    struct Shape {
        enum Kind { Sphere, Box, Cylinder, Mesh } kind;
        Transform origin, world;
        V half, center{V::Zero()};
        Eigen::AlignedBox3d bounds;
        std::vector<V> vertices;
        V support(const V& direction) const;
        void update(const Transform& link);
    };
    struct Link {
        std::string name;
        V position{V::Zero()};
        std::vector<Shape> shapes;
        Eigen::AlignedBox3d bounds;
    };
    struct Pair {
        std::size_t a, b;
        std::string reason;
        // Outwards from the common ancestor, excluding the shared joints.
        std::vector<std::size_t> first, second;
    };
    struct Order {
        std::size_t pair;
        V axis;
    };
    std::vector<Order> orders;
    double gap{};
    const Pair* crossed{};
    Kinematics fk;
    std::vector<Link> links;
    std::vector<Pair> pairs;
    std::vector<bool> linear;
    const Pair* hit{};
    PoseGeometry(const std::string& file, const RobotModel& model);
    const char* collision(const JointVector& q);
private:
    PoseGeometry(const std::string& file, const RobotModel& model, const std::string& xml);
};

}  // namespace open_bridge::sdk::internal
