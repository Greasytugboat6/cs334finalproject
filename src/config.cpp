#include "config.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace {

// Removes whitespace surrounding a configuration value.
std::string trim(const std::string& value)
{
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

// Parses a TOML string value and validates that the complete value is quoted.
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

// Converts a TOML rotation-mode name into the corresponding enum value.
RotationMode parseRotationMode(const std::string& value, const std::string& context)
{
    const std::string mode = parseTomlString(value, context, "rotation_mode");
    if (mode == "individual" || mode == "independent") {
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
        context +
        ": rotation_mode must be individual, independent, quarter_turn, layout, or constant");
}

// Parses a bracketed, comma-separated array of finite numeric values.
std::vector<double> parseNumberArray(const std::string& value,
                                     const std::string& context,
                                     const std::string& key)
{
    if (value.size() < 2 || value.front() != '[' || value.back() != ']') {
        throw std::runtime_error(context + ": " + key + " must be an array");
    }
    std::vector<double> values;
    std::istringstream parser(value.substr(1, value.size() - 2));
    std::string item;
    while (std::getline(parser, item, ',')) {
        item = trim(item);
        if (item.empty()) {
            if (values.empty() && parser.eof()) {
                return values;
            }
            throw std::runtime_error(context + ": invalid " + key + " array");
        }
        std::istringstream numberParser(item);
        double number = 0.0;
        numberParser >> number;
        if (numberParser.fail()) {
            throw std::runtime_error(context + ": invalid number in " + key + " array");
        }
        numberParser >> std::ws;
        if (!numberParser.eof() || !std::isfinite(number)) {
            throw std::runtime_error(context + ": invalid number in " + key + " array");
        }
        values.push_back(number);
    }
    return values;
}

// Builds material choices after validating indices and positive weights.
std::vector<MaterialChoice> makeMaterialChoices(const std::vector<double>& indices,
                                                const std::vector<double>& weights,
                                                const std::string& context,
                                                const std::string& key)
{
    if (indices.empty() || indices.size() != weights.size()) {
        throw std::runtime_error(context + ": " + key +
                                 " index and weight arrays must be non-empty and equal length");
    }
    std::vector<MaterialChoice> choices;
    choices.reserve(indices.size());
    bool hasPositiveWeight = false;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (indices[i] < 0.0 ||
            indices[i] >= static_cast<double>(std::numeric_limits<std::size_t>::max()) ||
            std::floor(indices[i]) != indices[i]) {
            throw std::runtime_error(context + ": " + key + " indices must be integers");
        }
        if (weights[i] < 0.0) {
            throw std::runtime_error(context + ": " + key + " weights cannot be negative");
        }
        hasPositiveWeight = hasPositiveWeight || weights[i] > 0.0;
        choices.push_back({static_cast<std::size_t>(indices[i]), weights[i]});
    }
    if (!hasPositiveWeight) {
        throw std::runtime_error(context + ": " + key + " needs a positive weight");
    }
    return choices;
}

// Parses an #RRGGBB color string into normalized RGB components.
glm::vec3 parseHexColor(const std::string& value, const std::string& context)
{
    const std::string color = parseTomlString(value, context, "color");
    if (color.size() != 7 || color.front() != '#') {
        throw std::runtime_error(context + ": color must use #RRGGBB format");
    }
    // Decodes one two-digit hexadecimal channel from the color string.
    const auto parseChannel = [&](std::size_t offset) {
        unsigned int channel = 0;
        const char* begin = color.data() + offset;
        const char* end = begin + 2;
        const auto parsed = std::from_chars(begin, end, channel, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != end) {
            throw std::runtime_error(context + ": color must use #RRGGBB format");
        }
        return static_cast<float>(channel) / 255.0f;
    };
    return {parseChannel(1), parseChannel(3), parseChannel(5)};
}

}

// Reads and validates all configuration sections from a TOML file.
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
    bool foundBaseMaterial = false;
    bool foundPrismMaterialIndices = false;
    bool foundPrismMaterialWeights = false;
    std::vector<double> prismMaterialIndices;
    std::vector<double> prismMaterialWeights;
    struct MaterialFields {
        bool color{};
        bool ambient{};
        bool diffuse{};
        bool specular{};
        bool shininess{};
    };
    std::vector<MaterialFields> materialFields;
    struct ObjectFields {
        bool path{};
        bool weight{};
        bool minScale{};
        bool maxScale{};
        bool rotationMode{};
        bool materialIndices{};
        bool materialWeights{};
        std::vector<double> materialIndexValues;
        std::vector<double> materialWeightValues;
    };
    struct BoundaryObjectFields {
        bool path{};
        bool minScale{};
        bool maxScale{};
        bool stretchToFit{};
        bool includeExternal{};
        bool materialIndices{};
        bool materialWeights{};
        std::vector<double> materialIndexValues;
        std::vector<double> materialWeightValues;
    } boundaryObjectFields;
    struct VertexObjectFields {
        bool path{};
        bool minScale{};
        bool maxScale{};
        bool includeExternal{};
        bool rotationMode{};
        bool rotationDegrees{};
        bool materialIndices{};
        bool materialWeights{};
        std::vector<double> materialIndexValues;
        std::vector<double> materialWeightValues;
    } vertexObjectFields;
    std::vector<ObjectFields> objectFields;
    // Parse TOML sections and assignments while tracking duplicate and required fields.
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
            } else if (content == "[layout.boundary_object]") {
                if (result.layout.boundaryObject) {
                    throw std::runtime_error(configPath + ":" +
                                             std::to_string(lineNumber) +
                                             ": duplicate [layout.boundary_object] section");
                }
                section = "layout.boundary_object";
                result.layout.boundaryObject.emplace();
            } else if (content == "[layout.vertex_object]") {
                if (result.layout.vertexObject) {
                    throw std::runtime_error(configPath + ":" +
                                             std::to_string(lineNumber) +
                                             ": duplicate [layout.vertex_object] section");
                }
                section = "layout.vertex_object";
                result.layout.vertexObject.emplace();
            } else if (content == "[[materials]]") {
                section = "materials";
                result.materials.emplace_back();
                materialFields.emplace_back();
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
        // Parse top-level model, density, and material settings.
        if (section.empty() &&
            (key == "base_model" || key == "base_material" || key == "face_count" ||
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
            } else if (key == "base_material") {
                if (foundBaseMaterial) {
                    throw std::runtime_error(context + ": duplicate base_material attribute");
                }
                const char* begin = value.data();
                const char* end = begin + value.size();
                const auto parsed = std::from_chars(begin, end, result.baseMaterial);
                if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != end) {
                    throw std::runtime_error(context + ": base_material must be a non-negative integer");
                }
                foundBaseMaterial = true;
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
            // Parse general layout ranges, rotation, and prism materials.
            // Parses and validates a numeric layout setting.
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
            } else if (key == "prism_material_indices") {
                if (foundPrismMaterialIndices) {
                    throw std::runtime_error(context +
                                             ": duplicate prism_material_indices attribute");
                }
                prismMaterialIndices = parseNumberArray(value, context, key);
                foundPrismMaterialIndices = true;
            } else if (key == "prism_material_weights") {
                if (foundPrismMaterialWeights) {
                    throw std::runtime_error(context +
                                             ": duplicate prism_material_weights attribute");
                }
                prismMaterialWeights = parseNumberArray(value, context, key);
                foundPrismMaterialWeights = true;
            }
        } else if (section == "layout.objects") {
            // Parse one layout-object entry and its weighted materials.
            LayoutObjectConfig& object = result.layout.objects.back();
            ObjectFields& fields = objectFields.back();
            // Parses and validates a numeric layout-object setting.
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
            } else if (key == "material_indices") {
                if (fields.materialIndices) {
                    throw std::runtime_error(context + ": duplicate material_indices attribute");
                }
                fields.materialIndexValues = parseNumberArray(value, context, key);
                fields.materialIndices = true;
            } else if (key == "material_weights") {
                if (fields.materialWeights) {
                    throw std::runtime_error(context + ": duplicate material_weights attribute");
                }
                fields.materialWeightValues = parseNumberArray(value, context, key);
                fields.materialWeights = true;
            } else {
                throw std::runtime_error(context + ": unknown layout object setting '" + key + "'");
            }
        } else if (section == "layout.boundary_object") {
            // Parse boundary-object placement and scaling options.
            BoundaryObjectConfig& object = *result.layout.boundaryObject;
            // Parses and validates a positive numeric boundary-object setting.
            const auto parseBoundaryNumber = [&](double& destination, bool& found) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                std::istringstream parser(value);
                parser >> destination;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": " + key + " must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(destination) || destination <= 0.0) {
                    throw std::runtime_error(context + ": invalid value for " + key);
                }
                found = true;
            };
            // Parses and validates a boolean boundary-object setting.
            const auto parseBoundaryBool = [&](bool& destination, bool& found) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                if (value == "true") {
                    destination = true;
                } else if (value == "false") {
                    destination = false;
                } else {
                    throw std::runtime_error(context + ": " + key + " must be true or false");
                }
                found = true;
            };
            if (key == "path") {
                if (boundaryObjectFields.path) {
                    throw std::runtime_error(context + ": duplicate path attribute");
                }
                object.path = parseTomlString(value, context, "path");
                if (object.path.empty()) {
                    throw std::runtime_error(context + ": boundary object path must not be empty");
                }
                boundaryObjectFields.path = true;
            } else if (key == "min_scale") {
                parseBoundaryNumber(object.minScale, boundaryObjectFields.minScale);
            } else if (key == "max_scale") {
                parseBoundaryNumber(object.maxScale, boundaryObjectFields.maxScale);
            } else if (key == "stretch_to_fit") {
                parseBoundaryBool(object.stretchToFit, boundaryObjectFields.stretchToFit);
            } else if (key == "include_external") {
                parseBoundaryBool(object.includeExternal,
                                  boundaryObjectFields.includeExternal);
            } else if (key == "material_indices") {
                if (boundaryObjectFields.materialIndices) {
                    throw std::runtime_error(context + ": duplicate material_indices attribute");
                }
                boundaryObjectFields.materialIndexValues = parseNumberArray(value, context, key);
                boundaryObjectFields.materialIndices = true;
            } else if (key == "material_weights") {
                if (boundaryObjectFields.materialWeights) {
                    throw std::runtime_error(context + ": duplicate material_weights attribute");
                }
                boundaryObjectFields.materialWeightValues = parseNumberArray(value, context, key);
                boundaryObjectFields.materialWeights = true;
            } else {
                throw std::runtime_error(context +
                                         ": unknown boundary object setting '" + key + "'");
            }
        } else if (section == "layout.vertex_object") {
            // Parse vertex-object placement, rotation, and material options.
            VertexObjectConfig& object = *result.layout.vertexObject;
            // Parses and validates a positive numeric vertex-object setting.
            const auto parseVertexNumber = [&](double& destination, bool& found) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                std::istringstream parser(value);
                parser >> destination;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": " + key + " must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(destination) || destination <= 0.0) {
                    throw std::runtime_error(context + ": invalid value for " + key);
                }
                found = true;
            };
            // Parses and validates a boolean vertex-object setting.
            const auto parseVertexBool = [&](bool& destination, bool& found) {
                if (found) {
                    throw std::runtime_error(context + ": duplicate " + key + " attribute");
                }
                if (value == "true") {
                    destination = true;
                } else if (value == "false") {
                    destination = false;
                } else {
                    throw std::runtime_error(context + ": " + key + " must be true or false");
                }
                found = true;
            };
            if (key == "path") {
                if (vertexObjectFields.path) {
                    throw std::runtime_error(context + ": duplicate path attribute");
                }
                object.path = parseTomlString(value, context, "path");
                if (object.path.empty()) {
                    throw std::runtime_error(context + ": vertex object path must not be empty");
                }
                vertexObjectFields.path = true;
            } else if (key == "min_scale") {
                parseVertexNumber(object.minScale, vertexObjectFields.minScale);
            } else if (key == "max_scale") {
                parseVertexNumber(object.maxScale, vertexObjectFields.maxScale);
            } else if (key == "include_external") {
                parseVertexBool(object.includeExternal,
                                vertexObjectFields.includeExternal);
            } else if (key == "rotation_mode") {
                if (vertexObjectFields.rotationMode) {
                    throw std::runtime_error(context +
                                             ": duplicate rotation_mode attribute");
                }
                object.rotationMode = parseRotationMode(value, context);
                vertexObjectFields.rotationMode = true;
            } else if (key == "rotation_degrees") {
                if (vertexObjectFields.rotationDegrees) {
                    throw std::runtime_error(context +
                                             ": duplicate rotation_degrees attribute");
                }
                double degrees = 0.0;
                std::istringstream parser(value);
                parser >> degrees;
                if (parser.fail()) {
                    throw std::runtime_error(
                        context + ": rotation_degrees must be a number");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(degrees) ||
                    std::abs(degrees) > std::numeric_limits<float>::max()) {
                    throw std::runtime_error(context +
                                             ": invalid rotation_degrees value");
                }
                object.rotationRadians =
                    glm::radians(static_cast<float>(degrees));
                vertexObjectFields.rotationDegrees = true;
            } else if (key == "material_indices") {
                if (vertexObjectFields.materialIndices) {
                    throw std::runtime_error(context + ": duplicate material_indices attribute");
                }
                vertexObjectFields.materialIndexValues = parseNumberArray(value, context, key);
                vertexObjectFields.materialIndices = true;
            } else if (key == "material_weights") {
                if (vertexObjectFields.materialWeights) {
                    throw std::runtime_error(context + ": duplicate material_weights attribute");
                }
                vertexObjectFields.materialWeightValues = parseNumberArray(value, context, key);
                vertexObjectFields.materialWeights = true;
            } else {
                throw std::runtime_error(context +
                                         ": unknown vertex object setting '" + key + "'");
            }
        } else if (section == "materials") {
            Material& material = result.materials.back();
            MaterialFields& fields = materialFields.back();
            bool* found = nullptr;
            float* destination = nullptr;
            if (key == "color") {
                found = &fields.color;
            } else if (key == "ambient") {
                found = &fields.ambient;
                destination = &material.ambient;
            } else if (key == "diffuse") {
                found = &fields.diffuse;
                destination = &material.diffuse;
            } else if (key == "specular") {
                found = &fields.specular;
                destination = &material.specular;
            } else if (key == "shininess") {
                found = &fields.shininess;
                destination = &material.shininess;
            } else {
                throw std::runtime_error(context + ": unknown material setting '" + key + "'");
            }
            if (*found) {
                throw std::runtime_error(context + ": duplicate " + key + " attribute");
            }
            if (key == "color") {
                material.color = parseHexColor(value, context);
            } else {
                std::istringstream parser(value);
                double number = 0.0;
                parser >> number;
                if (parser.fail()) {
                    throw std::runtime_error(context + ": invalid " + key + " coefficient");
                }
                parser >> std::ws;
                if (!parser.eof() || !std::isfinite(number) ||
                    number < 0.0 || number > std::numeric_limits<float>::max() ||
                    (key == "shininess" && number <= 0.0)) {
                    throw std::runtime_error(context + ": invalid " + key + " coefficient");
                }
                *destination = static_cast<float>(number);
            }
            *found = true;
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
    if (!foundBaseMaterial) {
        throw std::runtime_error(configPath + ": missing top-level base_material index");
    }
    if (result.materials.empty()) {
        throw std::runtime_error(configPath + ": define at least one [[materials]] table");
    }
    if (result.baseMaterial >= result.materials.size()) {
        throw std::runtime_error(configPath + ": base_material index is out of range");
    }
    for (std::size_t i = 0; i < result.materials.size(); ++i) {
        const MaterialFields& fields = materialFields[i];
        if (!fields.color || !fields.ambient || !fields.diffuse ||
            !fields.specular || !fields.shininess) {
            throw std::runtime_error(configPath +
                                     ": each [[materials]] entry must define color, ambient, "
                                     "diffuse, specular, and shininess");
        }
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
    // Validate required prism choices and material indices after parsing all sections.
    if (!foundPrismMaterialIndices || !foundPrismMaterialWeights) {
        throw std::runtime_error(configPath +
                                 ": [layout] must define prism_material_indices and "
                                 "prism_material_weights");
    }
    result.layout.prismMaterials = makeMaterialChoices(
        prismMaterialIndices, prismMaterialWeights, configPath, "prism_materials");
    // Ensures every chosen material index exists in the loaded material list.
    const auto validateChoices = [&](const std::vector<MaterialChoice>& choices,
                                     const std::string& context) {
        for (const MaterialChoice& choice : choices) {
            if (choice.index >= result.materials.size()) {
                throw std::runtime_error(context + ": material index is out of range");
            }
        }
    };
    validateChoices(result.layout.prismMaterials, configPath + ": [layout]");
    // Validate the optional boundary-object configuration and material references.
    if (result.layout.boundaryObject) {
        BoundaryObjectConfig& object = *result.layout.boundaryObject;
        if (!boundaryObjectFields.path || !boundaryObjectFields.minScale ||
            !boundaryObjectFields.maxScale || !boundaryObjectFields.stretchToFit ||
            !boundaryObjectFields.includeExternal ||
            !boundaryObjectFields.materialIndices ||
            !boundaryObjectFields.materialWeights) {
            throw std::runtime_error(
                configPath +
                ": [layout.boundary_object] must define path, min_scale, max_scale, "
                "stretch_to_fit, include_external, material_indices, and material_weights");
        }
        if (object.minScale > object.maxScale) {
            throw std::runtime_error(
                configPath + ": boundary object min_scale cannot exceed max_scale");
        }
        if (object.maxScale > std::numeric_limits<float>::max() * 0.5) {
            throw std::runtime_error(
                configPath + ": boundary object max_scale is too large for model coordinates");
        }
        object.materials = makeMaterialChoices(boundaryObjectFields.materialIndexValues,
                                               boundaryObjectFields.materialWeightValues,
                                               configPath + ": [layout.boundary_object]",
                                               "materials");
        validateChoices(object.materials, configPath + ": [layout.boundary_object]");
    }
    // Validate optional vertex-object fields and build their weighted choices.
    if (result.layout.vertexObject) {
        VertexObjectConfig& object = *result.layout.vertexObject;
        if (!vertexObjectFields.path || !vertexObjectFields.minScale ||
            !vertexObjectFields.maxScale || !vertexObjectFields.includeExternal ||
            !vertexObjectFields.materialIndices ||
            !vertexObjectFields.materialWeights) {
            throw std::runtime_error(
                configPath +
                ": [layout.vertex_object] must define path, min_scale, max_scale, "
                "include_external, material_indices, and material_weights");
        }
        if (object.minScale > object.maxScale) {
            throw std::runtime_error(
                configPath + ": vertex object min_scale cannot exceed max_scale");
        }
        if (object.maxScale > std::numeric_limits<float>::max() * 0.5) {
            throw std::runtime_error(
                configPath + ": vertex object max_scale is too large for model coordinates");
        }
        if ((object.rotationMode == RotationMode::Constant ||
             object.rotationMode == RotationMode::QuarterTurn) &&
            !vertexObjectFields.rotationDegrees) {
            throw std::runtime_error(
                configPath +
                ": vertex object constant or quarter_turn rotation requires "
                "rotation_degrees");
        }
        object.materials = makeMaterialChoices(vertexObjectFields.materialIndexValues,
                                               vertexObjectFields.materialWeightValues,
                                               configPath + ": [layout.vertex_object]",
                                               "materials");
        validateChoices(object.materials, configPath + ": [layout.vertex_object]");
    }
    // Validate every layout-object entry before constructing the final configuration.
    for (std::size_t i = 0; i < result.layout.objects.size(); ++i) {
        LayoutObjectConfig& object = result.layout.objects[i];
        ObjectFields& fields = objectFields[i];
        if (!fields.path || !fields.weight || !fields.minScale ||
            !fields.maxScale || !fields.rotationMode ||
            !fields.materialIndices || !fields.materialWeights) {
            throw std::runtime_error(configPath +
                                     ": each [[layout.objects]] entry must define path, "
                                     "weight, min_scale, max_scale, rotation_mode, "
                                     "material_indices, and material_weights");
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
        object.materials = makeMaterialChoices(fields.materialIndexValues,
                                               fields.materialWeightValues,
                                               configPath + ": [[layout.objects]]",
                                               "materials");
        validateChoices(object.materials, configPath + ": [[layout.objects]]");
    }
    return result;
}
