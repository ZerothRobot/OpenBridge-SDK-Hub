#include "detail/pose_geometry.hpp"
#include <cmath>
#include <limits>

namespace open_bridge::sdk::internal {
namespace {
using V = Eigen::Vector3d;
using Shape = PoseGeometry::Shape;

// GJK intersection of two convex pieces. The last support point added is A.
// Only faces incident to A can be closer than the previous simplex.
struct Simplex {
    V p[4];
    unsigned n{};

    void edge(const V& a, const V& b, V& d) {
        const V ab = b-a;
        if (ab.dot(-a) <= 0) {
            p[0] = a;
            n = 1;
            d = -a;
        } else {
            p[0] = b;
            p[1] = a;
            n = 2;
            d = ab.cross(-a).cross(ab);
        }
    }

    void face(const V& a, const V& b, const V& c, V& d) {
        const V ab = b-a, ac = c-a, normal = ab.cross(ac);
        if (normal.cross(ac).dot(-a) > 0) {
            if (ac.dot(-a) > 0) edge(a,c,d);
            else edge(a,b,d);
        } else if (ab.cross(normal).dot(-a) > 0) {
            edge(a,b,d);
        } else {
            const bool front = normal.dot(-a) >= 0;
            p[0] = front ? c : b;
            p[1] = front ? b : c;
            p[2] = a;
            n = 3;
            d = front ? normal : -normal;
        }
    }

    bool contains_origin(V& d) {
        const V a = p[n-1], b = p[n-2];
        if (n == 2) edge(a,b,d);
        else {
            const V c = p[n-3];
            if (n == 3) face(a,b,c,d);
            else {
                const V e = p[0];
                if ((b-a).cross(c-a).dot(-a) > 0) face(a,b,c,d);
                else if ((c-a).cross(e-a).dot(-a) > 0) face(a,c,e,d);
                else if ((e-a).cross(b-a).dot(-a) > 0) face(a,e,b,d);
                else return true;
            }
        }
        return false;
    }
};

bool intersect(const Shape& a, const Shape& b, double margin) {
    if (a.bounds.squaredExteriorDistance(b.bounds) > margin*margin) return false;
    V d = b.bounds.center() - a.bounds.center();
    if (d.squaredNorm() == 0) d = V::UnitX();
    Simplex s;
    for (int i = 0; i < 48; ++i) {
        const double norm = d.norm();
        if (!(norm > 0)) return true;
        d /= norm;
        const V p = a.support(d) - b.support(-d) + margin*d;
        if (p.dot(d) < -1e-10) return false;  // proven separation
        s.p[s.n++] = p;
        if (s.n == 1) d = -p;
        else if (s.contains_origin(d)) return true;
    }
    return true;  // no separating plane proved within the iteration budget
}
}  // namespace

void PoseGeometry::Shape::update(const Transform& link) {
    world = link * origin;
    V extent;
    if (kind == Sphere) extent = half;
    else if (kind == Cylinder) {
        const V axis = world.linear().col(2).cwiseAbs();
        extent = axis * half.z() + (V::Ones() - axis.cwiseAbs2()).cwiseMax(0.).cwiseSqrt() * half.x();
    } else extent = world.linear().cwiseAbs() * half;
    const V c = world * center;
    bounds = Eigen::AlignedBox3d(c-extent, c+extent);
}

V PoseGeometry::Shape::support(const V& direction) const {
    if (kind == Sphere) return world.translation() + direction * half.x();
    const V d = world.linear().transpose() * direction;
    V v;
    if (kind == Cylinder) {
        const double r = d.head<2>().norm();
        v = V(0., 0., std::copysign(half.z(), d.z()));
        if (r > 0) v.head<2>() = d.head<2>() * (half.x() / r);
    } else if (kind == Box) {
        v = (d.array() >= 0).select(half, -half);
    } else {
        v = vertices.front();
        double best = d.dot(v);
        for (const auto& point : vertices) {
            const double value = d.dot(point);
            if (value > best) { best = value; v = point; }
        }
    }
    return world * v;
}

const char* PoseGeometry::collision(const JointVector& q) {
    hit = nullptr;
    fk.update(q);
    for (auto& link : links) {
        const auto pose = fk.pose(link.name);
        const auto& r = pose.orientation;
        Transform t = Transform::Identity();
        link.position = Eigen::Map<const V>(pose.position.data());
        t.translation() = link.position;
        t.linear() = Eigen::Quaterniond(r[0],r[1],r[2],r[3]).toRotationMatrix();
        link.bounds.setEmpty();
        for (auto& s : link.shapes) {
            s.update(t);
            link.bounds.extend(s.bounds);
        }
    }
    crossed = nullptr;
    gap = std::numeric_limits<double>::infinity();
    for (const auto& order : orders) {
        const auto& p = pairs[order.pair];
        const double distance = (links[p.a].position - links[p.b].position).dot(order.axis);
        if (distance < gap) {
            gap = distance;
            if (gap <= 0) crossed = &p;
        }
    }
    for (const auto& pair : pairs) {
        const auto& a = links[pair.a];
        const auto& b = links[pair.b];
        // Keep a millimetre of clearance between separate moving parts.
        // Adjacent joint surfaces are tested at their actual dimensions.
        const double margin = pair.first.size()+pair.second.size() == 1 ? 0. : .001;
        if (a.bounds.squaredExteriorDistance(b.bounds) > margin*margin) continue;
        for (const auto& x : a.shapes) for (const auto& y : b.shapes) {
            if (intersect(x,y,margin)) {
                hit = &pair;
                return pair.reason.c_str();
            }
        }
    }
    return nullptr;
}
}  // namespace open_bridge::sdk::internal
