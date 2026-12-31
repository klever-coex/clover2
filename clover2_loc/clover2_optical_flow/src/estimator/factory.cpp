// clover2
#include <clover2_optical_flow/estimator/factory.hpp>
#include <clover2_optical_flow/estimator/lk.hpp>
#include <clover2_optical_flow/estimator/phase.hpp>

// STL
#include <sstream>
#include <stdexcept>
#include <utility>

namespace clover2_optical_flow::estimator {

factory::factory() {
    add<lk>();
    add<phase>();
}

factory& factory::instance() {
    static factory inst;
    return inst;
}

bool factory::has(const std::string& name) const {
    return m_builders.find(name) != m_builders.end();
}

factory::value_type factory::create(
    const std::string& name, base::required_interfaces interfaces) const {
    auto it = m_builders.find(name);

    if (it == m_builders.end()) {
        std::ostringstream oss;
        oss << "unknown estimator '" << name << "'; available:";

        for (const auto& estimator : list_estimators()) {
            oss << " " << estimator;
        }

        throw std::runtime_error(oss.str());
    }

    return it->second(std::move(interfaces));
}

std::vector<std::string> factory::list_estimators() const {
    std::vector<std::string> names;
    names.reserve(m_builders.size());

    for (const auto& [name, builder] : m_builders) {
        names.push_back(name);
    }

    return names;
}

}  // namespace clover2_optical_flow::estimator
