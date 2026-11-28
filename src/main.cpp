#include "gl_api.hpp"
#include "layout.hpp"
#include "obj.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <exception>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

std::string trim(const std::string& value)
{
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string parseTomlString(const std::string& value,
                            const std::string& context,
                            const std::string& key)
{
    if (value.empty() || (value.front() != '"' && value.front() != '\'')) {
        throw std::runtime_error(context + ": " + key + " must be a string");
    }
    if (value.front() == '"') {
        std::istringstream parser(value);
        std::string result;
        parser >> std::quoted(result);
        parser >> std::ws;
        if (!parser || !parser.eof()) {
            throw std::runtime_error(context + ": invalid " + key + " string");
        }
        return result;
    }

    const std::size_t closingQuote = value.find('\'', 1);
    if (closingQuote == std::string::npos ||
        !trim(value.substr(closingQuote + 1)).empty()) {
        throw std::runtime_error(context + ": invalid " + key + " string");
    }
    return value.substr(1, closingQuote - 1);
}

RotationMode parseRotationMode(const std::string& value, const std::string& context)
{
    const std::string mode = parseTomlString(value, context, "rotation_mode");
    if (mode == "individual") {
        return RotationMode::Individual;
    }
    if (mode == "quarter_turn") {
        return RotationMode::QuarterTurn;
    }
    if (mode == "layout") {
        return RotationMode::Layout;
    }
    if (mode == "constant") {
        return RotationMode::Constant;
    }
    throw std::runtime_error(
        context + ": rotation_mode must be individual, quarter_turn, layout, or constant");
}

struct Config {
    std::string baseModel;
    float modelScale{1.0f};
    std::size_t faceCount{};
    double voronoiDensity{1.0};
    LayoutConfig layout;
};

Config readConfig(const std::string& configPath)
{
    std::ifstream config(configPath);
    if (!config) {
        throw std::runtime_error("could not open configuration file: " + configPath);
    }

    Config result;
    bool foundBaseModel = false;
    bool foundModelScale = false;
    bool foundFaceCount = false;
    bool foundVoronoiDensity = false;
    bool foundObjectRange = false;
    bool foundPrismRange = false;
    bool foundAttemptsPerArea = false;
    bool foundMinFootprintSize = false;
    bool foundMaxFootprintSize = false;
    bool foundMinHeight = false;
    bool foundMaxHeight = false;
    bool foundRotationMode = false;
    bool foundRotationDegrees = false;
    struct ObjectFields {
        bool path{};
        bool weight{};
        bool minScale{};
        bool maxScale{};
        bool rotationMode{};
    };
    std::vector<ObjectFields> objectFields;
    std::string section;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(config, line)) {
        ++lineNumber;
        char quote = '\0';
        bool escaped = false;
        std::size_t contentEnd = line.size();
        for (std::size_t i = 0; i < line.size(); ++i) {
            const char character = line[i];
            if (quote != '\0') {
                if (quote == '"' && character == '\\' && !escaped) {
                    escaped = true;
                    continue;
                }
                if (character == quote && !escaped) {
                    quote = '\0';
                }
                escaped = false;
            } else if (character == '"' || character == '\'') {
                quote = character;
            } else if (character == '#') {
                contentEnd = i;
                break;
            }
        }

        const std::string content = trim(line.substr(0, contentEnd));
        if (content.empty()) {
            continue;
        }
        if (content.front() == '[') {
            if (content == "[layout]") {
                section = "layout";
            } else if (content == "[[layout.objects]]") {
                section = "layout.objects";
                result.layout.objects.emplace_back();
                objectFields.emplace_back();
            } else {
                section = "other";
            }
            continue;
        }

        const std::size_t assignment = content.find('=');
        if (assignment == std::string::npos) {
            continue;
        }
        const std::string key = trim(content.substr(0, assignment));
        const std::string context = configPath + ":" + std::to_string(lineNumber);
        const std::string value = trim(content.substr(assignment + 1));
        if (section.empty() &&
            (key == "base_model" || key == "face_count" ||
             key == "voronoi_density" || key == "model_scale")) {
            if (key == "base_model") {
                if (foundBaseModel) {
                    throw std::runtime_error(context + ": duplicate base_model attribute");
                }
                if (value.empty() || (value.front() != '"' && value.front() != '\'')) {
                    throw std::runtime_error(context + ": base_model must be a TOML string");
                }
                if (value.front() == '"') {
                    std::istringstream parser(value);
                    parser >> std::quoted(result.baseModel);
                    parser >> std::ws;
                    if (!parser || !parser.eof()) {
                        throw std::runtime_error(context + ": invalid base_model string");
                    }
                } else {
                    const std::size_t closingQuote = value.find('\'', 1);
                    if (closingQuote == std::string::npos ||
                        !trim(value.substr(closingQuote + 1)).empty()) {
                        throw std::runtime_error(context + ": invalid base_model string");
                    }
                    result.baseModel = value.substr(1, closingQuote - 1);
                }
                if (result.baseModel.empty()) {
                    throw std::runtime_error(
                        context + ": base_model filepath must not be empty");
                }
                foundBaseModel = true;
            } else if (key == "model_scale") {
                if (foundModelScale) {
                    throw std::runtime_error(context + ": duplicate model_scale attribute");
                }
                double scale = 0.0;
                std::istringstream parser(value);
                parser >> scale;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": model_scale must be a positive number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(scale) || scale <= 0.0 ||
                    scale > std::numeric_limits<float>::max()) {
                    throw std::runtime_error(
                        context + ": model_scale must be a positive finite number");
                }
                result.modelScale = static_cast<float>(scale);
                foundModelScale = true;
            } else if (key == "face_count") {
                if (foundFaceCount) {
                    throw std::runtime_error(context + ": duplicate face_count attribute");
                }
                const char* begin = value.data();
                const char* end = begin + value.size();
                const auto parsed = std::from_chars(begin, end, result.faceCount);
                if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != end) {
                    throw std::runtime_error(
                        context + ": face_count must be a non-negative integer");
                }
                foundFaceCount = true;
            } else {
                if (foundVoronoiDensity) {
                    throw std::runtime_error(
                        context + ": duplicate voronoi_density attribute");
                }
                std::istringstream parser(value);
                parser >> result.voronoiDensity;
                if (parser.fail()) {
                    throw std::runtime_error(
                        context + ": voronoi_density must be a positive finite number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(result.voronoiDensity) ||
                    result.voronoiDensity <= 0.0) {
                    throw std::runtime_error(
                        context + ": voronoi_density must be a positive finite number");
                }
                foundVoronoiDensity = true;
            }
        } else if (section == "layout") {
            const auto parseLayoutNumber = [&](double& destination, bool& found,
                                               bool allowZero) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                std::istringstream parser(value);
                parser >> destination;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": " + key + " must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(destination) ||
                    (allowZero ? destination < 0.0 : destination <= 0.0)) {
                    throw std::runtime_error(context + ": invalid value for " + key);
                }
                found = true;
            };
            if (key == "object_range") {
                parseLayoutNumber(result.layout.objectRange, foundObjectRange, true);
            } else if (key == "prism_range") {
                parseLayoutNumber(result.layout.prismRange, foundPrismRange, true);
            } else if (key == "attempts_per_area") {
                parseLayoutNumber(result.layout.attemptsPerArea,
                                  foundAttemptsPerArea, true);
            } else if (key == "min_footprint_size") {
                parseLayoutNumber(result.layout.minFootprintSize,
                                  foundMinFootprintSize, false);
            } else if (key == "max_footprint_size") {
                parseLayoutNumber(result.layout.maxFootprintSize,
                                  foundMaxFootprintSize, false);
            } else if (key == "min_height") {
                parseLayoutNumber(result.layout.minHeight, foundMinHeight, false);
            } else if (key == "max_height") {
                parseLayoutNumber(result.layout.maxHeight, foundMaxHeight, false);
            } else if (key == "rotation_mode") {
                if (foundRotationMode) {
                    throw std::runtime_error(context + ": duplicate rotation_mode attribute");
                }
                result.layout.rotationMode = parseRotationMode(value, context);
                foundRotationMode = true;
            } else if (key == "rotation_degrees") {
                if (foundRotationDegrees) {
                    throw std::runtime_error(context + ": duplicate rotation_degrees attribute");
                }
                double degrees = 0.0;
                std::istringstream parser(value);
                parser >> degrees;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": rotation_degrees must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(degrees) ||
                    std::abs(degrees) > std::numeric_limits<float>::max()) {
                    throw std::runtime_error(context + ": invalid rotation_degrees value");
                }
                foundRotationDegrees = true;
                result.layout.constantRotationRadians =
                    glm::radians(static_cast<float>(degrees));
            }
        } else if (section == "layout.objects") {
            LayoutObjectConfig& object = result.layout.objects.back();
            ObjectFields& fields = objectFields.back();
            const auto parseObjectNumber = [&](double& destination, bool& found,
                                               bool positive) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                std::istringstream parser(value);
                parser >> destination;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": " + key + " must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(destination) ||
                    (positive ? destination <= 0.0 : destination < 0.0)) {
                    throw std::runtime_error(context + ": invalid value for " + key);
                }
                found = true;
            };
            if (key == "path") {
                if (fields.path) {
                    throw std::runtime_error(context + ": duplicate path attribute");
                }
                object.path = parseTomlString(value, context, "path");
                if (object.path.empty()) {
                    throw std::runtime_error(context + ": object path must not be empty");
                }
                fields.path = true;
            } else if (key == "weight") {
                parseObjectNumber(object.weight, fields.weight, true);
            } else if (key == "min_scale") {
                parseObjectNumber(object.minScale, fields.minScale, true);
            } else if (key == "max_scale") {
                parseObjectNumber(object.maxScale, fields.maxScale, true);
            } else if (key == "rotation_mode") {
                if (fields.rotationMode) {
                    throw std::runtime_error(context + ": duplicate rotation_mode attribute");
                }
                object.rotationMode = parseRotationMode(value, context);
                fields.rotationMode = true;
            } else {
                throw std::runtime_error(context + ": unknown layout object setting '" + key + "'");
            }
        } else if (section == "other" &&
                   (key == "base_model" || key == "model_scale" ||
                    key == "face_count" ||
                    key == "voronoi_density" || key == "attempts_per_area" ||
                    key == "object_range" || key == "prism_range" ||
                    key == "min_footprint_size" || key == "max_footprint_size" ||
                    key == "min_height" || key == "max_height" ||
                    key == "rotation_mode" || key == "rotation_degrees")) {
            throw std::runtime_error(context + ": " + key + " is in the wrong TOML section");
        } else if (section == "layout.objects" &&
                   (key == "base_model" || key == "model_scale" ||
                    key == "face_count" || key == "voronoi_density" ||
                    key == "attempts_per_area" || key == "min_footprint_size" ||
                    key == "object_range" || key == "prism_range" ||
                    key == "max_footprint_size" || key == "min_height" ||
                    key == "max_height" || key == "rotation_degrees")) {
            throw std::runtime_error(context + ": " + key + " is in the wrong TOML section");
        }
    }

    if (!foundBaseModel) {
        throw std::runtime_error(configPath + ": missing top-level base_model string");
    }
    if (!foundModelScale) {
        throw std::runtime_error(configPath + ": missing top-level model_scale number");
    }
    if (!foundFaceCount) {
        throw std::runtime_error(configPath + ": missing top-level face_count integer");
    }
    if (!foundVoronoiDensity) {
        throw std::runtime_error(configPath + ": missing top-level voronoi_density number");
    }
    if (!foundAttemptsPerArea || !foundMinFootprintSize || !foundMaxFootprintSize ||
        !foundMinHeight || !foundMaxHeight || !foundRotationMode) {
        throw std::runtime_error(configPath +
                                 ": [layout] must define attempts_per_area, "
                                 "min_footprint_size, max_footprint_size, min_height, "
                                 "max_height, and rotation_mode");
    }
    if (result.layout.objectRange > result.layout.prismRange) {
        throw std::runtime_error(
            configPath + ": [layout] object_range cannot exceed prism_range");
    }
    if (result.layout.minFootprintSize > result.layout.maxFootprintSize) {
        throw std::runtime_error(configPath +
                                 ": min_footprint_size cannot exceed max_footprint_size");
    }
    if (result.layout.minHeight > result.layout.maxHeight) {
        throw std::runtime_error(configPath + ": min_height cannot exceed max_height");
    }
    if ((result.layout.rotationMode == RotationMode::Constant ||
         result.layout.rotationMode == RotationMode::QuarterTurn) &&
        !foundRotationDegrees) {
        throw std::runtime_error(
            configPath +
            ": [layout] rotation_mode = \"constant\" or \"quarter_turn\" requires "
            "rotation_degrees");
    }
    for (std::size_t i = 0; i < result.layout.objects.size(); ++i) {
        const LayoutObjectConfig& object = result.layout.objects[i];
        const ObjectFields& fields = objectFields[i];
        if (!fields.path || !fields.weight || !fields.minScale ||
            !fields.maxScale || !fields.rotationMode) {
            throw std::runtime_error(configPath +
                                     ": each [[layout.objects]] entry must define path, "
                                     "weight, min_scale, max_scale, and rotation_mode");
        }
        if (object.minScale > object.maxScale) {
            throw std::runtime_error(configPath +
                                     ": object min_scale cannot exceed max_scale");
        }
        if (object.maxScale > std::numeric_limits<float>::max() * 0.5) {
            throw std::runtime_error(configPath +
                                     ": object max_scale is too large for model coordinates");
        }
        if ((object.rotationMode == RotationMode::Constant ||
             object.rotationMode == RotationMode::QuarterTurn) &&
            !foundRotationDegrees) {
            throw std::runtime_error(
                configPath +
                ": object constant or quarter_turn rotation requires layout rotation_degrees");
        }
    }
    return result;
}

struct Camera {
    glm::vec3 position{2.8f, 2.1f, 3.8f};
    float yaw{-2.206f};
    float pitch{-0.4185f};

    glm::vec3 forward() const
    {
        const float horizontal = std::cos(pitch);
        return glm::normalize(glm::vec3{std::cos(yaw) * horizontal,
                                        std::sin(pitch),
                                        std::sin(yaw) * horizontal});
    }

    glm::vec3 right() const
    {
        return glm::normalize(glm::cross(forward(), glm::vec3{0.0f, 1.0f, 0.0f}));
    }

    void update(GLFWwindow* window, float deltaTime)
    {
        constexpr float moveSpeed = 3.0f;
        constexpr float lookSpeed = 1.8f;
        const float distance = moveSpeed * deltaTime;
        glm::vec3 movement{};
        const glm::vec3 horizontalForward = glm::normalize(glm::vec3{forward().x, 0.0f, forward().z});
        const glm::vec3 horizontalRight = right();

        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) movement = movement + horizontalForward;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) movement = movement - horizontalForward;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) movement = movement + horizontalRight;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) movement = movement - horizontalRight;
        if (glm::dot(movement, movement) > 0.0f) {
            position = position + glm::normalize(movement) * distance;
        }
        if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS) position.y += distance;
        if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) position.y -= distance;

        if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) yaw -= lookSpeed * deltaTime;
        if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) yaw += lookSpeed * deltaTime;
        if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS) pitch += lookSpeed * deltaTime;
        if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS) pitch -= lookSpeed * deltaTime;

        constexpr float pitchLimit = 1.55334f;
        pitch = std::clamp(pitch, -pitchLimit, pitchLimit);
    }
};

struct RenderVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
};

struct SplitMesh {
    std::vector<RenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::size_t objectPlacementCount{};
};

enum class LayoutLod {
    None,
    PrismsOnly,
    Full
};

enum class LayoutJobState {
    Unloaded,
    Generating,
    Ready,
    Cancelled,
    Failed
};

struct DynamicLayout {
    const Polygon* polygon{};
    const Polygon* region{};
    glm::vec3 center{};
    std::atomic<bool> cancelRequested{false};
    std::atomic<LayoutJobState> state{LayoutJobState::Unloaded};
    LayoutLod generatedLod{LayoutLod::None};
    std::thread worker;
    SplitMesh mesh;
    std::vector<Layout::Placement> generatedPrismPlacements;
    std::vector<Layout::Placement> prismPlacements;
    std::exception_ptr failure;
    LayoutLod uploadedLod{LayoutLod::None};
    GLuint vertexArray{};
    GLuint vertexBuffer{};
    GLuint elementBuffer{};
    GLsizei indexCount{};
    bool uploaded{};
    bool hasUploadedLod{};

    ~DynamicLayout()
    {
        cancelRequested.store(true, std::memory_order_relaxed);
        if (worker.joinable()) {
            worker.join();
        }
    }
};

std::vector<std::size_t> allocateRegionCounts(const std::vector<Polygon>& polygons,
                                              std::size_t totalRegionCount)
{
    if (polygons.empty()) {
        return {};
    }
    if (totalRegionCount < polygons.size()) {
        throw std::runtime_error("Voronoi region budget must cover every polygon");
    }

    std::vector<std::size_t> counts(polygons.size(), 1);
    std::size_t remaining = totalRegionCount - polygons.size();
    if (remaining == 0) {
        return counts;
    }

    double totalArea = 0.0;
    for (const Polygon& polygon : polygons) {
        totalArea += polygon.area();
    }
    if (totalArea <= 0.0) {
        const std::size_t base = remaining / polygons.size();
        const std::size_t extra = remaining % polygons.size();
        for (std::size_t i = 0; i < counts.size(); ++i) {
            counts[i] += base + (i < extra ? 1 : 0);
        }
        return counts;
    }

    struct Remainder {
        std::size_t index;
        double fractionalPart;
    };
    std::vector<Remainder> remainders;
    remainders.reserve(polygons.size());
    std::size_t assigned = 0;
    for (std::size_t i = 0; i < polygons.size(); ++i) {
        const double exactShare = static_cast<double>(remaining) *
                                  polygons[i].area() / totalArea;
        const auto wholeShare = static_cast<std::size_t>(std::floor(exactShare));
        counts[i] += wholeShare;
        assigned += wholeShare;
        remainders.push_back({i, exactShare - static_cast<double>(wholeShare)});
    }
    std::stable_sort(remainders.begin(), remainders.end(),
                     [](const Remainder& a, const Remainder& b) {
                         return a.fractionalPart > b.fractionalPart;
                     });
    const std::size_t unassigned = remaining - assigned;
    for (std::size_t i = 0; i < unassigned; ++i) {
        ++counts[remainders[i].index];
    }
    return counts;
}

std::size_t scaleRegionBudget(std::size_t baseRegionCount,
                              double density,
                              std::size_t polygonCount)
{
    const long double scaledCount = std::round(
        static_cast<long double>(baseRegionCount) * density);
    if (!std::isfinite(scaledCount) ||
        scaledCount >= static_cast<long double>(std::numeric_limits<std::size_t>::max())) {
        throw std::runtime_error("voronoi_density produces too many regions");
    }
    return std::max(static_cast<std::size_t>(scaledCount), polygonCount);
}

glm::vec3 polygonColor(std::size_t index)
{
    constexpr double goldenRatioConjugate = 0.6180339887498948482;
    const double hue = std::fmod(static_cast<double>(index) * goldenRatioConjugate, 1.0);
    const double saturation = 0.72;
    const double value = 0.95;
    const double chroma = value * saturation;
    const double hueSector = hue * 6.0;
    const double x = chroma * (1.0 - std::abs(std::fmod(hueSector, 2.0) - 1.0));
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    if (hueSector < 1.0) {
        red = chroma;
        green = x;
    } else if (hueSector < 2.0) {
        red = x;
        green = chroma;
    } else if (hueSector < 3.0) {
        green = chroma;
        blue = x;
    } else if (hueSector < 4.0) {
        green = x;
        blue = chroma;
    } else if (hueSector < 5.0) {
        red = x;
        blue = chroma;
    } else {
        red = chroma;
        blue = x;
    }
    const double match = value - chroma;
    return {static_cast<float>(red + match),
            static_cast<float>(green + match),
            static_cast<float>(blue + match)};
}

std::vector<Polygon> buildVoronoiRegions(const std::vector<Polygon>& polygons,
                                         const std::vector<std::size_t>& regionCounts)
{
    std::vector<Polygon> regions;
    for (std::size_t polygonIndex = 0; polygonIndex < polygons.size(); ++polygonIndex) {
        std::vector<Polygon> splitRegions =
            polygons[polygonIndex].splitVoronoi(regionCounts[polygonIndex]);
        regions.insert(regions.end(),
                       std::make_move_iterator(splitRegions.begin()),
                       std::make_move_iterator(splitRegions.end()));
    }
    return regions;
}

SplitMesh buildSplitMesh(const std::vector<Polygon>& regions)
{
    SplitMesh mesh;
    std::size_t colorIndex = 0;
    for (const Polygon& region : regions) {
        const auto& points = region.exteriorPoints();
        if (points.size() < 3) {
            continue;
        }
        const std::size_t maxVertexCount =
            std::numeric_limits<std::uint32_t>::max();
        if (mesh.vertices.size() > maxVertexCount ||
            points.size() > maxVertexCount - mesh.vertices.size()) {
            throw std::runtime_error("Voronoi mesh has too many vertices");
        }
        const glm::vec3 color = polygonColor(colorIndex++);
        const std::uint32_t firstVertex = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& point : points) {
            mesh.vertices.push_back({point, region.normal(), color});
        }
        for (std::size_t point = 1; point + 1 < points.size(); ++point) {
            mesh.indices.push_back(firstVertex);
            mesh.indices.push_back(firstVertex + static_cast<std::uint32_t>(point));
            mesh.indices.push_back(firstVertex + static_cast<std::uint32_t>(point + 1));
        }
    }
    return mesh;
}

glm::vec3 layoutBasisU(const glm::vec3& normal)
{
    const glm::vec3 axes[] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}
    };
    const glm::vec3 referenceAxis = *std::min_element(
        std::begin(axes), std::end(axes),
        [&](const glm::vec3& a, const glm::vec3& b) {
            return std::abs(glm::dot(normal, a)) < std::abs(glm::dot(normal, b));
        });
    const glm::vec3 basis = referenceAxis - normal * glm::dot(referenceAxis, normal);
    if (glm::length(basis) <= std::numeric_limits<float>::epsilon()) {
        throw std::runtime_error("could not construct layout orientation basis");
    }
    return glm::normalize(basis);
}

SplitMesh buildRegionLayoutMesh(const Polygon& polygon,
                                const Polygon& region,
                                const LayoutConfig& config,
                                const std::vector<LayoutObjectModel>& objectModels,
                                bool includeObjects,
                                const std::vector<Layout::Placement>* initialPrisms,
                                std::vector<Layout::Placement>& prismPlacements,
                                const std::atomic<bool>& cancelRequested)
{
    SplitMesh mesh;
    if (cancelRequested.load(std::memory_order_relaxed)) {
        return mesh;
    }

    const auto& boundary = region.exteriorPoints();
    if (boundary.size() < 3) {
        return mesh;
    }

    const glm::vec3 polygonNormal = glm::normalize(polygon.normal());
    const glm::vec3 referenceBasisU = layoutBasisU(polygonNormal);
    std::uniform_real_distribution<float> rotationDistribution(
        0.0f, 2.0f * 3.14159265358979323846f);
    std::mt19937_64 rotationGenerator(polygon.positionSeed());
    const float objectLayoutRotation = rotationDistribution(rotationGenerator);
    const float layoutRotation = config.rotationMode == RotationMode::Layout
        ? objectLayoutRotation : config.constantRotationRadians;

    glm::vec3 origin{};
    for (const glm::vec3& point : boundary) {
        origin += point;
    }
    origin /= static_cast<float>(boundary.size());

    const glm::vec3 normal = glm::normalize(region.normal());
    const glm::vec3 basisU = glm::normalize(
        referenceBasisU - normal * glm::dot(referenceBasisU, normal));
    const glm::vec3 basisV = glm::normalize(glm::cross(normal, basisU));

    const Layout layout(region, config, referenceBasisU, layoutRotation,
                        objectLayoutRotation, objectModels, includeObjects,
                        initialPrisms,
                        cancelRequested);
    if (cancelRequested.load(std::memory_order_relaxed)) {
        return mesh;
    }
    mesh.objectPlacementCount = layout.objectPlacementCount();
    if (initialPrisms == nullptr) {
        for (const Layout::Placement& placement : layout.placements()) {
            if (std::holds_alternative<Obj>(std::get<2>(placement))) {
                prismPlacements.push_back(placement);
            }
        }
    } else {
        prismPlacements = *initialPrisms;
    }
    for (const Layout::Placement& placement : layout.placements()) {
        if (cancelRequested.load(std::memory_order_relaxed)) {
            return {};
        }
        const glm::vec3& offset = std::get<0>(placement);
        const float rotation = std::get<1>(placement);
        const Layout::PlacementObject& placementObject = std::get<2>(placement);
        const Obj* object = nullptr;
        double objectScale = 1.0;
        float objectMinimumY = 0.0f;
        if (const Obj* generatedObject = std::get_if<Obj>(&placementObject)) {
            object = generatedObject;
        } else {
            const Layout::ObjectInstance& instance =
                std::get<Layout::ObjectInstance>(placementObject);
            object = instance.model;
            objectScale = instance.scale;
            objectMinimumY = instance.minimumY;
        }
        const glm::mat3 rotationMatrix =
            glm::mat3(glm::rotate(glm::mat4{1.0f}, -rotation,
                                  glm::vec3{0.0f, 1.0f, 0.0f}));
        const glm::vec3 center = origin + offset;
        const std::uint32_t firstVertex =
            static_cast<std::uint32_t>(mesh.vertices.size());

        if (object->vertices().size() >
            std::numeric_limits<std::uint32_t>::max() - mesh.vertices.size()) {
            throw std::runtime_error("Layout mesh has too many vertices");
        }
        for (const Obj::Vertex& vertex : object->vertices()) {
            if (cancelRequested.load(std::memory_order_relaxed)) {
                return {};
            }
            const glm::vec3 localPosition{
                static_cast<float>(vertex.position[0] * objectScale),
                static_cast<float>((vertex.position[1] - objectMinimumY) * objectScale),
                static_cast<float>(vertex.position[2] * objectScale)
            };
            const glm::vec3 localNormal{vertex.normal[0], vertex.normal[1],
                                        vertex.normal[2]};
            const glm::vec3 rotatedPosition = rotationMatrix * localPosition;
            const glm::vec3 rotatedNormal = rotationMatrix * localNormal;
            const glm::vec3 worldPosition = center +
                basisU * rotatedPosition.x + basisV * rotatedPosition.z +
                normal * rotatedPosition.y;
            const glm::vec3 worldNormal = glm::normalize(
                basisU * rotatedNormal.x + basisV * rotatedNormal.z +
                normal * rotatedNormal.y);
            mesh.vertices.push_back({worldPosition, worldNormal,
                                     glm::vec3{0.72f, 0.48f, 0.28f}});
        }
        for (const Obj::Triangle& triangle : object->triangles()) {
            for (std::uint32_t index : triangle) {
                if (index > std::numeric_limits<std::uint32_t>::max() - firstVertex) {
                    throw std::runtime_error("Layout mesh has too many indices");
                }
                mesh.indices.push_back(firstVertex + index);
            }
        }
    }
    return mesh;
}

GLuint compileShader(GLenum type, const char* source)
{
    const GLuint shader = gl.CreateShader(type);
    gl.ShaderSource(shader, 1, &source, nullptr);
    gl.CompileShader(shader);

    GLint success = GL_FALSE;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success == GL_FALSE) {
        GLint length = 0;
        gl.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string message(static_cast<std::size_t>(std::max(length, 1)), '\0');
        gl.GetShaderInfoLog(shader, length, nullptr, message.data());
        gl.DeleteShader(shader);
        throw std::runtime_error("shader compilation failed:\n" + message);
    }
    return shader;
}

std::string loadTextFile(const std::string& path)
{
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("could not open shader file: " + path);
    }
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

GLuint createProgram(const std::string& vertexPath, const std::string& fragmentPath)
{
    const std::string vertexSource = loadTextFile(vertexPath);
    const std::string fragmentSource = loadTextFile(fragmentPath);
    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, vertexSource.c_str());
    const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentSource.c_str());
    const GLuint program = gl.CreateProgram();
    gl.AttachShader(program, vertexShader);
    gl.AttachShader(program, fragmentShader);
    gl.LinkProgram(program);
    gl.DeleteShader(vertexShader);
    gl.DeleteShader(fragmentShader);

    GLint success = GL_FALSE;
    gl.GetProgramiv(program, GL_LINK_STATUS, &success);
    if (success == GL_FALSE) {
        GLint length = 0;
        gl.GetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::string message(static_cast<std::size_t>(std::max(length, 1)), '\0');
        gl.GetProgramInfoLog(program, length, nullptr, message.data());
        gl.DeleteProgram(program);
        throw std::runtime_error("shader program linking failed:\n" + message);
    }
    return program;
}

void framebufferSizeCallback(GLFWwindow*, int width, int height)
{
    gl.Viewport(0, 0, width, height);
}

} // namespace

int main(int argc, char** argv)
{
    try {
        if (argc != 2) {
            std::cerr << "Usage: " << argv[0] << " <config.toml>\n";
            return 2;
        }
        const Config config = readConfig(argv[1]);
        const std::filesystem::path configPath(argv[1]);
        const std::filesystem::path configuredModelPath(config.baseModel);
        const std::filesystem::path objPath = configuredModelPath.is_absolute()
            ? configuredModelPath
            : configPath.parent_path() / configuredModelPath;
        const std::string modelPath = objPath.lexically_normal().string();
        const Obj obj(modelPath, config.modelScale);
        std::vector<LayoutObjectModel> layoutObjectModels;
        layoutObjectModels.reserve(config.layout.objects.size());
        for (const LayoutObjectConfig& objectConfig : config.layout.objects) {
            const std::filesystem::path objectPath(objectConfig.path);
            const std::filesystem::path resolvedObjectPath = objectPath.is_absolute()
                ? objectPath
                : configPath.parent_path() / objectPath;
            layoutObjectModels.emplace_back(resolvedObjectPath.lexically_normal().string());
        }
        const std::vector<Polygon> polygons = obj.polygons();
        if (config.faceCount > polygons.size()) {
            throw std::runtime_error("face_count (" + std::to_string(config.faceCount) +
                                     ") exceeds the model polygon count (" +
                                     std::to_string(polygons.size()) + ")");
        }
        const auto& vertices = obj.vertices();
        const auto& triangles = obj.triangles();
        const std::size_t regionBudget =
            scaleRegionBudget(triangles.size(), config.voronoiDensity, polygons.size());
        const std::vector<std::size_t> regionCounts =
            allocateRegionCounts(polygons, regionBudget);
        const std::vector<Polygon> regions = buildVoronoiRegions(polygons, regionCounts);
        const SplitMesh splitMesh = buildSplitMesh(regions);
        std::vector<std::unique_ptr<DynamicLayout>> dynamicLayouts;
        std::size_t firstRegion = 0;
        for (std::size_t faceIndex = 0;
             faceIndex < config.faceCount;
             ++faceIndex) {
            for (std::size_t regionIndex = firstRegion;
                 regionIndex < firstRegion + regionCounts[faceIndex];
                 ++regionIndex) {
                auto layout = std::make_unique<DynamicLayout>();
                layout->polygon = &polygons[faceIndex];
                layout->region = &regions[regionIndex];
                const auto& boundary = layout->region->exteriorPoints();
                for (const glm::vec3& point : boundary) {
                    layout->center += point;
                }
                if (!boundary.empty()) {
                    layout->center /= static_cast<float>(boundary.size());
                }
                dynamicLayouts.push_back(std::move(layout));
            }
            firstRegion += regionCounts[faceIndex];
        }
        std::cout << "Detected " << polygons.size() << " polygons in " << modelPath << ":\n";
        for (std::size_t i = 0; i < polygons.size(); ++i) {
            const Polygon& polygon = polygons[i];
            std::cout << "Polygon " << i << " (normal "
                      << polygon.normal().x << ", " << polygon.normal().y << ", "
                      << polygon.normal().z << ", " << polygon.triangleCount()
                      << " triangles, area " << polygon.area() << "):\n";
            for (const auto& point : polygon.exteriorPoints()) {
                std::cout << "  (" << point.x << ", " << point.y << ", "
                          << point.z << ")\n";
            }
        }
        if (triangles.size() >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) / 3) {
            throw std::runtime_error("OBJ has too many vertices for a single draw call");
        }
        if (splitMesh.indices.size() >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            throw std::runtime_error("Voronoi mesh has too many indices for a single draw call");
        }
        if (glfwInit() != GLFW_TRUE) {
            throw std::runtime_error("GLFW initialization failed");
        }
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);

        GLFWwindow* window = glfwCreateWindow(1000, 720, "OBJ Phong Renderer", nullptr, nullptr);
        if (window == nullptr) {
            glfwTerminate();
            throw std::runtime_error("could not create an OpenGL 3.3 window");
        }
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1);

        if (!gl.Load()) {
            glfwDestroyWindow(window);
            glfwTerminate();
            throw std::runtime_error("could not load required OpenGL 3.3 functions");
        }
        glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
        gl.Enable(GL_DEPTH_TEST);

        const GLuint program = createProgram("shaders/vertex.glsl",
                                             "shaders/fragment.glsl");
        auto createMesh = [](const std::vector<RenderVertex>& meshVertices,
                             const std::vector<std::uint32_t>& meshIndices,
                             GLuint& vertexArray,
                             GLuint& vertexBuffer,
                             GLuint& elementBuffer) {
            gl.GenVertexArrays(1, &vertexArray);
            gl.GenBuffers(1, &vertexBuffer);
            gl.GenBuffers(1, &elementBuffer);
            gl.BindVertexArray(vertexArray);
            gl.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
            gl.BufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(meshVertices.size() * sizeof(RenderVertex)),
                          meshVertices.data(), GL_STATIC_DRAW);
            gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex),
                                   reinterpret_cast<void*>(offsetof(RenderVertex, position)));
            gl.EnableVertexAttribArray(0);
            gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex),
                                   reinterpret_cast<void*>(offsetof(RenderVertex, normal)));
            gl.EnableVertexAttribArray(1);
            gl.VertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex),
                                   reinterpret_cast<void*>(offsetof(RenderVertex, color)));
            gl.EnableVertexAttribArray(2);
            gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, elementBuffer);
            gl.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(meshIndices.size() * sizeof(std::uint32_t)),
                          meshIndices.data(), GL_STATIC_DRAW);
        };

        std::vector<RenderVertex> modelVertices;
        modelVertices.reserve(vertices.size());
        for (const Obj::Vertex& vertex : vertices) {
            modelVertices.push_back({glm::vec3{vertex.position[0], vertex.position[1], vertex.position[2]},
                                     glm::vec3{vertex.normal[0], vertex.normal[1], vertex.normal[2]},
                                     glm::vec3{1.0f, 1.0f, 1.0f}});
        }
        std::vector<std::uint32_t> modelIndices;
        modelIndices.reserve(triangles.size() * 3);
        for (const Obj::Triangle& triangle : triangles) {
            modelIndices.insert(modelIndices.end(), triangle.begin(), triangle.end());
        }

        GLuint modelVertexArray = 0;
        GLuint modelVertexBuffer = 0;
        GLuint modelElementBuffer = 0;
        createMesh(modelVertices, modelIndices, modelVertexArray, modelVertexBuffer,
                   modelElementBuffer);
        GLuint splitVertexArray = 0;
        GLuint splitVertexBuffer = 0;
        GLuint splitElementBuffer = 0;
        createMesh(splitMesh.vertices, splitMesh.indices, splitVertexArray, splitVertexBuffer,
                   splitElementBuffer);
        const GLint modelLocation = gl.GetUniformLocation(program, "uModel");
        const GLint viewLocation = gl.GetUniformLocation(program, "uView");
        const GLint projectionLocation = gl.GetUniformLocation(program, "uProjection");
        const GLint lightLocation = gl.GetUniformLocation(program, "uLightDirection");
        const GLint cameraLocation = gl.GetUniformLocation(program, "uViewPosition");
        const GLint polygonColorsLocation = gl.GetUniformLocation(program, "uUsePolygonColors");
        const glm::mat4 model{1.0f};
        Camera camera;
        int framebufferWidth = 1000;
        int framebufferHeight = 720;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        gl.Viewport(0, 0, framebufferWidth, framebufferHeight);
        double previousFrameTime = glfwGetTime();
        bool splitViewEnabled = false;
        bool vKeyWasPressed = false;
        bool layoutsEnabled = true;
        bool lKeyWasPressed = false;
        const auto releaseLayoutGpu = [](DynamicLayout& layout) {
            if (!layout.uploaded) {
                return;
            }
            gl.DeleteBuffers(1, &layout.elementBuffer);
            gl.DeleteBuffers(1, &layout.vertexBuffer);
            gl.DeleteVertexArrays(1, &layout.vertexArray);
            layout.elementBuffer = 0;
            layout.vertexBuffer = 0;
            layout.vertexArray = 0;
            layout.indexCount = 0;
            layout.uploaded = false;
            layout.hasUploadedLod = false;
        };
        const auto startLayoutWorker = [&](DynamicLayout& layout, LayoutLod lod) {
            layout.cancelRequested.store(false, std::memory_order_relaxed);
            layout.generatedLod = lod;
            layout.failure = nullptr;
            layout.state.store(LayoutJobState::Generating, std::memory_order_release);
            try {
                DynamicLayout* const layoutState = &layout;
                const std::vector<Layout::Placement>* const initialPrisms =
                    !layout.prismPlacements.empty() ? &layout.prismPlacements : nullptr;
                layout.worker = std::thread(
                    [layoutState, &config, &layoutObjectModels, lod, initialPrisms] {
                    try {
                        layoutState->generatedPrismPlacements.clear();
                        layoutState->mesh = buildRegionLayoutMesh(
                            *layoutState->polygon, *layoutState->region, config.layout,
                            layoutObjectModels, lod == LayoutLod::Full,
                            initialPrisms,
                            layoutState->generatedPrismPlacements,
                            layoutState->cancelRequested);
                        layoutState->state.store(
                            layoutState->cancelRequested.load(std::memory_order_relaxed)
                                ? LayoutJobState::Cancelled
                                : LayoutJobState::Ready,
                            std::memory_order_release);
                    } catch (...) {
                        layoutState->failure = std::current_exception();
                        layoutState->state.store(LayoutJobState::Failed,
                                                 std::memory_order_release);
                    }
                });
            } catch (...) {
                layout.state.store(LayoutJobState::Unloaded, std::memory_order_release);
                throw;
            }
        };

        std::cout << "Loaded " << triangles.size() << " triangles from " << modelPath
                  << " and generated " << splitMesh.indices.size() / 3
                  << " Voronoi triangles. Layouts are generated on demand within "
                  << config.layout.objectRange << " units (objects) and "
                  << config.layout.prismRange << " units (prisms). WASD move, "
                     "Space/Shift rise/descend, arrows look, "
                     "V toggles colored Voronoi view, L toggles region layouts, Escape quits.\n";
        while (glfwWindowShouldClose(window) == GLFW_FALSE) {
            if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            glfwPollEvents();
            const double currentFrameTime = glfwGetTime();
            const float deltaTime = static_cast<float>(
                std::min(currentFrameTime - previousFrameTime, 0.1));
            previousFrameTime = currentFrameTime;
            camera.update(window, deltaTime);
            const bool vKeyIsPressed = glfwGetKey(window, GLFW_KEY_V) == GLFW_PRESS;
            if (vKeyIsPressed && !vKeyWasPressed) {
                splitViewEnabled = !splitViewEnabled;
                std::cout << (splitViewEnabled ? "Voronoi color view enabled\n"
                                               : "Phong model view enabled\n");
            }
            vKeyWasPressed = vKeyIsPressed;
            const bool lKeyIsPressed = glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS;
            if (lKeyIsPressed && !lKeyWasPressed) {
                layoutsEnabled = !layoutsEnabled;
                std::cout << (layoutsEnabled ? "Voronoi region layouts enabled\n"
                                             : "Voronoi region layouts disabled\n");
            }
            lKeyWasPressed = lKeyIsPressed;

            const unsigned int reportedConcurrency = std::thread::hardware_concurrency();
            const std::size_t maxConcurrentLayouts =
                std::min<std::size_t>(
                    8, std::max<std::size_t>(1, reportedConcurrency));
            std::size_t activeLayoutWorkers = 0;
            for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                if (layout->state.load(std::memory_order_acquire) ==
                    LayoutJobState::Generating) {
                    ++activeLayoutWorkers;
                }
            }

            for (const std::unique_ptr<DynamicLayout>& layoutPointer : dynamicLayouts) {
                DynamicLayout& layout = *layoutPointer;
                const float distance = glm::distance(camera.position, layout.center);
                const LayoutLod desiredLod = !layoutsEnabled
                    ? LayoutLod::None
                    : distance <= config.layout.objectRange
                        ? LayoutLod::Full
                        : distance <= config.layout.prismRange
                            ? LayoutLod::PrismsOnly
                            : LayoutLod::None;

                LayoutJobState state = layout.state.load(std::memory_order_acquire);
                if (state != LayoutJobState::Generating && layout.worker.joinable()) {
                    layout.worker.join();
                }
                if (state == LayoutJobState::Generating) {
                    layout.cancelRequested.store(
                        desiredLod != layout.generatedLod,
                        std::memory_order_relaxed);
                    continue;
                }
                if (state == LayoutJobState::Failed) {
                    try {
                        std::rethrow_exception(layout.failure);
                    } catch (const std::exception& error) {
                        throw std::runtime_error(
                            std::string("layout generation failed: ") + error.what());
                    } catch (...) {
                        throw std::runtime_error(
                            "layout generation failed with an unknown exception");
                    }
                }
                if (state == LayoutJobState::Cancelled) {
                    layout.mesh = SplitMesh{};
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    state = LayoutJobState::Unloaded;
                }
                if (desiredLod == LayoutLod::None) {
                    releaseLayoutGpu(layout);
                    layout.mesh = SplitMesh{};
                    layout.prismPlacements.clear();
                    layout.generatedPrismPlacements.clear();
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    continue;
                }
                if (state == LayoutJobState::Ready &&
                    layout.generatedLod != desiredLod) {
                    layout.mesh = SplitMesh{};
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    state = LayoutJobState::Unloaded;
                }
                if (state == LayoutJobState::Unloaded) {
                    if (activeLayoutWorkers < maxConcurrentLayouts) {
                        startLayoutWorker(layout, desiredLod);
                        ++activeLayoutWorkers;
                        continue;
                    }
                }
                if (state == LayoutJobState::Ready &&
                    (!layout.hasUploadedLod ||
                     layout.uploadedLod != layout.generatedLod)) {
                    if (layout.mesh.indices.size() >
                        static_cast<std::size_t>(
                            std::numeric_limits<GLsizei>::max())) {
                        throw std::runtime_error(
                            "Generated layout has too many indices for a draw call");
                    }
                    if (!layout.generatedPrismPlacements.empty()) {
                        layout.prismPlacements =
                            std::move(layout.generatedPrismPlacements);
                    }
                    GLuint newVertexArray = 0;
                    GLuint newVertexBuffer = 0;
                    GLuint newElementBuffer = 0;
                    if (!layout.mesh.indices.empty()) {
                        createMesh(layout.mesh.vertices, layout.mesh.indices,
                                   newVertexArray, newVertexBuffer, newElementBuffer);
                    }
                    if (layout.uploaded) {
                        releaseLayoutGpu(layout);
                    }
                    layout.vertexArray = newVertexArray;
                    layout.vertexBuffer = newVertexBuffer;
                    layout.elementBuffer = newElementBuffer;
                    layout.indexCount = static_cast<GLsizei>(layout.mesh.indices.size());
                    layout.mesh = SplitMesh{};
                    layout.uploaded = layout.indexCount > 0;
                    layout.uploadedLod = layout.generatedLod;
                    layout.hasUploadedLod = true;
                }
            }

            gl.ClearColor(0.08f, 0.10f, 0.14f, 1.0f);
            gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            gl.UseProgram(program);
            glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
            const glm::mat4 projection = glm::perspective(
                glm::radians(45.0f),
                static_cast<float>(std::max(framebufferWidth, 1)) /
                    static_cast<float>(std::max(framebufferHeight, 1)),
                0.1f, 100.0f);
            const glm::mat4 view = glm::lookAt(camera.position,
                                               camera.position + camera.forward(),
                                               glm::vec3{0.0f, 1.0f, 0.0f});
            gl.UniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(model));
            gl.UniformMatrix4fv(viewLocation, 1, GL_FALSE, glm::value_ptr(view));
            gl.UniformMatrix4fv(projectionLocation, 1, GL_FALSE,
                                glm::value_ptr(projection));
            gl.Uniform3f(lightLocation, -0.5f, -1.0f, -0.4f);
            gl.Uniform3f(cameraLocation, camera.position.x, camera.position.y,
                         camera.position.z);
            gl.Uniform1i(polygonColorsLocation, splitViewEnabled ? 1 : 0);
            gl.BindVertexArray(splitViewEnabled ? splitVertexArray : modelVertexArray);
            gl.DrawElements(GL_TRIANGLES,
                            static_cast<GLsizei>(splitViewEnabled
                                ? splitMesh.indices.size()
                                : modelIndices.size()),
                            GL_UNSIGNED_INT, nullptr);
            if (layoutsEnabled) {
                for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                    if (layout->uploaded && layout->indexCount > 0) {
                        gl.BindVertexArray(layout->vertexArray);
                        gl.DrawElements(GL_TRIANGLES, layout->indexCount,
                                        GL_UNSIGNED_INT, nullptr);
                    }
                }
            }
            glfwSwapBuffers(window);
        }

        for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
            layout->cancelRequested.store(true, std::memory_order_relaxed);
        }
        for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
            if (layout->worker.joinable()) {
                layout->worker.join();
            }
            releaseLayoutGpu(*layout);
        }
        gl.DeleteBuffers(1, &modelElementBuffer);
        gl.DeleteBuffers(1, &modelVertexBuffer);
        gl.DeleteVertexArrays(1, &modelVertexArray);
        gl.DeleteBuffers(1, &splitElementBuffer);
        gl.DeleteBuffers(1, &splitVertexBuffer);
        gl.DeleteVertexArrays(1, &splitVertexArray);
        gl.DeleteProgram(program);
        glfwDestroyWindow(window);
        glfwTerminate();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
