#ifndef VEXIS_DETAIL_TYPE_NAME_HPP_
#define VEXIS_DETAIL_TYPE_NAME_HPP_

#include <cxxabi.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <typeinfo>

namespace Vexis {
namespace detail {

template<typename T>
const std::string& CachedTypeName() {
  static const std::string kName = [] {
    int status = 0;
    std::unique_ptr<char, void (*)(void*)> demangled(
        abi::__cxa_demangle(typeid(T).name(), nullptr, nullptr, &status),
        std::free);
    return status == 0 && demangled
               ? std::string(demangled.get())
               : std::string(typeid(T).name());
  }();
  return kName;
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_TYPE_NAME_HPP_
