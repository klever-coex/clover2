#pragma once

// clover2
#include <clover2_optical_flow/feature_detector/base.hpp>

// STL
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace clover2_optical_flow::feature_detector {

class factory {
public:
    using value_type = base::unique_ptr;
    using builder_type = std::function<value_type(base::required_interfaces)>;

    static factory& instance();

    template <typename T>
    void add() {
        static_assert(std::is_base_of_v<base, T>,
                      "T must be derived from feature_detector::base");
        m_builders[T::name] = [](base::required_interfaces interfaces) {
            auto cfg = T::config::declare_parameters(interfaces);
            return std::make_unique<T>(std::move(cfg));
        };
    }

    bool has(const std::string& name) const;
    value_type create(const std::string& name,
                      base::required_interfaces interfaces) const;

    std::vector<std::string> list_detectors() const;

private:
    factory();
    std::unordered_map<std::string, builder_type> m_builders;
};

}  // namespace clover2_optical_flow::feature_detector
