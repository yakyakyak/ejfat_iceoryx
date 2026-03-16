#ifndef EJFAT_ICEORYX_SERVICE_DESCRIPTION_HPP
#define EJFAT_ICEORYX_SERVICE_DESCRIPTION_HPP

#include <string>
#include <iceoryx_posh/capro/service_description.hpp>
#include <yaml-cpp/yaml.h>

namespace ejfat_iceoryx {

/**
 * @brief Wrapper for iceoryx service description with string-based construction.
 *
 * Provides a convenient interface for creating iceoryx service descriptions
 * from strings and YAML configuration.
 */
struct ServiceDescription {
    std::string service;   ///< Service name (Group in iceoryx terms)
    std::string instance;  ///< Instance name (Instance in iceoryx terms)
    std::string event;     ///< Event name (Topic in iceoryx terms)

    /**
     * @brief Default constructor.
     */
    ServiceDescription() = default;

    /**
     * @brief Construct from service triplet.
     * @param service Service/Group name
     * @param instance Instance name
     * @param event Event/Topic name
     */
    ServiceDescription(const std::string& service,
                      const std::string& instance,
                      const std::string& event);

    /**
     * @brief Convert to iceoryx native ServiceDescription.
     * @return iceoryx::capro::ServiceDescription
     */
    iox::capro::ServiceDescription toIceoryx() const;

    /**
     * @brief Parse from YAML node.
     * @param node YAML node containing service/instance/event fields
     * @return ServiceDescription
     */
    static ServiceDescription fromYaml(const YAML::Node& node);

    /**
     * @brief Equality comparison.
     */
    bool operator==(const ServiceDescription& other) const;

    /**
     * @brief Get string representation.
     * @return String in format "service/instance/event"
     */
    std::string toString() const;
};

} // namespace ejfat_iceoryx

#endif // EJFAT_ICEORYX_SERVICE_DESCRIPTION_HPP
