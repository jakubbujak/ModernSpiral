#include "GL.h"

#include <type_traits>

namespace ms::gl
{
Functions f {};

bool load (ProcLoader loader)
{
    bool ok = true;
    auto get = [&] (auto& fn, const char* name)
    {
        fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> (loader (name));
        if (fn == nullptr) ok = false;
    };

    get (f.Viewport, "glViewport");             get (f.ClearColor, "glClearColor");
    get (f.Clear, "glClear");                   get (f.Enable, "glEnable");
    get (f.Disable, "glDisable");               get (f.BlendFunc, "glBlendFunc");
    get (f.Scissor, "glScissor");               get (f.GenTextures, "glGenTextures");
    get (f.DeleteTextures, "glDeleteTextures"); get (f.BindTexture, "glBindTexture");
    get (f.TexImage2D, "glTexImage2D");         get (f.TexSubImage2D, "glTexSubImage2D");
    get (f.TexParameteri, "glTexParameteri");   get (f.PixelStorei, "glPixelStorei");
    get (f.ActiveTexture, "glActiveTexture");   get (f.CreateShader, "glCreateShader");
    get (f.ShaderSource, "glShaderSource");     get (f.CompileShader, "glCompileShader");
    get (f.GetShaderiv, "glGetShaderiv");       get (f.GetShaderInfoLog, "glGetShaderInfoLog");
    get (f.DeleteShader, "glDeleteShader");     get (f.CreateProgram, "glCreateProgram");
    get (f.AttachShader, "glAttachShader");     get (f.BindAttribLocation, "glBindAttribLocation");
    get (f.LinkProgram, "glLinkProgram");       get (f.GetProgramiv, "glGetProgramiv");
    get (f.GetProgramInfoLog, "glGetProgramInfoLog"); get (f.DeleteProgram, "glDeleteProgram");
    get (f.UseProgram, "glUseProgram");         get (f.GetUniformLocation, "glGetUniformLocation");
    get (f.Uniform1i, "glUniform1i");           get (f.Uniform1f, "glUniform1f");
    get (f.Uniform2f, "glUniform2f");           get (f.GenVertexArrays, "glGenVertexArrays");
    get (f.DeleteVertexArrays, "glDeleteVertexArrays"); get (f.BindVertexArray, "glBindVertexArray");
    get (f.GenBuffers, "glGenBuffers");         get (f.DeleteBuffers, "glDeleteBuffers");
    get (f.BindBuffer, "glBindBuffer");         get (f.BufferData, "glBufferData");
    get (f.EnableVertexAttribArray, "glEnableVertexAttribArray");
    get (f.VertexAttribPointer, "glVertexAttribPointer");
    get (f.DrawArrays, "glDrawArrays");
    get (f.GenFramebuffers, "glGenFramebuffers");
    get (f.DeleteFramebuffers, "glDeleteFramebuffers");
    get (f.BindFramebuffer, "glBindFramebuffer");
    get (f.FramebufferTexture2D, "glFramebufferTexture2D");
    get (f.CheckFramebufferStatus, "glCheckFramebufferStatus");
    return ok;
}
} // namespace ms::gl
