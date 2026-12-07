// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/shared_library.h"

#include <string>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "fmi/load_error.h"

namespace vecosim::fmi {
namespace {

#ifdef _WIN32

// Converts a UTF-16 text of the system into UTF-8.
std::string ToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}

// Returns the system's message for an error code, without the trailing line break.
std::string SystemErrorMessage(const DWORD code) {
    LPWSTR buffer = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                                        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string message = length > 0 && buffer != nullptr ? ToUtf8(std::wstring(buffer, length)) : std::string();
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' ')) {
        message.pop_back();
    }
    return message + " (error " + std::to_string(code) + ")";
}

void* OpenLibrary(const std::filesystem::path& path, std::string& error) {
    // No message boxes of the system for missing DLLs or unreadable media: Vecosim reports the error itself and may
    // run headless.
    DWORD previous_mode = 0;
    const bool mode_set = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &previous_mode) != FALSE;
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    const DWORD code = GetLastError();
    if (mode_set) {
        SetThreadErrorMode(previous_mode, nullptr);
    }
    if (module == nullptr) {
        error = SystemErrorMessage(code);
    }
    return static_cast<void*>(module);
}

void CloseLibrary(void* handle) noexcept { FreeLibrary(static_cast<HMODULE>(handle)); }

void* FindSymbol(void* handle, const char* name) noexcept { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), name)); }

#else

void* OpenLibrary(const std::filesystem::path& path, std::string& error) {
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* message = dlerror();
        error = message != nullptr ? message : "unknown error";
    }
    return handle;
}

void CloseLibrary(void* handle) noexcept { dlclose(handle); }

void* FindSymbol(void* handle, const char* name) noexcept { return dlsym(handle, name); }

#endif

}  // namespace

SharedLibrary SharedLibrary::Load(const std::filesystem::path& path, const std::string& source) {
    if (!path.is_absolute()) {
        ThrowLoadError(source, "Internal error: the FMU's binary " + path.u8string() + " is not given as an absolute path.",
                       "This is an internal error of Vecosim; please report it.");
    }
    std::string error;
    // Windows' LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR needs a fully qualified path with backslashes.
    void* handle = OpenLibrary(path.lexically_normal().make_preferred(), error);
    if (handle == nullptr) {
        ThrowLoadError(source, "The FMU's binary " + path.filename().u8string() + " cannot be loaded: " + error,
                       "Check that the FMU is built for this platform (64-bit) and that the libraries it needs are installed; the message names the missing "
                       "or incompatible file.");
    }
    return {path, handle};
}

SharedLibrary::~SharedLibrary() { Unload(); }

SharedLibrary::SharedLibrary(SharedLibrary&& other) noexcept : path_(std::move(other.path_)), handle_(std::exchange(other.handle_, nullptr)) {}

SharedLibrary& SharedLibrary::operator=(SharedLibrary&& other) noexcept {
    if (this != &other) {
        Unload();
        path_ = std::move(other.path_);
        handle_ = std::exchange(other.handle_, nullptr);
    }
    return *this;
}

void* SharedLibrary::Symbol(const char* name) const noexcept { return handle_ != nullptr ? FindSymbol(handle_, name) : nullptr; }

void SharedLibrary::Unload() noexcept {
    if (handle_ != nullptr) {
        CloseLibrary(handle_);
        handle_ = nullptr;
    }
}

}  // namespace vecosim::fmi
