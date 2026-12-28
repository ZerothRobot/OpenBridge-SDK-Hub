#ifndef TYPE_STRUCT_H_
#define TYPE_STRUCT_H_

#include <cstdint>
#include <string>
#include <vector>

using BinaryData = std::vector<std::uint8_t>;

enum class DataType : std::uint8_t {
  kNull = 0,
  kBool,
  kInt,
  kDouble,
  kString,
  kBinary
};

class TypeStruct {
public:
  TypeStruct();
  TypeStruct(bool data);
  TypeStruct(int data);
  TypeStruct(unsigned int data);
  TypeStruct(double data);
  TypeStruct(const char* data);
  TypeStruct(const unsigned char* data, int size);
  TypeStruct(const char* data, int size);
  TypeStruct(std::string data);
  bool operator<(const TypeStruct& other) const;
  bool operator==(const TypeStruct& other) const;
  bool operator!=(const TypeStruct& other) const;
  // Explicit accessors interpret the stored bytes in the requested form.
  // Call Type()/ValueRule when the original declared type must be enforced.
  bool Bool() const;
  int Int() const ;
  double Double() const ;
  std::string Str() const ;
  BinaryData Binary() const;

  DataType Type() const noexcept { return type_; }
  bool IsNull() const noexcept { return type_ == DataType::kNull; }
  bool IsBinary() const noexcept { return type_ == DataType::kBinary; }

  // Storage helpers are used by the Redis adapter. Business code should use
  // the typed accessors above.
  const std::string& Storage() const noexcept { return data_; }
  static TypeStruct FromStorage(std::string data, DataType type);

private:
  DataType type_{DataType::kNull};
  std::string data_;
};



namespace Vexis {
using ::BinaryData;
using ::DataType;
using ::TypeStruct;
}  // namespace Vexis

#endif
