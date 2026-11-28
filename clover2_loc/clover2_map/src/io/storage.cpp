// clover2
#include <clover2_map/io/storage.hpp>
#include <clover2_map/io/providers/base_provider.hpp>

// STL
#include <algorithm>
#include <stdexcept>

namespace clover2_map::io {

namespace {

bool has_map_extension(const std::filesystem::path& path) {
    const auto ext = path.extension().string();
    return ext == ".yaml" || ext == ".yml" || ext == ".txt";
}

}  // namespace

storage::storage(rclcpp::Logger logger)
    : m_logger(std::move(logger)) {}

void storage::set_dir(std::filesystem::path dir) {
    if (dir.empty()) {
        return;
    }

    dir = std::filesystem::absolute(dir).lexically_normal();
    if (!std::filesystem::is_directory(dir)) {
        throw std::invalid_argument("Maps directory " + dir.string() +
                                    " does not exist");
    }

    m_dir = std::move(dir);
}

const std::filesystem::path& storage::dir() const {
    return m_dir;
}

std::filesystem::path storage::resolve(const std::string& file) const {
    if (file.empty()) {
        throw std::invalid_argument("Map file is empty");
    }

    std::filesystem::path path(file);

    if (!path.is_absolute()) {
        if (m_dir.empty()) {
            throw std::invalid_argument(
                "Relative map path '" + file +
                "' requires the maps directory to be set");
        }
        path = m_dir / path;
    }

    path = path.lexically_normal();

    if (!has_map_extension(path)) {
        throw std::invalid_argument("Unknown map file extension in '" + file +
                                    "' (supported: .txt, .yaml, .yml)");
    }

    if (!m_dir.empty()) {
        const auto rel = path.lexically_relative(m_dir);
        if (rel.empty() || *rel.begin() == "..") {
            throw std::invalid_argument("Map file '" + file +
                                        "' escapes the maps directory");
        }
    }

    return path;
}

map_entry storage::probe(const std::filesystem::path& path) const {
    clover2_map::map parsed;
    auto provider = providers::make_provider(path, m_logger);
    provider->load(parsed);

    map_entry entry;
    entry.file = path.lexically_relative(m_dir).generic_string();
    if (entry.file.empty() || *entry.file.begin() == '.') {
        entry.file = path.filename().generic_string();
    }
    entry.frame_id = parsed.frame_id;
    entry.dictionary = parsed.dictionary;
    entry.marker_count = static_cast<int>(parsed.markers.size());
    entry.valid = true;
    return entry;
}

std::vector<map_entry> storage::scan() const {
    if (m_dir.empty()) {
        throw std::runtime_error("Maps directory is not set");
    }
    if (!std::filesystem::is_directory(m_dir)) {
        throw std::runtime_error("Maps directory " + m_dir.string() +
                                 " does not exist");
    }

    std::vector<std::filesystem::path> files;
    for (const auto& it :
         std::filesystem::recursive_directory_iterator(m_dir)) {
        if (it.is_regular_file() && has_map_extension(it.path())) {
            files.push_back(it.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::vector<map_entry> entries;
    entries.reserve(files.size());
    for (const auto& path : files) {
        try {
            entries.push_back(probe(path));
        } catch (const std::exception& e) {
            map_entry entry;
            entry.file = path.lexically_relative(m_dir).generic_string();
            entry.error = e.what();
            entries.push_back(std::move(entry));
        }
    }

    return entries;
}

void storage::open(const std::filesystem::path& path) {
    if (is_active(path)) {
        return;
    }

    clover2_map::map next;
    auto provider = providers::make_provider(path, m_logger);
    provider->load(next);  // throws; the active map stays untouched

    if (m_dir.empty()) {
        m_dir = path.parent_path();
    }

    next.file = path.lexically_relative(m_dir).generic_string();

    m_active = std::move(next);
    m_active_path = path;
    m_open = true;

    RCLCPP_INFO(m_logger, "Opened map '%s' with %zu markers",
                m_active.file.c_str(), m_active.markers.size());
}

bool storage::is_active(const std::filesystem::path& path) const {
    return m_open && path.lexically_normal() == m_active_path;
}

std::string storage::active_file() const {
    return m_open ? m_active.file : std::string{};
}

void storage::save() const {
    if (!m_open) {
        throw std::runtime_error("No map is loaded");
    }

    auto provider = providers::make_provider(m_active_path, m_logger);
    provider->save(m_active);
}

}  // namespace clover2_map::io
