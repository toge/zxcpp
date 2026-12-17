#include "catch2/catch_all.hpp"

#include <cstdint>
#include <vector>

#include "zxarc.hpp"

TEST_CASE("arc mutate: add and remove preserve compression options") {
  auto const opt = zxarc::Options{.level = 7, .checksum = false, .block_size = 4096};
  auto arc = zxarc::create({{.name = "a.txt", .data = {'a'}}}, opt);
  REQUIRE(arc.has_value());

  auto original_footer = zxarc::detail::parse_footer(arc.value());
  REQUIRE(original_footer.has_value());
  REQUIRE((original_footer->flags & 1u) == 0u);
  REQUIRE(((original_footer->flags >> 1) & 0x7u) == 7u);
  REQUIRE(((original_footer->flags >> 4) & 0xFu) == 1u); // 4KB

  auto added = zxarc::add(arc.value(), {{.name = "b.txt", .data = {'b'}}});
  REQUIRE(added.has_value());
  auto added_footer = zxarc::detail::parse_footer(added.value());
  REQUIRE(added_footer.has_value());
  REQUIRE(added_footer->flags == original_footer->flags);

  auto removed = zxarc::remove(added.value(), {"a.txt"});
  REQUIRE(removed.has_value());
  auto removed_footer = zxarc::detail::parse_footer(removed.value());
  REQUIRE(removed_footer.has_value());
  REQUIRE(removed_footer->flags == original_footer->flags);

  auto extracted = zxarc::extract(removed.value(), "b.txt");
  REQUIRE(extracted.has_value());
  REQUIRE(extracted.value() == std::vector<std::uint8_t>{'b'});
}

TEST_CASE("arc mutate: explicit compression options override inherited options") {
  auto arc = zxarc::create({{.name = "a.txt", .data = {'a'}}},
                           {.level = 7, .checksum = false, .block_size = 4096});
  REQUIRE(arc.has_value());

  auto added = zxarc::add(arc.value(), {{.name = "b.txt", .data = {'b'}}},
                          zxarc::Options{.level = 1, .checksum = true, .block_size = 0});
  REQUIRE(added.has_value());
  auto footer = zxarc::detail::parse_footer(added.value());
  REQUIRE(footer.has_value());
  REQUIRE((footer->flags & 1u) == 1u);
  REQUIRE(((footer->flags >> 1) & 0x7u) == 1u);
  REQUIRE(((footer->flags >> 4) & 0xFu) == 0u);
}
