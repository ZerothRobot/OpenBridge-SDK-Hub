#pragma once
#include "open_bridge/model.hpp"
#include <utility>
#include <variant>

namespace open_bridge::sdk::internal {

// Product-only synchronous execution. Buffers belong to the derived model and
// stay bound for its lifetime. Only RequestStop may run concurrently with Run.
class ModelRunner {
public:
    using Buffer = std::variant<float*, double*, std::int32_t*, std::int64_t*>;
    struct Tensor {
        std::string name;
        std::vector<std::int64_t> shape;
    };

    virtual ~ModelRunner() = default;
    virtual const std::vector<Tensor>& Inputs() const noexcept = 0;
    virtual const std::vector<Tensor>& Outputs() const noexcept = 0;
    virtual const std::map<std::string, std::string>& Metadata() const noexcept {
        static const std::map<std::string, std::string> empty;
        return empty;
    }
    virtual void Bind(bool input, const std::string& name, Buffer data, std::size_t count,
                      const std::vector<std::int64_t>& shape) = 0;
    virtual bool Ready() const noexcept = 0;
    virtual void Reset() {}
    virtual void Run() = 0;
    virtual void RequestStop() {}
};

std::unique_ptr<ModelRunner> make_onnx_runner(const std::string& path);

// Only built-in product policies can supply an executor. The installed SDK
// keeps its existing path-based Model constructor and ONNX behavior.
class RunnerModel : public Model {
protected:
    RunnerModel(Robot& robot, std::unique_ptr<ModelRunner> runner, double hz)
        : Model(std::move(runner), robot, hz) {}
    RunnerModel(Robot& robot, std::unique_ptr<ModelRunner> runner, double hz, AnkleSpace ankle_space)
        : Model(std::move(runner), robot, hz, ankle_space) {}
};

}  // namespace open_bridge::sdk::internal
