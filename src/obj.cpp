#include "obj.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {

using PointKey = std::array<float, 3>;
using EdgeKey = std::pair<PointKey, PointKey>;

PointKey pointKey(const Obj::Vertex& vertex)
{
    return vertex.position;
}

EdgeKey edgeKey(PointKey a, PointKey b)
{
    if (b < a) {
        std::swap(a, b);
    }
    return {a, b};
}

struct DisjointSet {
    explicit DisjointSet(std::size_t count) : parents(count), ranks(count, 0)
    {
        std::iota(parents.begin(), parents.end(), 0);
    }

    // Finds the representative for a value using path compression.
    std::size_t find(std::size_t value)
    {
        if (parents[value] != value) {
            parents[value] = find(parents[value]);
        }
        return parents[value];
    }

    // Joins two sets by rank and preserves a balanced disjoint-set forest.
    void unite(std::size_t a, std::size_t b)
    {
        a = find(a);
        b = find(b);
        if (a == b) {
            return;
        }
        if (ranks[a] < ranks[b]) {
            std::swap(a, b);
        }
        parents[b] = a;
        if (ranks[a] == ranks[b]) {
            ++ranks[a];
        }
    }

    std::vector<std::size_t> parents;
    std::vector<unsigned char> ranks;
};

struct ObjIndex {
    std::size_t position{};
    int normal{-1};
};

// Resolves a positive or negative OBJ index and validates it against a collection.
int resolveIndex(const std::string& value, std::size_t count, const std::string& path)
{
    if (value.empty()) {
        return -1;
    }

    std::size_t parsedLength = 0;
    const int rawIndex = std::stoi(value, &parsedLength);
    if (parsedLength != value.size() || rawIndex == 0) {
        throw std::runtime_error(path + ": invalid OBJ index '" + value + "'");
    }

    const long long resolved = rawIndex > 0
        ? static_cast<long long>(rawIndex) - 1
        : static_cast<long long>(count) + rawIndex;
    if (resolved < 0 || resolved >= static_cast<long long>(count)) {
        throw std::runtime_error(path + ": OBJ index is out of range");
    }
    return static_cast<int>(resolved);
}

// Splits an OBJ face token and resolves its position and normal indices.
ObjIndex parseFaceIndex(const std::string& token,
                        std::size_t positionCount,
                        std::size_t normalCount,
                        const std::string& path)
{
    const auto firstSlash = token.find('/');
    const auto secondSlash = firstSlash == std::string::npos
        ? std::string::npos
        : token.find('/', firstSlash + 1);
    const std::string positionText = token.substr(0, firstSlash);
    const std::string normalText = secondSlash == std::string::npos
        ? std::string{}
        : token.substr(secondSlash + 1);

    const int position = resolveIndex(positionText, positionCount, path);
    if (position < 0) {
        throw std::runtime_error(path + ": face is missing a position index");
    }
    const int normal = resolveIndex(normalText, normalCount, path);
    return {static_cast<std::size_t>(position), normal};
}

} // namespace

Obj::Obj(std::vector<Vertex> vertices, std::vector<Triangle> triangles)
    : vertices_(std::move(vertices)), triangles_(std::move(triangles))
{
}

// Loads and normalizes an OBJ file, generating missing vertex normals and indexed triangles.
Obj::Obj(const std::string& path, float coordinateScale)
{
    if (!std::isfinite(coordinateScale) || coordinateScale <= 0.0f) {
        throw std::invalid_argument("OBJ coordinate scale must be a positive finite number");
    }
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("could not open OBJ file: " + path);
    }

    // Parse all vertex records and fan polygon faces into source triangles.
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<std::array<ObjIndex, 3>> sourceTriangles;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        if (kind.empty() || kind[0] == '#') {
            continue;
        }

        if (kind == "v" || kind == "vn") {
            glm::vec3 value;
            if (!(row >> value.x >> value.y >> value.z)) {
                throw std::runtime_error(path + ":" + std::to_string(lineNumber) +
                                         ": malformed vertex");
            }
            (kind == "v" ? positions : normals).push_back(value);
        } else if (kind == "f") {
            std::vector<ObjIndex> face;
            std::string token;
            while (row >> token) {
                if (!token.empty() && token[0] == '#') {
                    break;
                }
                face.push_back(parseFaceIndex(token, positions.size(), normals.size(), path));
            }
            if (face.size() < 3) {
                throw std::runtime_error(path + ":" + std::to_string(lineNumber) +
                                         ": face must have at least three vertices");
            }
            for (std::size_t i = 1; i + 1 < face.size(); ++i) {
                sourceTriangles.push_back({face[0], face[i], face[i + 1]});
            }
        }

    }

    if (positions.empty() || sourceTriangles.empty()) {
        throw std::runtime_error(path + ": OBJ contains no renderable faces");
    }

    // Generate face normals for positions that do not use explicit OBJ normals.
    std::vector<glm::vec3> generatedNormals(positions.size());
    for (const auto& triangle : sourceTriangles) {
        const glm::vec3 faceNormal = glm::cross(
            positions[triangle[1].position] - positions[triangle[0].position],
            positions[triangle[2].position] - positions[triangle[0].position]);
        for (const ObjIndex& index : triangle) {
            generatedNormals[index.position] = generatedNormals[index.position] + faceNormal;
        }
    }

    glm::vec3 minimum{std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
    glm::vec3 maximum{-minimum.x, -minimum.y, -minimum.z};
    for (glm::vec3 position : positions) {
        minimum.x = std::min(minimum.x, position.x);
        minimum.y = std::min(minimum.y, position.y);
        minimum.z = std::min(minimum.z, position.z);
        maximum.x = std::max(maximum.x, position.x);
        maximum.y = std::max(maximum.y, position.y);
        maximum.z = std::max(maximum.z, position.z);
    }
    // Center and uniformly scale the mesh before applying the requested coordinate scale.
    const glm::vec3 center = (minimum + maximum) * 0.5f;
    const glm::vec3 extent = maximum - minimum;
    const float largestExtent = std::max({extent.x, extent.y, extent.z});
    if (largestExtent <= std::numeric_limits<float>::epsilon()) {
        throw std::runtime_error(path + ": OBJ has zero size");
    }
    const float fitScale = 2.0f / largestExtent;

    // Deduplicate position/normal pairs while emitting the final indexed vertices.
    std::map<std::pair<std::size_t, int>, std::uint32_t> vertexIndices;
    triangles_.reserve(sourceTriangles.size());
    for (const auto& sourceTriangle : sourceTriangles) {
        Triangle triangle{};
        for (std::size_t corner = 0; corner < sourceTriangle.size(); ++corner) {
            const ObjIndex& index = sourceTriangle[corner];
            const auto key = std::make_pair(index.position, index.normal);
            auto vertex = vertexIndices.find(key);
            if (vertex == vertexIndices.end()) {
                if (vertices_.size() >= std::numeric_limits<std::uint32_t>::max()) {
                    throw std::runtime_error(path + ": OBJ has too many vertices");
                }
                const glm::vec3 normal = index.normal >= 0
                    ? glm::normalize(normals[static_cast<std::size_t>(index.normal)])
                    : glm::normalize(generatedNormals[index.position]);
                const glm::vec3 position =
                    ((positions[index.position] - center) * fitScale) * coordinateScale;
                const auto vertexIndex = static_cast<std::uint32_t>(vertices_.size());
                vertices_.push_back({{position.x, position.y, position.z},
                                     {normal.x, normal.y, normal.z}});
                vertex = vertexIndices.emplace(key, vertexIndex).first;
            }
            triangle[corner] = vertex->second;
        }
        triangles_.push_back(triangle);
    }
}

// Reconstructs coplanar polygon regions and their boundary edges from the mesh triangles.
std::vector<Polygon> Obj::polygons() const
{
    struct TriangleInfo {
        glm::vec3 normal;
        float areaTwice{};
        bool valid{};
    };
    struct DirectedEdge {
        PointKey start;
        PointKey end;
    };

    // Measure and index every triangle normal and shared geometric edge.
    constexpr float normalAlignmentThreshold = 0.9999f;
    std::vector<TriangleInfo> triangleInfo(triangles_.size());
    std::map<EdgeKey, std::vector<std::size_t>> edgeTriangles;
    DisjointSet components(triangles_.size());

    for (std::size_t i = 0; i < triangles_.size(); ++i) {
        const Triangle& triangle = triangles_[i];
        const glm::vec3 a = glm::make_vec3(vertices_[triangle[0]].position.data());
        const glm::vec3 b = glm::make_vec3(vertices_[triangle[1]].position.data());
        const glm::vec3 c = glm::make_vec3(vertices_[triangle[2]].position.data());
        const glm::vec3 areaNormal = glm::cross(b - a, c - a);
        const float areaTwice = std::sqrt(glm::dot(areaNormal, areaNormal));
        if (areaTwice <= std::numeric_limits<float>::epsilon()) {
            continue;
        }

        triangleInfo[i] = {areaNormal * (1.0f / areaTwice), areaTwice, true};
        for (std::size_t edge = 0; edge < 3; ++edge) {
            const PointKey start = pointKey(vertices_[triangle[edge]]);
            const PointKey end = pointKey(vertices_[triangle[(edge + 1) % 3]]);
            edgeTriangles[edgeKey(start, end)].push_back(i);
        }
    }

    for (const auto& entry : edgeTriangles) {
        const std::vector<std::size_t>& adjacent = entry.second;
        for (std::size_t i = 0; i < adjacent.size(); ++i) {
            for (std::size_t j = i + 1; j < adjacent.size(); ++j) {
                const std::size_t a = adjacent[i];
                const std::size_t b = adjacent[j];
                if (glm::dot(triangleInfo[a].normal, triangleInfo[b].normal) >=
                    normalAlignmentThreshold) {
                    components.unite(a, b);
                }
            }
        }
    }

    // Merge coplanar triangles into components and collect their directed boundary edges.
    struct ComponentData {
        glm::vec3 weightedNormal{};
        std::map<EdgeKey, std::vector<DirectedEdge>> edges;
        std::vector<std::size_t> triangles;
        std::size_t triangleCount{};
    };
    std::map<std::size_t, ComponentData> componentData;
    for (std::size_t i = 0; i < triangles_.size(); ++i) {
        if (!triangleInfo[i].valid) {
            continue;
        }
        const std::size_t root = components.find(i);
        ComponentData& component = componentData[root];
        ++component.triangleCount;
        component.triangles.push_back(i);
        component.weightedNormal =
            component.weightedNormal + triangleInfo[i].normal * triangleInfo[i].areaTwice;

        const Triangle& triangle = triangles_[i];
        for (std::size_t edge = 0; edge < 3; ++edge) {
            const PointKey start = pointKey(vertices_[triangle[edge]]);
            const PointKey end = pointKey(vertices_[triangle[(edge + 1) % 3]]);
            component.edges[edgeKey(start, end)].push_back({start, end});
        }
    }

    // Trace each component boundary and identify its exterior loop.
    std::vector<Polygon> result;
    for (const auto& entry : componentData) {
        const ComponentData& component = entry.second;
        const glm::vec3 normal = glm::normalize(component.weightedNormal);
        std::vector<DirectedEdge> boundary;
        for (const auto& edge : component.edges) {
            if (edge.second.size() == 1) {
                boundary.push_back(edge.second.front());
            }
        }
        if (boundary.size() < 3) {
            continue;
        }

        std::map<PointKey, std::vector<std::size_t>> outgoing;
        for (std::size_t i = 0; i < boundary.size(); ++i) {
            outgoing[boundary[i].start].push_back(i);
        }

        std::vector<bool> used(boundary.size(), false);
        std::vector<PointKey> exterior;
        std::vector<float> loopWindings;
        float largestArea = 0.0f;
        float exteriorWinding = 0.0f;
        for (std::size_t startEdge = 0; startEdge < boundary.size(); ++startEdge) {
            if (used[startEdge]) {
                continue;
            }

            std::vector<PointKey> loop;
            std::size_t edgeIndex = startEdge;
            const PointKey startPoint = boundary[startEdge].start;
            bool closed = false;
            while (!used[edgeIndex]) {
                used[edgeIndex] = true;
                loop.push_back(boundary[edgeIndex].start);
                const PointKey nextPoint = boundary[edgeIndex].end;
                if (nextPoint == startPoint) {
                    closed = true;
                    break;
                }

                const auto nextEdges = outgoing.find(nextPoint);
                if (nextEdges == outgoing.end()) {
                    break;
                }
                const auto next = std::find_if(
                    nextEdges->second.begin(), nextEdges->second.end(),
                    [&used](std::size_t candidate) { return !used[candidate]; });
                if (next == nextEdges->second.end()) {
                    break;
                }
                edgeIndex = *next;
            }

            if (!closed || loop.size() < 3) {
                continue;
            }
            float signedAreaTwice = 0.0f;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                signedAreaTwice += glm::dot(
                    normal,
                    glm::cross(glm::make_vec3(loop[i].data()),
                               glm::make_vec3(loop[(i + 1) % loop.size()].data())));
            }
            loopWindings.push_back(signedAreaTwice);
            if (std::abs(signedAreaTwice) > largestArea) {
                largestArea = std::abs(signedAreaTwice);
                exteriorWinding = signedAreaTwice;
                exterior = std::move(loop);
            }
        }

        const bool hasHole = std::any_of(
            loopWindings.begin(), loopWindings.end(),
            [exteriorWinding](float winding) {
                return winding != 0.0f && exteriorWinding != 0.0f &&
                       std::signbit(winding) != std::signbit(exteriorWinding);
            });
        // Preserve holed components as individually external triangles.
        if (hasHole) {
            for (std::size_t triangleIndex : component.triangles) {
                const Triangle& triangle = triangles_[triangleIndex];
                std::vector<glm::vec3> trianglePoints;
                std::vector<bool> externalSegments;
                trianglePoints.reserve(triangle.size());
                externalSegments.reserve(triangle.size());
                for (std::uint32_t vertexIndex : triangle) {
                    const auto& position = vertices_[vertexIndex].position;
                    trianglePoints.emplace_back(position[0], position[1], position[2]);
                }
                for (std::size_t edge = 0; edge < triangle.size(); ++edge) {
                    const PointKey start = pointKey(vertices_[triangle[edge]]);
                    const PointKey end =
                        pointKey(vertices_[triangle[(edge + 1) % triangle.size()]]);
                    const auto found = component.edges.find(edgeKey(start, end));
                    externalSegments.push_back(
                        found != component.edges.end() && found->second.size() == 1);
                }
                result.emplace_back(std::move(trianglePoints), normal, 1,
                                    std::move(externalSegments));
            }
            continue;
        }

        // Convert the selected exterior loop into a Polygon result.
        if (!exterior.empty()) {
            std::vector<glm::vec3> exteriorPoints;
            exteriorPoints.reserve(exterior.size());
            for (const PointKey& point : exterior) {
                exteriorPoints.push_back({point[0], point[1], point[2]});
            }
            result.emplace_back(std::move(exteriorPoints),
                                glm::vec3{normal.x, normal.y, normal.z},
                                component.triangleCount);
        }
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const Polygon& a, const Polygon& b) {
                         return a.area() > b.area();
                     });
    return result;
}
