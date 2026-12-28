#include "options.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <toml/toml.hpp>

AppOptions AppOptions::parse(int argc, char** argv) {
    AppOptions result;
    std::vector<std::string> cli_interfaces;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--help") {
            std::cout
                << "--config FILE.toml --mode development|remote_development "
                   "--interface NIC --namespace NAME --duration SECONDS --walk --model FILE.onnx\n"
                   "--handover blends standing into Walk over 200 ms. --hermite interpolates position targets. Both default off.\n"
                   "--config is required. TOML [dds].interfaces selects host network devices "
                   "(or override via --interface).\n"
                   "No automatic motor enable. --walk explicitly enables, resets to the configured pose and runs Walk.\n";
            std::exit(0);
        }
        if (a == "--mode" && i + 1 < argc) {
            const std::string mode = argv[++i];
            if (mode == "development") result.mode = open_bridge::sdk::Mode::Development;
            else if (mode == "remote_development") result.mode = open_bridge::sdk::Mode::RemoteDevelopment;
            else throw std::runtime_error("--mode requires development or remote_development");
        } else if (a == "--walk") {
            result.walk = true;
        } else if (a == "--hermite") {
            result.interpolation = open_bridge::sdk::TargetInterpolation::Hermite;
        } else if (a == "--handover") {
            result.handover = true;
        } else if (a == "--model" && i + 1 < argc) {
            result.model = argv[++i];
        } else if (a == "--interface" && i + 1 < argc) {
            cli_interfaces.emplace_back(argv[++i]);
        } else if ((a == "--config" || a == "--namespace" || a == "--duration") && i + 1 < argc) {
            const std::string value = argv[++i];
            if (a == "--config") result.config = value;
            else if (a == "--namespace") result.topic_namespace = value;
            else result.duration = std::stod(value);
        } else {
            throw std::runtime_error("unknown/incomplete option: " + a);
        }
    }
    if (!std::isfinite(result.duration) || result.duration < 0.0) {
        throw std::runtime_error("invalid duration");
    }
    if (result.config.empty()) {
        throw std::runtime_error("--config FILE.toml is required; use this host's configuration");
    }

    const auto config = toml::parse(result.config);
    result.interfaces = cli_interfaces.empty()
                            ? toml::find<std::vector<std::string>>(config, "dds", "interfaces")
                            : cli_interfaces;

    const auto read_array = [](const toml::value& table, const char* key, auto& output) {
        if (!table.contains(key)) return;
        const auto v = toml::find<std::vector<double>>(table, key);
        if (v.size() != output.size()) {
            throw std::runtime_error(std::string("invalid array size: ") + key);
        }
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!std::isfinite(v[i])) {
                throw std::runtime_error(std::string("non-finite setting: ") + key);
            }
            output[i] = v[i];
        }
    };

    std::string model_path = "walk/98_01.onnx";
    if (config.contains("walk")) {
        const auto& walk = config.at("walk");
        if (walk.contains("joints")) {
            result.walk_joints = toml::find<std::vector<std::string>>(walk, "joints");
            if (result.walk_joints.size() != open_bridge::deploy_app::WalkModel::kActionDim) {
                throw std::runtime_error("walk.joints must contain 21 joint names");
            }
        }
        read_array(walk, "default_position", result.default_position);
        if (result.model.empty() && walk.contains("model_path")) {
            const auto path = toml::find<std::string>(walk, "model_path");
            if (!path.empty()) model_path = path;
        }
    }
    if (result.model.empty()) {
        result.model = open_bridge::sdk::resolve_model_path(model_path, OPEN_BRIDGE_MODELS_DIR);
    }
    if (config.contains("joy")) {
        const auto& joy = config.at("joy");
        read_array(joy, "velocity_scale", result.velocity_scale);
        read_array(joy, "velocity_limits", result.velocity_limits);
        for (std::size_t i = 0; i < 3; ++i) {
            if (result.velocity_limits[2 * i] > 0.0 || result.velocity_limits[2 * i + 1] < 0.0) {
                throw std::runtime_error("joy velocity limits must include zero");
            }
        }
    }
    return result;
}
