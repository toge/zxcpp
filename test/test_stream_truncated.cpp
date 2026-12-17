#include "catch2/catch_all.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "zxcpp.hpp"

TEST_CASE("StreamDecompressor reports truncated input instead of NeedMoreInput loop") {
  auto const text = std::string(100, 'a');
  auto compressed = zxcpp::compress(text);
  REQUIRE(compressed.has_value());
  compressed->resize(compressed->size() - 1); // フッタを途中で切り詰める

  zxcpp::StreamDecompressor decompressor;
  auto out = std::array<std::uint8_t, 1024>{};
  auto first = decompressor.update(compressed.value(), out);
  REQUIRE(first.has_value());

  auto errored = false;
  for (auto i = 0; i < 8 && !errored; ++i) {
    auto eof = decompressor.update(std::span<std::uint8_t const>{}, out);
    if (!eof) {
      REQUIRE(eof.error() == zxcpp::Error::DecompressionFailed);
      errored = true;
      break;
    }
    REQUIRE(eof->state != zxcpp::StreamState::NeedMoreInput);
  }
  REQUIRE(errored);
}
