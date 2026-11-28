#pragma once

// clover2
#include <clover2_map/data/map.hpp>
#include <clover2_map/data/map_entry.hpp>

// ROS2
#include <rclcpp/rclcpp.hpp>

// STL
#include <filesystem>
#include <string>
#include <vector>

namespace clover2_map::io {

// Owns the maps directory and the active map. Not thread-safe: callers must
// serialize access (the node default callback group is mutually exclusive).
class storage {
public:
    RCLCPP_DISABLE_COPY(storage)

    explicit storage(
        rclcpp::Logger logger = rclcpp::get_logger("storage"));
    ~storage() = default;

    // Sets the maps directory. Must exist. Empty value keeps the current one.
    void set_dir(std::filesystem::path dir);
    const std::filesystem::path& dir() const;

    // Resolves a map identifier (relative path inside the maps directory, or
    // an absolute path when the directory is not set yet) to a normalized
    // absolute path. Throws std::invalid_argument on traversal, unknown
    // extension or a path escaping the maps directory.
    std::filesystem::path resolve(const std::string& file) const;

    // Metadata of a single map file, no side effects. Throws on parse errors.
    map_entry probe(const std::filesystem::path& path) const;

    // All map files under the maps directory (recursive, sorted by id).
    // Broken files are reported with valid=false instead of failing the scan.
    std::vector<map_entry> scan() const;

    // Loads the map and swaps it in atomically: on error the active map stays
    // untouched. No-op when the path is already active. Derives the maps
    // directory from the file location when it is not set yet.
    void open(const std::filesystem::path& path);

    bool is_open() const { return m_open; }
    bool is_active(const std::filesystem::path& path) const;
    const std::filesystem::path& active_path() const { return m_active_path; }

    // Identifier of the active map (path relative to the maps directory),
    // empty when no map is loaded.
    std::string active_file() const;

    clover2_map::map& map() { return m_active; }
    const clover2_map::map& map() const { return m_active; }

    // Writes the active map back to its file. Throws when no map is loaded.
    void save() const;

private:
    rclcpp::Logger m_logger;
    std::filesystem::path m_dir;
    std::filesystem::path m_active_path;
    clover2_map::map m_active;
    bool m_open = false;
};

}  // namespace clover2_map::io
