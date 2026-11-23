#include "layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace {

double cross2(const glm::dvec2& a, const glm::dvec2& b)
{
    return a.x * b.y - a.y * b.x;
}

bool pointInPolygon(const glm::dvec2& point,
                    const std::vector<glm::dvec2>& polygon)
{
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const glm::dvec2 a = polygon[j];
        const glm::dvec2 b = polygon[i];
        const bool crosses = ((a.y > point.y) != (b.y > point.y)) &&
            (point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x);
        if (crosses) {
            inside = !inside;
        }
    }
    return inside;
}

bool segmentsIntersect(const glm::dvec2& a,
                       const glm::dvec2& b,
                       const glm::dvec2& c,
                       const glm::dvec2& d)
{
    const double denominator = cross2(b - a, d - c);
    if (std::abs(denominator) <= std::numeric_limits<double>::epsilon()) {
        return false;
    }
    const double t = cross2(c - a, d - c) / denominator;
    const double u = cross2(c - a, b - a) / denominator;
    return t >= 0.0 && t <= 1.0 && u >= 0.0 && u <= 1.0;
}

bool rectanglesOverlap(const glm::dvec2& aCenter, double aWidth, double aDepth,
                       const glm::dvec2& bCenter, double bWidth, double bDepth)
{
    constexpr double epsilon = 1.0e-8;
    return std::abs(aCenter.x - bCenter.x) < (aWidth + bWidth) * 0.5 - epsilon &&
           std::abs(aCenter.y - bCenter.y) < (aDepth + bDepth) * 0.5 - epsilon;
}

Obj makePrism(double width, double depth, double height)
{
    const float halfWidth = static_cast<float>(width * 0.5);
    const float halfDepth = static_cast<float>(depth * 0.5);
    const float h = static_cast<float>(height);
    std::vector<Obj::Vertex> vertices{
        {{-halfWidth, 0.0f, -halfDepth}, {0.0f, -1.0f, 0.0f}},
        {{halfWidth, 0.0f, -halfDepth}, {0.0f, -1.0f, 0.0f}},
        {{halfWidth, 0.0f, halfDepth}, {0.0f, -1.0f, 0.0f}},
        {{-halfWidth, 0.0f, halfDepth}, {0.0f, -1.0f, 0.0f}},
        {{-halfWidth, h, -halfDepth}, {0.0f, 1.0f, 0.0f}},
        {{halfWidth, h, -halfDepth}, {0.0f, 1.0f, 0.0f}},
        {{halfWidth, h, halfDepth}, {0.0f, 1.0f, 0.0f}},
        {{-halfWidth, h, halfDepth}, {0.0f, 1.0f, 0.0f}}
    };

    std::vector<Obj::Triangle> triangles{
        {0, 2, 1}, {0, 3, 2},
        {4, 5, 6}, {4, 6, 7},
        {0, 1, 5}, {0, 5, 4},
        {3, 7, 6}, {3, 6, 2},
        {0, 4, 7}, {0, 7, 3},
        {1, 2, 6}, {1, 6, 5}
    };
    return Obj(std::move(vertices), std::move(triangles));
}

} // namespace

Layout::Layout(const Polygon& polygon)
{
    const auto& exterior = polygon.exteriorPoints();
    if (exterior.size() < 3) {
        return;
    }

    glm::vec3 origin{};
    for (const glm::vec3& point : exterior) {
        origin += point;
    }
    origin /= static_cast<float>(exterior.size());

    glm::vec3 normal = glm::normalize(polygon.normal());
    if (!std::isfinite(normal.x) || !std::isfinite(normal.y) || !std::isfinite(normal.z) ||
        glm::length(normal) <= std::numeric_limits<float>::epsilon()) {
        return;
    }

    glm::vec3 basisU{};
    for (std::size_t i = 0; i < exterior.size(); ++i) {
        basisU = exterior[(i + 1) % exterior.size()] - exterior[i];
        basisU -= normal * glm::dot(basisU, normal);
        if (glm::length(basisU) > std::numeric_limits<float>::epsilon()) {
            basisU = glm::normalize(basisU);
            break;
        }
    }
    if (glm::length(basisU) <= std::numeric_limits<float>::epsilon()) {
        return;
    }
    const glm::vec3 basisV = glm::normalize(glm::cross(normal, basisU));

    std::vector<glm::dvec2> localPolygon;
    localPolygon.reserve(exterior.size());
    for (const glm::vec3& point : exterior) {
        const glm::vec3 relative = point - origin;
        localPolygon.push_back({glm::dot(relative, basisU), glm::dot(relative, basisV)});
    }

    double minU = std::numeric_limits<double>::max();
    double maxU = -std::numeric_limits<double>::max();
    double minV = std::numeric_limits<double>::max();
    double maxV = -std::numeric_limits<double>::max();
    for (const glm::dvec2& point : localPolygon) {
        minU = std::min(minU, point.x);
        maxU = std::max(maxU, point.x);
        minV = std::min(minV, point.y);
        maxV = std::max(maxV, point.y);
    }

    const double spanU = maxU - minU;
    const double spanV = maxV - minV;
    if (spanU <= std::numeric_limits<double>::epsilon() ||
        spanV <= std::numeric_limits<double>::epsilon()) {
        return;
    }

    std::mt19937_64 generator(polygon.positionSeed());
    std::uniform_real_distribution<double> uDistribution(minU, maxU);
    std::uniform_real_distribution<double> vDistribution(minV, maxV);
    std::uniform_real_distribution<double> aspectDistribution(0.65, 1.55);

    std::vector<glm::dvec2> placedCenters;
    std::vector<glm::dvec2> placedDimensions;
    constexpr std::size_t desiredCount = 32;

    for (int sizeStep = 0; sizeStep < 5 && placements_.size() < desiredCount; ++sizeStep) {
        const double sizeFactor = 1.0 - sizeStep * 0.16;
        const double maxWidth = spanU * 0.30 * sizeFactor;
        const double maxDepth = spanV * 0.30 * sizeFactor;
        const double maxHeight = std::sqrt(std::abs(polygon.area())) * 0.28 * sizeFactor;
        if (maxWidth <= 0.01 || maxDepth <= 0.01 || maxHeight <= 0.01) {
            break;
        }

        for (std::size_t attempt = 0;
             attempt < 100 && placements_.size() < desiredCount;
             ++attempt) {
            const double aspect = aspectDistribution(generator);
            const double width = std::max(0.02, maxWidth *
                std::uniform_real_distribution<double>(0.65, 1.0)(generator));
            const double depth = std::max(0.02,
                std::min(maxDepth, width / aspect));
            const double height = maxHeight *
                std::uniform_real_distribution<double>(0.55, 1.0)(generator);

            const glm::dvec2 center{uDistribution(generator), vDistribution(generator)};
            const glm::dvec2 corners[] = {
                {center.x - width * 0.5, center.y - depth * 0.5},
                {center.x + width * 0.5, center.y - depth * 0.5},
                {center.x + width * 0.5, center.y + depth * 0.5},
                {center.x - width * 0.5, center.y + depth * 0.5}
            };

            bool valid = std::all_of(std::begin(corners), std::end(corners),
                                     [&](const glm::dvec2& corner) {
                                         return pointInPolygon(corner, localPolygon);
                                     });

            if (valid) {
                for (std::size_t i = 0; i < 4 && valid; ++i) {
                    for (std::size_t j = 0; j < localPolygon.size() && valid; ++j) {
                        valid = !segmentsIntersect(corners[i], corners[(i + 1) % 4],
                                                   localPolygon[j],
                                                   localPolygon[(j + 1) % localPolygon.size()]);
                    }
                }
            }

            if (valid) {
                for (std::size_t i = 0; i < placedCenters.size(); ++i) {
                    if (rectanglesOverlap(center, width, depth,
                                          placedCenters[i],
                                          placedDimensions[i].x,
                                          placedDimensions[i].y)) {
                        valid = false;
                        break;
                    }
                }
            }

            if (!valid) {
                continue;
            }

            placedCenters.push_back(center);
            placedDimensions.push_back({width, depth});

            const glm::vec3 worldPosition = origin +
                basisU * static_cast<float>(center.x) +
                basisV * static_cast<float>(center.y);
            Obj prism = makePrism(width, depth, height);
            placements_.push_back({worldPosition - origin, 0.0f, std::move(prism)});
        }
    }
}

const std::vector<Layout::Placement>& Layout::placements() const
{
    return placements_;
}
