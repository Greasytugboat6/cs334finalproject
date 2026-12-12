#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

class Polygon {
public:
    Polygon(std::vector<glm::vec3> exteriorPoints,
            glm::vec3 normal,
            std::size_t triangleCount,
            std::vector<bool> externalSegments = {});

    const std::vector<glm::vec3>& exteriorPoints() const;
    const std::vector<bool>& externalSegments() const; //Marks which edges of the polygon are external to the face of the model
    const glm::vec3& normal() const;
    std::size_t triangleCount() const;
    double area() const;
    bool pointInPolygon(const glm::dvec3& point) const;
    std::vector<Polygon> splitVoronoi(std::size_t regionCount) const;
    std::uint64_t positionSeed() const;

private:
    std::vector<glm::vec3> exteriorPoints_;
    std::vector<bool> externalSegments_;
    glm::vec3 normal_;
    std::size_t triangleCount_;
    double area_;
};
