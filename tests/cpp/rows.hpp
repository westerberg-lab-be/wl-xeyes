#pragma once

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

#include "../../src/record_row.hpp"
#include "folder.hpp"

namespace xeyes {

/// `live.bin` as it lies on the disk, a column asked for by its name.
class RowsOnDisk {
 public:
  explicit RowsOnDisk(const std::filesystem::path& session) : bytes_(text(session / "live.bin")) {}
  std::size_t size() const { return bytes_.size() / bytes_of_row<Row>(); }

  template <class T = std::uint64_t>
  T at(std::size_t row, std::string_view name) const {
    T out{};
    copy(row, name, &out, sizeof out);
    return out;
  }

 private:
  /// Not in `at` itself: g++ 16.2 fails on a generic lambda there ("internal compiler error").
  void copy(std::size_t row, std::string_view name, void* out, std::size_t size) const {
    std::size_t offset = row * bytes_of_row<Row>();
    bool found = false;
    columns([&](std::string_view eye, const Column& column, const auto& value) {
      if (!found && name == std::string(eye) + std::string(column.name)) {
        found = true;
        EXPECT_LE(sizeof value, size) << name;
        std::memcpy(out, bytes_.data() + offset, std::min(sizeof value, size));
      }
      offset += sizeof value;
    }, Row{});
    EXPECT_TRUE(found) << name;
  }

  const std::string bytes_;
};

}  // namespace xeyes
