#pragma once

// Minimal OpenGL 3.3 core loader (no external headers, no GLEW/GLAD).
#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
  #define MSGL_APIENTRY __stdcall
#else
  #define MSGL_APIENTRY
#endif

namespace ms::gl
{
using GLenum = unsigned int;   using GLuint = unsigned int;   using GLint = int;
using GLsizei = int;           using GLfloat = float;         using GLboolean = unsigned char;
using GLbitfield = unsigned int; using GLchar = char;         using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

enum : GLenum
{
    COLOR_BUFFER_BIT = 0x4000, BLEND = 0x0BE2, SCISSOR_TEST = 0x0C11, DEPTH_TEST = 0x0B71, CULL_FACE = 0x0B44,
    ONE = 1, ONE_MINUS_SRC_ALPHA = 0x0303, TRIANGLES = 0x0004, TRIANGLE_STRIP = 0x0005,
    TEXTURE_2D = 0x0DE1, TEXTURE0 = 0x84C0, TEXTURE_MIN_FILTER = 0x2801, TEXTURE_MAG_FILTER = 0x2800,
    TEXTURE_WRAP_S = 0x2802, TEXTURE_WRAP_T = 0x2803, NEAREST = 0x2600, LINEAR = 0x2601, CLAMP_TO_EDGE = 0x812F,
    UNPACK_ALIGNMENT = 0x0CF5, RED = 0x1903, R8 = 0x8229, RGBA = 0x1908, RGBA16 = 0x805B,
    UNSIGNED_BYTE = 0x1401, UNSIGNED_SHORT = 0x1403, FLOAT = 0x1406, FALSE_ = 0,
    ARRAY_BUFFER = 0x8892, STREAM_DRAW = 0x88E0, STATIC_DRAW = 0x88E4,
    VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30, COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82,
    INFO_LOG_LENGTH = 0x8B84, FRAMEBUFFER_SRGB = 0x8DB9,
    FRAMEBUFFER = 0x8D40, COLOR_ATTACHMENT0 = 0x8CE0, FRAMEBUFFER_COMPLETE = 0x8CD5, RGBA8 = 0x8058,
    TEXTURE1 = 0x84C1
};

struct Functions
{
    void (MSGL_APIENTRY* Viewport) (GLint, GLint, GLsizei, GLsizei);
    void (MSGL_APIENTRY* ClearColor) (GLfloat, GLfloat, GLfloat, GLfloat);
    void (MSGL_APIENTRY* Clear) (GLbitfield);
    void (MSGL_APIENTRY* Enable) (GLenum);
    void (MSGL_APIENTRY* Disable) (GLenum);
    void (MSGL_APIENTRY* BlendFunc) (GLenum, GLenum);
    void (MSGL_APIENTRY* Scissor) (GLint, GLint, GLsizei, GLsizei);
    void (MSGL_APIENTRY* GenTextures) (GLsizei, GLuint*);
    void (MSGL_APIENTRY* DeleteTextures) (GLsizei, const GLuint*);
    void (MSGL_APIENTRY* BindTexture) (GLenum, GLuint);
    void (MSGL_APIENTRY* TexImage2D) (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    void (MSGL_APIENTRY* TexSubImage2D) (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
    void (MSGL_APIENTRY* TexParameteri) (GLenum, GLenum, GLint);
    void (MSGL_APIENTRY* PixelStorei) (GLenum, GLint);
    void (MSGL_APIENTRY* ActiveTexture) (GLenum);
    GLuint (MSGL_APIENTRY* CreateShader) (GLenum);
    void (MSGL_APIENTRY* ShaderSource) (GLuint, GLsizei, const GLchar* const*, const GLint*);
    void (MSGL_APIENTRY* CompileShader) (GLuint);
    void (MSGL_APIENTRY* GetShaderiv) (GLuint, GLenum, GLint*);
    void (MSGL_APIENTRY* GetShaderInfoLog) (GLuint, GLsizei, GLsizei*, GLchar*);
    void (MSGL_APIENTRY* DeleteShader) (GLuint);
    GLuint (MSGL_APIENTRY* CreateProgram) ();
    void (MSGL_APIENTRY* AttachShader) (GLuint, GLuint);
    void (MSGL_APIENTRY* BindAttribLocation) (GLuint, GLuint, const GLchar*);
    void (MSGL_APIENTRY* LinkProgram) (GLuint);
    void (MSGL_APIENTRY* GetProgramiv) (GLuint, GLenum, GLint*);
    void (MSGL_APIENTRY* GetProgramInfoLog) (GLuint, GLsizei, GLsizei*, GLchar*);
    void (MSGL_APIENTRY* DeleteProgram) (GLuint);
    void (MSGL_APIENTRY* UseProgram) (GLuint);
    GLint (MSGL_APIENTRY* GetUniformLocation) (GLuint, const GLchar*);
    void (MSGL_APIENTRY* Uniform1i) (GLint, GLint);
    void (MSGL_APIENTRY* Uniform1f) (GLint, GLfloat);
    void (MSGL_APIENTRY* Uniform2f) (GLint, GLfloat, GLfloat);
    void (MSGL_APIENTRY* GenVertexArrays) (GLsizei, GLuint*);
    void (MSGL_APIENTRY* DeleteVertexArrays) (GLsizei, const GLuint*);
    void (MSGL_APIENTRY* BindVertexArray) (GLuint);
    void (MSGL_APIENTRY* GenBuffers) (GLsizei, GLuint*);
    void (MSGL_APIENTRY* DeleteBuffers) (GLsizei, const GLuint*);
    void (MSGL_APIENTRY* BindBuffer) (GLenum, GLuint);
    void (MSGL_APIENTRY* BufferData) (GLenum, GLsizeiptr, const void*, GLenum);
    void (MSGL_APIENTRY* EnableVertexAttribArray) (GLuint);
    void (MSGL_APIENTRY* VertexAttribPointer) (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
    void (MSGL_APIENTRY* DrawArrays) (GLenum, GLint, GLsizei);
    void (MSGL_APIENTRY* GenFramebuffers) (GLsizei, GLuint*);
    void (MSGL_APIENTRY* DeleteFramebuffers) (GLsizei, const GLuint*);
    void (MSGL_APIENTRY* BindFramebuffer) (GLenum, GLuint);
    void (MSGL_APIENTRY* FramebufferTexture2D) (GLenum, GLenum, GLenum, GLuint, GLint);
    GLenum (MSGL_APIENTRY* CheckFramebufferStatus) (GLenum);
};

// Filled by load(); valid for the thread/context that called it.
extern Functions f;

using ProcLoader = void* (*) (const char* name);
bool load (ProcLoader loader);
} // namespace ms::gl
