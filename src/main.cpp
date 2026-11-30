#include "config.hpp"
#include "gl_api.hpp"
#include "layout.hpp"
#include "obj.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <csetjmp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <exception>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

extern "C" {
#include <jpeglib.h>
}

namespace {

struct JpegErrorState {
    jpeg_error_mgr manager{};
    std::jmp_buf jumpBuffer;
    char message[JMSG_LENGTH_MAX]{};
};

struct JpegLoadState {
    jpeg_decompress_struct decoder{};
    JpegErrorState error{};
    std::FILE* file{};
    unsigned char* pixels{};
    bool decoderCreated{};
};

void jpegErrorExit(j_common_ptr common)
{
    auto* error = reinterpret_cast<JpegErrorState*>(common->err);
    (*common->err->format_message)(common, error->message);
    std::longjmp(error->jumpBuffer, 1);
}

struct RgbImage {
    unsigned int width{};
    unsigned int height{};
    std::vector<unsigned char> pixels;
};

RgbImage loadJpeg(const std::string& path)
{
    std::unique_ptr<JpegLoadState> state = std::make_unique<JpegLoadState>();
    state->file = std::fopen(path.c_str(), "rb");
    if (state->file == nullptr) {
        throw std::runtime_error("could not open background image: " + path);
    }

    state->decoder.err = jpeg_std_error(&state->error.manager);
    state->error.manager.error_exit = jpegErrorExit;
    if (setjmp(state->error.jumpBuffer) != 0) {
        if (state->decoderCreated) {
            jpeg_destroy_decompress(&state->decoder);
        }
        std::fclose(state->file);
        std::free(state->pixels);
        throw std::runtime_error("could not decode background image " + path + ": " +
                                 state->error.message);
    }

    jpeg_create_decompress(&state->decoder);
    state->decoderCreated = true;
    jpeg_stdio_src(&state->decoder, state->file);
    jpeg_read_header(&state->decoder, TRUE);
    state->decoder.out_color_space = JCS_RGB;
    jpeg_start_decompress(&state->decoder);
    if (state->decoder.output_components != 3 ||
        state->decoder.output_width == 0 || state->decoder.output_height == 0) {
        jpeg_destroy_decompress(&state->decoder);
        state->decoderCreated = false;
        std::fclose(state->file);
        throw std::runtime_error("background image must decode to RGB pixels: " + path);
    }

    const std::size_t width = state->decoder.output_width;
    const std::size_t height = state->decoder.output_height;
    if (width > std::numeric_limits<std::size_t>::max() / 3 ||
        height > std::numeric_limits<std::size_t>::max() / (width * 3)) {
        jpeg_destroy_decompress(&state->decoder);
        state->decoderCreated = false;
        std::fclose(state->file);
        throw std::runtime_error("background image dimensions are too large: " + path);
    }
    const std::size_t rowSize = width * 3;
    const std::size_t imageSize = rowSize * height;
    state->pixels = static_cast<unsigned char*>(std::malloc(imageSize));
    if (state->pixels == nullptr) {
        jpeg_destroy_decompress(&state->decoder);
        state->decoderCreated = false;
        std::fclose(state->file);
        throw std::bad_alloc();
    }
    while (state->decoder.output_scanline < state->decoder.output_height) {
        JSAMPROW row = state->pixels +
            static_cast<std::size_t>(state->decoder.output_scanline) * rowSize;
        jpeg_read_scanlines(&state->decoder, &row, 1);
    }
    jpeg_finish_decompress(&state->decoder);
    jpeg_destroy_decompress(&state->decoder);
    state->decoderCreated = false;
    std::fclose(state->file);
    state->file = nullptr;

    RgbImage image;
    image.width = static_cast<unsigned int>(width);
    image.height = static_cast<unsigned int>(height);
    image.pixels.assign(state->pixels, state->pixels + imageSize);
    std::free(state->pixels);
    state->pixels = nullptr;
    return image;
}

GLuint createCubemapFromCross(const std::string& path)
{
    const RgbImage image = loadJpeg(path);
    if (image.width % 3 != 0 || image.height % 4 != 0 ||
        image.width / 3 != image.height / 4) {
        throw std::runtime_error(
            "background image must be a 3-by-4 cubemap cross with square faces: " + path);
    }

    const unsigned int faceSize = image.width / 3;
    struct FaceSource {
        GLenum target;
        unsigned int column;
        unsigned int row;
        bool flipX;
        bool flipY;
    };
    const FaceSource faces[] = {
        {GL_TEXTURE_CUBE_MAP_POSITIVE_X, 2, 1, false, true},
        {GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0, 1, false, true},
        {GL_TEXTURE_CUBE_MAP_POSITIVE_Y, 1, 0, false, true},
        {GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 1, 2, false, true},
        {GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 1, 1, false, true},
        {GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 1, 3, true, false}
    };
    std::vector<unsigned char> facePixels(
        static_cast<std::size_t>(faceSize) * faceSize * 3);
    GLuint cubemap = 0;
    gl.GenTextures(1, &cubemap);
    gl.BindTexture(GL_TEXTURE_CUBE_MAP, cubemap);
    for (const FaceSource& face : faces) {
        for (unsigned int y = 0; y < faceSize; ++y) {
            const unsigned int sourceY = face.row * faceSize +
                (face.flipY ? y : faceSize - 1 - y);
            for (unsigned int x = 0; x < faceSize; ++x) {
                const unsigned int sourceX = face.column * faceSize +
                    (face.flipX ? faceSize - 1 - x : x);
                const std::size_t sourceOffset =
                    (static_cast<std::size_t>(sourceY) * image.width + sourceX) * 3;
                const std::size_t destinationOffset =
                    (static_cast<std::size_t>(y) * faceSize + x) * 3;
                std::copy_n(image.pixels.data() + sourceOffset, 3,
                            facePixels.data() + destinationOffset);
            }
        }
        gl.TexImage2D(face.target, 0, GL_RGB8, static_cast<GLsizei>(faceSize),
                      static_cast<GLsizei>(faceSize), 0, GL_RGB, GL_UNSIGNED_BYTE,
                      facePixels.data());
    }
    gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    gl.BindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return cubemap;
}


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

struct RenderVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
    glm::vec4 phong;
};

struct SplitMesh {
    std::vector<RenderVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::size_t objectPlacementCount{};
};

enum class LayoutLod {
    None,
    PrismsOnly,
    Full
};

enum class LayoutJobState {
    Unloaded,
    Generating,
    Ready,
    Cancelled,
    Failed
};

struct DynamicLayout {
    const Polygon* polygon{};
    const Polygon* region{};
    glm::vec3 center{};
    std::atomic<bool> cancelRequested{false};
    std::atomic<LayoutJobState> state{LayoutJobState::Unloaded};
    LayoutLod generatedLod{LayoutLod::None};
    std::thread worker;
    SplitMesh mesh;
    std::vector<Layout::Placement> generatedPrismPlacements;
    std::vector<Layout::Placement> prismPlacements;
    std::vector<bool> vertexObjectOwners;
    std::exception_ptr failure;
    LayoutLod uploadedLod{LayoutLod::None};
    GLuint vertexArray{};
    GLuint vertexBuffer{};
    GLuint elementBuffer{};
    GLsizei indexCount{};
    bool uploaded{};
    bool hasUploadedLod{};

    ~DynamicLayout()
    {
        cancelRequested.store(true, std::memory_order_relaxed);
        if (worker.joinable()) {
            worker.join();
        }
    }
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

std::size_t scaleRegionBudget(std::size_t baseRegionCount,
                              double density,
                              std::size_t polygonCount)
{
    const long double scaledCount = std::round(
        static_cast<long double>(baseRegionCount) * density);
    if (!std::isfinite(scaledCount) ||
        scaledCount >= static_cast<long double>(std::numeric_limits<std::size_t>::max())) {
        throw std::runtime_error("voronoi_density produces too many regions");
    }
    return std::max(static_cast<std::size_t>(scaledCount), polygonCount);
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
            mesh.vertices.push_back({point, region.normal(), color, glm::vec4{0.0f}});
        }
        for (std::size_t point = 1; point + 1 < points.size(); ++point) {
            mesh.indices.push_back(firstVertex);
            mesh.indices.push_back(firstVertex + static_cast<std::uint32_t>(point));
            mesh.indices.push_back(firstVertex + static_cast<std::uint32_t>(point + 1));
        }
    }
    return mesh;
}

glm::vec3 layoutBasisU(const glm::vec3& normal)
{
    const glm::vec3 axes[] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}
    };
    const glm::vec3 referenceAxis = *std::min_element(
        std::begin(axes), std::end(axes),
        [&](const glm::vec3& a, const glm::vec3& b) {
            return std::abs(glm::dot(normal, a)) < std::abs(glm::dot(normal, b));
        });
    const glm::vec3 basis = referenceAxis - normal * glm::dot(referenceAxis, normal);
    if (glm::length(basis) <= std::numeric_limits<float>::epsilon()) {
        throw std::runtime_error("could not construct layout orientation basis");
    }
    return glm::normalize(basis);
}

SplitMesh buildRegionLayoutMesh(const Polygon& polygon,
                                const Polygon& region,
                                const LayoutConfig& config,
                                const std::vector<Material>& materials,
                                const std::vector<LayoutObjectModel>& objectModels,
                                const LayoutObjectModel* boundaryObjectModel,
                                const LayoutObjectModel* vertexObjectModel,
                                const std::vector<bool>* vertexObjectOwners,
                                bool includeObjects,
                                const std::vector<Layout::Placement>* initialPrisms,
                                std::vector<Layout::Placement>& prismPlacements,
                                const std::atomic<bool>& cancelRequested)
{
    SplitMesh mesh;
    if (cancelRequested.load(std::memory_order_relaxed)) {
        return mesh;
    }

    const auto& boundary = region.exteriorPoints();
    if (boundary.size() < 3) {
        return mesh;
    }

    const glm::vec3 polygonNormal = glm::normalize(polygon.normal());
    const glm::vec3 referenceBasisU = layoutBasisU(polygonNormal);
    std::uniform_real_distribution<float> rotationDistribution(
        0.0f, 2.0f * 3.14159265358979323846f);
    std::mt19937_64 rotationGenerator(polygon.positionSeed());
    const float objectLayoutRotation = rotationDistribution(rotationGenerator);
    const float layoutRotation = config.rotationMode == RotationMode::Layout
        ? objectLayoutRotation : config.constantRotationRadians;

    glm::vec3 origin{};
    for (const glm::vec3& point : boundary) {
        origin += point;
    }
    origin /= static_cast<float>(boundary.size());

    const glm::vec3 normal = glm::normalize(region.normal());
    const glm::vec3 basisU = glm::normalize(
        referenceBasisU - normal * glm::dot(referenceBasisU, normal));
    const glm::vec3 basisV = glm::normalize(glm::cross(normal, basisU));

    const Layout layout(region, config, referenceBasisU, layoutRotation,
                        objectLayoutRotation, objectModels, boundaryObjectModel,
                        vertexObjectModel, vertexObjectOwners,
                        includeObjects,
                        initialPrisms,
                        cancelRequested);
    if (cancelRequested.load(std::memory_order_relaxed)) {
        return mesh;
    }
    mesh.objectPlacementCount = layout.objectPlacementCount();
    if (initialPrisms == nullptr) {
        for (const Layout::Placement& placement : layout.placements()) {
            if (std::holds_alternative<Obj>(std::get<2>(placement))) {
                prismPlacements.push_back(placement);
            }
        }
    } else {
        prismPlacements = *initialPrisms;
    }
    for (const Layout::Placement& placement : layout.placements()) {
        if (cancelRequested.load(std::memory_order_relaxed)) {
            return {};
        }
        const glm::vec3& offset = std::get<0>(placement);
        const float rotation = std::get<1>(placement);
        const Layout::PlacementObject& placementObject = std::get<2>(placement);
        const std::size_t materialIndex = std::get<3>(placement);
        if (materialIndex >= materials.size()) {
            throw std::runtime_error("layout placement references an invalid material");
        }
        const Material& material = materials[materialIndex];
        const Obj* object = nullptr;
        glm::vec3 objectScale{1.0f};
        float objectMinimumY = 0.0f;
        if (const Obj* generatedObject = std::get_if<Obj>(&placementObject)) {
            object = generatedObject;
        } else {
            const Layout::ObjectInstance& instance =
                std::get<Layout::ObjectInstance>(placementObject);
            object = instance.model;
            objectScale = instance.scale;
            objectMinimumY = instance.minimumY;
        }
        const glm::mat3 rotationMatrix =
            glm::mat3(glm::rotate(glm::mat4{1.0f}, -rotation,
                                  glm::vec3{0.0f, 1.0f, 0.0f}));
        const glm::vec3 center = origin + offset;
        const std::uint32_t firstVertex =
            static_cast<std::uint32_t>(mesh.vertices.size());

        if (object->vertices().size() >
            std::numeric_limits<std::uint32_t>::max() - mesh.vertices.size()) {
            throw std::runtime_error("Layout mesh has too many vertices");
        }
        for (const Obj::Vertex& vertex : object->vertices()) {
            if (cancelRequested.load(std::memory_order_relaxed)) {
                return {};
            }
            const glm::vec3 localPosition{
                static_cast<float>(vertex.position[0] * objectScale.x),
                static_cast<float>((vertex.position[1] - objectMinimumY) * objectScale.y),
                static_cast<float>(vertex.position[2] * objectScale.z)
            };
            const glm::vec3 localNormal{vertex.normal[0], vertex.normal[1],
                                        vertex.normal[2]};
            const glm::vec3 rotatedPosition = rotationMatrix * localPosition;
            const glm::vec3 scaledNormal = glm::normalize(glm::vec3{
                localNormal.x / objectScale.x,
                localNormal.y / objectScale.y,
                localNormal.z / objectScale.z
            });
            const glm::vec3 rotatedNormal = rotationMatrix * scaledNormal;
            const glm::vec3 worldPosition = center +
                basisU * rotatedPosition.x + basisV * rotatedPosition.z +
                normal * rotatedPosition.y;
            const glm::vec3 worldNormal = glm::normalize(
                basisU * rotatedNormal.x + basisV * rotatedNormal.z +
                normal * rotatedNormal.y);
            mesh.vertices.push_back({
                worldPosition, worldNormal, material.color,
                {material.ambient, material.diffuse, material.specular,
                 material.shininess}
            });
        }
        for (const Obj::Triangle& triangle : object->triangles()) {
            for (std::uint32_t index : triangle) {
                if (index > std::numeric_limits<std::uint32_t>::max() - firstVertex) {
                    throw std::runtime_error("Layout mesh has too many indices");
                }
                mesh.indices.push_back(firstVertex + index);
            }
        }
    }
    return mesh;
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
        if (argc != 2) {
            std::cerr << "Usage: " << argv[0] << " <config.toml>\n";
            return 2;
        }
        const Config config = readConfig(argv[1]);
        const std::filesystem::path configPath(argv[1]);
        const std::filesystem::path configuredModelPath(config.baseModel);
        const std::filesystem::path objPath = configuredModelPath.is_absolute()
            ? configuredModelPath
            : configPath.parent_path() / configuredModelPath;
        const std::string modelPath = objPath.lexically_normal().string();
        const Obj obj(modelPath, config.modelScale);
        std::vector<LayoutObjectModel> layoutObjectModels;
        layoutObjectModels.reserve(config.layout.objects.size());
        for (const LayoutObjectConfig& objectConfig : config.layout.objects) {
            const std::filesystem::path objectPath(objectConfig.path);
            const std::filesystem::path resolvedObjectPath = objectPath.is_absolute()
                ? objectPath
                : configPath.parent_path() / objectPath;
            layoutObjectModels.emplace_back(resolvedObjectPath.lexically_normal().string());
        }
        std::unique_ptr<LayoutObjectModel> boundaryObjectModel;
        if (config.layout.boundaryObject) {
            const std::filesystem::path boundaryPath(config.layout.boundaryObject->path);
            const std::filesystem::path resolvedBoundaryPath = boundaryPath.is_absolute()
                ? boundaryPath
                : configPath.parent_path() / boundaryPath;
            boundaryObjectModel = std::make_unique<LayoutObjectModel>(
                resolvedBoundaryPath.lexically_normal().string());
        }
        std::unique_ptr<LayoutObjectModel> vertexObjectModel;
        if (config.layout.vertexObject) {
            const std::filesystem::path vertexPath(config.layout.vertexObject->path);
            const std::filesystem::path resolvedVertexPath = vertexPath.is_absolute()
                ? vertexPath
                : configPath.parent_path() / vertexPath;
            vertexObjectModel = std::make_unique<LayoutObjectModel>(
                resolvedVertexPath.lexically_normal().string());
        }
        const std::vector<Polygon> polygons = obj.polygons();
        if (config.faceCount > polygons.size()) {
            throw std::runtime_error("face_count (" + std::to_string(config.faceCount) +
                                     ") exceeds the model polygon count (" +
                                     std::to_string(polygons.size()) + ")");
        }
        const auto& vertices = obj.vertices();
        const auto& triangles = obj.triangles();
        const std::size_t regionBudget =
            scaleRegionBudget(triangles.size(), config.voronoiDensity, polygons.size());
        const std::vector<std::size_t> regionCounts =
            allocateRegionCounts(polygons, regionBudget);
        const std::vector<Polygon> regions = buildVoronoiRegions(polygons, regionCounts);
        const SplitMesh splitMesh = buildSplitMesh(regions);
        std::vector<std::unique_ptr<DynamicLayout>> dynamicLayouts;
        std::size_t firstRegion = 0;
        for (std::size_t faceIndex = 0;
             faceIndex < config.faceCount;
             ++faceIndex) {
            for (std::size_t regionIndex = firstRegion;
                 regionIndex < firstRegion + regionCounts[faceIndex];
                 ++regionIndex) {
                auto layout = std::make_unique<DynamicLayout>();
                layout->polygon = &polygons[faceIndex];
                layout->region = &regions[regionIndex];
                const auto& boundary = layout->region->exteriorPoints();
                for (const glm::vec3& point : boundary) {
                    layout->center += point;
                }
                if (!boundary.empty()) {
                    layout->center /= static_cast<float>(boundary.size());
                }
                dynamicLayouts.push_back(std::move(layout));
            }
            firstRegion += regionCounts[faceIndex];
        }
        if (config.layout.vertexObject) {
            double coordinateScale = 1.0;
            for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                for (const glm::vec3& point : layout->region->exteriorPoints()) {
                    coordinateScale = std::max({
                        coordinateScale, std::abs(static_cast<double>(point.x)),
                        std::abs(static_cast<double>(point.y)),
                        std::abs(static_cast<double>(point.z))});
                }
            }
            const double pointQuantum = coordinateScale * 1.0e-6;
            using VertexPointKey = std::tuple<std::int64_t, std::int64_t, std::int64_t>;
            std::map<VertexPointKey, std::pair<std::size_t, std::size_t>> pointOwners;
            for (std::size_t layoutIndex = 0;
                 layoutIndex < dynamicLayouts.size(); ++layoutIndex) {
                const auto& points =
                    dynamicLayouts[layoutIndex]->region->exteriorPoints();
                dynamicLayouts[layoutIndex]->vertexObjectOwners.assign(
                    points.size(), false);
                for (std::size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
                    const glm::vec3& point = points[pointIndex];
                    const VertexPointKey key{
                        static_cast<std::int64_t>(std::llround(point.x / pointQuantum)),
                        static_cast<std::int64_t>(std::llround(point.y / pointQuantum)),
                        static_cast<std::int64_t>(std::llround(point.z / pointQuantum))
                    };
                    const auto inserted = pointOwners.emplace(
                        key, std::make_pair(layoutIndex, pointIndex));
                    if (!inserted.second &&
                        std::make_pair(layoutIndex, pointIndex) < inserted.first->second) {
                        inserted.first->second = {layoutIndex, pointIndex};
                    }
                }
            }
            for (const auto& owner : pointOwners) {
                dynamicLayouts[owner.second.first]
                    ->vertexObjectOwners[owner.second.second] = true;
            }
        }
        /*std::cout << "Detected " << polygons.size() << " polygons in " << modelPath << ":\n";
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
        }*/
        if (triangles.size() >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) / 3) {
            throw std::runtime_error("OBJ has too many vertices for a single draw call");
        }
        if (splitMesh.indices.size() >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            throw std::runtime_error("Voronoi mesh has too many indices for a single draw call");
        }
        if (glfwInit() != GLFW_TRUE) {
            throw std::runtime_error("GLFW initialization failed");
        }
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);

        GLFWwindow* window = glfwCreateWindow(
            1000, 720, "Procedural Kitbasher", nullptr, nullptr);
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
        gl.Enable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

        const GLuint program = createProgram("shaders/vertex.glsl",
                                             "shaders/fragment.glsl");
        const GLuint backgroundProgram = createProgram(
            "shaders/background_vertex.glsl",
            "shaders/background_fragment.glsl");
        const GLuint depthProgram = createProgram(
            "shaders/depth_vertex.glsl",
            "shaders/depth_fragment.glsl");
        const GLuint backgroundCubemap =
            createCubemapFromCross("assets/background.jpg");
        const GLint backgroundViewLocation =
            gl.GetUniformLocation(backgroundProgram, "uView");
        const GLint backgroundProjectionLocation =
            gl.GetUniformLocation(backgroundProgram, "uProjection");
        const GLint backgroundSamplerLocation =
            gl.GetUniformLocation(backgroundProgram, "uBackground");

        constexpr GLsizei requestedShadowMapSize = 4096;
        GLint maximumTextureSize = 0;
        gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &maximumTextureSize);
        if (maximumTextureSize < 1) {
            throw std::runtime_error("could not determine the maximum texture size");
        }
        const GLsizei shadowMapSize =
            std::min(requestedShadowMapSize, static_cast<GLsizei>(maximumTextureSize));
        if (shadowMapSize < requestedShadowMapSize) {
            std::cout << "Shadow map limited to " << shadowMapSize
                      << "x" << shadowMapSize
                      << " by the graphics device.\n";
        }
        constexpr GLsizei sceneDepthWidth = 1024;
        constexpr GLsizei sceneDepthHeight = 768;
        GLuint shadowFramebuffer = 0;
        GLuint shadowDepthTexture = 0;
        GLuint sceneDepthFramebuffer = 0;
        GLuint sceneDepthTexture = 0;
        gl.GenTextures(1, &shadowDepthTexture);
        gl.BindTexture(GL_TEXTURE_2D, shadowDepthTexture);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
                      shadowMapSize, shadowMapSize, 0,
                      GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        gl.GenFramebuffers(1, &shadowFramebuffer);
        gl.BindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                GL_TEXTURE_2D, shadowDepthTexture, 0);
        gl.DrawBuffer(GL_NONE);
        gl.ReadBuffer(GL_NONE);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            throw std::runtime_error("could not create the shadow-map framebuffer");
        }

        const auto createDepthTarget = [](GLsizei width, GLsizei height,
                                          GLuint& framebuffer, GLuint& texture) {
            gl.GenTextures(1, &texture);
            gl.BindTexture(GL_TEXTURE_2D, texture);
            gl.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height,
                          0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

            gl.GenFramebuffers(1, &framebuffer);
            gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                    GL_TEXTURE_2D, texture, 0);
            gl.DrawBuffer(GL_NONE);
            gl.ReadBuffer(GL_NONE);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                throw std::runtime_error("could not create a depth-only framebuffer");
            }
        };
        createDepthTarget(shadowMapSize, shadowMapSize,
                          shadowFramebuffer, shadowDepthTexture);
        createDepthTarget(sceneDepthWidth, sceneDepthHeight,
                          sceneDepthFramebuffer, sceneDepthTexture);
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        gl.BindTexture(GL_TEXTURE_2D, 0);
        constexpr std::array<float, 108> backgroundCubeVertices{
            -1.0f,  1.0f, -1.0f, -1.0f, -1.0f, -1.0f,  1.0f, -1.0f, -1.0f,
             1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f, -1.0f,  1.0f, -1.0f,
            -1.0f, -1.0f,  1.0f, -1.0f, -1.0f, -1.0f, -1.0f,  1.0f, -1.0f,
            -1.0f,  1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f, -1.0f,  1.0f,
             1.0f, -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,  1.0f,  1.0f,
             1.0f,  1.0f,  1.0f,  1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,
            -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,
             1.0f,  1.0f,  1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,  1.0f,
            -1.0f,  1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f,  1.0f,  1.0f,
             1.0f,  1.0f,  1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f, -1.0f,
            -1.0f, -1.0f, -1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f, -1.0f,
             1.0f, -1.0f, -1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f
        };
        GLuint backgroundVertexArray = 0;
        GLuint backgroundVertexBuffer = 0;
        gl.GenVertexArrays(1, &backgroundVertexArray);
        gl.GenBuffers(1, &backgroundVertexBuffer);
        gl.BindVertexArray(backgroundVertexArray);
        gl.BindBuffer(GL_ARRAY_BUFFER, backgroundVertexBuffer);
        gl.BufferData(GL_ARRAY_BUFFER, sizeof(backgroundCubeVertices),
                      backgroundCubeVertices.data(), GL_STATIC_DRAW);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
        gl.EnableVertexAttribArray(0);
        gl.BindVertexArray(0);
        gl.UseProgram(backgroundProgram);
        gl.Uniform1i(backgroundSamplerLocation, 0);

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
            gl.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(RenderVertex),
                                   reinterpret_cast<void*>(offsetof(RenderVertex, phong)));
            gl.EnableVertexAttribArray(3);
            gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, elementBuffer);
            gl.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(meshIndices.size() * sizeof(std::uint32_t)),
                          meshIndices.data(), GL_STATIC_DRAW);
        };

        std::vector<RenderVertex> modelVertices;
        modelVertices.reserve(vertices.size());
        const Material& baseMaterial = config.materials[config.baseMaterial];
        for (const Obj::Vertex& vertex : vertices) {
            modelVertices.push_back({glm::vec3{vertex.position[0], vertex.position[1], vertex.position[2]},
                                     glm::vec3{vertex.normal[0], vertex.normal[1], vertex.normal[2]},
                                     baseMaterial.color,
                                     {baseMaterial.ambient, baseMaterial.diffuse,
                                      baseMaterial.specular, baseMaterial.shininess}});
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
        const GLint modelLocation = gl.GetUniformLocation(program, "uModel");
        const GLint viewLocation = gl.GetUniformLocation(program, "uView");
        const GLint projectionLocation = gl.GetUniformLocation(program, "uProjection");
        const GLint lightLocation = gl.GetUniformLocation(program, "uLightDirection");
        const GLint cameraLocation = gl.GetUniformLocation(program, "uViewPosition");
        const GLint polygonColorsLocation = gl.GetUniformLocation(program, "uUsePolygonColors");
        const GLint lightViewProjectionLocation =
            gl.GetUniformLocation(program, "uLightViewProjection");
        const GLint shadowSamplerLocation = gl.GetUniformLocation(program, "uShadowMap");
        const GLint sceneDepthSamplerLocation =
            gl.GetUniformLocation(program, "uSceneDepth");
        const GLint viewportSizeLocation = gl.GetUniformLocation(program, "uViewportSize");
        const GLint nearPlaneLocation = gl.GetUniformLocation(program, "uNearPlane");
        const GLint farPlaneLocation = gl.GetUniformLocation(program, "uFarPlane");
        const GLint aoStrengthLocation =
            gl.GetUniformLocation(program, "uAmbientOcclusionStrength");
        const GLint depthModelLocationForRender =
            gl.GetUniformLocation(depthProgram, "uModel");
        const GLint depthViewProjectionLocationForRender =
            gl.GetUniformLocation(depthProgram, "uViewProjection");
        const glm::mat4 model{1.0f};
        bool layoutsEnabled = true;
        gl.UseProgram(program);
        gl.Uniform1i(shadowSamplerLocation, 2);
        gl.Uniform1i(sceneDepthSamplerLocation, 1);
        gl.Uniform1f(aoStrengthLocation, 0.85f);
        const glm::vec3 lightDirection =
            glm::normalize(glm::vec3{0.5f, 1.0f, 0.4f});
        float shadowRadius = config.layout.prismRange + 2.0f;
        for (const Obj::Vertex& vertex : vertices) {
            shadowRadius = std::max(
                shadowRadius,
                static_cast<float>(
                    glm::length(glm::vec3{vertex.position[0], vertex.position[1],
                                          vertex.position[2]}) +
                    config.layout.prismRange + 2.0));
        }
        constexpr float nearPlane = 0.1f;
        constexpr float farPlane = 100.0f;
        const glm::mat4 lightView = glm::lookAt(
            lightDirection * shadowRadius * 2.0f,
            glm::vec3{0.0f},
            glm::vec3{0.0f, 1.0f, 0.0f});
        const glm::mat4 lightProjection = glm::ortho(
            -shadowRadius, shadowRadius, -shadowRadius, shadowRadius,
            nearPlane, shadowRadius * 4.0f);
        const glm::mat4 lightViewProjection = lightProjection * lightView;
        const auto drawDepthScene = [&](const glm::mat4& viewProjection,
                                        bool useSplitMesh) {
            gl.UseProgram(depthProgram);
            gl.UniformMatrix4fv(depthViewProjectionLocationForRender, 1, GL_FALSE,
                                glm::value_ptr(viewProjection));
            gl.UniformMatrix4fv(depthModelLocationForRender, 1, GL_FALSE,
                                glm::value_ptr(model));
            gl.BindVertexArray(useSplitMesh ? splitVertexArray : modelVertexArray);
            gl.DrawElements(GL_TRIANGLES,
                            static_cast<GLsizei>(useSplitMesh
                                ? splitMesh.indices.size() : modelIndices.size()),
                            GL_UNSIGNED_INT, nullptr);
            if (layoutsEnabled) {
                for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                    if (layout->uploaded && layout->indexCount > 0) {
                        gl.BindVertexArray(layout->vertexArray);
                        gl.DrawElements(GL_TRIANGLES, layout->indexCount,
                                        GL_UNSIGNED_INT, nullptr);
                    }
                }
            }
        };
        Camera camera;
        int framebufferWidth = 1000;
        int framebufferHeight = 720;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        gl.Viewport(0, 0, framebufferWidth, framebufferHeight);
        double previousFrameTime = glfwGetTime();
        bool splitViewEnabled = false;
        bool vKeyWasPressed = false;
        bool lKeyWasPressed = false;
        const auto releaseLayoutGpu = [](DynamicLayout& layout) {
            if (!layout.uploaded) {
                return;
            }
            gl.DeleteBuffers(1, &layout.elementBuffer);
            gl.DeleteBuffers(1, &layout.vertexBuffer);
            gl.DeleteVertexArrays(1, &layout.vertexArray);
            layout.elementBuffer = 0;
            layout.vertexBuffer = 0;
            layout.vertexArray = 0;
            layout.indexCount = 0;
            layout.uploaded = false;
            layout.hasUploadedLod = false;
        };
        const auto startLayoutWorker = [&](DynamicLayout& layout, LayoutLod lod) {
            layout.cancelRequested.store(false, std::memory_order_relaxed);
            layout.generatedLod = lod;
            layout.failure = nullptr;
            layout.state.store(LayoutJobState::Generating, std::memory_order_release);
            try {
                DynamicLayout* const layoutState = &layout;
                const std::vector<Layout::Placement>* const initialPrisms =
                    !layout.prismPlacements.empty() ? &layout.prismPlacements : nullptr;
                layout.worker = std::thread(
                    [layoutState, &config, &layoutObjectModels,
                     boundaryObjectModel = boundaryObjectModel.get(),
                     vertexObjectModel = vertexObjectModel.get(),
                     vertexObjectOwners = &layout.vertexObjectOwners,
                     lod, initialPrisms] {
                    try {
                        layoutState->generatedPrismPlacements.clear();
                        layoutState->mesh = buildRegionLayoutMesh(
                            *layoutState->polygon, *layoutState->region, config.layout,
                            config.materials, layoutObjectModels,
                            boundaryObjectModel,
                            vertexObjectModel, vertexObjectOwners,
                            lod == LayoutLod::Full,
                            initialPrisms,
                            layoutState->generatedPrismPlacements,
                            layoutState->cancelRequested);
                        layoutState->state.store(
                            layoutState->cancelRequested.load(std::memory_order_relaxed)
                                ? LayoutJobState::Cancelled
                                : LayoutJobState::Ready,
                            std::memory_order_release);
                    } catch (...) {
                        layoutState->failure = std::current_exception();
                        layoutState->state.store(LayoutJobState::Failed,
                                                 std::memory_order_release);
                    }
                });
            } catch (...) {
                layout.state.store(LayoutJobState::Unloaded, std::memory_order_release);
                throw;
            }
        };

        std::cout << "Loaded " << triangles.size() << " triangles from " << modelPath
                  << " and generated " << splitMesh.indices.size() / 3
                  << " Voronoi triangles. Layouts are generated on demand within "
                  << config.layout.objectRange << " units (objects) and "
                  << config.layout.prismRange << " units (prisms). WASD move, "
                     "Space/Shift rise/descend, arrows look, "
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
                                               : "Material-shaded model view enabled\n");
            }
            vKeyWasPressed = vKeyIsPressed;
            const bool lKeyIsPressed = glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS;
            if (lKeyIsPressed && !lKeyWasPressed) {
                layoutsEnabled = !layoutsEnabled;
                std::cout << (layoutsEnabled ? "Voronoi region layouts enabled\n"
                                             : "Voronoi region layouts disabled\n");
            }
            lKeyWasPressed = lKeyIsPressed;

            const unsigned int reportedConcurrency = std::thread::hardware_concurrency();
            const std::size_t maxConcurrentLayouts =
                std::min<std::size_t>(
                    8, std::max<std::size_t>(1, reportedConcurrency));
            std::size_t activeLayoutWorkers = 0;
            for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                if (layout->state.load(std::memory_order_acquire) ==
                    LayoutJobState::Generating) {
                    ++activeLayoutWorkers;
                }
            }

            for (const std::unique_ptr<DynamicLayout>& layoutPointer : dynamicLayouts) {
                DynamicLayout& layout = *layoutPointer;
                const float distance = glm::distance(camera.position, layout.center);
                const LayoutLod desiredLod = !layoutsEnabled
                    ? LayoutLod::None
                    : distance <= config.layout.objectRange
                        ? LayoutLod::Full
                        : distance <= config.layout.prismRange
                            ? LayoutLod::PrismsOnly
                            : LayoutLod::None;

                LayoutJobState state = layout.state.load(std::memory_order_acquire);
                if (state != LayoutJobState::Generating && layout.worker.joinable()) {
                    layout.worker.join();
                }
                if (state == LayoutJobState::Generating) {
                    layout.cancelRequested.store(
                        desiredLod != layout.generatedLod,
                        std::memory_order_relaxed);
                    continue;
                }
                if (state == LayoutJobState::Failed) {
                    try {
                        std::rethrow_exception(layout.failure);
                    } catch (const std::exception& error) {
                        throw std::runtime_error(
                            std::string("layout generation failed: ") + error.what());
                    } catch (...) {
                        throw std::runtime_error(
                            "layout generation failed with an unknown exception");
                    }
                }
                if (state == LayoutJobState::Cancelled) {
                    layout.mesh = SplitMesh{};
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    state = LayoutJobState::Unloaded;
                }
                if (desiredLod == LayoutLod::None) {
                    releaseLayoutGpu(layout);
                    layout.mesh = SplitMesh{};
                    layout.prismPlacements.clear();
                    layout.generatedPrismPlacements.clear();
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    continue;
                }
                if (state == LayoutJobState::Ready &&
                    layout.generatedLod != desiredLod) {
                    layout.mesh = SplitMesh{};
                    layout.state.store(LayoutJobState::Unloaded,
                                       std::memory_order_release);
                    state = LayoutJobState::Unloaded;
                }
                if (state == LayoutJobState::Unloaded) {
                    if (activeLayoutWorkers < maxConcurrentLayouts) {
                        startLayoutWorker(layout, desiredLod);
                        ++activeLayoutWorkers;
                        continue;
                    }
                }
                if (state == LayoutJobState::Ready &&
                    (!layout.hasUploadedLod ||
                     layout.uploadedLod != layout.generatedLod)) {
                    if (layout.mesh.indices.size() >
                        static_cast<std::size_t>(
                            std::numeric_limits<GLsizei>::max())) {
                        throw std::runtime_error(
                            "Generated layout has too many indices for a draw call");
                    }
                    if (!layout.generatedPrismPlacements.empty()) {
                        layout.prismPlacements =
                            std::move(layout.generatedPrismPlacements);
                    }
                    GLuint newVertexArray = 0;
                    GLuint newVertexBuffer = 0;
                    GLuint newElementBuffer = 0;
                    if (!layout.mesh.indices.empty()) {
                        createMesh(layout.mesh.vertices, layout.mesh.indices,
                                   newVertexArray, newVertexBuffer, newElementBuffer);
                    }
                    if (layout.uploaded) {
                        releaseLayoutGpu(layout);
                    }
                    layout.vertexArray = newVertexArray;
                    layout.vertexBuffer = newVertexBuffer;
                    layout.elementBuffer = newElementBuffer;
                    layout.indexCount = static_cast<GLsizei>(layout.mesh.indices.size());
                    layout.mesh = SplitMesh{};
                    layout.uploaded = layout.indexCount > 0;
                    layout.uploadedLod = layout.generatedLod;
                    layout.hasUploadedLod = true;
                }
            }

            glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
            const glm::mat4 projection = glm::perspective(
                glm::radians(45.0f),
                static_cast<float>(std::max(framebufferWidth, 1)) /
                    static_cast<float>(std::max(framebufferHeight, 1)),
                0.1f, 100.0f);
            const glm::mat4 view = glm::lookAt(camera.position,
                                               camera.position + camera.forward(),
                                               glm::vec3{0.0f, 1.0f, 0.0f});
            const bool useSplitMesh = splitViewEnabled;

            gl.BindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer);
            gl.Viewport(0, 0, shadowMapSize, shadowMapSize);
            gl.ClearDepth(1.0);
            gl.Clear(GL_DEPTH_BUFFER_BIT);
            drawDepthScene(lightViewProjection, useSplitMesh);

            gl.BindFramebuffer(GL_FRAMEBUFFER, sceneDepthFramebuffer);
            gl.Viewport(0, 0, sceneDepthWidth, sceneDepthHeight);
            gl.ClearDepth(1.0);
            gl.Clear(GL_DEPTH_BUFFER_BIT);
            drawDepthScene(projection * view, useSplitMesh);

            gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
            gl.Viewport(0, 0, framebufferWidth, framebufferHeight);
            gl.ClearColor(0.08f, 0.10f, 0.14f, 1.0f);
            gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            gl.UseProgram(backgroundProgram);
            gl.UniformMatrix4fv(backgroundViewLocation, 1, GL_FALSE,
                                glm::value_ptr(glm::mat4{glm::mat3{view}}));
            gl.UniformMatrix4fv(backgroundProjectionLocation, 1, GL_FALSE,
                                glm::value_ptr(projection));
            gl.DepthFunc(GL_LEQUAL);
            gl.DepthMask(GL_FALSE);
            gl.ActiveTexture(GL_TEXTURE0);
            gl.BindTexture(GL_TEXTURE_CUBE_MAP, backgroundCubemap);
            gl.BindVertexArray(backgroundVertexArray);
            gl.DrawArrays(GL_TRIANGLES, 0, 36);
            gl.DepthMask(GL_TRUE);
            gl.DepthFunc(GL_LESS);

            gl.UseProgram(program);
            gl.UniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(model));
            gl.UniformMatrix4fv(viewLocation, 1, GL_FALSE, glm::value_ptr(view));
            gl.UniformMatrix4fv(projectionLocation, 1, GL_FALSE,
                                glm::value_ptr(projection));
            gl.UniformMatrix4fv(lightViewProjectionLocation, 1, GL_FALSE,
                                glm::value_ptr(lightViewProjection));
            gl.Uniform3f(lightLocation, -lightDirection.x, -lightDirection.y,
                         -lightDirection.z);
            gl.Uniform3f(cameraLocation, camera.position.x, camera.position.y,
                         camera.position.z);
            gl.Uniform2f(viewportSizeLocation,
                         static_cast<float>(std::max(framebufferWidth, 1)),
                         static_cast<float>(std::max(framebufferHeight, 1)));
            gl.Uniform1f(nearPlaneLocation, nearPlane);
            gl.Uniform1f(farPlaneLocation, farPlane);
            gl.Uniform1i(polygonColorsLocation, splitViewEnabled ? 1 : 0);
            gl.ActiveTexture(GL_TEXTURE1);
            gl.BindTexture(GL_TEXTURE_2D, sceneDepthTexture);
            gl.ActiveTexture(GL_TEXTURE2);
            gl.BindTexture(GL_TEXTURE_2D, shadowDepthTexture);
            gl.BindVertexArray(splitViewEnabled ? splitVertexArray : modelVertexArray);
            gl.DrawElements(GL_TRIANGLES,
                            static_cast<GLsizei>(splitViewEnabled
                                ? splitMesh.indices.size()
                                : modelIndices.size()),
                            GL_UNSIGNED_INT, nullptr);
            if (layoutsEnabled) {
                for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
                    if (layout->uploaded && layout->indexCount > 0) {
                        gl.BindVertexArray(layout->vertexArray);
                        gl.DrawElements(GL_TRIANGLES, layout->indexCount,
                                        GL_UNSIGNED_INT, nullptr);
                    }
                }
            }
            glfwSwapBuffers(window);
        }

        for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
            layout->cancelRequested.store(true, std::memory_order_relaxed);
        }
        for (const std::unique_ptr<DynamicLayout>& layout : dynamicLayouts) {
            if (layout->worker.joinable()) {
                layout->worker.join();
            }
            releaseLayoutGpu(*layout);
        }
        gl.DeleteBuffers(1, &modelElementBuffer);
        gl.DeleteBuffers(1, &modelVertexBuffer);
        gl.DeleteVertexArrays(1, &modelVertexArray);
        gl.DeleteBuffers(1, &splitElementBuffer);
        gl.DeleteBuffers(1, &splitVertexBuffer);
        gl.DeleteVertexArrays(1, &splitVertexArray);
        gl.DeleteBuffers(1, &backgroundVertexBuffer);
        gl.DeleteVertexArrays(1, &backgroundVertexArray);
        gl.DeleteTextures(1, &backgroundCubemap);
        gl.DeleteTextures(1, &shadowDepthTexture);
        gl.DeleteFramebuffers(1, &shadowFramebuffer);
        gl.DeleteTextures(1, &sceneDepthTexture);
        gl.DeleteFramebuffers(1, &sceneDepthFramebuffer);
        gl.DeleteProgram(depthProgram);
        gl.DeleteProgram(backgroundProgram);
        gl.DeleteProgram(program);
        glfwDestroyWindow(window);
        glfwTerminate();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
