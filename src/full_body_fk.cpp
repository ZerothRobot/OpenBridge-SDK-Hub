#include "open_bridge/kinematics.hpp"
#include "detail/pose_geometry.hpp"
#include "tinyxml2.h"
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <locale>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace open_bridge::sdk {
namespace {
using Element = tinyxml2::XMLElement;
using Vec = Eigen::Vector3d;
using Transform = Eigen::Isometry3d;
constexpr std::size_t max_xml_bytes = 8 * 1024 * 1024;

[[noreturn]] void invalid(const std::string& reason) {
    throw std::invalid_argument("URDF: " + reason);
}

std::string required(const Element* e, const char* key) {
    const char* text = e ? e->Attribute(key) : nullptr;
    if (!text || !*text) invalid(std::string("missing ") + key);
    return text;
}

const Element* child(const Element& e, const char* name) {
    const auto* first = e.FirstChildElement(name);
    if (first && first->NextSiblingElement(name)) invalid(std::string("duplicate ") + name);
    return first;
}

Vec vector3(const Element* e, const char* key, const Vec& fallback = Vec::Zero()) {
    const auto* text = e ? e->Attribute(key) : nullptr;
    if (!text) return fallback;
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    Vec v;
    if (!(input >> v.x() >> v.y() >> v.z()) || !(input >> std::ws).eof() || !v.allFinite())
        invalid(std::string("bad vector ") + key);
    return v;
}

struct Joint {
    enum Kind { Fixed, Revolute, Prismatic } kind{Fixed};
    std::string name;
    std::size_t parent{}, child{}, slot{};
    Transform origin{Transform::Identity()};
    Vec axis{Vec::UnitX()};
};

Transform read_origin(const Element& e) {
    Transform result = Transform::Identity();
    const auto* origin = child(e, "origin");
    result.translation() = vector3(origin, "xyz");
    const auto rpy = vector3(origin, "rpy");
    result.linear() = (Eigen::AngleAxisd(rpy.z(), Vec::UnitZ()) *
                         Eigen::AngleAxisd(rpy.y(), Vec::UnitY()) *
                         Eigen::AngleAxisd(rpy.x(), Vec::UnitX())).toRotationMatrix();
    return result;
}

Joint read_joint(const Element& e) {
    Joint j;
    j.name = required(&e, "name");
    const auto type = required(&e, "type");
    if (type == "revolute" || type == "continuous") j.kind = Joint::Revolute;
    else if (type == "prismatic") j.kind = Joint::Prismatic;
    else if (type != "fixed") invalid("unsupported joint type " + type);
    if (e.FirstChildElement("mimic")) invalid("unsupported mimic joint " + j.name);
    j.origin = read_origin(e);
    if (j.kind != Joint::Fixed) {
        const auto* axis = child(e, "axis");
        if (axis && !axis->Attribute("xyz")) invalid("missing axis xyz for " + j.name);
        j.axis = vector3(axis, "xyz", Vec::UnitX());
        const double norm = j.axis.norm();
        if (!std::isfinite(norm) || norm < 1e-12) invalid("invalid axis for " + j.name);
        j.axis /= norm;
    }
    return j;
}
}  // namespace

struct Kinematics::Impl {
    std::unordered_map<std::string, std::size_t> links;
    std::vector<Joint> joints;
    std::vector<Transform> poses;
    std::size_t count{};
    bool valid{};

    explicit Impl(const Element& robot) {
        for (auto* e = robot.FirstChildElement("link"); e; e = e->NextSiblingElement("link")) {
            auto name = required(e, "name");
            if (!links.emplace(name, links.size()).second) invalid("duplicate link " + name);
        }
        const auto n = links.size();
        if (!n) invalid("no links");
        std::vector<std::vector<Joint>> edges(n);
        std::vector<bool> has_parent(n);
        std::unordered_set<std::string> names;
        auto index = [&](const Element* element) {
            auto name = required(element, "link");
            auto it = links.find(name);
            if (it == links.end()) invalid("unknown link " + name);
            return it->second;
        };
        for (auto* e = robot.FirstChildElement("joint"); e; e = e->NextSiblingElement("joint")) {
            auto j = read_joint(*e);
            if (!names.insert(j.name).second) invalid("duplicate joint " + j.name);
            j.parent = index(child(*e, "parent"));
            j.child = index(child(*e, "child"));
            if (has_parent[j.child]) invalid("multiple parents at " + j.name);
            has_parent[j.child] = true;
            if (j.kind != Joint::Fixed) j.slot = count++;
            edges[j.parent].push_back(std::move(j));
        }
        // Flatten the tree once. FK then needs only a parent-before-child pass.
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < n; ++i) if (!has_parent[i]) order.push_back(i);
        if (order.size() != 1) invalid("expected a single root");
        for (std::size_t i = 0; i < order.size(); ++i) {
            for (auto& j : edges[order[i]]) {
                order.push_back(j.child);
                joints.push_back(std::move(j));
            }
        }
        if (order.size() != n) invalid("disconnected or cyclic links");
        poses.resize(n, Transform::Identity());
    }

    const Transform& get(const std::string& link) const {
        if (!valid) throw std::logic_error("update kinematics before reading link poses");
        auto it = links.find(link);
        if (it == links.end()) throw std::out_of_range("unknown URDF link " + link);
        return poses[it->second];
    }
};

Kinematics::Kinematics(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Kinematics::Kinematics(Kinematics&&) noexcept = default;
Kinematics& Kinematics::operator=(Kinematics&&) noexcept = default;
Kinematics::~Kinematics() = default;

static std::string read_description(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open URDF: " + path);
    const auto length = in.tellg();
    if (length <= 0 || length > std::streamoff(max_xml_bytes)) invalid("invalid file size");
    std::string xml(static_cast<std::size_t>(length), '\0');
    if (!in.seekg(0).read(xml.data(), length)) throw std::runtime_error("cannot read URDF: " + path);
    return xml;
}

Kinematics Kinematics::from_urdf_file(const std::string& path) {
    return from_urdf(read_description(path));
}

namespace {
using Shape = internal::PoseGeometry::Shape;

double dimension(const Element& shape, const char* name) {
    std::istringstream input(required(&shape, name));
    input.imbue(std::locale::classic());
    double value{};
    if (!(input >> value) || !(input >> std::ws).eof() || !std::isfinite(value) || value <= 0)
        invalid(std::string("bad collision ") + name);
    return value;
}

// Each OBJ represents a convex piece. Its extreme point is a vertex, so
// neither triangulation nor an explicit hull construction is necessary.
void read_mesh(Shape& s, const Element& e, const std::filesystem::path& dir) {
    const auto path = dir / required(&e, "filename");
    if (path.extension() != ".obj" && path.extension() != ".OBJ")
        invalid("expected an OBJ collision mesh: " + path.string());
    const Vec scale = vector3(&e, "scale", Vec::Ones());
    std::istringstream obj(read_description(path.string()));
    Eigen::AlignedBox3d box;
    std::string line, tag;
    while (std::getline(obj, line)) {
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        if (!(row >> tag) || tag != "v") continue;
        Vec v;
        if (!(row >> v.x() >> v.y() >> v.z())) invalid("bad vertex: " + path.string());
        v = v.cwiseProduct(scale);
        if (!v.allFinite()) invalid("nonfinite mesh: " + path.string());
        box.extend(v);
        s.vertices.push_back(v);
    }
    if (s.vertices.size() < 4 || (box.sizes().array() <= 0).any())
        invalid("empty or degenerate collision mesh: " + path.string());
    s.half = box.sizes() * .5;
    s.center = box.center();
}

Shape read_shape(const Element& collision, const std::filesystem::path& dir) {
    Shape s;
    s.world.setIdentity();
    s.origin = read_origin(collision);
    const auto* geo = child(collision, "geometry");
    const auto* shape = geo ? geo->FirstChildElement() : nullptr;
    if (!shape || shape->NextSiblingElement()) invalid("expected one collision geometry");
    const std::string kind = shape->Name();
    if (kind == "sphere") {
        s.kind = Shape::Sphere;
        s.half.setConstant(dimension(*shape, "radius"));
    } else if (kind == "box") {
        s.kind = Shape::Box;
        s.half = .5 * vector3(shape, "size");
    } else if (kind == "cylinder") {
        s.kind = Shape::Cylinder;
        const double r = dimension(*shape, "radius");
        s.half = Vec(r, r, .5 * dimension(*shape, "length"));
    } else if (kind == "mesh") {
        s.kind = Shape::Mesh;
        read_mesh(s, *shape, dir);
    } else invalid("unsupported collision geometry: " + kind);
    if (!s.half.allFinite() || !s.center.allFinite() || s.half.minCoeff() <= 0)
        invalid("invalid collision geometry dimensions");
    return s;
}
}  // namespace

internal::PoseGeometry::PoseGeometry(const std::string& file, const RobotModel& model)
    : PoseGeometry(file, model, read_description(file)) {}

internal::PoseGeometry::PoseGeometry(const std::string& file, const RobotModel& model,
                                     const std::string& xml)
    : fk(Kinematics::from_urdf(xml)), linear(model.joint_count()) {
    fk.bind(model);
    const auto dir = std::filesystem::path(file).parent_path();
    tinyxml2::XMLDocument doc;
    if (doc.Parse(xml.data(), xml.size()) != tinyxml2::XML_SUCCESS) invalid(doc.ErrorStr());
    const auto* robot = doc.RootElement();
    std::unordered_map<std::string, const Element*> parents;
    for (auto* j = robot->FirstChildElement("joint"); j; j = j->NextSiblingElement("joint")) {
        parents.emplace(required(child(*j, "child"), "link"), j);
        if (required(j, "type") == "prismatic") linear[model.joint(required(j, "name")).index] = true;
    }
    std::vector<std::vector<std::size_t>> chains;
    for (auto* e = robot->FirstChildElement("link"); e; e = e->NextSiblingElement("link")) {
        if (!e->FirstChildElement("collision")) continue;
        auto& link = links.emplace_back();
        link.name = required(e, "name");
        for (auto* c = e->FirstChildElement("collision"); c; c = c->NextSiblingElement("collision"))
            link.shapes.push_back(read_shape(*c, dir));
        auto& chain = chains.emplace_back();
        for (auto name = link.name; parents.count(name); ) {
            const auto* j = parents.at(name);
            if (required(j, "type") != "fixed") chain.push_back(model.joint(required(j, "name")).index);
            name = required(child(*j, "parent"), "link");
        }
        std::reverse(chain.begin(), chain.end());
        for (std::size_t i = 0; i+1 < links.size(); ++i) {
            const auto& other = chains[i];
            if (chain == other) continue;  // same rigid body
            const auto split = std::mismatch(other.begin(), other.end(), chain.begin(), chain.end());
            pairs.push_back({i, links.size()-1, "self collision: " + links[i].name + " / " + link.name,
                             {split.first, other.end()}, {split.second, chain.end()}});
        }
    }
    const auto find_pair = [&](const std::string& a, const std::string& b) {
        return std::find_if(pairs.begin(), pairs.end(), [&](const Pair& p) {
            const auto& x = links[p.a].name;
            const auto& y = links[p.b].name;
            return (x == a && y == b) || (x == b && y == a);
        });
    };
    // Only explicit assembly contacts across one joint can be excluded.
    for (auto* e = robot->FirstChildElement("disable_collisions"); e; e = e->NextSiblingElement("disable_collisions")) {
        const auto a = required(e, "link1"), b = required(e, "link2");
        const auto match = find_pair(a, b);
        if (match == pairs.end() || match->first.size() + match->second.size() != 1)
            invalid("invalid adjacent contact: " + a + " / " + b);
        pairs.erase(match);
    }
    if (pairs.empty()) invalid("no moving collision pairs");
    for (auto* e = robot->FirstChildElement("link_order"); e; e = e->NextSiblingElement("link_order")) {
        const auto a = required(e, "link1"), b = required(e, "link2");
        Vec axis = vector3(e, "axis");
        if (!std::isfinite(axis.norm()) || axis.norm() < 1e-12) invalid("bad link order axis");
        axis.normalize();
        const auto it = find_pair(a, b);
        if (it == pairs.end()) invalid("unknown link order pair");
        orders.push_back({static_cast<std::size_t>(it - pairs.begin()), links[it->a].name == a ? axis : -axis});
    }
}

Kinematics Kinematics::from_urdf(const std::string& xml) {
    if (xml.empty() || xml.size() > max_xml_bytes || xml.find('\0') != std::string::npos ||
        xml.find("<!DOCTYPE") != std::string::npos) invalid("invalid XML input");
    tinyxml2::XMLDocument doc;
    if (doc.Parse(xml.data(), xml.size()) != tinyxml2::XML_SUCCESS) invalid(doc.ErrorStr());
    const auto* root = doc.RootElement();
    if (!root || std::string(root->Name()) != "robot" || root->NextSiblingElement())
        invalid("expected a single robot element");
    return Kinematics(std::make_unique<Impl>(*root));
}

void Kinematics::bind(const RobotModel& model) {
    impl_->valid = false;
    if (model.joint_count() != impl_->count) invalid("active joint count mismatch");
    for (const auto& j : impl_->joints)
        if (j.kind != Joint::Fixed && !model.has_joint(j.name)) invalid("unknown joint " + j.name);
    for (auto& j : impl_->joints)
        if (j.kind != Joint::Fixed) j.slot = model.joint(j.name).index;
}

void Kinematics::update(const JointVector& position) {
    impl_->valid = false;
    if (position.size() != impl_->count) throw std::invalid_argument("FK joint count mismatch");
    for (const auto& j : impl_->joints) {
        auto& tf = impl_->poses[j.child];
        tf = impl_->poses[j.parent] * j.origin;
        if (j.kind != Joint::Fixed) {
            const double q = position[j.slot];
            if (!std::isfinite(q)) throw std::invalid_argument("non-finite FK joint " + j.name);
            if (j.kind == Joint::Revolute) tf.rotate(Eigen::AngleAxisd(q, j.axis));
            else tf.translate(q * j.axis);
        }
        if (!tf.matrix().allFinite()) throw std::invalid_argument("non-finite FK transform");
    }
    impl_->valid = true;
}

Kinematics::Pose Kinematics::pose(const std::string& link) const {
    const auto& tf = impl_->get(link);
    const auto p = tf.translation();
    const Eigen::Quaterniond q(tf.linear());
    return {{p.x(), p.y(), p.z()}, {q.w(), q.x(), q.y(), q.z()}};
}

double Kinematics::distance(const std::string& first, const std::string& second) const {
    return (impl_->get(first).translation() - impl_->get(second).translation()).norm();
}

}  // namespace open_bridge::sdk
