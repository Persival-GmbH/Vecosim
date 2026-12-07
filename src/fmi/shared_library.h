// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_SHARED_LIBRARY_H_
#define VECOSIM_FMI_SHARED_LIBRARY_H_

#include <filesystem>
#include <string>
#include <utility>

namespace vecosim::fmi {

/**
 * @brief A shared library loaded at run time (the binary of an FMU); unloads it on destruction.
 *
 * - Linux: `dlopen(path, RTLD_NOW | RTLD_LOCAL)`. RTLD_LOCAL keeps the FMU's symbols out of the global scope, so two
 *   FMUs with their own copies of a library (e.g. protobuf) do not bind to each other's copy. RTLD_DEEPBIND is not used:
 *   AddressSanitizer does not support it. The FMU finds its own dependencies through its RUNPATH.
 * - Windows: `LoadLibraryExW` with the UTF-16 path and `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
 *   LOAD_LIBRARY_SEARCH_DEFAULT_DIRS`, so DLLs next to the FMU binary are found. Error dialogs of the system are
 *   suppressed.
 *
 * Loading the same file twice gives the same image. Copies of a file at different paths give separate images, each with
 * its own global state; this is why every FMU instance is unpacked into a folder of its own (FmuArchive). On Windows,
 * this holds for the FMU binary itself, which is loaded by its full path; DLLs that it imports by name are shared
 * between the copies once one of them is loaded.
 */
class SharedLibrary {
   public:
    /**
     * @brief Loads a shared library.
     * @param path Absolute path of the library; a relative path is an internal error (LoadError).
     * @param source Report source for errors, usually the FMU file.
     * @return The loaded library.
     * @throws LoadError with the system's error message if the library cannot be loaded, e.g. because it is
     * built for another platform or a library it depends on is missing.
     */
    static SharedLibrary Load(const std::filesystem::path& path, const std::string& source);

    /// Unloads the library.
    ~SharedLibrary();

    SharedLibrary(const SharedLibrary&) = delete;
    SharedLibrary& operator=(const SharedLibrary&) = delete;
    /// Moves the ownership of the loaded library.
    SharedLibrary(SharedLibrary&& other) noexcept;
    /// Unloads the own library and takes over the other one's.
    SharedLibrary& operator=(SharedLibrary&& other) noexcept;

    /**
     * @brief Looks up an exported symbol.
     * @param name The symbol name, e.g. "fmi2DoStep".
     * @return Its address, or nullptr if the library does not export it.
     */
    [[nodiscard]] void* Symbol(const char* name) const noexcept;

    /**
     * @brief Gives up the ownership without unloading: the library stays loaded until the process ends. For FMUs that
     * must not be called any more, not even to be freed (FMI 2 fmi2Fatal).
     * @return The system handle, or nullptr if nothing was loaded.
     */
    void* Release() noexcept { return std::exchange(handle_, nullptr); }

    /// @return The path the library was loaded from.
    [[nodiscard]] const std::filesystem::path& Path() const { return path_; }

   private:
    SharedLibrary(std::filesystem::path path, void* handle) : path_(std::move(path)), handle_(handle) {}

    void Unload() noexcept;

    std::filesystem::path path_;
    void* handle_ = nullptr;
};

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_SHARED_LIBRARY_H_
