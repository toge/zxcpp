#include "catch2/catch_all.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "zxarc.hpp"

namespace {
void put32(std::vector<std::uint8_t>& b, std::size_t const off, std::uint32_t const v) {
  for (auto i = 0; i < 4; ++i) {
    b[off + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8u * i)) & 0xFFu);
  }
}

void put64(std::vector<std::uint8_t>& b, std::size_t const off, std::uint64_t const v) {
  for (auto i = 0; i < 8; ++i) {
    b[off + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8u * i)) & 0xFFu);
  }
}

void refresh_footer_crc(std::vector<std::uint8_t>& arc) {
  auto const footer = arc.size() - zxarc::detail::kFooterSize;
  put32(arc, footer + 32, zxarc::crc32(arc.data() + footer, 32));
}
} // namespace

TEST_CASE("arc extract_all: actual decompressed size must match footer total_decomp") {
  auto arc = zxarc::create({{.name = "a.txt", .data = {'a', 'a'}}});
  REQUIRE(arc.has_value());

  auto forged = arc.value();
  auto const footer = forged.size() - zxarc::detail::kFooterSize;
  auto const cd_offset = static_cast<std::size_t>(zxarc::detail::load64(forged.data() + footer + 4));
  auto const name_len = zxarc::detail::load16(forged.data() + cd_offset + 10);
  auto const entry_offset_pos = cd_offset + 12 + name_len;

  put64(forged, footer + 20, 100);              // total_decomp を実展開サイズ 2 より大きく偽装
  put64(forged, entry_offset_pos, 50);          // エントリを実展開サイズ外へ
  refresh_footer_crc(forged);

  auto out = zxarc::extract_all(forged);
  REQUIRE(!out.has_value());
  REQUIRE(out.error() == zxarc::Error::DecompressionFailed);
}
