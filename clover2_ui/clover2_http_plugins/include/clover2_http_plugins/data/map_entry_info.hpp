#pragma once

// JSON
#include <nlohmann/json.hpp>

// STL
#include <string>

namespace clover2_http_plugins::data {

struct map_entry_info {
    std::string file;
    std::string frame_id;
    std::string dictionary;
    int marker_count = 0;
    bool valid = false;
    std::string error;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(map_entry_info, file, frame_id, dictionary,
                                   marker_count, valid, error)

}  // namespace clover2_http_plugins::data
