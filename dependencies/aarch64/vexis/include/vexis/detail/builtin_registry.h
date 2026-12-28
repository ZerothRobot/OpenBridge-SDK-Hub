#ifndef VEXIS_DETAIL_BUILTIN_REGISTRY_H_
#define VEXIS_DETAIL_BUILTIN_REGISTRY_H_

namespace Vexis {
namespace BuiltinChannels {
namespace detail {

using Registrar = void (*)();

// Component libraries register their own built-in Channel/Codec descriptors.
// Registration happens only during component load/initialization and never on
// a communication hot path.
bool RegisterProvider(const char* name, Registrar registrar);

}  // namespace detail
}  // namespace BuiltinChannels
}  // namespace Vexis

#endif  // VEXIS_DETAIL_BUILTIN_REGISTRY_H_
