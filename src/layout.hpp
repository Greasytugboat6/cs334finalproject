#pragma once

#include "obj.hpp"
#include "material.hpp"

#include <glm/glm.hpp>

#include <atomic>
#include <optional>
#include <tuple>
#include <string>
#include <variant>
#include <vector>

enum class RotationMode {
    Individual,
    QuarterTurn,
    Layout,
    Constant
};

struct LayoutObjectModel {
    explicit LayoutObjectModel(const std::string& path);
    LayoutObjectModel(const LayoutObjectModel&) = delete;
    LayoutObjectModel& operator=(const LayoutObjectModel&) = delete;
    LayoutObjectModel(LayoutObjectModel&&) = default;
    LayoutObjectModel& operator=(LayoutObjectModel&&) = default;

    Obj model;
    glm::vec3 minimum;
    glm::vec3 maximum;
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

class Layout {
public:
    struct ObjectInstance {
        const Obj* model;
        glm::vec3 scale;
        float minimumY;
    };

    using PlacementObject = std::variant<Obj, ObjectInstance>;
    using Placement = std::tuple<glm::vec3, float, PlacementObject, std::size_t>;
    Layout(const Polygon& polygon,
           const LayoutConfig& config,
           const glm::vec3& basisU,
           float layoutRotation,
           float objectLayoutRotation,
           const std::vector<LayoutObjectModel>& objectModels,
           const LayoutObjectModel* boundaryObjectModel,
           const LayoutObjectModel* vertexObjectModel,
           const std::vector<bool>* vertexObjectOwners,
           bool includeObjects,
           const std::vector<Placement>* initialPrisms,
           const std::atomic<bool>& cancelRequested);

    const std::vector<Placement>& placements() const;
    std::size_t objectPlacementCount() const;

private:
    std::vector<Placement> placements_;
    std::size_t objectPlacementCount_{};
};
