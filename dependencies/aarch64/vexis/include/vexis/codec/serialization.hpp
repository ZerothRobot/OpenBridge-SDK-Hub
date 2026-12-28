#ifndef VEXIS_CODEC_SERIALIZATION_HPP_
#define VEXIS_CODEC_SERIALIZATION_HPP_

#include <string>
#include <vector>
#include <cstddef>
#include <stdexcept>
#include <cstring>

#include <fastcdr/FastBuffer.h>
#include <fastcdr/Cdr.h>
#include <fastcdr/CdrSizeCalculator.hpp>
#if defined(VEXIS_COMPONENT_ZENOH)
#include <msgpack.hpp>
#endif

namespace Vexis {

enum class CodecType {
    kCDR,
    kMsgPack
};

class Codec {
public:
    static Codec& Instance() {
        static Codec instance;
        return instance;
    }

    Codec(const Codec&) = delete;
    Codec& operator=(const Codec&) = delete;
    Codec(Codec&&) = delete;
    Codec& operator=(Codec&&) = delete;

    template<typename T>
    std::vector<char> SerializeCdr(const T& obj);

    // bagctl 录制格式：XCDRv1 + 4 字节 encapsulation header
    template<typename T>
    std::vector<char> SerializeCdrRos2(const T& obj);

    template<typename T>
    std::vector<char> SerializeMsgPack(const T& obj);

    template<typename T>
    T DeserializeCdr(const char* data, size_t size);

    // 用于读取 bagctl 录制的 MCAP 消息：XCDRv1 + 4 字节 encapsulation header
    template<typename T>
    T DeserializeCdrRos2(const char* data, size_t size);

    template<typename T>
    T DeserializeMsgPack(const char* data, size_t size);

    // Decode directly into caller-owned storage. Read out only on success.
    template<typename T>
    bool TryDeserializeCdr(const char* data, size_t size, T& out);

    template<typename T>
    bool TryDeserializeCdrRos2(const char* data, size_t size, T& out);

    template<typename T>
    bool TryDeserializeMsgPack(const char* data, size_t size, T& out);

    const char* GetLastError() const { return TLError().c_str(); }

private:
    Codec() = default;

    template<class Decode>
    static bool TryDecode(const char* data, size_t size, Decode decode) {
        TLError().clear();
        if (!data || !size) {
            TLError() = "empty input";
            return false;
        }
        try {
            decode();
            return true;
        } catch (const eprosima::fastcdr::exception::Exception& e) {
            TLError() = e.what();
        } catch (const std::exception& e) {
            TLError() = e.what();
        }
        return false;
    }

    // 各线程独立错误信息，消除多线程并发序列化时的数据竞争
    static std::string& TLError() {
        thread_local std::string err;
        return err;
    }
};

template<typename T>
std::vector<char> Codec::SerializeCdr(const T& obj) {
    TLError().clear();
    // Fast path for small messages: single-pass serialize into stack buffer
    // without CdrSizeCalculator traversal or zero-initializing a large vector.
    char stack_buf[1024];
    try {
        eprosima::fastcdr::FastBuffer fb(stack_buf, sizeof(stack_buf));
        eprosima::fastcdr::Cdr cdr(fb);
        serialize(cdr, obj);
        const size_t len = cdr.get_serialized_data_length();
        return std::vector<char>(stack_buf, stack_buf + len);
    } catch (const eprosima::fastcdr::exception::NotEnoughMemoryException&) {
        // Message > 1KB: compute exact size once and serialize directly.
    } catch (const eprosima::fastcdr::exception::Exception& e) {
        TLError() = e.what();
        return {};
    }

    try {
        eprosima::fastcdr::CdrSizeCalculator calc(eprosima::fastcdr::CdrVersion::XCDRv2);
        size_t alignment = 0;
        const size_t total_sz = eprosima::fastcdr::calculate_serialized_size(calc, obj, alignment);
        std::vector<char> buffer(total_sz);
        eprosima::fastcdr::FastBuffer fb(buffer.data(), total_sz);
        eprosima::fastcdr::Cdr cdr(fb);
        serialize(cdr, obj);
        buffer.resize(cdr.get_serialized_data_length());
        return buffer;
    } catch (const eprosima::fastcdr::exception::Exception& e) {
        TLError() = e.what();
        return {};
    }
}

#if defined(VEXIS_COMPONENT_ZENOH)
template<typename T>
std::vector<char> Codec::SerializeMsgPack(const T& obj) {
    TLError().clear();
    struct VectorWriter {
        std::vector<char> buffer;
        void write(const char* ptr, size_t len) {
            buffer.insert(buffer.end(), ptr, ptr + len);
        }
    };
    VectorWriter writer;
    writer.buffer.reserve(256);
    try {
        msgpack::pack(writer, obj);
    } catch (const std::exception& e) {
        TLError() = e.what();
        return {};
    }
    return std::move(writer.buffer);
}
#endif

template<typename T>
T Codec::DeserializeCdr(const char* data, size_t size) {
    T obj{};
    if (!TryDeserializeCdr(data, size, obj)) return {};
    return obj;
}

template<typename T>
bool Codec::TryDeserializeCdr(const char* data, size_t size, T& out) {
    return TryDecode(data, size, [&] {
        eprosima::fastcdr::FastBuffer fb(const_cast<char*>(data), size);
        eprosima::fastcdr::Cdr cdr(fb);
        deserialize(cdr, out);
    });
}

template<typename T>
std::vector<char> Codec::SerializeCdrRos2(const T& obj) {
    TLError().clear();
    eprosima::fastcdr::CdrSizeCalculator calc(eprosima::fastcdr::CdrVersion::XCDRv1);
    size_t alignment = 0;
    size_t payload_sz = eprosima::fastcdr::calculate_serialized_size(calc, obj, alignment);
    size_t total_sz = 4 + payload_sz;

    std::vector<char> buffer(total_sz);
    eprosima::fastcdr::FastBuffer fb(buffer.data(), total_sz);
    eprosima::fastcdr::Cdr cdr(fb, eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
                                eprosima::fastcdr::CdrVersion::XCDRv1);
    try {
        cdr.set_encoding_flag(eprosima::fastcdr::EncodingAlgorithmFlag::PLAIN_CDR);
        cdr.serialize_encapsulation();
        serialize(cdr, obj);
        buffer.resize(cdr.get_serialized_data_length());
    } catch (const eprosima::fastcdr::exception::Exception& e) {
        TLError() = e.what();
        return {};
    }
    return buffer;
}

template<typename T>
T Codec::DeserializeCdrRos2(const char* data, size_t size) {
    T obj{};
    if (!TryDeserializeCdrRos2(data, size, obj)) return {};
    return obj;
}

template<typename T>
bool Codec::TryDeserializeCdrRos2(const char* data, size_t size, T& out) {
    return TryDecode(data, size, [&] {
        eprosima::fastcdr::FastBuffer fb(const_cast<char*>(data), size);
        eprosima::fastcdr::Cdr cdr(fb, eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
                                  eprosima::fastcdr::CdrVersion::XCDRv1);
        cdr.read_encapsulation();
        deserialize(cdr, out);
    });
}

#if defined(VEXIS_COMPONENT_ZENOH)
template<typename T>
T Codec::DeserializeMsgPack(const char* data, size_t size) {
    T obj{};
    if (!TryDeserializeMsgPack(data, size, obj)) return {};
    return obj;
}

template<typename T>
bool Codec::TryDeserializeMsgPack(const char* data, size_t size, T& out) {
    return TryDecode(data, size, [&] {
        msgpack::object_handle oh = msgpack::unpack(data, size);
        oh.get().convert(out);
    });
}
#endif

}  // namespace Vexis

#endif  // VEXIS_CODEC_SERIALIZATION_HPP_
