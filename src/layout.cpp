#include "layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>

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
                       double aRotation, const glm::dvec2& bCenter,
                       double bWidth, double bDepth, double bRotation)
{
    constexpr double epsilon = 1.0e-8;
    const glm::dvec2 axes[] = {
        {std::cos(aRotation), std::sin(aRotation)},
        {-std::sin(aRotation), std::cos(aRotation)},
        {std::cos(bRotation), std::sin(bRotation)},
        {-std::sin(bRotation), std::cos(bRotation)}
    };
    const glm::dvec2 centerDifference = bCenter - aCenter;
    for (const glm::dvec2& axis : axes) {
        const double aRadius = aWidth * 0.5 *
                                   std::abs(glm::dot(axis, axes[0])) +
                               aDepth * 0.5 *
                                   std::abs(glm::dot(axis, axes[1]));
        const double bRadius = bWidth * 0.5 *
                                   std::abs(glm::dot(axis, axes[2])) +
                               bDepth * 0.5 *
                                   std::abs(glm::dot(axis, axes[3]));
        if (std::abs(glm::dot(centerDifference, axis)) >=
            aRadius + bRadius - epsilon) {
            return false;
        }
    }
    return true;
}

bool rectangleFitsOnTop(const glm::dvec2& center,
                        double width,
                        double depth,
                        double rotation,
                        const glm::dvec2& supportCenter,
                        double supportWidth,
                        double supportDepth,
                        double supportRotation)
{
    constexpr double epsilon = 1.0e-8;
    const glm::dvec2 supportAxes[] = {
        {std::cos(supportRotation), std::sin(supportRotation)},
        {-std::sin(supportRotation), std::cos(supportRotation)}
    };
    const glm::dvec2 objectAxes[] = {
        {std::cos(rotation), std::sin(rotation)},
        {-std::sin(rotation), std::cos(rotation)}
    };
    const glm::dvec2 centerDifference = center - supportCenter;
    for (std::size_t i = 0; i < 2; ++i) {
        const double objectRadius =
            width * 0.5 * std::abs(glm::dot(supportAxes[i], objectAxes[0])) +
            depth * 0.5 * std::abs(glm::dot(supportAxes[i], objectAxes[1]));
        if (std::abs(glm::dot(centerDifference, supportAxes[i])) + objectRadius >
            (i == 0 ? supportWidth : supportDepth) * 0.5 - epsilon) {
            return false;
        }
    }
    return true;
}

bool fitsPolygon(const glm::dvec2& center,
                 double width,
                 double depth,
                 double rotation,
                 const std::vector<glm::dvec2>& polygon)
{
    const double cosine = std::cos(rotation);
    const double sine = std::sin(rotation);
    const auto rotateCorner = [&](const glm::dvec2& corner) {
        return center + glm::dvec2{corner.x * cosine - corner.y * sine,
                                   corner.x * sine + corner.y * cosine};
    };
    const glm::dvec2 corners[] = {
        rotateCorner({-width * 0.5, -depth * 0.5}),
        rotateCorner({width * 0.5, -depth * 0.5}),
        rotateCorner({width * 0.5, depth * 0.5}),
        rotateCorner({-width * 0.5, depth * 0.5})
    };

    const bool allCornersInside = std::all_of(
        std::begin(corners), std::end(corners),
        [&](const glm::dvec2& corner) { return pointInPolygon(corner, polygon); });
    if (!allCornersInside) {
        return false;
    }

    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < polygon.size(); ++j) {
            if (segmentsIntersect(corners[i], corners[(i + 1) % 4],
                                  polygon[j], polygon[(j + 1) % polygon.size()])) {
                return false;
            }
        }
    }
    return true;
}

bool overlapsPlaced(const glm::dvec2& center,
                    double width,
                    double depth,
                    double rotation,
                    const std::vector<glm::dvec2>& placedCenters,
                    const std::vector<glm::dvec2>& placedDimensions,
                    const std::vector<double>& placedRotations,
                    const std::vector<double>& placedBaseHeights,
                    const std::vector<double>& placedHeights,
                    double baseHeight,
                    double height)
{
    for (std::size_t i = 0; i < placedCenters.size(); ++i) {
        constexpr double epsilon = 1.0e-8;
        if (baseHeight >= placedBaseHeights[i] + placedHeights[i] - epsilon ||
            baseHeight + height <= placedBaseHeights[i] + epsilon) {
            continue;
        }
        if (rectanglesOverlap(center, width, depth, rotation, placedCenters[i],
                              placedDimensions[i].x, placedDimensions[i].y,
                              placedRotations[i])) {
            return true;
        }
    }
    return false;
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

LayoutObjectModel::LayoutObjectModel(const std::string& path)
    : model(path),
      minimum(std::numeric_limits<float>::max()),
      maximum(-std::numeric_limits<float>::max())
{
    for (const Obj::Vertex& vertex : model.vertices()) {
        const glm::vec3 position{vertex.position[0], vertex.position[1],
                                 vertex.position[2]};
        minimum = glm::min(minimum, position);
        maximum = glm::max(maximum, position);
    }
}

Layout::Layout(const Polygon& polygon,
               const LayoutConfig& config,
               const glm::vec3& layoutBasisU,
               float layoutRotation,
               float objectLayoutRotation,
               const std::vector<LayoutObjectModel>& objectModels,
               bool includeObjects,
               const std::vector<Placement>* initialPrisms,
               const std::atomic<bool>& cancelRequested)
{
    if (cancelRequested.load(std::memory_order_relaxed)) {
        return;
    }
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

    glm::vec3 basisU = layoutBasisU - normal * glm::dot(layoutBasisU, normal);
    if (glm::length(basisU) <= std::numeric_limits<float>::epsilon()) {
        return;
    }
    basisU = glm::normalize(basisU);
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
    std::uniform_real_distribution<float> rotationDistribution(
        0.0f, 2.0f * 3.14159265358979323846f);
    const auto makeMaterialDistribution = [](const std::vector<MaterialChoice>& choices) {
        if (choices.empty()) {
            throw std::invalid_argument("material choices must not be empty");
        }
        std::vector<double> weights;
        weights.reserve(choices.size());
        for (const MaterialChoice& choice : choices) {
            weights.push_back(choice.weight);
        }
        return std::discrete_distribution<std::size_t>(weights.begin(), weights.end());
    };
    auto prismMaterialDistribution = makeMaterialDistribution(config.prismMaterials);
    std::vector<std::discrete_distribution<std::size_t>> objectMaterialDistributions;
    objectMaterialDistributions.reserve(config.objects.size());
    for (const LayoutObjectConfig& object : config.objects) {
        objectMaterialDistributions.push_back(makeMaterialDistribution(object.materials));
    }

    std::vector<glm::dvec2> placedCenters;
    std::vector<glm::dvec2> placedDimensions;
    std::vector<double> placedRotations;
    std::vector<double> placedBaseHeights;
    std::vector<double> placedHeights;
    std::vector<bool> placedPrisms;
    constexpr std::size_t desiredCount = 32;
    if (initialPrisms != nullptr) {
        placements_ = *initialPrisms;
        placedCenters.reserve(initialPrisms->size());
        placedDimensions.reserve(initialPrisms->size());
        placedRotations.reserve(initialPrisms->size());
        placedBaseHeights.reserve(initialPrisms->size());
        placedHeights.reserve(initialPrisms->size());
        placedPrisms.reserve(initialPrisms->size());
        for (const Placement& placement : *initialPrisms) {
            const Obj* prism = std::get_if<Obj>(&std::get<2>(placement));
            if (prism == nullptr || prism->vertices().empty()) {
                continue;
            }
            glm::vec3 minimum{std::numeric_limits<float>::max()};
            glm::vec3 maximum{-std::numeric_limits<float>::max()};
            for (const Obj::Vertex& vertex : prism->vertices()) {
                const glm::vec3 position{vertex.position[0], vertex.position[1],
                                         vertex.position[2]};
                minimum = glm::min(minimum, position);
                maximum = glm::max(maximum, position);
            }
            const glm::vec3& offset = std::get<0>(placement);
            placedCenters.push_back({glm::dot(offset, basisU),
                                     glm::dot(offset, basisV)});
            placedDimensions.push_back({maximum.x - minimum.x,
                                        maximum.z - minimum.z});
            placedRotations.push_back(std::get<1>(placement));
            placedBaseHeights.push_back(0.0);
            placedHeights.push_back(maximum.y - minimum.y);
            placedPrisms.push_back(true);
        }
    }
    const double area = std::abs(polygon.area());
    const double attemptsPerStep = std::ceil(area * config.attemptsPerArea);
    if (!std::isfinite(attemptsPerStep) ||
        attemptsPerStep >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        throw std::runtime_error("layout attempt count is too large");
    }
    const std::size_t attemptCount = static_cast<std::size_t>(attemptsPerStep);
    for (int sizeStep = 0;
         initialPrisms == nullptr && sizeStep < 5 && placements_.size() < desiredCount;
         ++sizeStep) {
        const double sizeFactor = 1.0 - sizeStep * 0.16;
        const double maxWidth = std::min(config.maxFootprintSize,
                                         spanU * 0.30 * sizeFactor);
        const double maxDepth = std::min(config.maxFootprintSize,
                                         spanV * 0.30 * sizeFactor);
        const double maxHeight = std::min(config.maxHeight,
                                          std::sqrt(area) * 0.28 * sizeFactor);
        if (maxWidth < config.minFootprintSize ||
            maxDepth < config.minFootprintSize ||
            maxHeight < config.minHeight) {
            break;
        }

        for (std::size_t attempt = 0;
             attempt < attemptCount && placements_.size() < desiredCount;
             ++attempt) {
            if (cancelRequested.load(std::memory_order_relaxed)) {
                return;
            }
            const double aspect = aspectDistribution(generator);
            const double width = std::uniform_real_distribution<double>(
                config.minFootprintSize, maxWidth)(generator);
            const double depth = std::clamp(width / aspect,
                                            config.minFootprintSize, maxDepth);
            const double height = std::uniform_real_distribution<double>(
                config.minHeight, maxHeight)(generator);
            float rotation = layoutRotation;
            if (config.rotationMode == RotationMode::Individual) {
                rotation = rotationDistribution(generator);
            } else if (config.rotationMode == RotationMode::QuarterTurn) {
                const int quarterTurns =
                    std::uniform_int_distribution<int>(0, 3)(generator);
                rotation = config.constantRotationRadians +
                    glm::radians(90.0f * static_cast<float>(quarterTurns));
            }

            const glm::dvec2 center{uDistribution(generator), vDistribution(generator)};
            if (!fitsPolygon(center, width, depth, rotation, localPolygon) ||
                overlapsPlaced(center, width, depth, rotation,
                               placedCenters, placedDimensions, placedRotations,
                               placedBaseHeights, placedHeights, 0.0, height)) {
                continue;
            }

            placedCenters.push_back(center);
            placedDimensions.push_back({width, depth});
            placedRotations.push_back(rotation);
            placedBaseHeights.push_back(0.0);
            placedHeights.push_back(height);
            placedPrisms.push_back(true);

            const glm::vec3 worldPosition = origin +
                basisU * static_cast<float>(center.x) +
                basisV * static_cast<float>(center.y);
            Obj prism = makePrism(width, depth, height);
            const std::size_t materialChoice =
                prismMaterialDistribution(generator);
            placements_.push_back({worldPosition - origin, rotation, std::move(prism),
                                   config.prismMaterials[materialChoice].index});
        }
    }

    if (!includeObjects || config.objects.empty() || attemptCount == 0) {
        return;
    }
    if (objectModels.size() != config.objects.size()) {
        throw std::invalid_argument("layout object model/configuration count does not match");
    }

    std::vector<double> objectWeights;
    objectWeights.reserve(config.objects.size());
    for (const LayoutObjectConfig& object : config.objects) {
        objectWeights.push_back(object.weight);
    }
    std::discrete_distribution<std::size_t> objectDistribution(
        objectWeights.begin(), objectWeights.end());
    std::uniform_real_distribution<double> unitDistribution(0.0, 1.0);
    std::size_t placedObjectCount = 0;
    for (std::size_t attempt = 0;
         attempt < attemptCount && placedObjectCount < desiredCount;
         ++attempt) {
        if (cancelRequested.load(std::memory_order_relaxed)) {
            return;
        }
        const std::size_t objectIndex = objectDistribution(generator);
        const LayoutObjectConfig& objectConfig = config.objects[objectIndex];
        const LayoutObjectModel& sourceObject = objectModels[objectIndex];
        const glm::vec3 extent = sourceObject.maximum - sourceObject.minimum;
        if (extent.x <= std::numeric_limits<float>::epsilon() ||
            extent.z <= std::numeric_limits<float>::epsilon()) {
            continue;
        }

        const double scale = objectConfig.minScale +
            unitDistribution(generator) * (objectConfig.maxScale - objectConfig.minScale);
        const double width = extent.x * scale;
        const double depth = extent.z * scale;
        if (width > config.maxFootprintSize || depth > config.maxFootprintSize) {
            continue;
        }
        float rotation = config.constantRotationRadians;
        if (objectConfig.rotationMode == RotationMode::Individual) {
            rotation = rotationDistribution(generator);
        } else if (objectConfig.rotationMode == RotationMode::QuarterTurn) {
            const int quarterTurns = std::uniform_int_distribution<int>(0, 3)(generator);
            rotation += glm::radians(90.0f * static_cast<float>(quarterTurns));
        } else if (objectConfig.rotationMode == RotationMode::Layout) {
            rotation = objectLayoutRotation;
        }
        const glm::dvec2 center{uDistribution(generator), vDistribution(generator)};
        if (!fitsPolygon(center, width, depth, rotation, localPolygon)) {
            continue;
        }

        const double objectHeight = extent.y * scale;
        const bool collidesWithPrism = [&] {
            for (std::size_t i = 0; i < placedCenters.size(); ++i) {
                if (placedPrisms[i] &&
                    rectanglesOverlap(center, width, depth, rotation,
                                      placedCenters[i], placedDimensions[i].x,
                                      placedDimensions[i].y, placedRotations[i])) {
                    return true;
                }
            }
            return false;
        }();

        double baseHeight = 0.0;
        if (collidesWithPrism) {
            bool foundSupport = false;
            for (std::size_t i = 0; i < placedCenters.size(); ++i) {
                if (!placedPrisms[i] ||
                    !rectangleFitsOnTop(center, width, depth, rotation,
                                        placedCenters[i], placedDimensions[i].x,
                                        placedDimensions[i].y, placedRotations[i])) {
                    continue;
                }

                const double candidateBaseHeight =
                    placedBaseHeights[i] + placedHeights[i];
                if (overlapsPlaced(center, width, depth, rotation,
                                   placedCenters, placedDimensions, placedRotations,
                                   placedBaseHeights, placedHeights,
                                   candidateBaseHeight, objectHeight)) {
                    continue;
                }
                baseHeight = candidateBaseHeight;
                foundSupport = true;
                break;
            }
            if (!foundSupport) {
                continue;
            }
        } else if (overlapsPlaced(center, width, depth, rotation,
                                  placedCenters, placedDimensions, placedRotations,
                                  placedBaseHeights, placedHeights,
                                  0.0, objectHeight)) {
            continue;
        }

        placedCenters.push_back(center);
        placedDimensions.push_back({width, depth});
        placedRotations.push_back(rotation);
        placedBaseHeights.push_back(baseHeight);
        placedHeights.push_back(objectHeight);
        placedPrisms.push_back(false);

        const glm::vec3 worldPosition = origin +
            basisU * static_cast<float>(center.x) +
            basisV * static_cast<float>(center.y) +
            normal * static_cast<float>(baseHeight);
        placements_.push_back({
            worldPosition - origin,
            rotation,
            ObjectInstance{&sourceObject.model, scale, sourceObject.minimum.y},
            objectConfig.materials[objectMaterialDistributions[objectIndex](generator)].index
        });
        ++placedObjectCount;
        ++objectPlacementCount_;
    }
}

const std::vector<Layout::Placement>& Layout::placements() const
{
    return placements_;
}

std::size_t Layout::objectPlacementCount() const
{
    return objectPlacementCount_;
}
