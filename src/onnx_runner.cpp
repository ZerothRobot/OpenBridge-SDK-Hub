#include "detail/onnx_runner.hpp"
#include <algorithm>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace open_bridge::sdk::internal {
namespace {

std::vector<ModelRunner::Tensor> read_tensor_info(
    Ort::Session& session, bool read_inputs, std::vector<ONNXTensorElementDataType>& types) {
    Ort::AllocatorWithDefaultOptions allocator;
    const std::size_t count = read_inputs ? session.GetInputCount() : session.GetOutputCount();
    std::vector<ModelRunner::Tensor> result;
    result.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        auto name = read_inputs ? session.GetInputNameAllocated(index, allocator)
                                : session.GetOutputNameAllocated(index, allocator);
        auto type_info = read_inputs ? session.GetInputTypeInfo(index)
                                     : session.GetOutputTypeInfo(index);
        if (type_info.GetONNXType() != ONNX_TYPE_TENSOR) {
            throw std::runtime_error(std::string(read_inputs ? "Input '" : "Output '") +
                                     name.get() + "' is not a tensor");
        }
        const auto info = type_info.GetTensorTypeAndShapeInfo();
        types.push_back(info.GetElementType());
        result.push_back({name.get(), info.GetShape()});
    }
    return result;
}

std::size_t element_count_of(const std::vector<std::int64_t>& shape) {
    std::size_t total = 1;
    for (std::int64_t dim : shape) {
        if (dim < 0) throw std::invalid_argument("Concrete tensor shape cannot contain negative dims");
        const auto u = static_cast<std::size_t>(dim);
        if (u != 0 && total > std::numeric_limits<std::size_t>::max() / u) {
            throw std::overflow_error("Tensor element count overflow");
        }
        total *= u;
    }
    return total;
}

}  // namespace

Ort::Env& OnnxRunner::SharedEnv() {
    static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "open_bridge_onnx");
    return env;
}

OnnxRunner::OnnxRunner(const std::string& model_path, OnnxRunnerOptions options)
    : memory_info_(Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)),
      options_(options) {
    if (model_path.empty()) throw std::invalid_argument("Model path must not be empty");
    if (options_.intra_op_threads < 1) throw std::invalid_argument("intra_op_threads must be >= 1");

    session_options_.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
    session_options_.SetIntraOpNumThreads(options_.intra_op_threads);
    session_options_.SetInterOpNumThreads(1);
    session_options_.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

    session_ = Ort::Session(SharedEnv(), model_path.c_str(), session_options_);
    inputs_ = read_tensor_info(session_, true, input_types_);
    outputs_ = read_tensor_info(session_, false, output_types_);

    Ort::AllocatorWithDefaultOptions allocator;
    auto metadata = session_.GetModelMetadata();
    for (const auto& key : metadata.GetCustomMetadataMapKeysAllocated(allocator)) {
        auto val = metadata.LookupCustomMetadataMapAllocated(key.get(), allocator);
        if (val) metadata_.emplace(key.get(), val.get());
    }
    if (inputs_.empty() || outputs_.empty()) {
        throw std::runtime_error("ONNX model must have at least one input and one output");
    }

    input_names_.reserve(inputs_.size());
    input_values_.reserve(inputs_.size());
    for (const auto& in : inputs_) {
        input_names_.push_back(in.name.c_str());
        input_values_.emplace_back(nullptr);
    }
    output_names_.reserve(outputs_.size());
    output_values_.reserve(outputs_.size());
    for (const auto& out : outputs_) {
        output_names_.push_back(out.name.c_str());
        output_values_.emplace_back(nullptr);
    }
    input_bound_.assign(inputs_.size(), false);
    output_bound_.assign(outputs_.size(), false);
}

std::unique_ptr<ModelRunner> make_onnx_runner(const std::string& path) {
    return std::make_unique<OnnxRunner>(path);
}

void OnnxRunner::Bind(bool input, const std::string& name, Buffer data, std::size_t count,
                      const std::vector<std::int64_t>& shape) {
    std::visit([&](auto* ptr) {
        if (input) SetInput(name, ptr, count, shape);
        else SetOutput(name, ptr, count, shape);
    }, data);
}

bool OnnxRunner::Ready() const noexcept {
    return std::all_of(input_bound_.begin(), input_bound_.end(), [](bool v) { return v; }) &&
           std::all_of(output_bound_.begin(), output_bound_.end(), [](bool v) { return v; });
}

void OnnxRunner::Run(const Ort::RunOptions& run_options) {
    session_.Run(run_options, input_names_.data(), input_values_.data(), input_values_.size(),
                 output_names_.data(), output_values_.data(), output_values_.size());
}

std::size_t OnnxRunner::FindTensorIndex(const std::string& name, bool input) const {
    const auto& list = input ? inputs_ : outputs_;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].name == name) return i;
    }
    throw std::invalid_argument(std::string("Unknown ONNX ") + (input ? "input" : "output") +
                                " tensor: '" + name + "'");
}

std::vector<std::int64_t> OnnxRunner::ResolveAndValidateBinding(
    std::size_t index, ONNXTensorElementDataType element_type, std::size_t element_count,
    std::vector<std::int64_t> shape, bool input) const {
    const auto& info = (input ? inputs_ : outputs_)[index];
    if ((input ? input_types_ : output_types_)[index] != element_type) {
        throw std::invalid_argument("ONNX tensor '" + info.name + "' element type mismatch");
    }
    if (shape.empty()) {
        for (std::int64_t dim : info.shape) {
            if (dim < 0) {
                throw std::invalid_argument("ONNX tensor '" + info.name +
                                            "' has dynamic shape; explicit shape is required");
            }
        }
        shape = info.shape;
    } else {
        if (shape.size() != info.shape.size()) {
            throw std::invalid_argument("ONNX tensor '" + info.name + "' rank mismatch");
        }
        for (std::size_t i = 0; i < shape.size(); ++i) {
            if (shape[i] < 0 || (info.shape[i] >= 0 && shape[i] != info.shape[i])) {
                throw std::invalid_argument("ONNX tensor '" + info.name + "' dimension mismatch");
            }
        }
    }
    if (element_count != element_count_of(shape)) {
        throw std::invalid_argument("ONNX tensor '" + info.name + "' buffer size mismatch");
    }
    return shape;
}

void OnnxRunner::StoreBinding(std::size_t index, Ort::Value value, bool input) {
    if (input) {
        input_values_[index] = std::move(value);
        input_bound_[index] = true;
    } else {
        output_values_[index] = std::move(value);
        output_bound_[index] = true;
    }
}

}  // namespace open_bridge::sdk::internal
