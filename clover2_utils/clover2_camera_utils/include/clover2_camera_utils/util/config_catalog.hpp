#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace clover2_camera_utils::util {

class config_catalog {
public:
    using validator = std::function<bool(const std::filesystem::path&)>;

    /// An empty extension list means no filter. Extensions include the dot.
    explicit config_catalog(const std::filesystem::path& root,
                            std::vector<std::string> extensions = {});

    /// Lists sorted relative paths. The optional validator receives each file
    /// and returns false to omit it. Symlinks within the root are not followed.
    std::vector<std::string> list(const validator& validate = {}) const;

    /// Resolves a relative path to a regular config file inside the root;
    /// throws on invalid paths. The caller still validates the file contents.
    std::filesystem::path resolve(const std::filesystem::path& relative) const;

private:
    bool matches_extension(const std::filesystem::path& path) const;

    std::filesystem::path m_root;
    std::vector<std::string> m_extensions;
};

}  // namespace clover2_camera_utils::util
