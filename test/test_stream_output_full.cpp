#include "catch2/catch_all.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "zxcpp.hpp"

using namespace zxcpp;

namespace {
auto sample_data(std::size_t const size) -> std::vector<std::uint8_t> {
  auto data = std::vector<std::uint8_t>(size);
  for (std::size_t i = 0; i < size; ++i) {
    data[i] = static_cast<std::uint8_t>((i * 7 + i / 13) % 251);
  }
  return data;
}
}  // namespace

TEST_CASE("StreamDecompressor returns OutputBufferFull only when the output buffer is full") {
  auto const src        = sample_data(12300);
  auto const compressed = zxcpp::compress(src);
  REQUIRE(compressed.has_value());

  auto decompressor = StreamDecompressor{};
  auto dbuf         = std::array<std::uint8_t, 4096>{};
  auto restored     = std::vector<std::uint8_t>{};

  auto in_pos = std::size_t{0};
  while (true) {
    auto const in  = std::span{compressed->data() + in_pos, compressed->size() - in_pos};
    auto const res = decompressor.update(in, dbuf);
    REQUIRE(res.has_value());
    in_pos += res->input_consumed;
    restored.insert(restored.end(), dbuf.begin(),
                    dbuf.begin() + static_cast<std::ptrdiff_t>(res->output_produced));

    if (res->state == StreamState::OutputBufferFull) {
      REQUIRE(res->output_produced == dbuf.size());
    }
    if (res->state == StreamState::Completed) {
      break;
    }
    REQUIRE(in_pos < compressed->size());
  }

  REQUIRE(std::ranges::equal(src, restored));
}

TEST_CASE("StreamCompressor returns OutputBufferFull only when the output buffer is full") {
  auto const src        = sample_data(12300);
  auto       compressor = StreamCompressor{};
  auto       cbuf       = std::array<std::uint8_t, 4096>{};
  auto       compressed = std::vector<std::uint8_t>{};

  auto check = [&](StreamResult const& res) {
    compressed.insert(compressed.end(), cbuf.begin(),
                      cbuf.begin() + static_cast<std::ptrdiff_t>(res.output_produced));
    if (res.state == StreamState::OutputBufferFull) {
      REQUIRE(res.output_produced == cbuf.size());
    }
  };

  auto pos = std::size_t{0};
  while (pos < src.size()) {
    auto const chunk = std::min<std::size_t>(1000, src.size() - pos);
    auto const res   = compressor.update(std::span{src.data() + pos, chunk}, cbuf);
    REQUIRE(res.has_value());
    pos += res->input_consumed;
    check(*res);
  }

  compressor.finish();
  while (true) {
    auto const res = compressor.update({}, cbuf);
    REQUIRE(res.has_value());
    check(*res);
    if (res->state == StreamState::Completed) {
      break;
    }
  }

  auto const restored = zxcpp::decompress(compressed);
  REQUIRE(restored.has_value());
  REQUIRE(std::ranges::equal(src, restored.value()));
}
