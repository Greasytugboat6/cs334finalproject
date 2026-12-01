#include "cubemap.hpp"

#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>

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

// Reports libjpeg errors by returning control to the caller's setjmp handler.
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

// Decodes a JPEG file into a tightly packed RGB pixel buffer.
RgbImage loadJpeg(const std::string& path)
{
    std::unique_ptr<JpegLoadState> state = std::make_unique<JpegLoadState>();
    state->file = std::fopen(path.c_str(), "rb");
    if (state->file == nullptr) {
        throw std::runtime_error("could not open background image: " + path);
    }

    // Configure libjpeg error handling and begin decompressing the source.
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

    // Validate dimensions and allocate the full RGB scan buffer.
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
    // Copy decompressed scanlines into the buffer and release libjpeg resources.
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

} // namespace

// Builds an OpenGL cubemap by extracting and orienting faces from a 3-by-4 JPEG cross.
GLuint createCubemapFromCross(const std::string& path)
{
    const RgbImage image = loadJpeg(path);
    if (image.width % 3 != 0 || image.height % 4 != 0 ||
        image.width / 3 != image.height / 4) {
        throw std::runtime_error(
            "background image must be a 3-by-4 cubemap cross with square faces: " + path);
    }

    // Validate and describe the six source regions within the cubemap cross.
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
    // Extract each oriented face and upload it to its cube-map target.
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
