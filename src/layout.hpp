#pragma once

#include "config.hpp"
#include "obj.hpp"

#include <glm/glm.hpp>

#include <atomic>
#include <tuple>
#include <string>
#include <variant>
#include <vector>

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
