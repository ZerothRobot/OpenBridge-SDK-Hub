#ifndef VEXIS_DETAIL_FRAME_CHANNEL_REGISTRY_IMPL_HPP_
#define VEXIS_DETAIL_FRAME_CHANNEL_REGISTRY_IMPL_HPP_

#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

#if defined(VEXIS_COMPONENT_DDS)
#include <fastcdr/Cdr.h>
#include <fastcdr/FastBuffer.h>
#include <fastcdr/CdrSizeCalculator.hpp>
#endif

#include "vexis/registry/channel_registry_runtime.h"
#include "vexis/detail/type_name.hpp"

template<typename PubSubType>
class DDSChannel;
template<typename MsgType, typename Codec>
class ZenohChannel;
template<typename MsgType>
class SHMChannel;
template<typename MsgType, typename Codec>
struct LCMChannel;

namespace Vexis {
namespace ChannelRegistry {

namespace detail {
template<typename Codec, typename Type, typename = void>
struct HasSizedSerializeInto : std::false_type {};

template<typename Codec, typename Type>
struct HasSizedSerializeInto<
    Codec, Type,
    std::void_t<
        decltype(Codec::SerializedSize(std::declval<const Type&>())),
        decltype(Codec::SerializeInto(std::declval<const Type&>(),
                                      std::declval<char*>(),
                                      std::declval<size_t>()))>>
    : std::true_type {};

template<typename Codec, typename Type, typename Stream, typename = void>
struct HasStreamPack : std::false_type {};

template<typename Codec, typename Type, typename Stream>
struct HasStreamPack<
    Codec, Type, Stream,
    std::void_t<decltype(Codec::PackToStream(
        std::declval<Stream&>(), std::declval<const Type&>()))>>
    : std::true_type {};

struct VectorOverwriteStream {
  std::vector<uint8_t>& out;
  size_t pos{0};

  void write(const char* ptr, size_t len) {
    if (len == 0) return;
    if (pos + len > out.size()) {
      out.resize(std::max(pos + len, out.size() * 2 + 256));
    }
    std::memcpy(out.data() + pos, ptr, len);
    pos += len;
  }
};

template<typename ChannelType, typename = void>
struct HasPublisherLoan : std::false_type {};

template<typename ChannelType>
struct HasPublisherLoan<
    ChannelType,
    std::void_t<decltype(std::declval<typename ChannelType::Publisher&>().Loan())>>
    : std::true_type {};

template<typename ChannelType>
void AttachBagChannelFactories(BagChannelDescriptor& descriptor) {
  using Type = typename ChannelType::Type;
  using Publisher = typename ChannelType::Publisher;
  using Subscriber = typename ChannelType::Subscriber;
  descriptor.create_recorder =
      [](const BagCommon::TopicConfig& cfg,
         BagRecordHandler on_message) -> Common::ChannelBase* {
        typename ChannelType::Callback handler = [on_message](const Type& data) {
          if (on_message) on_message(static_cast<const void*>(&data));
        };
        return new Subscriber(
            handler, cfg.topic_name,
            Vexis::detail::ChannelOptionsFromStyle<
                typename ChannelType::SubscriberOptions>(cfg.style));
      };
  descriptor.create_player =
      [](const BagCommon::TopicConfig& cfg) -> Common::ChannelBase* {
        return new Publisher(
            cfg.topic_name,
            Vexis::detail::ChannelOptionsFromStyle<
                typename ChannelType::PublisherOptions>(cfg.style));
      };
}
}  // namespace detail

template<typename MessageType>
std::string CppTypeName() {
  return Vexis::detail::CachedTypeName<MessageType>();
}

#if defined(VEXIS_COMPONENT_DDS)
template<typename MsgType>
bool SerializeCdrMessage(const MsgType& data, std::vector<uint8_t>& out) {
  try {
    eprosima::fastcdr::CdrSizeCalculator calc(eprosima::fastcdr::CdrVersion::XCDRv1);
    size_t alignment = 0;
    const size_t payload_size =
        eprosima::fastcdr::calculate_serialized_size(calc, data, alignment);
    const size_t required = 4 + payload_size;
    if (out.size() < required) {
      out.resize(required);
    }

    eprosima::fastcdr::FastBuffer buffer(
        reinterpret_cast<char*>(out.data()), required);
    eprosima::fastcdr::Cdr cdr(buffer,
                               eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
                               eprosima::fastcdr::CdrVersion::XCDRv1);
    cdr.set_encoding_flag(eprosima::fastcdr::EncodingAlgorithmFlag::PLAIN_CDR);
    cdr.serialize_encapsulation();
    cdr << data;
    out.resize(cdr.get_serialized_data_length());
    return true;
  } catch (...) {
    return false;
  }
}

template<typename MsgType>
bool DeserializeCdrMessage(const std::byte* data, size_t size, MsgType& out) {
  if (!data || size == 0) return false;
  try {
    eprosima::fastcdr::FastBuffer buffer(
        const_cast<char*>(reinterpret_cast<const char*>(data)), size);
    eprosima::fastcdr::Cdr cdr(buffer,
                               eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
                               eprosima::fastcdr::CdrVersion::XCDRv1);
    cdr.read_encapsulation();
    cdr >> out;
    return true;
  } catch (...) {
    return false;
  }
}

template<typename ChannelType, bool UseLoanedPublish = false>
BagChannelDescriptor MakeDdsBagChannelDescriptor(const std::string& channel_type,
                                                 const std::string& ros2_type_name = "",
                                                 const std::string& schema_content = "") {
  using Type = typename ChannelType::Type;
  using PubSubType = typename ChannelType::PubSubTypeT;
  using Publisher = typename ChannelType::Publisher;
  using Subscriber = typename ChannelType::Subscriber;

  BagChannelDescriptor descriptor;
  descriptor.channel_type = channel_type;
  descriptor.timestamp_type_name = PubSubType().get_name();
  descriptor.cpp_type_id = typeid(Type).name();
  descriptor.transport = BagChannelTransport::kDDS;
  descriptor.supports_uninitialized_reuse = true;
  // 未显式给 ROS2 名时，从 DDS 注册名(= GetTypeName)按定式转换得到 sensor_msgs/msg/Xxx。
  descriptor.ros2_type_name =
      ros2_type_name.empty() ? Ros2NameFromDds(descriptor.timestamp_type_name) : ros2_type_name;
  descriptor.schema_content = schema_content;
  detail::AttachBagChannelFactories<ChannelType>(descriptor);

  descriptor.serialize =
      [](const void* data, std::vector<uint8_t>& out) -> bool {
        if (!data) return false;
        return SerializeCdrMessage(*static_cast<const Type*>(data), out);
      };

  descriptor.deserialize =
      [](const std::byte* data, size_t size, void* output) -> bool {
        return output && DeserializeCdrMessage(
                             data, size, *static_cast<Type*>(output));
      };

  descriptor.publish =
      [](Common::ChannelBase* pub, const std::byte* data, size_t size) -> bool {
        if (!pub) return false;
        auto* ch = static_cast<Publisher*>(pub);

        if constexpr (UseLoanedPublish) {
          auto loan = ch->Loan();
          if (!loan ||
              !DeserializeCdrMessage(data, size, loan.Get())) {
            return false;
          }
          return ch->Write(std::move(loan));
        } else {
          static thread_local std::unique_ptr<Type> scratch_msg;
          if (!scratch_msg) scratch_msg = std::make_unique<Type>();
          if (!DeserializeCdrMessage(data, size, *scratch_msg)) return false;
          return ch->Write(*scratch_msg);
        }
      };

  return descriptor;
}
#endif  // VEXIS_COMPONENT_DDS

template<typename ChannelType, typename Codec>
BagChannelDescriptor MakeCodecBagChannelDescriptor(
    const std::string& channel_type,
    const std::string& schema_name = "",
    const std::string& schema_encoding = "vexis.type",
    const std::string& message_encoding = Codec::MessageEncoding(),
    const std::string& schema_content = "",
    BagChannelTransport transport = BagChannelTransport::kZenoh) {
  using Type = typename ChannelType::Type;
  using Publisher = typename ChannelType::Publisher;
  using Subscriber = typename ChannelType::Subscriber;

  BagChannelDescriptor descriptor;
  descriptor.channel_type = channel_type;
  descriptor.ros2_type_name =
      schema_name.empty() ? CppTypeName<Type>() : schema_name;
  descriptor.schema_encoding = schema_encoding;
  descriptor.message_encoding = message_encoding;
  descriptor.schema_content = schema_content;
  descriptor.timestamp_type_name = CppTypeName<Type>();
  descriptor.cpp_type_id = typeid(Type).name();
  descriptor.transport = transport;
  descriptor.supports_uninitialized_reuse = true;
  detail::AttachBagChannelFactories<ChannelType>(descriptor);

  descriptor.serialize =
      [](const void* data, std::vector<uint8_t>& out) -> bool {
        if (!data) return false;
        try {
          const auto& msg = *static_cast<const Type*>(data);
          if constexpr (detail::HasSizedSerializeInto<Codec, Type>::value) {
            const size_t required = Codec::SerializedSize(msg);
            if (out.size() < required) {
              out.resize(required);
            }
            const size_t written = Codec::SerializeInto(
                msg, reinterpret_cast<char*>(out.data()), required);
            out.resize(written);
          } else if constexpr (detail::HasStreamPack<
                                   Codec, Type,
                                   detail::VectorOverwriteStream>::value) {
            detail::VectorOverwriteStream stream{out, 0};
            Codec::PackToStream(stream, msg);
            out.resize(stream.pos);
          } else {
            out = Codec::Serialize(msg);
          }
          return true;
        } catch (...) {
          return false;
        }
      };

  descriptor.deserialize =
      [](const std::byte* data, size_t size, void* output) -> bool {
        if (!data || !output) return false;
        try {
          Codec::Deserialize(reinterpret_cast<const uint8_t*>(data), size,
                             *static_cast<Type*>(output));
          return true;
        } catch (...) {
          return false;
        }
      };

  const bool reuse_decoded_instance =
      std::is_trivially_copyable<Type>::value ||
      message_encoding == "cdr" ||
      message_encoding == "lcm";
  descriptor.publish =
      [reuse_decoded_instance](Common::ChannelBase* publisher,
                               const std::byte* data,
                               size_t size) -> bool {
        if (!publisher || !data) return false;
        auto* channel = static_cast<Publisher*>(publisher);
        try {
          static thread_local std::unique_ptr<Type> scratch_msg;
          if (!scratch_msg) scratch_msg = std::make_unique<Type>();
          if constexpr (!std::is_trivially_copyable<Type>::value) {
            if (!reuse_decoded_instance) {
              *scratch_msg = Type{};
            }
          }
          Codec::Deserialize(reinterpret_cast<const uint8_t*>(data), size,
                             *scratch_msg);
          return channel->Write(*scratch_msg);
        } catch (...) {
          return false;
        }
      };

  return descriptor;
}

template<typename ChannelType>
BagChannelDescriptor MakeRawBagChannelDescriptor(
    const std::string& channel_type,
    const std::string& schema_name = "",
    const std::string& schema_content = "") {
  using Type = typename ChannelType::Type;
  using Publisher = typename ChannelType::Publisher;
  static_assert(std::is_trivially_copyable<Type>::value,
                "SHM bag messages must be trivially copyable");
  static_assert(std::is_standard_layout<Type>::value,
                "SHM bag messages must use standard layout");

  struct RawCodec {
    static const char* MessageEncoding() { return "vexis.raw"; }
    static size_t SerializedSize(const Type&) { return sizeof(Type); }
    static size_t SerializeInto(const Type& value, char* buffer, size_t capacity) {
      if (!buffer || capacity < sizeof(Type)) {
        throw std::runtime_error("raw bag buffer overflow");
      }
      std::memcpy(buffer, &value, sizeof(Type));
      return sizeof(Type);
    }
    static void Deserialize(const uint8_t* data, size_t size, Type& output) {
      if (!data || size != sizeof(Type)) {
        throw std::runtime_error("raw bag payload size mismatch");
      }
      std::memcpy(&output, data, sizeof(Type));
    }
  };

  auto descriptor = MakeCodecBagChannelDescriptor<ChannelType, RawCodec>(
      channel_type, schema_name, "vexis.type", "vexis.raw", schema_content,
      BagChannelTransport::kShm);
  if constexpr (detail::HasPublisherLoan<ChannelType>::value) {
    descriptor.publish =
        [](Common::ChannelBase* publisher,
           const std::byte* data,
           size_t size) -> bool {
          if (!publisher || !data || size != sizeof(Type)) return false;
          auto* channel = static_cast<Publisher*>(publisher);
          auto loan = channel->Loan();
          if (loan) {
            std::memcpy(&loan.Get(), data, sizeof(Type));
            return channel->Write(std::move(loan));
          }
          static thread_local std::unique_ptr<Type> scratch_msg;
          if (!scratch_msg) scratch_msg = std::make_unique<Type>();
          std::memcpy(scratch_msg.get(), data, sizeof(Type));
          return channel->Write(*scratch_msg);
        };
  }
  return descriptor;
}

template<typename ChannelType>
struct ChannelBagDescriptorFactory;

inline std::string Ros2NameFromCppType(std::string type_name) {
  constexpr const char* kVexisNamespace = "vexis::";
  if (type_name.compare(0, std::strlen(kVexisNamespace),
                        kVexisNamespace) == 0) {
    type_name.erase(0, std::strlen(kVexisNamespace));
  }
  size_t position = 0;
  while ((position = type_name.find("::", position)) != std::string::npos) {
    type_name.replace(position, 2, "/");
    ++position;
  }
  return type_name;
}

#if defined(VEXIS_COMPONENT_DDS)
template<typename PubSubType>
struct ChannelBagDescriptorFactory<DDSChannel<PubSubType>> {
  using ChannelType = DDSChannel<PubSubType>;
  static BagChannelDescriptor Make(const std::string& channel_type) {
    return MakeDdsBagChannelDescriptor<ChannelType>(channel_type);
  }
};
#endif

#if defined(VEXIS_COMPONENT_ZENOH)
template<typename MessageType, typename Codec>
struct ChannelBagDescriptorFactory<ZenohChannel<MessageType, Codec>> {
  using ChannelType = ZenohChannel<MessageType, Codec>;
  static BagChannelDescriptor Make(const std::string& channel_type) {
    const bool is_cdr = std::string(Codec::MessageEncoding()) == "cdr";
    return MakeCodecBagChannelDescriptor<ChannelType, Codec>(
        channel_type,
        is_cdr ? Ros2NameFromCppType(CppTypeName<MessageType>())
               : CppTypeName<MessageType>(),
        is_cdr ? "ros2msg" : "vexis.type",
        Codec::MessageEncoding(), "", BagChannelTransport::kZenoh);
  }
};
#endif

#if defined(VEXIS_COMPONENT_SHM)
template<typename MessageType>
struct ChannelBagDescriptorFactory<SHMChannel<MessageType>> {
  using ChannelType = SHMChannel<MessageType>;
  static BagChannelDescriptor Make(const std::string& channel_type) {
    return MakeRawBagChannelDescriptor<ChannelType>(
        channel_type, CppTypeName<MessageType>());
  }
};
#endif

#if defined(VEXIS_COMPONENT_LCM)
template<typename MessageType, typename Codec>
struct ChannelBagDescriptorFactory<LCMChannel<MessageType, Codec>> {
  using ChannelType = LCMChannel<MessageType, Codec>;
  static BagChannelDescriptor Make(const std::string& channel_type) {
    return MakeCodecBagChannelDescriptor<ChannelType, Codec>(
        channel_type, CppTypeName<MessageType>(), "vexis.type",
        Codec::MessageEncoding(), "", BagChannelTransport::kLCM);
  }
};
#endif

template<typename ChannelType>
BagChannelDescriptor MakeBagChannelDescriptor(
    const std::string& channel_type = CppTypeName<ChannelType>()) {
  return ChannelBagDescriptorFactory<ChannelType>::Make(channel_type);
}

// Public custom-message entry: users provide only the business timestamp.
// The Channel type already carries its transport and codec, so prepare the
// Bag/MsgCtl descriptor once here instead of asking applications to register
// DDS, Zenoh and SHM adapters separately.
template<typename ChannelType>
bool RegisterChannelTimestampExtractor(
    const std::string& channel_type,
    std::function<Common::Time(const typename ChannelType::Type&)> extractor) {
  if (channel_type.empty() || !extractor) {
    return false;
  }

  BagChannelDescriptor descriptor =
      MakeBagChannelDescriptor<ChannelType>(channel_type);
  if (descriptor.timestamp_type_name.empty() ||
      !RegisterBagChannelType(descriptor)) {
    return false;
  }

  using MessageType = typename ChannelType::Type;
  return RegisterTimestampExtractor(
      descriptor.timestamp_type_name,
      [extractor = std::move(extractor)](const void* message) {
        return message
            ? extractor(*static_cast<const MessageType*>(message))
            : Common::Time{0, 0};
      });
}

template<typename ChannelType>
bool RegisterChannelTimestampExtractor(TimestampExtractor extractor) {
  const auto descriptor = MakeBagChannelDescriptor<ChannelType>();
  return !descriptor.timestamp_type_name.empty() &&
      RegisterTimestampExtractor(
          descriptor.timestamp_type_name, std::move(extractor));
}

template<typename ChannelType>
bool RegisterChannelHeaderTimestampExtractor() {
  using MsgType = typename ChannelType::Type;
  return RegisterChannelTimestampExtractor<ChannelType>(
      [](const void* message) {
        Common::Time time{0, 0};
        if (!message) return time;
        const auto* typed = static_cast<const MsgType*>(message);
        time.sec_ = static_cast<int32_t>(typed->header.stamp.sec);
        time.nsec_ = typed->header.stamp.nanosec;
        return time;
      });
}

template<typename ChannelType>
bool RegisterChannelNanosecondTimestampExtractor() {
  using MsgType = typename ChannelType::Type;
  return RegisterChannelTimestampExtractor<ChannelType>(
      [](const void* message) {
        Common::Time time{0, 0};
        if (!message) return time;
        const auto nanoseconds =
            static_cast<const MsgType*>(message)->stamp_nsec;
        if (nanoseconds > 0) {
          time.sec_ = static_cast<int32_t>(nanoseconds / 1'000'000'000LL);
          time.nsec_ = static_cast<uint32_t>(nanoseconds % 1'000'000'000LL);
        }
        return time;
      });
}

}  // namespace ChannelRegistry
}  // namespace Vexis

#endif  // VEXIS_DETAIL_FRAME_CHANNEL_REGISTRY_IMPL_HPP_
