#include "layout.hpp"

#include <glm/gtc/matrix_transform.hpp>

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

// Tests whether two line segments overlap in the polygon's 2D coordinate plane.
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

// Uses separating axes to test overlap between two rotated rectangles.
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

// Checks whether an object's footprint fits within a support rectangle.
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

// Checks that a rotated rectangle is contained in the polygon without crossing boundaries.
bool fitsPolygon(const glm::dvec2& center,
                 double width,
                 double depth,
                 double rotation,
                 const Polygon& polygon,
                 const glm::vec3& origin,
                 const glm::vec3& basisU,
                 const glm::vec3& basisV,
                 const std::vector<glm::dvec2>& localPolygon)
{
    const double cosine = std::cos(rotation);
    const double sine = std::sin(rotation);
    // Rotates a rectangle-local corner into the polygon coordinate system.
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
        [&](const glm::dvec2& corner) {
            const glm::dvec3 worldCorner = glm::dvec3{origin} +
                glm::dvec3{basisU} * corner.x + glm::dvec3{basisV} * corner.y;
            return polygon.pointInPolygon(worldCorner);
        });
    if (!allCornersInside) {
        return false;
    }

    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = 0; j < localPolygon.size(); ++j) {
            if (segmentsIntersect(corners[i], corners[(i + 1) % 4],
                                  localPolygon[j], localPolygon[(j + 1) % localPolygon.size()])) {
                return false;
            }
        }
    }
    return true;
}

// Detects vertical and horizontal overlap with previously placed objects.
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

// Creates the vertices and triangles for a rectangular prism with the given dimensions.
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

// Loads an OBJ layout model and computes its local coordinate bounds.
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

// Generates and validates object and prism placements within a polygon region.
Layout::Layout(const Polygon& polygon,
               const LayoutConfig& config,
               const glm::vec3& layoutBasisU,
               float layoutRotation,
               float objectLayoutRotation,
               const std::vector<LayoutObjectModel>& objectModels,
               const LayoutObjectModel* boundaryObjectModel,
               const LayoutObjectModel* vertexObjectModel,
               const std::vector<bool>* vertexObjectOwners,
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

    // Project the polygon into local coordinates and establish a stable basis.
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
    double localPolygonAreaTwice = 0.0;
    for (std::size_t edge = 0; edge < localPolygon.size(); ++edge) {
        localPolygonAreaTwice += cross2(localPolygon[edge],
                                       localPolygon[(edge + 1) % localPolygon.size()]);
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

    // Initialize deterministic distributions and weighted material selections.
    std::mt19937_64 generator(polygon.positionSeed());
    std::uniform_real_distribution<double> uDistribution(minU, maxU);
    std::uniform_real_distribution<double> vDistribution(minV, maxV);
    std::uniform_real_distribution<double> aspectDistribution(0.65, 1.55);
    std::uniform_real_distribution<float> rotationDistribution(
        0.0f, 2.0f * 3.14159265358979323846f);
    // Builds a discrete weighted distribution from a material-choice list.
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
    std::size_t prismCount = initialPrisms == nullptr ? 0 : initialPrisms->size();
    // Place configured models on polygon vertices using external-edge ownership.
    if (includeObjects && config.vertexObject && vertexObjectModel != nullptr) {
        if (vertexObjectOwners == nullptr ||
            vertexObjectOwners->size() != exterior.size()) {
            throw std::invalid_argument(
                "vertex object ownership does not match the polygon vertices");
        }
        const VertexObjectConfig& vertexConfig = *config.vertexObject;
        std::vector<double> materialWeights;
        materialWeights.reserve(vertexConfig.materials.size());
        for (const MaterialChoice& choice : vertexConfig.materials) {
            materialWeights.push_back(choice.weight);
        }
        std::discrete_distribution<std::size_t> materialDistribution(
            materialWeights.begin(), materialWeights.end());
        std::uniform_real_distribution<double> scaleDistribution(
            vertexConfig.minScale, vertexConfig.maxScale);
        std::uniform_real_distribution<float> rotationDistribution(
            0.0f, 2.0f * 3.14159265358979323846f);
        double boundaryObjectHalfWidth = 0.0;
        if (config.boundaryObject && boundaryObjectModel != nullptr) {
            const glm::vec3 boundaryExtent =
                boundaryObjectModel->maximum - boundaryObjectModel->minimum;
            const double transverseExtent =
                std::min(boundaryExtent.x, boundaryExtent.z);
            const double boundaryScale =
                (config.boundaryObject->minScale + config.boundaryObject->maxScale) * 0.5;
            boundaryObjectHalfWidth = transverseExtent * boundaryScale * 0.5;
        }
        for (std::size_t vertex = 0; vertex < exterior.size(); ++vertex) {
            if (cancelRequested.load(std::memory_order_relaxed)) {
                return;
            }
            if (!(*vertexObjectOwners)[vertex]) {
                continue;
            }
            const std::size_t previousEdge =
                (vertex + exterior.size() - 1) % exterior.size();
            if (polygon.externalSegments()[previousEdge] &&
                polygon.externalSegments()[vertex] &&
                !vertexConfig.includeExternal) {
                continue;
            }

            glm::dvec2 inward{};
            // Adds the inward normal implied by an external polygon edge.
            const auto addExternalEdgeInward = [&](std::size_t edge) {
                const glm::dvec2 edgeVector =
                    localPolygon[(edge + 1) % localPolygon.size()] - localPolygon[edge];
                const double edgeLength = glm::length(edgeVector);
                if (edgeLength <= std::numeric_limits<double>::epsilon()) {
                    return;
                }
                inward += localPolygonAreaTwice > 0.0
                    ? glm::dvec2{-edgeVector.y, edgeVector.x} / edgeLength
                    : glm::dvec2{edgeVector.y, -edgeVector.x} / edgeLength;
            };
            const bool previousEdgeIsExternal =
                polygon.externalSegments()[previousEdge];
            const bool nextEdgeIsExternal = polygon.externalSegments()[vertex];
            if (previousEdgeIsExternal) {
                addExternalEdgeInward(previousEdge);
            }
            if (nextEdgeIsExternal) {
                addExternalEdgeInward(vertex);
            }
            const bool isExternalBoundaryVertex =
                previousEdgeIsExternal || nextEdgeIsExternal;
            if (isExternalBoundaryVertex &&
                glm::length(inward) <= std::numeric_limits<double>::epsilon()) {
                glm::dvec2 polygonCenter{};
                for (const glm::dvec2& point : localPolygon) {
                    polygonCenter += point;
                }
                polygonCenter /= static_cast<double>(localPolygon.size());
                inward = polygonCenter - localPolygon[vertex];
            }
            if (glm::length(inward) > std::numeric_limits<double>::epsilon()) {
                inward = glm::normalize(inward) * boundaryObjectHalfWidth;
            }

            const float scale = static_cast<float>(scaleDistribution(generator));
            float rotation = vertexConfig.rotationRadians;
            if (vertexConfig.rotationMode == RotationMode::Individual) {
                rotation = rotationDistribution(generator);
            } else if (vertexConfig.rotationMode == RotationMode::QuarterTurn) {
                const int quarterTurns =
                    std::uniform_int_distribution<int>(0, 3)(generator);
                rotation += glm::radians(90.0f * static_cast<float>(quarterTurns));
            }
            const glm::mat3 rotationMatrix =
                glm::mat3(glm::rotate(glm::mat4{1.0f}, -rotation,
                                      glm::vec3{0.0f, 1.0f, 0.0f}));
            const glm::vec3 vertexObjectCenter =
                rotationMatrix *
                ((vertexObjectModel->minimum + vertexObjectModel->maximum) * 0.5f);
            const glm::vec3 offset = exterior[vertex] - origin +
                basisU * static_cast<float>(inward.x) +
                basisV * static_cast<float>(inward.y) -
                basisU * (vertexObjectCenter.x * scale) -
                basisV * (vertexObjectCenter.z * scale);
            const std::size_t materialIndex =
                vertexConfig.materials[materialDistribution(generator)].index;
            placements_.push_back({
                offset, rotation,
                ObjectInstance{&vertexObjectModel->model, glm::vec3{scale},
                               vertexObjectModel->minimum.y},
                materialIndex
            });
            ++objectPlacementCount_;
        }
    } else if (includeObjects && config.vertexObject) {
        throw std::invalid_argument(
            "vertex object configuration requires a loaded vertex object model");
    }

    // Distribute boundary objects along internal and external polygon edges.
    if (config.boundaryObject && boundaryObjectModel != nullptr) {
        const BoundaryObjectConfig& boundaryConfig = *config.boundaryObject;
        const glm::vec3 extent =
            boundaryObjectModel->maximum - boundaryObjectModel->minimum;
        const bool longitudinalX = extent.x >= extent.z;
        const double modelLength = longitudinalX ? extent.x : extent.z;
        const double transverseExtent = longitudinalX ? extent.z : extent.x;
        if (modelLength > std::numeric_limits<float>::epsilon()) {
            std::vector<double> materialWeights;
            materialWeights.reserve(boundaryConfig.materials.size());
            for (const MaterialChoice& choice : boundaryConfig.materials) {
                materialWeights.push_back(choice.weight);
            }
            std::discrete_distribution<std::size_t> materialDistribution(
                materialWeights.begin(), materialWeights.end());
            std::uniform_real_distribution<double> scaleDistribution(
                boundaryConfig.minScale, boundaryConfig.maxScale);
            for (std::size_t edge = 0; edge < exterior.size(); ++edge) {
                if (cancelRequested.load(std::memory_order_relaxed)) {
                    return;
                }
                const bool external = polygon.externalSegments()[edge];
                if (external && !boundaryConfig.includeExternal) {
                    continue;
                }
                const glm::vec3 start = exterior[edge];
                const glm::vec3 end = exterior[(edge + 1) % exterior.size()];
                const glm::vec3 edgeVector = end - start;
                const double segmentLength = glm::length(edgeVector);
                if (segmentLength <= std::numeric_limits<double>::epsilon()) {
                    continue;
                }
                if (!external) {
                    const double localX = glm::dot(edgeVector, basisU);
                    const double localY = glm::dot(edgeVector, basisV);
                    constexpr double directionEpsilon = 1.0e-8;
                    const bool facesPositive =
                        localY > directionEpsilon ||
                        (std::abs(localY) <= directionEpsilon &&
                         localX > directionEpsilon);
                    if (!facesPositive) {
                        continue;
                    }
                }

                const double baseScale = scaleDistribution(generator);
                const double objectLength = modelLength * baseScale;
                if (objectLength <= std::numeric_limits<double>::epsilon()) {
                    continue;
                }
                const double requestedCount =
                    boundaryConfig.stretchToFit
                        ? std::max(1.0, std::round(segmentLength / objectLength))
                        : std::floor(segmentLength / objectLength);
                if (!std::isfinite(requestedCount) ||
                    requestedCount >
                        static_cast<double>(std::numeric_limits<std::size_t>::max())) {
                    throw std::runtime_error(
                        "boundary object count is too large for a polygon edge");
                }
                std::size_t count = static_cast<std::size_t>(requestedCount);
                if (!boundaryConfig.stretchToFit) {
                    if (count == 0) {
                        continue;
                    }
                }
                const double fittedLength =
                    boundaryConfig.stretchToFit ? segmentLength / count : objectLength;
                const double longitudinalScale = fittedLength / modelLength;
                const double transverseScale = baseScale;
                const glm::vec3 instanceScale = longitudinalX
                    ? glm::vec3{static_cast<float>(longitudinalScale),
                                static_cast<float>(baseScale),
                                static_cast<float>(transverseScale)}
                    : glm::vec3{static_cast<float>(transverseScale),
                                static_cast<float>(baseScale),
                                static_cast<float>(longitudinalScale)};
                const glm::vec3 direction = glm::normalize(edgeVector);
                const double localX = glm::dot(direction, basisU);
                const double localZ = glm::dot(direction, basisV);
                const float rotation = longitudinalX
                    ? static_cast<float>(std::atan2(localZ, localX))
                    : static_cast<float>(std::atan2(-localX, localZ));
                const double width = longitudinalX
                    ? fittedLength : extent.x * transverseScale;
                const double depth = longitudinalX
                    ? transverseExtent * transverseScale : fittedLength;
                glm::dvec2 inward{};
                if (external) {
                    const glm::dvec2 edgeDirection{localX, localZ};
                    inward = localPolygonAreaTwice > 0.0
                        ? glm::dvec2{-edgeDirection.y, edgeDirection.x}
                        : glm::dvec2{edgeDirection.y, -edgeDirection.x};
                    inward = glm::normalize(inward) *
                        ((longitudinalX ? transverseExtent : extent.x) *
                         transverseScale * 0.5);
                }
                const std::size_t materialIndex =
                    boundaryConfig.materials[materialDistribution(generator)].index;
                for (std::size_t copy = 0; copy < count; ++copy) {
                    const double along = segmentLength *
                        (static_cast<double>(copy) + 0.5) / count;
                    const glm::vec3 worldPosition = start +
                        direction * static_cast<float>(along) +
                        basisU * static_cast<float>(inward.x) +
                        basisV * static_cast<float>(inward.y);
                    const glm::vec3 offset = worldPosition - origin;
                    const glm::dvec2 center{glm::dot(offset, basisU),
                                            glm::dot(offset, basisV)};
                    const double objectHeight = extent.y * baseScale;
                    placedCenters.push_back(center);
                    placedDimensions.push_back({width, depth});
                    placedRotations.push_back(rotation);
                    placedBaseHeights.push_back(0.0);
                    placedHeights.push_back(objectHeight);
                    placedPrisms.push_back(false);
                    if (includeObjects) {
                        placements_.push_back({
                            offset, rotation,
                            ObjectInstance{&boundaryObjectModel->model, instanceScale,
                                           boundaryObjectModel->minimum.y},
                            materialIndex
                        });
                    }
                }
            }
        }
    } else if (config.boundaryObject) {
        throw std::invalid_argument(
            "boundary object configuration requires a loaded boundary model");
    }

    if (initialPrisms != nullptr) {
        placements_.insert(placements_.end(), initialPrisms->begin(),
                           initialPrisms->end());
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
    // Select the attempt budget and begin generating stacked prism placements.
    const std::size_t attemptCount = static_cast<std::size_t>(attemptsPerStep);
    for (int sizeStep = 0;
         initialPrisms == nullptr && sizeStep < 5 && prismCount < desiredCount;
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
             attempt < attemptCount && prismCount < desiredCount;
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
            if (!fitsPolygon(center, width, depth, rotation, polygon, origin,
                             basisU, basisV, localPolygon) ||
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
            ++prismCount;
        }
    }

    // Switch to random loose-object placement once prism generation is complete.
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
        if (!fitsPolygon(center, width, depth, rotation, polygon, origin,
                         basisU, basisV, localPolygon)) {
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
            ObjectInstance{&sourceObject.model, glm::vec3{static_cast<float>(scale)},
                           sourceObject.minimum.y},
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
