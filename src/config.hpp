#pragma once

#include "layout.hpp"
#include "material.hpp"

#include <cstddef>
#include <string>
#include <vector>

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
