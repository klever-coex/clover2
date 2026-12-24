#include <clover2_camera_utils/util/config_catalog.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace clover2_camera_utils::util {
namespace fs = std::filesystem;

config_catalog::config_catalog(const fs::path& root,
                               std::vector<std::string> extensions)
    : m_extensions(std::move(extensions)) {
    if (root.empty()) {
        throw std::invalid_argument("Configuration directory must not be empty");
    }
    m_root = fs::canonical(root);
    if (!fs::is_directory(m_root)) {
        throw std::invalid_argument("Configuration root is not a directory");
    }
}

bool config_catalog::matches_extension(const fs::path& path) const {
    return m_extensions.empty() ||
           std::ranges::find(m_extensions, path.extension().string()) !=
               m_extensions.end();
}

fs::path config_catalog::resolve(const fs::path& relative) const {
    if (relative.empty() || relative.has_root_path() ||
        relative.native().find(fs::path::value_type{}) != fs::path::string_type::npos ||
        std::ranges::any_of(relative, [](const fs::path& part) {
            return part == "..";
        }) || !matches_extension(relative)) {
        throw std::invalid_argument("Invalid relative configuration path");
    }

    auto file = m_root;
    for (const auto& part : relative) {
        file /= part;
        std::error_code error;
        if (fs::is_symlink(fs::symlink_status(file, error))) {
            throw std::invalid_argument("Configuration path uses a symlink");
        }
    }

    std::error_code error;
    const auto resolved = fs::canonical(file, error);
    // Compare components: a sibling named <root>-other is not inside <root>.
    if (error || std::ranges::mismatch(m_root, resolved).in1 != m_root.end() ||
        !fs::is_regular_file(resolved, error) || !matches_extension(resolved)) {
        throw std::invalid_argument("Configuration path is not a supported file inside the catalog");
    }
    return resolved;
}

std::vector<std::string> config_catalog::list(const validator& validate) const {
    std::vector<std::string> paths;
    for (const auto& entry : fs::recursive_directory_iterator(m_root)) {
        if (!matches_extension(entry.path()) ||
            !fs::is_regular_file(entry.symlink_status())) {
            continue;
        }

        const auto relative = entry.path().lexically_relative(m_root);
        fs::path resolved;
        try {
            resolved = resolve(relative);
        } catch (const std::invalid_argument&) {
            continue;
        }
        if (!validate || validate(resolved)) {
            paths.push_back(relative.generic_string());
        }
    }
    std::ranges::sort(paths);
    return paths;
}

}  // namespace clover2_camera_utils::util
