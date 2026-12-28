#pragma once
#include "open_bridge/internal/model_runner.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <onnxruntime_cxx_api.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace open_bridge::sdk::internal {

struct OnnxRunnerOptions {
    int cpu_affinity{-1};
    int intra_op_threads{1};
};

template <typename>
inline constexpr bool kUnsupportedTensorType = false;

template <typename T>
constexpr ONNXTensorElementDataType ElementTypeOf() {
    using ValueType = std::remove_cv_t<T>;
    if constexpr (std::is_same_v<ValueType, float>) return ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
    else if constexpr (std::is_same_v<ValueType, double>) return ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE;
    else if constexpr (std::is_same_v<ValueType, std::int32_t>) return ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32;
    else if constexpr (std::is_same_v<ValueType, std::int64_t>) return ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64;
    else static_assert(kUnsupportedTensorType<ValueType>, "Unsupported ONNX tensor element type");
}

// CPU-only ONNX Runtime wrapper using a single process-wide Ort::Env.
class OnnxRunner final : public ModelRunner {
public:
    explicit OnnxRunner(const std::string& model_path, OnnxRunnerOptions options = {});
    OnnxRunner(const OnnxRunner&) = delete;
    OnnxRunner& operator=(const OnnxRunner&) = delete;

    template <typename T>
    void SetInput(const std::string& name, const T* data, std::size_t count,
                  std::vector<std::int64_t> shape = {}) {
        if (data == nullptr && count != 0) throw std::invalid_argument("Input buffer must not be null");
        const std::size_t index = FindTensorIndex(name, true);
        const auto resolved = ResolveAndValidateBinding(index, ElementTypeOf<T>(), count, std::move(shape), true);
        Ort::Value tensor = Ort::Value::CreateTensor<T>(
            memory_info_, const_cast<T*>(data), count, resolved.data(), resolved.size());
        StoreBinding(index, std::move(tensor), true);
    }

    template <typename T>
    void SetOutput(const std::string& name, T* data, std::size_t count,
                   std::vector<std::int64_t> shape = {}) {
        if (data == nullptr && count != 0) throw std::invalid_argument("Output buffer must not be null");
        const std::size_t index = FindTensorIndex(name, false);
        const auto resolved = ResolveAndValidateBinding(index, ElementTypeOf<T>(), count, std::move(shape), false);
        Ort::Value tensor = Ort::Value::CreateTensor<T>(
            memory_info_, data, count, resolved.data(), resolved.size());
        StoreBinding(index, std::move(tensor), false);
    }

    void Bind(bool input, const std::string& name, Buffer data, std::size_t count,
              const std::vector<std::int64_t>& shape) override;
    bool Ready() const noexcept override;
    void Reset() override { run_options_.UnsetTerminate(); }
    void RequestStop() override { run_options_.SetTerminate(); }
    void Run() override { Run(run_options_); }
    void Run(const Ort::RunOptions& run_options);
    const std::vector<Tensor>& Inputs() const noexcept override { return inputs_; }
    const std::vector<Tensor>& Outputs() const noexcept override { return outputs_; }
    const std::map<std::string, std::string>& Metadata() const noexcept override { return metadata_; }

private:
    static Ort::Env& SharedEnv();
    std::vector<std::int64_t> ResolveAndValidateBinding(
        std::size_t index, ONNXTensorElementDataType element_type, std::size_t element_count,
        std::vector<std::int64_t> shape, bool input) const;
    void StoreBinding(std::size_t index, Ort::Value value, bool input);
    std::size_t FindTensorIndex(const std::string& name, bool input) const;

    Ort::RunOptions run_options_;
    Ort::SessionOptions session_options_;
    Ort::Session session_{nullptr};
    Ort::MemoryInfo memory_info_;
    OnnxRunnerOptions options_;
    std::vector<ONNXTensorElementDataType> input_types_, output_types_;
    std::vector<Tensor> inputs_;
    std::vector<Tensor> outputs_;
    std::map<std::string, std::string> metadata_;
    std::vector<const char*> input_names_;
    std::vector<const char*> output_names_;
    std::vector<Ort::Value> input_values_;
    std::vector<Ort::Value> output_values_;
    std::vector<bool> input_bound_;
    std::vector<bool> output_bound_;
};

}  // namespace open_bridge::sdk::internal
