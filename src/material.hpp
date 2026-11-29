#pragma once

#include <glm/glm.hpp>

#include <cstddef>

struct MaterialChoice {
    std::size_t index{};
    double weight{1.0};
};

struct Material {
    glm::vec3 color{1.0f};
    float ambient{0.16f};
    float diffuse{0.78f};
    float specular{0.35f};
    float shininess{32.0f};
};
