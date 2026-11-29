#pragma once

#define GLFW_INCLUDE_NONE
#include <GL/glcorearb.h>
#include <GLFW/glfw3.h>

struct GLApi {
    PFNGLCREATESHADERPROC CreateShader{};
    PFNGLSHADERSOURCEPROC ShaderSource{};
    PFNGLCOMPILESHADERPROC CompileShader{};
    PFNGLGETSHADERIVPROC GetShaderiv{};
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog{};
    PFNGLDELETESHADERPROC DeleteShader{};
    PFNGLCREATEPROGRAMPROC CreateProgram{};
    PFNGLATTACHSHADERPROC AttachShader{};
    PFNGLLINKPROGRAMPROC LinkProgram{};
    PFNGLGETPROGRAMIVPROC GetProgramiv{};
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog{};
    PFNGLDELETEPROGRAMPROC DeleteProgram{};
    PFNGLUSEPROGRAMPROC UseProgram{};
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation{};
    PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv{};
    PFNGLUNIFORM3FPROC Uniform3f{};
    PFNGLUNIFORM1IPROC Uniform1i{};
    PFNGLGENTEXTURESPROC GenTextures{};
    PFNGLBINDTEXTUREPROC BindTexture{};
    PFNGLDELETETEXTURESPROC DeleteTextures{};
    PFNGLTEXIMAGE2DPROC TexImage2D{};
    PFNGLTEXPARAMETERIPROC TexParameteri{};
    PFNGLACTIVETEXTUREPROC ActiveTexture{};
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays{};
    PFNGLBINDVERTEXARRAYPROC BindVertexArray{};
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays{};
    PFNGLGENBUFFERSPROC GenBuffers{};
    PFNGLBINDBUFFERPROC BindBuffer{};
    PFNGLBUFFERDATAPROC BufferData{};
    PFNGLDELETEBUFFERSPROC DeleteBuffers{};
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer{};
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray{};
    PFNGLENABLEPROC Enable{};
    PFNGLDEPTHMASKPROC DepthMask{};
    PFNGLDEPTHFUNCPROC DepthFunc{};
    PFNGLVIEWPORTPROC Viewport{};
    PFNGLCLEARCOLORPROC ClearColor{};
    PFNGLCLEARPROC Clear{};
    PFNGLDRAWARRAYSPROC DrawArrays{};
    PFNGLDRAWELEMENTSPROC DrawElements{};

    bool Load()
    {
#define LOAD_GL(member, suffix, functionName) \
        member = reinterpret_cast<PFNGL##suffix##PROC>(glfwGetProcAddress("gl" #functionName)); \
        if (member == nullptr) return false
        LOAD_GL(CreateShader, CREATESHADER, CreateShader);
        LOAD_GL(ShaderSource, SHADERSOURCE, ShaderSource);
        LOAD_GL(CompileShader, COMPILESHADER, CompileShader);
        LOAD_GL(GetShaderiv, GETSHADERIV, GetShaderiv);
        LOAD_GL(GetShaderInfoLog, GETSHADERINFOLOG, GetShaderInfoLog);
        LOAD_GL(DeleteShader, DELETESHADER, DeleteShader);
        LOAD_GL(CreateProgram, CREATEPROGRAM, CreateProgram);
        LOAD_GL(AttachShader, ATTACHSHADER, AttachShader);
        LOAD_GL(LinkProgram, LINKPROGRAM, LinkProgram);
        LOAD_GL(GetProgramiv, GETPROGRAMIV, GetProgramiv);
        LOAD_GL(GetProgramInfoLog, GETPROGRAMINFOLOG, GetProgramInfoLog);
        LOAD_GL(DeleteProgram, DELETEPROGRAM, DeleteProgram);
        LOAD_GL(UseProgram, USEPROGRAM, UseProgram);
        LOAD_GL(GetUniformLocation, GETUNIFORMLOCATION, GetUniformLocation);
        LOAD_GL(UniformMatrix4fv, UNIFORMMATRIX4FV, UniformMatrix4fv);
        LOAD_GL(Uniform3f, UNIFORM3F, Uniform3f);
        LOAD_GL(Uniform1i, UNIFORM1I, Uniform1i);
        LOAD_GL(GenTextures, GENTEXTURES, GenTextures);
        LOAD_GL(BindTexture, BINDTEXTURE, BindTexture);
        LOAD_GL(DeleteTextures, DELETETEXTURES, DeleteTextures);
        LOAD_GL(TexImage2D, TEXIMAGE2D, TexImage2D);
        LOAD_GL(TexParameteri, TEXPARAMETERI, TexParameteri);
        LOAD_GL(ActiveTexture, ACTIVETEXTURE, ActiveTexture);
        LOAD_GL(GenVertexArrays, GENVERTEXARRAYS, GenVertexArrays);
        LOAD_GL(BindVertexArray, BINDVERTEXARRAY, BindVertexArray);
        LOAD_GL(DeleteVertexArrays, DELETEVERTEXARRAYS, DeleteVertexArrays);
        LOAD_GL(GenBuffers, GENBUFFERS, GenBuffers);
        LOAD_GL(BindBuffer, BINDBUFFER, BindBuffer);
        LOAD_GL(BufferData, BUFFERDATA, BufferData);
        LOAD_GL(DeleteBuffers, DELETEBUFFERS, DeleteBuffers);
        LOAD_GL(VertexAttribPointer, VERTEXATTRIBPOINTER, VertexAttribPointer);
        LOAD_GL(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray);
        LOAD_GL(Enable, ENABLE, Enable);
        LOAD_GL(DepthMask, DEPTHMASK, DepthMask);
        LOAD_GL(DepthFunc, DEPTHFUNC, DepthFunc);
        LOAD_GL(Viewport, VIEWPORT, Viewport);
        LOAD_GL(ClearColor, CLEARCOLOR, ClearColor);
        LOAD_GL(Clear, CLEAR, Clear);
        LOAD_GL(DrawArrays, DRAWARRAYS, DrawArrays);
        LOAD_GL(DrawElements, DRAWELEMENTS, DrawElements);
#undef LOAD_GL
        return true;
    }
};

inline GLApi gl;
