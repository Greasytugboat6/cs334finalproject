#pragma once

#include "obj.hpp"

#include <glm/glm.hpp>

#include <tuple>
#include <vector>

class Layout {
public:
    using Placement = std::tuple<glm::vec3, float, Obj>;
    explicit Layout(const Polygon& polygon);

    const std::vector<Placement>& placements() const;

private:
    std::vector<Placement> placements_;
};
