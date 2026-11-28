#pragma once

// clover2
#include <clover2_http_plugins/data/map_entry_info.hpp>

// JSON
#include <nlohmann/json.hpp>

// STL
#include <string>
#include <vector>

namespace clover2_http_plugins::data {

struct map_list {
    std::string active_file;
    std::vector<map_entry_info> maps;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(map_list, active_file, maps)

}  // namespace clover2_http_plugins::data
