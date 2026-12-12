#pragma once

#include "material.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

enum class RotationMode {
    Individual,
    QuarterTurn,
    Layout,
    Constant
};

struct LayoutObjectConfig {
    std::string path;
    double weight{1.0};
    double minScale{0.1};
    double maxScale{0.2};
    RotationMode rotationMode{RotationMode::Individual};
    std::vector<MaterialChoice> materials;
};

struct BoundaryObjectConfig {
    std::string path;
    double minScale{1.0};
    double maxScale{1.0};
    bool stretchToFit{true};
    bool includeExternal{true};
    std::vector<MaterialChoice> materials;
};

struct VertexObjectConfig {
    std::string path;
    double minScale{1.0};
    double maxScale{1.0};
    bool includeExternal{true};
    RotationMode rotationMode{RotationMode::Individual};
    float rotationRadians{};
    std::vector<MaterialChoice> materials;
};

struct LayoutConfig {
    double objectRange{5.0};
    double prismRange{10.0};
    double attemptsPerArea{25.0};
    double minFootprintSize{0.02};
    double maxFootprintSize{0.6};
    double minHeight{0.02};
    double maxHeight{0.56};
    RotationMode rotationMode{RotationMode::Individual};
    float constantRotationRadians{};
    std::vector<MaterialChoice> prismMaterials;
    std::optional<BoundaryObjectConfig> boundaryObject;
    std::optional<VertexObjectConfig> vertexObject;
    std::vector<LayoutObjectConfig> objects;
};

struct Config {
    std::string baseModel;
    float modelScale{1.0f};
    std::size_t faceCount{};
    double voronoiDensity{1.0};
    std::size_t baseMaterial{};
    std::vector<Material> materials;
    LayoutConfig layout;
};

Config readConfig(const std::string& configPath);
