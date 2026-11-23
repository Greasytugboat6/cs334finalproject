#include "gl_api.hpp"
#include "layout.hpp"
#include "obj.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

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

struct Mat4 {
    std::array<float, 16> values{};
};

struct RenderVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
};

struct SplitMesh {
    std::vector<RenderVertex> vertices;
    std::vector<std::uint32_t> indices;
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

SplitMesh buildLayoutMesh(const std::vector<Polygon>& regions)
{
    SplitMesh mesh;
    for (const Polygon& region : regions) {
        const auto& boundary = region.exteriorPoints();
        if (boundary.size() < 3) {
            continue;
        }

        glm::vec3 origin{};
        for (const glm::vec3& point : boundary) {
            origin += point;
        }
        origin /= static_cast<float>(boundary.size());

        const glm::vec3 normal = glm::normalize(region.normal());
        glm::vec3 basisU{};
        for (std::size_t i = 0; i < boundary.size(); ++i) {
            basisU = boundary[(i + 1) % boundary.size()] - boundary[i];
            basisU -= normal * glm::dot(basisU, normal);
            if (glm::length(basisU) > std::numeric_limits<float>::epsilon()) {
                basisU = glm::normalize(basisU);
                break;
            }
        }
        if (glm::length(basisU) <= std::numeric_limits<float>::epsilon()) {
            continue;
        }
        const glm::vec3 basisV = glm::normalize(glm::cross(normal, basisU));

        const Layout layout(region);
        for (const Layout::Placement& placement : layout.placements()) {
            const glm::vec3& offset = std::get<0>(placement);
            const float rotation = std::get<1>(placement);
            const Obj& object = std::get<2>(placement);
            const float cosine = std::cos(rotation);
            const float sine = std::sin(rotation);
            const glm::vec3 center = origin + offset;
            const std::uint32_t firstVertex =
                static_cast<std::uint32_t>(mesh.vertices.size());

            if (object.vertices().size() >
                std::numeric_limits<std::uint32_t>::max() - mesh.vertices.size()) {
                throw std::runtime_error("Layout mesh has too many vertices");
            }
            for (const Obj::Vertex& vertex : object.vertices()) {
                const glm::vec3 localPosition{vertex.position[0], vertex.position[1],
                                              vertex.position[2]};
                const glm::vec3 localNormal{vertex.normal[0], vertex.normal[1],
                                            vertex.normal[2]};
                const float x = localPosition.x * cosine - localPosition.z * sine;
                const float z = localPosition.x * sine + localPosition.z * cosine;
                const glm::vec3 worldPosition = center +
                    basisU * x + basisV * z + normal * localPosition.y;
                const glm::vec3 worldNormal = glm::normalize(
                    basisU * (localNormal.x * cosine - localNormal.z * sine) +
                    basisV * (localNormal.x * sine + localNormal.z * cosine) +
                    normal * localNormal.y);
                mesh.vertices.push_back({worldPosition, worldNormal,
                                         glm::vec3{0.72f, 0.48f, 0.28f}});
            }
            for (const Obj::Triangle& triangle : object.triangles()) {
                for (std::uint32_t index : triangle) {
                    if (index > std::numeric_limits<std::uint32_t>::max() - firstVertex) {
                        throw std::runtime_error("Layout mesh has too many indices");
                    }
                    mesh.indices.push_back(firstVertex + index);
                }
            }
        }
    }
    return mesh;
}

Mat4 identity()
{
    Mat4 result;
    result.values[0] = result.values[5] = result.values[10] = result.values[15] = 1.0f;
    return result;
}

Mat4 perspective(float fovRadians, float aspect, float nearPlane, float farPlane)
{
    Mat4 result;
    const float f = 1.0f / std::tan(fovRadians * 0.5f);
    result.values[0] = f / aspect;
    result.values[5] = f;
    result.values[10] = (farPlane + nearPlane) / (nearPlane - farPlane);
    result.values[11] = -1.0f;
    result.values[14] = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
    return result;
}

Mat4 lookAt(glm::vec3 eye, glm::vec3 target, glm::vec3 up)
{
    const glm::vec3 forward = glm::normalize(target - eye);
    const glm::vec3 right = glm::normalize(glm::cross(forward, up));
    const glm::vec3 cameraUp = glm::cross(right, forward);

    Mat4 result = identity();
    result.values[0] = right.x;
    result.values[4] = right.y;
    result.values[8] = right.z;
    result.values[1] = cameraUp.x;
    result.values[5] = cameraUp.y;
    result.values[9] = cameraUp.z;
    result.values[2] = -forward.x;
    result.values[6] = -forward.y;
    result.values[10] = -forward.z;
    result.values[12] = -glm::dot(right, eye);
    result.values[13] = -glm::dot(cameraUp, eye);
    result.values[14] = glm::dot(forward, eye);
    return result;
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
        if (argc > 2) {
            std::cerr << "Usage: " << argv[0] << " [model.obj]\n";
            return 2;
        }
        const std::string objPath = argc == 2 ? argv[1] : "assets/cube.obj";
        const Obj obj(objPath);
        const std::vector<Polygon> polygons = obj.polygons();
        const auto& vertices = obj.vertices();
        const auto& triangles = obj.triangles();
        const std::vector<std::size_t> regionCounts =
            allocateRegionCounts(polygons, triangles.size());
        const std::vector<Polygon> regions = buildVoronoiRegions(polygons, regionCounts);
        const SplitMesh splitMesh = buildSplitMesh(regions);
        const SplitMesh layoutMesh = buildLayoutMesh(regions);
        std::cout << "Detected " << polygons.size() << " polygons in " << objPath << ":\n";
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
        if (layoutMesh.indices.size() >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            throw std::runtime_error("Layout mesh has too many indices for a single draw call");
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
        GLuint layoutVertexArray = 0;
        GLuint layoutVertexBuffer = 0;
        GLuint layoutElementBuffer = 0;
        createMesh(layoutMesh.vertices, layoutMesh.indices, layoutVertexArray, layoutVertexBuffer,
                   layoutElementBuffer);

        const GLint modelLocation = gl.GetUniformLocation(program, "uModel");
        const GLint viewLocation = gl.GetUniformLocation(program, "uView");
        const GLint projectionLocation = gl.GetUniformLocation(program, "uProjection");
        const GLint lightLocation = gl.GetUniformLocation(program, "uLightDirection");
        const GLint cameraLocation = gl.GetUniformLocation(program, "uViewPosition");
        const GLint polygonColorsLocation = gl.GetUniformLocation(program, "uUsePolygonColors");
        const Mat4 model = identity();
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

        std::cout << "Loaded " << triangles.size() << " triangles from " << objPath
                  << " and generated " << splitMesh.indices.size() / 3
                  << " Voronoi triangles and " << layoutMesh.vertices.size()
                  << " layout vertices. WASD move, Space/Shift rise/descend, arrows look, "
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
            gl.ClearColor(0.08f, 0.10f, 0.14f, 1.0f);
            gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            gl.UseProgram(program);
            glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
            const Mat4 projection = perspective(
                45.0f * 3.1415926535f / 180.0f,
                static_cast<float>(std::max(framebufferWidth, 1)) /
                    static_cast<float>(std::max(framebufferHeight, 1)),
                0.1f, 100.0f);
            const Mat4 view = lookAt(camera.position, camera.position + camera.forward(),
                                         {0.0f, 1.0f, 0.0f});
            gl.UniformMatrix4fv(modelLocation, 1, GL_FALSE, model.values.data());
            gl.UniformMatrix4fv(viewLocation, 1, GL_FALSE, view.values.data());
            gl.UniformMatrix4fv(projectionLocation, 1, GL_FALSE, projection.values.data());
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
            if (layoutsEnabled && !layoutMesh.indices.empty()) {
                gl.BindVertexArray(layoutVertexArray);
                gl.DrawElements(GL_TRIANGLES,
                                static_cast<GLsizei>(layoutMesh.indices.size()),
                                GL_UNSIGNED_INT, nullptr);
            }
            glfwSwapBuffers(window);
        }

        gl.DeleteBuffers(1, &layoutElementBuffer);
        gl.DeleteBuffers(1, &layoutVertexBuffer);
        gl.DeleteVertexArrays(1, &layoutVertexArray);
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
