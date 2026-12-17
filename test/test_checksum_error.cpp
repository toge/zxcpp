#include "catch2/catch_all.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "zxcpp.hpp"

using namespace zxcpp;

namespace {

// チェックサム付きフレームの digest フィールドを1バイト壊し、チェックサム不一致を作る
auto corrupt_digest(std::vector<std::uint8_t> frame) -> std::vector<std::uint8_t> {
  zxc_frame_info_t info{};
  REQUIRE(zxc_get_frame_info(frame.data(), frame.size(), &info, sizeof(info)) == ZXC_OK);
  REQUIRE(info.has_checksum == 1);

  auto digest = std::array<std::uint8_t, 8>{};
  std::memcpy(digest.data(), &info.digest, digest.size());

  auto const it = std::search(frame.rbegin(), frame.rend(), digest.rbegin(), digest.rend());
  REQUIRE(it != frame.rend());
  *it ^= 0xFF;
  return frame;
}

auto sample_data() -> std::string {
  auto data = std::string{};
  for (int i = 0; i < 300; ++i) {
    data += "Quick brown fox jumps over the lazy dog. ";
  }
  return data;
}

}  // namespace

TEST_CASE("checksum mismatch is reported as ChecksumMismatch") {
  auto const data = sample_data();
  auto const src  = std::span{reinterpret_cast<std::uint8_t const*>(data.data()), data.size()};

  auto const compressed = zxcpp::compress(src, 3, true);
  REQUIRE(compressed.has_value());

  SECTION("decompress (one-shot)") {
    auto const res = zxcpp::decompress(corrupt_digest(compressed.value()), true);
    REQUIRE_FALSE(res.has_value());
    REQUIRE(res.error() == Error::ChecksumMismatch);
  }

  SECTION("decompress_into") {
    auto const broken = corrupt_digest(compressed.value());
    auto       dst    = std::vector<std::uint8_t>(src.size());
    auto const res    = zxcpp::decompress_into(broken, dst, true);
    REQUIRE_FALSE(res.has_value());
    REQUIRE(res.error() == Error::ChecksumMismatch);
  }

  SECTION("StreamDecompressor") {
    auto const broken = corrupt_digest(compressed.value());

    auto decompressor = StreamDecompressor{StreamDecompressor::Options{.checksum = true}};
    auto dbuf         = std::array<std::uint8_t, 256>{};
    auto pos          = std::size_t{0};
    auto error        = std::optional<Error>{};
    while (pos < broken.size() && !error.has_value()) {
      auto const chunk = std::min<std::size_t>(29, broken.size() - pos);
      auto const res   = decompressor.update(std::span{broken.data() + pos, chunk}, dbuf);
      if (res.has_value()) {
        pos += res->input_consumed;
      } else {
        error = res.error();
      }
    }
    REQUIRE(error.has_value());
    REQUIRE(*error == Error::ChecksumMismatch);
  }
}
