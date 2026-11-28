#pragma once

#include "polygon.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class Obj {
public:
    struct Vertex {
        std::array<float, 3> position;
        std::array<float, 3> normal;
    };

    using Triangle = std::array<std::uint32_t, 3>;

    explicit Obj(const std::string& path, float coordinateScale = 1.0f);
    Obj(std::vector<Vertex> vertices, std::vector<Triangle> triangles);

    const std::vector<Vertex>& vertices() const { return vertices_; }
    const std::vector<Triangle>& triangles() const { return triangles_; }
    std::vector<Polygon> polygons() const;

private:
    std::vector<Vertex> vertices_;
    std::vector<Triangle> triangles_;
};
