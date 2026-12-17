#include "catch2/catch_all.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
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

TEST_CASE("arc footer: u64 overflow in cd_offset + cd_size is rejected") {
  auto arc = zxarc::create({{.name = "a.txt", .data = {'a'}}});
  REQUIRE(arc.has_value());
  auto forged = arc.value();
  auto const footer = forged.size() - zxarc::detail::kFooterSize;

  put64(forged, footer + 4, std::numeric_limits<std::uint64_t>::max() - 35); // 2^64-36
  put64(forged, footer + 12, static_cast<std::uint64_t>(forged.size()));
  refresh_footer_crc(forged);

  auto parsed = zxarc::detail::parse_footer(forged);
  REQUIRE(!parsed.has_value());
  REQUIRE(parsed.error() == zxarc::Error::BadFooter);

  auto entries = zxarc::list(forged);
  REQUIRE(!entries.has_value());
  REQUIRE(entries.error() == zxarc::Error::BadFooter);
}
