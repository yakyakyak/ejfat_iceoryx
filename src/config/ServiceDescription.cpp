#include "ejfat_iceoryx/config/ServiceDescription.hpp"
#include <stdexcept>

namespace ejfat_iceoryx {

ServiceDescription::ServiceDescription(const std::string& service,
                                     const std::string& instance,
                                     const std::string& event)
    : service(service), instance(instance), event(event) {
    if (service.empty() || instance.empty() || event.empty()) {
        throw std::invalid_argument("Service description fields cannot be empty");
    }
}

iox::capro::ServiceDescription ServiceDescription::toIceoryx() const {
    return iox::capro::ServiceDescription{
        iox::capro::IdString_t(iox::cxx::TruncateToCapacity, service.c_str()),
        iox::capro::IdString_t(iox::cxx::TruncateToCapacity, instance.c_str()),
        iox::capro::IdString_t(iox::cxx::TruncateToCapacity, event.c_str())
    };
}

ServiceDescription ServiceDescription::fromYaml(const YAML::Node& node) {
    if (!node["service"] || !node["instance"] || !node["event"]) {
        throw std::runtime_error("YAML node missing required fields: service, instance, event");
    }

    return ServiceDescription{
        node["service"].as<std::string>(),
        node["instance"].as<std::string>(),
        node["event"].as<std::string>()
    };
}

bool ServiceDescription::operator==(const ServiceDescription& other) const {
    return service == other.service &&
           instance == other.instance &&
           event == other.event;
}

std::string ServiceDescription::toString() const {
    return service + "/" + instance + "/" + event;
}

} // namespace ejfat_iceoryx
