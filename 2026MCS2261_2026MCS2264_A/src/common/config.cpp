#include "config.hpp"

#include <stdexcept>
#include "simple_json.hpp"

AppConfig loadConfig(const std::string& path)
{
    simplejson::Value root;
    try {
        root = simplejson::parse_file(path);
    } catch (const std::exception& e) {
        std::string msg = e.what();
        if (msg.rfind("cannot open config file", 0) == 0)
            throw std::runtime_error("error: " + msg);
        throw std::runtime_error("error: malformed JSON in config file '" + path + "'");
    }

    if (!root.is_object())
        throw std::runtime_error("error: top-level JSON value must be an object");

    AppConfig config;
    const simplejson::Value server = simplejson::required_object(root, "server", "server");
    config.server.ip = simplejson::required_string(server, "ip", "server.ip");
    config.server.port = simplejson::required_int(server, "port", "server.port");
    config.server.server_threads = simplejson::required_int(server, "server_threads", "server.server_threads");
    config.server.client_threads = simplejson::required_int(server, "client_threads", "server.client_threads");

    // Part A requires only the server section. Part B supplies the
    // load_balancer section and validates it in its own executable.
    if (root.find("load_balancer") != nullptr) {
        const simplejson::Value lb = simplejson::required_object(root, "load_balancer", "load_balancer");
        config.load_balancer.ip = simplejson::required_string(lb, "ip", "load_balancer.ip");
        config.load_balancer.port = simplejson::required_int(lb, "port", "load_balancer.port");
        config.load_balancer.health_interval_ms = simplejson::required_int(lb, "health_interval_ms", "load_balancer.health_interval_ms");

        const simplejson::Value backendsValue = simplejson::required_array(lb, "backends", "load_balancer.backends");
        const auto& backends = backendsValue.array();
        if (backends.size() != 4)
            throw std::runtime_error("error: 'load_balancer.backends' must contain exactly 4 entries");

        for (size_t i = 0; i < backends.size(); ++i) {
            const auto& backend = backends[i];
            const std::string prefix = "load_balancer.backends[" + std::to_string(i) + "]";
            if (!backend.is_object())
                throw std::runtime_error("error: wrong type for required field '" + prefix + "'");
            BackendConfig b;
            b.ip = simplejson::required_string(backend, "ip", prefix + ".ip");
            b.port = simplejson::required_int(backend, "port", prefix + ".port");
            config.load_balancer.backends.push_back(b);
        }
    }
    return config;
}
