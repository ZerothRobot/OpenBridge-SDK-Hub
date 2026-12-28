#ifndef VEXIS_BASE_VALUE_VALIDATION_H_
#define VEXIS_BASE_VALUE_VALIDATION_H_

#include <cstddef>
#include <cerrno>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "vexis/base/type_struct.h"

// Lightweight validation for ConfigCtl/ParamCtl values. Validation is only
// performed by the explicit validated getters and never enters a Channel hot
// path.
class ValueRule {
 public:
  static ValueRule Any() { return ValueRule(); }

  static ValueRule Type(DataType type) {
    ValueRule rule;
    rule.has_expected_type_ = true;
    rule.expected_type_ = type;
    return rule;
  }

  static ValueRule IntRange(int minimum, int maximum) {
    ValueRule rule = Type(DataType::kInt);
    rule.has_range_ = true;
    rule.minimum_ = minimum;
    rule.maximum_ = maximum;
    return rule;
  }

  static ValueRule DoubleRange(double minimum, double maximum) {
    ValueRule rule = Type(DataType::kDouble);
    rule.has_range_ = true;
    rule.minimum_ = minimum;
    rule.maximum_ = maximum;
    return rule;
  }

  ValueRule& NonEmpty() {
    non_empty_ = true;
    return *this;
  }

  ValueRule& Length(std::size_t minimum, std::size_t maximum) {
    has_length_ = true;
    minimum_length_ = minimum;
    maximum_length_ = maximum;
    return *this;
  }

  ValueRule& OneOf(std::initializer_list<TypeStruct> values) {
    allowed_values_.assign(values.begin(), values.end());
    return *this;
  }

  bool Validate(const TypeStruct& value, std::string* error = nullptr) const {
    auto fail = [error](const char* message) {
      if (error) *error = message;
      return false;
    };

    if (has_expected_type_ && value.Type() != expected_type_) {
      if (error) {
        std::ostringstream stream;
        stream << "type mismatch: expected " << TypeName(expected_type_)
               << ", got " << TypeName(value.Type());
        *error = stream.str();
      }
      return false;
    }
    double parsed_numeric = 0.0;
    if (!ValidateRepresentation(value, error, &parsed_numeric)) {
      return false;
    }

    if (has_range_) {
      if (!std::isfinite(minimum_) || !std::isfinite(maximum_) ||
          minimum_ > maximum_) {
        return fail("invalid numeric range rule");
      }
      if (value.Type() != DataType::kInt && value.Type() != DataType::kDouble) {
        return fail("range validation requires int or double");
      }
      if (!std::isfinite(parsed_numeric)) {
        return fail("numeric value must be finite");
      }
      if (parsed_numeric < minimum_ || parsed_numeric > maximum_) {
        if (error) {
          std::ostringstream stream;
          stream << "value " << parsed_numeric << " is outside [" << minimum_
                 << ", " << maximum_ << "]";
          *error = stream.str();
        }
        return false;
      }
    }

    if (non_empty_ || has_length_) {
      if (has_length_ && minimum_length_ > maximum_length_) {
        return fail("invalid length rule");
      }
      std::size_t size = 0;
      if (value.Type() == DataType::kString ||
          value.Type() == DataType::kBinary) {
        size = value.Storage().size();
      } else {
        return fail("length validation requires string or binary");
      }
      if (non_empty_ && size == 0) return fail("value must not be empty");
      if (has_length_ &&
          (size < minimum_length_ || size > maximum_length_)) {
        if (error) {
          std::ostringstream stream;
          stream << "length " << size << " is outside [" << minimum_length_
                 << ", " << maximum_length_ << "]";
          *error = stream.str();
        }
        return false;
      }
    }

    if (!allowed_values_.empty()) {
      bool matched = false;
      for (const auto& allowed : allowed_values_) {
        if (value == allowed) {
          matched = true;
          break;
        }
      }
      if (!matched) return fail("value is not in the allowed set");
    }

    if (error) error->clear();
    return true;
  }

  static bool IsDecimalFloatingText(const std::string& text) {
    if (text.empty()) return false;
    std::size_t position = 0;
    if (text[position] == '+' || text[position] == '-') ++position;

    bool has_digit = false;
    while (position < text.size() &&
           std::isdigit(static_cast<unsigned char>(text[position]))) {
      has_digit = true;
      ++position;
    }
    if (position < text.size() && text[position] == '.') {
      ++position;
      while (position < text.size() &&
             std::isdigit(static_cast<unsigned char>(text[position]))) {
        has_digit = true;
        ++position;
      }
    }
    if (!has_digit) return false;

    if (position < text.size() &&
        (text[position] == 'e' || text[position] == 'E')) {
      ++position;
      if (position < text.size() &&
          (text[position] == '+' || text[position] == '-')) {
        ++position;
      }
      const std::size_t exponent_begin = position;
      while (position < text.size() &&
             std::isdigit(static_cast<unsigned char>(text[position]))) {
        ++position;
      }
      if (position == exponent_begin) return false;
    }
    return position == text.size();
  }

 private:
  static bool ValidateRepresentation(const TypeStruct& value,
                                     std::string* error,
                                     double* parsed_numeric = nullptr) {
    const std::string& storage = value.Storage();
    switch (value.Type()) {
      case DataType::kBool:
        if (storage != "0" && storage != "1") {
          if (error) *error = "invalid bool representation";
          return false;
        }
        break;
      case DataType::kInt: {
        int parsed = 0;
        const char* begin = storage.data();
        const char* end = begin + storage.size();
        const auto result = std::from_chars(begin, end, parsed);
        if (begin == end || result.ec != std::errc{} || result.ptr != end) {
          if (error) *error = "invalid or out-of-range int representation";
          return false;
        }
        if (parsed_numeric) *parsed_numeric = static_cast<double>(parsed);
        break;
      }
      case DataType::kDouble: {
        if (!IsDecimalFloatingText(storage)) {
          if (error) *error = "invalid double representation";
          return false;
        }
        errno = 0;
        char* end = nullptr;
        const double parsed = std::strtod(storage.c_str(), &end);
        if (errno == ERANGE || end != storage.c_str() + storage.size() ||
            !std::isfinite(parsed)) {
          if (error) *error = "invalid or non-finite double representation";
          return false;
        }
        if (parsed_numeric) *parsed_numeric = parsed;
        break;
      }
      case DataType::kNull:
        if (!storage.empty()) {
          if (error) *error = "invalid null representation";
          return false;
        }
        break;
      case DataType::kString:
      case DataType::kBinary:
        break;
      default:
        if (error) *error = "invalid value type";
        return false;
    }
    if (error) error->clear();
    return true;
  }

  static const char* TypeName(DataType type) {
    switch (type) {
      case DataType::kNull: return "null";
      case DataType::kBool: return "bool";
      case DataType::kInt: return "int";
      case DataType::kDouble: return "double";
      case DataType::kString: return "string";
      case DataType::kBinary: return "binary";
    }
    return "unknown";
  }

  bool has_expected_type_{false};
  DataType expected_type_{DataType::kNull};
  bool has_range_{false};
  double minimum_{-std::numeric_limits<double>::infinity()};
  double maximum_{std::numeric_limits<double>::infinity()};
  bool non_empty_{false};
  bool has_length_{false};
  std::size_t minimum_length_{0};
  std::size_t maximum_length_{std::numeric_limits<std::size_t>::max()};
  std::vector<TypeStruct> allowed_values_;
};

struct ValidatedValue {
  TypeStruct value;
  bool valid{false};
  std::string error;

  explicit operator bool() const { return valid; }
};

namespace Vexis {
namespace detail {

template<typename T>
TypeStruct MakeTypedValue(T&& value) {
  using Value = std::decay_t<T>;
  static_assert(
      std::is_same_v<Value, bool> ||
          std::is_same_v<Value, int> ||
          std::is_same_v<Value, double> ||
          std::is_same_v<Value, std::string> ||
          std::is_convertible_v<T, const char*>,
      "typed ConfigCtl/ParamCtl/DataCtl values support only "
      "bool, int, double and string");

  if constexpr (std::is_convertible_v<T, const char*> &&
                !std::is_same_v<Value, std::string>) {
    return TypeStruct(static_cast<const char*>(value));
  } else {
    return TypeStruct(std::forward<T>(value));
  }
}

template<typename T>
T TypedValueOr(const TypeStruct& value, T fallback) {
  static_assert(
      std::is_same_v<T, bool> ||
          std::is_same_v<T, int> ||
          std::is_same_v<T, double> ||
          std::is_same_v<T, std::string>,
      "typed ConfigCtl/ParamCtl/DataCtl values support only "
      "bool, int, double and string");

  if (value.IsNull()) return fallback;
  const std::string& storage = value.Storage();

  if constexpr (std::is_same_v<T, bool>) {
    if (storage.size() == 1) {
      if (storage[0] == '0') return false;
      if (storage[0] == '1') return true;
    }
    return fallback;
  } else if constexpr (std::is_same_v<T, int>) {
    int parsed = 0;
    const char* begin = storage.data();
    const char* end = begin + storage.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (begin == end || result.ec != std::errc{} || result.ptr != end) {
      return fallback;
    }
    return parsed;
  } else if constexpr (std::is_same_v<T, double>) {
    if (!ValueRule::IsDecimalFloatingText(storage)) return fallback;
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(storage.c_str(), &end);
    if (errno == ERANGE || end != storage.c_str() + storage.size() ||
        !std::isfinite(parsed)) {
      return fallback;
    }
    return parsed;
  } else {
    return storage;
  }
}

}  // namespace detail
}  // namespace Vexis


namespace Vexis {
using ::ValueRule;
using ::ValidatedValue;
}  // namespace Vexis

#endif  // VEXIS_BASE_VALUE_VALIDATION_H_
