#include "catch2/catch_all.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "zxarc.hpp"

TEST_CASE("arc extract: verifies zxc block checksum according to footer flags") {
  auto arc = zxarc::create({{.name = "a.txt", .data = {'a', 'b', 'c'}}}, {.checksum = true});
  REQUIRE(arc.has_value());

  auto forged = arc.value();
  auto footer = zxarc::detail::parse_footer(forged);
  REQUIRE(footer.has_value());
  auto const block = std::size_t{16}; // zxc file header
  auto const comp_size = zxarc::detail::load32(forged.data() + block + 3);
  auto const checksum_pos = block + 8 + comp_size;
  REQUIRE(checksum_pos + 4 <= forged.size());
  forged[checksum_pos] ^= 0xFFu; // ブロックチェックサムだけを破壊

  auto out = zxarc::extract(forged, "a.txt");
  REQUIRE(!out.has_value());
  REQUIRE(out.error() == zxarc::Error::DecompressionFailed);
}
