#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

/// Numbers to and from little-endian bytes, on any machine. The caller has checked that they fit.
namespace xcore {

class ByteWriter {
 public:
  explicit ByteWriter(std::byte* at) : at_(at) {}

  template <std::integral T>
  void put(T value) {
    const auto bits = static_cast<std::uint64_t>(value);
    for (std::size_t n = 0; n < sizeof(T); ++n) *at_++ = static_cast<std::byte>(bits >> (8 * n) & 0xFF);
  }
  template <class E>
    requires std::is_enum_v<E>
  void put(E value) {
    put(static_cast<std::underlying_type_t<E>>(value));
  }
  /// Every NaN as the one NaN, so a message has one set of bytes.
  void put(float value) { put(std::isnan(value) ? 0x7FC00000U : std::bit_cast<std::uint32_t>(value)); }
  template <class T, std::size_t N>
  void put(const std::array<T, N>& values) {
    for (const T& value : values) put(value);
  }

 private:
  std::byte* at_;
};

class ByteReader {
 public:
  explicit ByteReader(const std::byte* at) : at_(at) {}

  template <std::integral T>
  void get(T& value) {
    std::uint64_t bits = 0;
    for (std::size_t n = 0; n < sizeof(T); ++n) bits |= std::to_integer<std::uint64_t>(*at_++) << (8 * n);
    value = static_cast<T>(bits);
  }
  template <class E>
    requires std::is_enum_v<E>
  void get(E& value) {  // a number outside the list is kept, for the caller to refuse
    std::underlying_type_t<E> number{};
    get(number);
    value = static_cast<E>(number);
  }
  void get(float& value) {
    std::uint32_t bits = 0;
    get(bits);
    value = std::bit_cast<float>(bits);
  }
  template <class T, std::size_t N>
  void get(std::array<T, N>& values) {
    for (T& value : values) get(value);
  }
  void skip(std::size_t bytes) { at_ += bytes; }

 private:
  const std::byte* at_;
};

}  // namespace xcore
