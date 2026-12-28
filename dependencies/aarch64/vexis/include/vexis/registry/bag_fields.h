#pragma once

#include "vexis/registry/channel_registry_runtime.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <type_traits>
#include <typeinfo>
#include <variant>

namespace Vexis::ChannelRegistry {

using BagFieldValue = std::variant<int64_t, uint64_t, double>;
using BagFieldValues = std::vector<BagFieldValue>;

struct BagFieldInfo {
  std::string name, type, unit;
  bool is_array{};
  size_t count{1};  // Capacity for fixed arrays, zero for a vector.
};

struct BagFieldReader {
  std::vector<BagFieldInfo> fields;
  // An empty selection reads all fields. Results follow selection order.
  bool Read(const std::byte* data, size_t size, const std::vector<std::string>& names,
            std::vector<BagFieldValues>& out) const;
  explicit operator bool() const { return bool(read); }

  std::function<bool(const std::byte*, size_t, const std::vector<size_t>&,
                     std::vector<BagFieldValues>&)> read;
};

// Resolve once per MCAP channel. Pass the original schema bytes to check raw layout.
BagFieldReader ResolveBagFields(const std::string& schema_name,
                                const std::string& message_encoding,
                                const std::string& schema_content = {},
                                const std::string& schema_encoding = {});

namespace detail {
struct BagMember {
  BagFieldInfo info;
  std::function<bool(const void*, BagFieldValues&)> get;
  std::string layout;
};
using BagDecode = std::function<bool(const BagDeserializer&, const std::byte*, size_t,
                                    const std::vector<size_t>&, std::vector<BagFieldValues>&)>;
bool RegisterFields(const std::string& cpp_type, size_t size, size_t align,
                    const std::vector<BagMember>& members, BagDecode decode);
std::string BagSchemaContent(const BagChannelDescriptor& descriptor);

template<class V> struct FieldShape {
  using Element = V;
  static constexpr bool array = false;
  static constexpr size_t count = 1;
};
template<class V, size_t N> struct FieldShape<V[N]> {
  using Element = V;
  static constexpr bool array = true;
  static constexpr size_t count = N;
};
template<class V, size_t N> struct FieldShape<std::array<V, N>> : FieldShape<V[N]> {};
template<class V, class A> struct FieldShape<std::vector<V, A>> {
  using Element = V;
  static constexpr bool array = true;
  static constexpr size_t count = 0;
};

template<class V>
using Number = std::conditional_t<std::is_floating_point_v<V>, double,
               std::conditional_t<std::is_signed_v<V>, int64_t, uint64_t>>;

template<class V>
std::string FieldType() {
  static_assert(std::is_arithmetic_v<V> && sizeof(V) <= 8, "Expected a numeric bag field");
  if constexpr (std::is_same_v<V, bool>) return "bool";
  return (std::is_floating_point_v<V> ? "float" : std::is_signed_v<V> ? "int" : "uint") +
         std::to_string(8 * sizeof(V));
}

// Only raw POD layouts need byte offsets. Never interpret wire data by offset.
template<class T, class M>
std::string MemberOffset(M T::*member) {
  if constexpr (std::is_standard_layout_v<T> && std::is_trivially_copyable_v<T>) {
    const auto sample = std::make_unique<T>();
    return std::to_string(reinterpret_cast<uintptr_t>(&(sample.get()->*member)) -
                          reinterpret_cast<uintptr_t>(sample.get()));
  }
  return {};
}
}  // namespace detail

template<class T>
struct BagField : detail::BagMember {};

template<class T, class Getter>
BagField<T> Field(std::string name, Getter getter, std::string unit = {}) {
  using Shape = detail::FieldShape<std::remove_cv_t<std::remove_reference_t<
      std::invoke_result_t<Getter, const T&>>>>;
  using V = typename Shape::Element;
  BagField<T> field;
  field.info = {std::move(name), detail::FieldType<V>(), std::move(unit),
                Shape::array, Shape::count};
  field.get = [getter](const void* data, BagFieldValues& out) {
    const auto& value = std::invoke(getter, *static_cast<const T*>(data));
    if constexpr (Shape::array) {
      out.reserve(std::size(value));
      for (const auto& v : value) out.emplace_back(detail::Number<V>(v));
    } else {
      out.emplace_back(detail::Number<V>(value));
    }
    return true;
  };
  return field;
}

template<class T, class M>
BagField<T> Field(std::string name, M T::*member, std::string unit = {}) {
  auto field = Field<T, M T::*>(std::move(name), member, std::move(unit));
  field.layout = detail::MemberOffset(member);
  return field;
}

template<class T, class M, class Count>
BagField<T> Field(std::string name, M T::*member, Count T::*length, std::string unit = {}) {
  static_assert(std::is_integral_v<Count> && detail::FieldShape<M>::array);
  using V = typename detail::FieldShape<M>::Element;
  auto field = Field(std::move(name), member, std::move(unit));
  field.layout += ":" + detail::MemberOffset(length) + ":" + detail::FieldType<Count>();
  field.get = [member, length](const void* data, BagFieldValues& out) {
    const auto& message = *static_cast<const T*>(data);
    const auto& values = message.*member;
    const auto n = static_cast<size_t>(message.*length);
    if (n > std::size(values)) return false;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) out.emplace_back(detail::Number<V>(values[i]));
    return true;
  };
  return field;
}

// Register the numeric view once per message type, independent of its transports.
template<class T>
bool RegisterBagFields(std::initializer_list<BagField<T>> fields) {
  std::vector<detail::BagMember> members(fields.begin(), fields.end());
  return detail::RegisterFields(typeid(T).name(), sizeof(T), alignof(T), members,
      [members](const BagDeserializer& decode, const std::byte* data, size_t size,
                const std::vector<size_t>& selected, std::vector<BagFieldValues>& out) {
        auto value = std::make_unique<T>();
        if (!decode(data, size, value.get())) return false;
        for (size_t i = 0; i < selected.size(); ++i) {
          if (!members.at(selected[i]).get(value.get(), out[i])) return false;
        }
        return true;
      });
}

}  // namespace Vexis::ChannelRegistry
