#include "polygon.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <stdexcept>
#include <utility>

namespace {

double cross2(glm::dvec2 a, glm::dvec2 b)
{
    return a.x * b.y - a.y * b.x;
}

glm::dvec3 toDvec3(const glm::vec3& point)
{
    return {static_cast<double>(point.x),
            static_cast<double>(point.y),
            static_cast<double>(point.z)};
}

// Computes a stable hash seed from a polygon's three-dimensional coordinates.
std::uint64_t positionSeed(const std::vector<glm::vec3>& points)
{
    std::uint64_t seed = 14695981039346656037ull;
    for (const glm::vec3& point : points) {
        const float coordinates[] = {point.x, point.y, point.z};
        for (float coordinate : coordinates) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &coordinate, sizeof(bits));
            seed ^= bits;
            seed *= 1099511628211ull;
        }
    }
    return seed;
}

// Clips a polygon to the half-plane closer to one Voronoi site than another.
std::vector<glm::dvec2> clipToVoronoiCell(const std::vector<glm::dvec2>& polygon,
                                      glm::dvec2 site,
                                      glm::dvec2 otherSite,
                                      double epsilon)
{
    if (polygon.empty()) {
        return {};
    }

    const glm::dvec2 normal = otherSite - site;
    const double limit = (otherSite.x * otherSite.x + otherSite.y * otherSite.y -
                          site.x * site.x - site.y * site.y) * 0.5;
    auto signedDistance = [normal, limit](glm::dvec2 point) {
        return normal.x * point.x + normal.y * point.y - limit;
    };

    std::vector<glm::dvec2> clipped;
    glm::dvec2 previous = polygon.back();
    double previousDistance = signedDistance(previous);
    for (glm::dvec2 current : polygon) {
        const double currentDistance = signedDistance(current);
        const bool previousInside = previousDistance <= epsilon;
        const bool currentInside = currentDistance <= epsilon;
        if (previousInside != currentInside) {
            const double t = previousDistance / (previousDistance - currentDistance);
            clipped.push_back(previous + (current - previous) * t);
        }
        if (currentInside) {
            clipped.push_back(current);
        }
        previous = current;
        previousDistance = currentDistance;
    }
    return clipped;
}

// Returns twice the signed area of a two-dimensional polygon ring.
double polygonAreaTwice(const std::vector<glm::dvec2>& points)
{
    double area = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        area += cross2(points[i], points[(i + 1) % points.size()]);
    }
    return area;
}

// Tests whether a point is inside a triangle using the polygon's winding orientation.
bool pointInTriangle(glm::dvec2 point, glm::dvec2 a, glm::dvec2 b, glm::dvec2 c, double orientation,
                     double epsilon)
{
    return orientation * cross2(b - a, point - a) >= -epsilon &&
           orientation * cross2(c - b, point - b) >= -epsilon &&
           orientation * cross2(a - c, point - c) >= -epsilon;
}

// Triangulates a polygon ring while clipping self-intersections and collinear edges.
std::vector<std::array<std::size_t, 3>> triangulateRing(
    const std::vector<glm::dvec2>& points,
    std::vector<std::size_t> remaining,
    double orientation,
    double epsilon)
{
    // Split at duplicate ring points so recursive triangulation handles loops safely.
    for (std::size_t i = 0; i < remaining.size(); ++i) {
        for (std::size_t j = i + 2; j < remaining.size(); ++j) {
            if (i == 0 && j + 1 == remaining.size()) {
                continue;
            }
            const glm::dvec2 difference = points[remaining[i]] - points[remaining[j]];
            if (difference.x * difference.x + difference.y * difference.y > epsilon) {
                continue;
            }

            std::vector<std::size_t> firstLoop(
                remaining.begin() + static_cast<std::ptrdiff_t>(i),
                remaining.begin() + static_cast<std::ptrdiff_t>(j));
            std::vector<std::size_t> secondLoop;
            secondLoop.insert(secondLoop.end(),
                              remaining.begin() + static_cast<std::ptrdiff_t>(j),
                              remaining.end());
            secondLoop.insert(secondLoop.end(), remaining.begin(),
                              remaining.begin() + static_cast<std::ptrdiff_t>(i));
            if (firstLoop.size() >= 3 && secondLoop.size() >= 3) {
                auto firstTriangles =
                    triangulateRing(points, std::move(firstLoop), orientation, epsilon);
                auto secondTriangles =
                    triangulateRing(points, std::move(secondLoop), orientation, epsilon);
                firstTriangles.insert(firstTriangles.end(),
                                      secondTriangles.begin(), secondTriangles.end());
                return firstTriangles;
            }
        }
    }

    std::vector<glm::dvec2> ringPoints;
    ringPoints.reserve(remaining.size());
    for (std::size_t index : remaining) {
        ringPoints.push_back(points[index]);
    }
    if (orientation * polygonAreaTwice(ringPoints) <= epsilon) {
        return {};
    }

    // Remove collinear vertices before ear-clipping begins.
    bool removedCollinearPoint = true;
    while (removedCollinearPoint && remaining.size() > 3) {
        removedCollinearPoint = false;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const glm::dvec2 previous = points[remaining[(i + remaining.size() - 1) %
                                                     remaining.size()]];
            const glm::dvec2 current = points[remaining[i]];
            const glm::dvec2 next = points[remaining[(i + 1) % remaining.size()]];
            if (std::abs(cross2(current - previous, next - current)) <= epsilon) {
                remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
                removedCollinearPoint = true;
                break;
            }
        }
    }

    // Ear-clip the remaining ring, rejecting ears that contain another vertex.
    // Ear-clip the remaining ring, rejecting ears that contain another vertex.
    std::vector<std::array<std::size_t, 3>> triangles;
    triangles.reserve(remaining.size() - 2);
    while (remaining.size() > 3) {
        bool foundEar = false;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const std::size_t previousIndex =
                remaining[(i + remaining.size() - 1) % remaining.size()];
            const std::size_t currentIndex = remaining[i];
            const std::size_t nextIndex = remaining[(i + 1) % remaining.size()];
            const glm::dvec2 a = points[previousIndex];
            const glm::dvec2 b = points[currentIndex];
            const glm::dvec2 c = points[nextIndex];
            if (orientation * cross2(b - a, c - b) <= epsilon) {
                continue;
            }

            bool containsVertex = false;
            for (std::size_t candidate : remaining) {
                if (candidate == previousIndex || candidate == currentIndex ||
                    candidate == nextIndex) {
                    continue;
                }
                if (pointInTriangle(points[candidate], a, b, c, orientation, epsilon)) {
                    containsVertex = true;
                    break;
                }
            }
            if (containsVertex) {
                continue;
            }

            triangles.push_back({previousIndex, currentIndex, nextIndex});
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            foundEar = true;
            break;
        }
        if (!foundEar) {
            throw std::invalid_argument(
                "Voronoi split could not triangulate the polygon boundary");
        }
    }
    triangles.push_back({remaining[0], remaining[1], remaining[2]});
    return triangles;
}

// Orders ring indices by winding and returns their Delaunay-style triangle indices.
std::vector<std::array<std::size_t, 3>> triangulatePolygon(
    const std::vector<glm::dvec2>& points, double orientation, double epsilon)
{
    std::vector<std::size_t> indices(points.size());
    std::iota(indices.begin(), indices.end(), 0);
    return triangulateRing(points, std::move(indices), orientation, epsilon);
}

using QuantizedPoint = std::pair<std::int64_t, std::int64_t>;
using QuantizedEdge = std::pair<QuantizedPoint, QuantizedPoint>;

QuantizedPoint quantize(glm::dvec2 point, double quantum)
{
    return {static_cast<std::int64_t>(std::llround(point.x / quantum)),
            static_cast<std::int64_t>(std::llround(point.y / quantum))};
}

// Calculates polygon area in 3D by summing triangle cross-product vectors.
double calculateArea(const std::vector<glm::vec3>& points)
{
    if (points.size() < 3) {
        return 0.0;
    }

    const glm::dvec3 origin = toDvec3(points.front());
    glm::dvec3 areaVector{};
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        const glm::dvec3 triangleArea = glm::cross(toDvec3(points[i]) - origin,
                                                   toDvec3(points[i + 1]) - origin);
        areaVector[0] += triangleArea[0];
        areaVector[1] += triangleArea[1];
        areaVector[2] += triangleArea[2];
    }
    return std::sqrt(glm::dot(areaVector, areaVector)) * 0.5;
}

} // namespace

Polygon::Polygon(std::vector<glm::vec3> exteriorPoints,
                 glm::vec3 normal,
                 std::size_t triangleCount,
                 std::vector<bool> externalSegments)
    : exteriorPoints_(std::move(exteriorPoints)),
      externalSegments_(std::move(externalSegments)),
      normal_(normal),
      triangleCount_(triangleCount),
      area_(calculateArea(exteriorPoints_))
{
    if (externalSegments_.empty()) {
        externalSegments_.assign(exteriorPoints_.size(), true);
    } else if (externalSegments_.size() != exteriorPoints_.size()) {
        throw std::invalid_argument("polygon external-segment flags must match its edges");
    }
}

const std::vector<glm::vec3>& Polygon::exteriorPoints() const
{
    return exteriorPoints_;
}

const std::vector<bool>& Polygon::externalSegments() const
{
    return externalSegments_;
}

const glm::vec3& Polygon::normal() const
{
    return normal_;
}

std::size_t Polygon::triangleCount() const
{
    return triangleCount_;
}

double Polygon::area() const
{
    return area_;
}

// Tests whether a 3D point lies inside the polygon's dominant projection plane.
bool Polygon::pointInPolygon(const glm::dvec3& point) const
{
    if (exteriorPoints_.size() < 3) {
        return false;
    }

    std::size_t firstAxis = 0;
    std::size_t secondAxis = 1;
    const glm::dvec3 normal = toDvec3(normal_);
    if (glm::length(normal) <= std::numeric_limits<double>::epsilon()) {
        return false;
    }
    const glm::dvec3 unitNormal = glm::normalize(normal);
    if (std::abs(unitNormal.x) >= std::abs(unitNormal.y) &&
        std::abs(unitNormal.x) >= std::abs(unitNormal.z)) {
        firstAxis = 1;
        secondAxis = 2;
    } else if (std::abs(unitNormal.y) >= std::abs(unitNormal.z)) {
        firstAxis = 0;
        secondAxis = 2;
    }

    const auto projected = [firstAxis, secondAxis](const glm::dvec3& value) {
        return glm::dvec2{value[firstAxis], value[secondAxis]};
    };
    const glm::dvec2 query = projected(point);
    bool inside = false;
    for (std::size_t i = 0, j = exteriorPoints_.size() - 1;
         i < exteriorPoints_.size(); j = i++) {
        const glm::dvec2 a = projected(toDvec3(exteriorPoints_[j]));
        const glm::dvec2 b = projected(toDvec3(exteriorPoints_[i]));
        const bool crosses = ((a.y > query.y) != (b.y > query.y)) &&
            (query.x < (b.x - a.x) * (query.y - a.y) / (b.y - a.y) + a.x);
        if (crosses) {
            inside = !inside;
        }
    }
    return inside;
}

std::uint64_t Polygon::positionSeed() const
{
    return ::positionSeed(exteriorPoints_);
}

// Splits the polygon into seeded Voronoi regions and triangulated polygon boundaries.
std::vector<Polygon> Polygon::splitVoronoi(std::size_t regionCount) const
{
    if (regionCount == 0) {
        throw std::invalid_argument("Voronoi region count must be greater than zero");
    }
    if (exteriorPoints_.size() < 3) {
        throw std::invalid_argument("Voronoi split requires at least three exterior points");
    }

    // Project the 3D polygon onto a stable 2D basis derived from its normal.
    const glm::dvec3 origin = toDvec3(exteriorPoints_.front());
    glm::dvec3 unitNormal = toDvec3(normal_);
    const double normalLength = glm::length(unitNormal);
    if (normalLength <= std::numeric_limits<double>::epsilon()) {
        throw std::invalid_argument("Voronoi split requires a non-degenerate polygon normal");
    }
    unitNormal = glm::normalize(unitNormal);

    glm::dvec3 unitU{};
    for (std::size_t i = 1; i < exteriorPoints_.size(); ++i) {
        const glm::dvec3 edge = toDvec3(exteriorPoints_[i]) - origin;
        const glm::dvec3 projectedEdge = edge - unitNormal * glm::dot(edge, unitNormal);
        const double edgeLength = glm::length(projectedEdge);
        if (edgeLength > std::numeric_limits<double>::epsilon()) {
            unitU = glm::normalize(projectedEdge);
            break;
        }
    }
    if (glm::dot(unitU, unitU) == 0.0) {
        throw std::invalid_argument("Voronoi split requires at least two distinct polygon points");
    }

    glm::dvec3 unitV = glm::cross(unitNormal, unitU);
    const double unitVLength = glm::length(unitV);
    if (unitVLength <= std::numeric_limits<double>::epsilon()) {
        throw std::invalid_argument("Voronoi split requires a non-degenerate polygon normal");
    }
    unitV = glm::normalize(unitV);

    std::vector<glm::dvec2> polygon2d;
    polygon2d.reserve(exteriorPoints_.size());
    for (const glm::vec3& point : exteriorPoints_) {
        const glm::dvec3 relative = toDvec3(point) - origin;
        polygon2d.push_back({glm::dot(relative, unitU), glm::dot(relative, unitV)});
    }

    const double signedArea = polygonAreaTwice(polygon2d);
    if (std::abs(signedArea) <= std::numeric_limits<double>::epsilon()) {
        throw std::invalid_argument("Voronoi split requires a non-zero-area polygon");
    }
    const double orientation = signedArea > 0.0 ? 1.0 : -1.0;

    double coordinateScale = 1.0;
    for (glm::dvec2 point : polygon2d) {
        coordinateScale = std::max({coordinateScale, std::abs(point.x), std::abs(point.y)});
    }
    const double clippingEpsilon = coordinateScale * coordinateScale * 1.0e-12;
    const std::vector<std::array<std::size_t, 3>> sourceTriangles =
        triangulatePolygon(polygon2d, orientation, clippingEpsilon);

    // Triangulate the projection and compute area-weighted sampling ranges.
    std::vector<double> triangleAreas;
    triangleAreas.reserve(sourceTriangles.size());
    double totalArea = 0.0;
    for (const auto& triangle : sourceTriangles) {
        const double triangleArea =
            std::abs(cross2(polygon2d[triangle[1]] - polygon2d[triangle[0]],
                            polygon2d[triangle[2]] - polygon2d[triangle[0]])) * 0.5;
        triangleAreas.push_back(triangleArea);
        totalArea += triangleArea;
    }

    std::mt19937_64 generator(::positionSeed(exteriorPoints_));
    std::uniform_real_distribution<double> unitRandom(0.0, 1.0);
    std::vector<glm::dvec2> sites;
    sites.reserve(regionCount);
    for (std::size_t siteIndex = 0; siteIndex < regionCount; ++siteIndex) {
        double selectedArea = unitRandom(generator) * totalArea;
        std::size_t triangleIndex = 0;
        while (triangleIndex + 1 < triangleAreas.size() &&
               selectedArea >= triangleAreas[triangleIndex]) {
            selectedArea -= triangleAreas[triangleIndex];
            ++triangleIndex;
        }

        const auto& triangle = sourceTriangles[triangleIndex];
        const glm::dvec2 a = polygon2d[triangle[0]];
        const glm::dvec2 b = polygon2d[triangle[1]];
        const glm::dvec2 c = polygon2d[triangle[2]];
        const double rootRandom = std::sqrt(unitRandom(generator));
        const double secondRandom = unitRandom(generator);
        sites.push_back(a * (1.0 - rootRandom) +
                        b * (rootRandom * (1.0 - secondRandom)) +
                        c * (rootRandom * secondRandom));
    }

    // Clip every source triangle against all sites and quantize the fragment edges.
    const double pointQuantum = coordinateScale * 1.0e-9;
    std::vector<Polygon> regions;
    regions.reserve(regionCount);
    for (std::size_t i = 0; i < sites.size(); ++i) {
        std::map<QuantizedEdge, int> boundaryEdges;
        for (const auto& sourceTriangle : sourceTriangles) {
            std::vector<glm::dvec2> fragment{
                polygon2d[sourceTriangle[0]],
                polygon2d[sourceTriangle[1]],
                polygon2d[sourceTriangle[2]]
            };
            for (std::size_t j = 0; j < sites.size() && !fragment.empty(); ++j) {
                if (i != j) {
                    fragment = clipToVoronoiCell(fragment, sites[i], sites[j],
                                                  clippingEpsilon);
                }
            }
            if (fragment.size() < 3 ||
                std::abs(polygonAreaTwice(fragment)) <= clippingEpsilon) {
                continue;
            }

            for (std::size_t edge = 0; edge < fragment.size(); ++edge) {
                const QuantizedPoint start = quantize(fragment[edge], pointQuantum);
                const QuantizedPoint end =
                    quantize(fragment[(edge + 1) % fragment.size()], pointQuantum);
                if (start == end) {
                    continue;
                }
                const QuantizedEdge key = start < end
                    ? QuantizedEdge{start, end}
                    : QuantizedEdge{end, start};
                boundaryEdges[key] += start < end ? 1 : -1;
            }
        }

        // Orient boundary edges and build an adjacency graph for closed loops.
        std::map<QuantizedPoint, std::vector<QuantizedPoint>> outgoing;
        for (const auto& edge : boundaryEdges) {
            if (edge.second == 0) {
                continue;
            }
            const QuantizedPoint start = edge.second > 0 ? edge.first.first : edge.first.second;
            const QuantizedPoint end = edge.second > 0 ? edge.first.second : edge.first.first;
            for (int copy = 0; copy < std::abs(edge.second); ++copy) {
                outgoing[start].push_back(end);
            }
        }

        while (!outgoing.empty()) {
            const QuantizedPoint start = outgoing.begin()->first;
            QuantizedPoint current = start;
            std::vector<glm::dvec2> loop;
            bool closed = false;
            while (true) {
                loop.push_back({static_cast<double>(current.first) * pointQuantum,
                                static_cast<double>(current.second) * pointQuantum});
                auto edges = outgoing.find(current);
                if (edges == outgoing.end() || edges->second.empty()) {
                    break;
                }
                const QuantizedPoint next = edges->second.back();
                edges->second.pop_back();
                if (edges->second.empty()) {
                    outgoing.erase(edges);
                }
                current = next;
                if (current == start) {
                    closed = true;
                    break;
                }
            }
            if (!closed || loop.size() < 3 ||
                std::abs(polygonAreaTwice(loop)) <= clippingEpsilon) {
                continue;
            }

            // Clean numerically redundant vertices from each reconstructed loop.
            const double collinearTolerance = pointQuantum * 2.0;
            bool removedCollinearPoint = true;
            while (removedCollinearPoint && loop.size() > 3) {
                removedCollinearPoint = false;
                for (std::size_t point = 0; point < loop.size(); ++point) {
                    const glm::dvec2 previous =
                        loop[(point + loop.size() - 1) % loop.size()];
                    const glm::dvec2 current = loop[point];
                    const glm::dvec2 next = loop[(point + 1) % loop.size()];
                    const glm::dvec2 chord = next - previous;
                    const double chordLength = glm::length(chord);
                    if (chordLength <= collinearTolerance) {
                        continue;
                    }
                    const double distanceFromChord =
                        std::abs(cross2(chord, current - previous)) / chordLength;
                    const double positionOnChord =
                        glm::dot(current - previous, current - next);
                    if (distanceFromChord <= collinearTolerance &&
                        positionOnChord <= collinearTolerance * collinearTolerance) {
                        loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(point));
                        removedCollinearPoint = true;
                        break;
                    }
                }
            }
            if (std::abs(polygonAreaTwice(loop)) <= clippingEpsilon) {
                continue;
            }

            // Map the cleaned 2D loop back into 3D and classify original edges.
            std::vector<glm::vec3> exterior;
            std::vector<bool> externalSegments;
            exterior.reserve(loop.size());
            externalSegments.reserve(loop.size());
            for (glm::dvec2 point : loop) {
                const glm::dvec3 world = {
                    origin[0] + unitU[0] * point.x + unitV[0] * point.y,
                    origin[1] + unitU[1] * point.x + unitV[1] * point.y,
                    origin[2] + unitU[2] * point.x + unitV[2] * point.y
                };
                exterior.push_back({static_cast<float>(world[0]),
                                    static_cast<float>(world[1]),
                                    static_cast<float>(world[2])});
            }
            // Quantizes and compares a point against a clipped boundary segment.
            const auto liesOnSegment = [pointQuantum, coordinateScale](
                const glm::dvec2& point,
                const glm::dvec2& start,
                const glm::dvec2& end) {
                const glm::dvec2 edge = end - start;
                const double edgeLength = glm::length(edge);
                if (edgeLength <= pointQuantum) {
                    return false;
                }
                const double crossDistance =
                    std::abs(cross2(edge, point - start)) / edgeLength;
                const double along = glm::dot(point - start, edge) /
                                     glm::dot(edge, edge);
                const double epsilon = coordinateScale * 1.0e-8;
                return crossDistance <= epsilon && along >= -epsilon &&
                       along <= 1.0 + epsilon;
            };
            for (std::size_t edge = 0; edge < loop.size(); ++edge) {
                bool isExternal = false;
                const glm::dvec2& edgeStart = loop[edge];
                const glm::dvec2& edgeEnd = loop[(edge + 1) % loop.size()];
                for (std::size_t sourceEdge = 0;
                     sourceEdge < exteriorPoints_.size(); ++sourceEdge) {
                    if (!externalSegments_[sourceEdge]) {
                        continue;
                    }
                    const glm::dvec3 relativeStart =
                        toDvec3(exteriorPoints_[sourceEdge]) - origin;
                    const glm::dvec3 relativeEnd =
                        toDvec3(exteriorPoints_[(sourceEdge + 1) %
                                                exteriorPoints_.size()]) - origin;
                    const glm::dvec2 sourceStart{glm::dot(relativeStart, unitU),
                                                 glm::dot(relativeStart, unitV)};
                    const glm::dvec2 sourceEnd{glm::dot(relativeEnd, unitU),
                                               glm::dot(relativeEnd, unitV)};
                    if (liesOnSegment(edgeStart, sourceStart, sourceEnd) &&
                        liesOnSegment(edgeEnd, sourceStart, sourceEnd)) {
                        isExternal = true;
                        break;
                    }
                }
                externalSegments.push_back(isExternal);
            }
            regions.emplace_back(std::move(exterior), normal_,
                                 loop.size() - 2, std::move(externalSegments));
        }
    }
    return regions;
}
