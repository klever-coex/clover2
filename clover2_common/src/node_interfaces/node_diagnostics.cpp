#include <clover2_common/node_interfaces/node_diagnostics.hpp>

// STL
#include <mutex>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace clover2_common::node_interfaces {

class diagnostic_registry {
public:
    template <typename... Args>
    explicit diagnostic_registry(Args&&... args)
        : updater(std::forward<Args>(args)...) {}

    diagnostic_updater::Updater updater;
    std::mutex mutex;
    std::unordered_multiset<std::string> tasks;
    std::unordered_set<std::string> callbacks;
};

diagnostic_handle::diagnostic_handle(
    std::weak_ptr<diagnostic_registry> registry, std::string name)
    : m_registry(std::move(registry))
    , m_name(std::move(name)) {}

diagnostic_handle& diagnostic_handle::operator=(
    diagnostic_handle&& other) noexcept {
    if (this != &other) {
        reset();
        m_registry = std::move(other.m_registry);
        m_name = std::move(other.m_name);
    }

    return *this;
}

diagnostic_handle::~diagnostic_handle() { reset(); }

void diagnostic_handle::reset() noexcept {
    if (auto registry = m_registry.lock()) {
        std::lock_guard lock(registry->mutex);
        registry->callbacks.erase(m_name);
        registry->updater.removeByName(std::move(m_name));
        m_registry.reset();
    }
}

NodeDiagnostics::NodeDiagnostics(
    rclcpp::node_interfaces::NodeBaseInterface::SharedPtr base_interface,
    rclcpp::node_interfaces::NodeClockInterface::SharedPtr clock_interface,
    rclcpp::node_interfaces::NodeLoggingInterface::SharedPtr logging_interface,
    rclcpp::node_interfaces::NodeParametersInterface::SharedPtr
        parameters_interface,
    rclcpp::node_interfaces::NodeTimersInterface::SharedPtr timers_interface,
    rclcpp::node_interfaces::NodeTopicsInterface::SharedPtr topics_interface)
    : m_registry(std::make_shared<diagnostic_registry>(
          base_interface, clock_interface, logging_interface,
          parameters_interface, timers_interface, topics_interface)) {
    m_registry->updater.setHardwareID(base_interface->get_name());
}

NodeDiagnostics::~NodeDiagnostics() = default;

void NodeDiagnostics::add(diagnostic_updater::DiagnosticTask& task) {
    const auto& name = task.getName();
    std::lock_guard lock(m_registry->mutex);

    if (m_registry->callbacks.count(name)) {
        throw std::invalid_argument("Diagnostic callback already registered: " +
                                    name);
    }

    auto entry = m_registry->tasks.insert(name);

    try {
        m_registry->updater.add(task);
    } catch (...) {
        m_registry->tasks.erase(entry);

        if (!m_registry->tasks.count(name)) {
            m_registry->updater.removeByName(name);
        }

        throw;
    }
}

diagnostic_handle NodeDiagnostics::add_callback(const std::string& name,
                                                diagnostic_callback callback) {
    if (name.empty() || !callback) {
        throw std::invalid_argument(
            "Diagnostic name and callback are required");
    }

    std::string handle_name = name;
    std::lock_guard lock(m_registry->mutex);

    if (m_registry->tasks.count(name) ||
        !m_registry->callbacks.insert(name).second) {
        throw std::invalid_argument("Diagnostic name already registered: " +
                                    name);
    }

    try {
        m_registry->updater.add(name, std::move(callback));
    } catch (...) {
        m_registry->updater.removeByName(std::move(handle_name));
        m_registry->callbacks.erase(name);
        throw;
    }

    return diagnostic_handle(m_registry, std::move(handle_name));
}

void NodeDiagnostics::add_by_type(
    std::type_index type,
    std::unique_ptr<diagnostic_updater::DiagnosticTask> task) {
    if (!task) {
        throw std::invalid_argument("Diagnostic task is null");
    }

    auto& task_ref = *task;

    const auto [_, inserted] =
        m_diagnostic_tasks.emplace(type, std::move(task));

    if (!inserted) {
        throw std::runtime_error("Diagnostic task is already registered");
    }

    try {
        add(task_ref);
    } catch (...) {
        m_diagnostic_tasks.erase(type);
        throw;
    }
}

diagnostic_updater::DiagnosticTask& NodeDiagnostics::get_by_type(
    std::type_index type) {
    const auto it = m_diagnostic_tasks.find(type);

    if (it == m_diagnostic_tasks.end()) {
        throw std::out_of_range("Diagnostic task is not registered");
    }

    return *it->second;
}

void NodeDiagnostics::remove_by_type(std::type_index type) {
    const auto it = m_diagnostic_tasks.find(type);

    if (it == m_diagnostic_tasks.end()) {
        return;
    }

    {
        const auto& name = it->second->getName();
        std::lock_guard lock(m_registry->mutex);
        m_registry->updater.removeByName(name);
        m_registry->tasks.erase(m_registry->tasks.find(name));
    }

    m_diagnostic_tasks.erase(it);
}

void NodeDiagnostics::force_update() { m_registry->updater.force_update(); }

}  // namespace clover2_common::node_interfaces
