#include <clover2_fcu_bridge/backend/factory.hpp>
#include <clover2_fcu_bridge/backend/mavros.hpp>

namespace clover2_fcu_bridge::backend {

factory::factory()  //
{
    add<mavros>();
}

factory& factory::instance() {
    static factory inst;
    return inst;
}

std::shared_ptr<base_backend> factory::create(const std::string& name,
                                             const context& ctx) const {
    auto it = m_builders.find(name);
    if (it != m_builders.end()) {
        return it->second(ctx);
    }
    return nullptr;
}

std::vector<std::string> factory::list_backends() const {
    std::vector<std::string> names;
    names.reserve(m_builders.size());
    for (const auto& pair : m_builders) {
        names.push_back(pair.first);
    }
    return names;
}

}  // namespace clover2_fcu_bridge::backend
