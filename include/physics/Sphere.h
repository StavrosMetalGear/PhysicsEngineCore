#pragma once
#include <array>
#include <cmath>

struct Sphere {
    std::array<float, 3> center;
    float radius;

    // Check if this sphere intersects with another sphere
    bool intersects(const Sphere& other) const {
        bool finite = std::isfinite(radius) && std::isfinite(other.radius);
        for (int i = 0; i < 3; ++i)
            finite = finite && std::isfinite(center[i]) && std::isfinite(other.center[i]);
        if (finite && radius >= 0.0f && other.radius >= 0.0f) {
            double distSq = 0.0;
            for (int i = 0; i < 3; ++i) {
                double d = static_cast<double>(center[i]) - other.center[i];
                distSq += d * d;
            }
            double rSum = static_cast<double>(radius) + other.radius;
            return distSq <= rSum * rSum;
        }
        float distSq = 0.0f;
        for (int i = 0; i < 3; ++i) {
            float d = center[i] - other.center[i];
            distSq += d * d;
        }
        float rSum = radius + other.radius;
        return distSq <= rSum * rSum;
    }
};

#include "physics/AABB.h"
// Check if an AABB intersects with a Sphere
inline bool intersects_aabb_sphere(const AABB& box, const Sphere& sphere) {
    bool finite = std::isfinite(sphere.radius);
    bool ordered = true;
    for (int i = 0; i < 3; ++i) {
        finite = finite && std::isfinite(sphere.center[i]) && std::isfinite(box.min[i]) && std::isfinite(box.max[i]);
        ordered = ordered && box.min[i] <= box.max[i];
    }
    if (finite && ordered && sphere.radius >= 0.0f) {
        double distSq = 0.0;
        for (int i = 0; i < 3; ++i) {
            double v = sphere.center[i];
            double d = v < box.min[i] ? static_cast<double>(box.min[i]) - v :
                (v > box.max[i] ? v - static_cast<double>(box.max[i]) : 0.0);
            distSq += d * d;
        }
        double radius = sphere.radius;
        return distSq <= radius * radius;
    }
    float distSq = 0.0f;
    for (int i = 0; i < 3; ++i) {
        float v = sphere.center[i];
        if (v < box.min[i]) distSq += (box.min[i] - v) * (box.min[i] - v);
        else if (v > box.max[i]) distSq += (v - box.max[i]) * (v - box.max[i]);
    }
    return distSq <= sphere.radius * sphere.radius;
}
