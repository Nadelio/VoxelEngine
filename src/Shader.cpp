#include "Shader.hpp"

#include <fstream>
#include <sstream>
#include <vector>
#include <cassert>
#include <filesystem>

namespace {
    PFNGLCREATESHADERPROC pglCreateShader = nullptr;
    PFNGLSHADERSOURCEPROC pglShaderSource = nullptr;
    PFNGLCOMPILESHADERPROC pglCompileShader = nullptr;
    PFNGLGETSHADERIVPROC pglGetShaderiv = nullptr;
    PFNGLGETSHADERINFOLOGPROC pglGetShaderInfoLog = nullptr;
    PFNGLCREATEPROGRAMPROC pglCreateProgram = nullptr;
    PFNGLATTACHSHADERPROC pglAttachShader = nullptr;
    PFNGLLINKPROGRAMPROC pglLinkProgram = nullptr;
    PFNGLGETPROGRAMIVPROC pglGetProgramiv = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC pglGetProgramInfoLog = nullptr;
    PFNGLUSEPROGRAMPROC pglUseProgram = nullptr;
    PFNGLDELETESHADERPROC pglDeleteShader = nullptr;
    PFNGLDELETEPROGRAMPROC pglDeleteProgram = nullptr;
    PFNGLGETUNIFORMLOCATIONPROC pglGetUniformLocation = nullptr;
    PFNGLUNIFORMMATRIX4FVPROC pglUniformMatrix4fv = nullptr;
    PFNGLUNIFORM1IPROC pglUniform1i = nullptr;
    PFNGLUNIFORM1FPROC pglUniform1f = nullptr;
    PFNGLUNIFORM2FPROC pglUniform2f = nullptr;
    PFNGLUNIFORM3FPROC pglUniform3f = nullptr;
    PFNGLUNIFORM4FPROC pglUniform4f = nullptr;

    bool gLoaded = false;

    template<typename Ft>
    Ft GLProc(const char* name) {
        return reinterpret_cast<Ft>(SDL_GL_GetProcAddress(name));
    }
}

Shader::~Shader() {
    assert (pglDeleteProgram);
    pglDeleteProgram(program_);
}

bool Shader::LoadOpenGLFunctions() {
    if (gLoaded) {
        return true;
    }

    gLoaded = (
       (pglCreateShader = GLProc<PFNGLCREATESHADERPROC>("glCreateShader"))
    && (pglShaderSource = GLProc<PFNGLSHADERSOURCEPROC>("glShaderSource"))
    && (pglCompileShader = GLProc<PFNGLCOMPILESHADERPROC>("glCompileShader"))
    && (pglGetShaderiv = GLProc<PFNGLGETSHADERIVPROC>("glGetShaderiv"))
    && (pglGetShaderInfoLog = GLProc<PFNGLGETSHADERINFOLOGPROC>("glGetShaderInfoLog"))
    && (pglCreateProgram = GLProc<PFNGLCREATEPROGRAMPROC>("glCreateProgram"))
    && (pglAttachShader = GLProc<PFNGLATTACHSHADERPROC>("glAttachShader"))
    && (pglLinkProgram = GLProc<PFNGLLINKPROGRAMPROC>("glLinkProgram"))
    && (pglGetProgramiv = GLProc<PFNGLGETPROGRAMIVPROC>("glGetProgramiv"))
    && (pglGetProgramInfoLog = GLProc<PFNGLGETPROGRAMINFOLOGPROC>("glGetProgramInfoLog"))
    && (pglUseProgram = GLProc<PFNGLUSEPROGRAMPROC>("glUseProgram"))
    && (pglDeleteShader = GLProc<PFNGLDELETESHADERPROC>("glDeleteShader"))
    && (pglDeleteProgram = GLProc<PFNGLDELETEPROGRAMPROC>("glDeleteProgram"))
    && (pglGetUniformLocation = GLProc<PFNGLGETUNIFORMLOCATIONPROC>("glGetUniformLocation"))
    && (pglUniformMatrix4fv = GLProc<PFNGLUNIFORMMATRIX4FVPROC>("glUniformMatrix4fv"))
    && (pglUniform1i = GLProc<PFNGLUNIFORM1IPROC>("glUniform1i"))
    && (pglUniform1f = GLProc<PFNGLUNIFORM1FPROC>("glUniform1f"))
    && (pglUniform2f = GLProc<PFNGLUNIFORM2FPROC>("glUniform2f"))
    && (pglUniform3f = GLProc<PFNGLUNIFORM3FPROC>("glUniform3f"))
    && (pglUniform4f = GLProc<PFNGLUNIFORM4FPROC>("glUniform4f"))
    );

    return gLoaded;
}

std::string Shader::ReadTextFile(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        SDL_Log("Could not open shader file: %s", path.c_str());
        return {};
    }

    // Includes are relative to their owning shader and bounded to reject cycles.
    thread_local int includeDepth = 0;
    if (includeDepth >= 16) {
        SDL_Log("Shader include nesting exceeded: %s", path.c_str());
        return {};
    }
    struct DepthGuard {
        int& depth;
        explicit DepthGuard(int& value) : depth(value) { ++depth; }
        ~DepthGuard() { --depth; }
    } guard(includeDepth);
    std::stringstream buffer;
    std::string line;
    while (std::getline(input, line)) {
        const auto start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line.compare(start, 8, "#include") == 0) {
            const auto first = line.find('"', start + 8);
            const auto last = first == std::string::npos ? first : line.find('"', first + 1);
            if (first == std::string::npos || last == std::string::npos) {
                SDL_Log("Malformed shader include in: %s", path.c_str());
                return {};
            }
            const auto includedPath = std::filesystem::path(path).parent_path() /
                line.substr(first + 1, last - first - 1);
            const std::string included = ReadTextFile(includedPath.string());
            if (included.empty()) return {};
            buffer << included << '\n';
        } else {
            buffer << line << '\n';
        }
    }
    return buffer.str();
}

bool Shader::CheckShaderCompile(GLuint shader, const char* label) {
    GLint ok = 0;
    pglGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE) {
        return true;
    }

    GLint logLength = 0;
    pglGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
    std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1));
    pglGetShaderInfoLog(shader, logLength, nullptr, log.data());
    SDL_Log("Shader compile failed (%s): %s", label, log.data());
    return false;
}

bool Shader::CheckProgramLink(GLuint program) {
    GLint ok = 0;
    pglGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok == GL_TRUE) {
        return true;
    }

    GLint logLength = 0;
    pglGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
    std::vector<char> log(static_cast<size_t>(logLength > 1 ? logLength : 1));
    pglGetProgramInfoLog(program, logLength, nullptr, log.data());
    SDL_Log("Program link failed: %s", log.data());
    return false;
}

bool Shader::LoadFromFiles(const std::string& vertexPath, const std::string& fragmentPath) {
    locationCache_.clear();
    if (!LoadOpenGLFunctions()) {
        SDL_Log("Failed to load OpenGL shader functions.");
        return false;
    }

    const std::string vertexSrc = ReadTextFile(vertexPath);
    const std::string fragmentSrc = ReadTextFile(fragmentPath);
    if (vertexSrc.empty() || fragmentSrc.empty()) {
        return false;
    }

    const char* vPtr = vertexSrc.c_str();
    const char* fPtr = fragmentSrc.c_str();

    GLuint vertexShader = pglCreateShader(GL_VERTEX_SHADER);
    GLuint fragmentShader = pglCreateShader(GL_FRAGMENT_SHADER);

    pglShaderSource(vertexShader, 1, &vPtr, nullptr);
    pglCompileShader(vertexShader);
    if (!CheckShaderCompile(vertexShader, "vertex")) {
        pglDeleteShader(vertexShader);
        pglDeleteShader(fragmentShader);
        return false;
    }

    pglShaderSource(fragmentShader, 1, &fPtr, nullptr);
    pglCompileShader(fragmentShader);
    if (!CheckShaderCompile(fragmentShader, "fragment")) {
        pglDeleteShader(vertexShader);
        pglDeleteShader(fragmentShader);
        return false;
    }

    program_ = pglCreateProgram();
    pglAttachShader(program_, vertexShader);
    pglAttachShader(program_, fragmentShader);
    pglLinkProgram(program_);

    pglDeleteShader(vertexShader);
    pglDeleteShader(fragmentShader);

    if (!CheckProgramLink(program_)) {
        pglDeleteProgram(program_);
        program_ = 0;
        return false;
    }

    return true;
}

void Shader::Use() const {
    if (program_ != 0) {
        pglUseProgram(program_);
    }
}

void Shader::SetMat4(const char* name, const float* matrix) const {
    assert(pglGetUniformLocation && pglUniformMatrix4fv && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniformMatrix4fv(it->second, 1, GL_FALSE, matrix);
}

void Shader::SetMat4Array(const char* name, const float* matrices, std::size_t count) const {
    assert(pglGetUniformLocation && pglUniformMatrix4fv && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniformMatrix4fv(it->second, static_cast<GLsizei>(count), GL_FALSE, matrices);
}

void Shader::SetInt(const char* name, int value) const {
    assert(pglGetUniformLocation && pglUniform1i && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniform1i(it->second, value);
}

void Shader::SetFloat(const char* name, float value) const {
    assert(pglGetUniformLocation && pglUniform1f && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniform1f(it->second, value);
}

void Shader::SetVec4(const char* name, float x, float y, float z, float w) const {
    assert(pglGetUniformLocation && pglUniform4f && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniform4f(it->second, x, y, z, w);
}

void Shader::SetVec3(const char* name, float x, float y, float z) const {
    assert(pglGetUniformLocation && pglUniform3f && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniform3f(it->second, x, y, z);
}

void Shader::SetVec2(const char* name, float x, float y) const {
    assert(pglGetUniformLocation && pglUniform2f && program_ != 0);
    auto it = locationCache_.find(name);
    if (it == locationCache_.end())
        it = locationCache_.emplace(name, pglGetUniformLocation(program_, name)).first;
    pglUniform2f(it->second, x, y);
}
