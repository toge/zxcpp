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
  auto dbuf         = std::array<std::uint8_t, 100>{};
  auto restored     = std::vector<std::uint8_t>{};

  auto append = [&](StreamResult const& res) {
    restored.insert(restored.end(), dbuf.begin(),
                    dbuf.begin() + static_cast<std::ptrdiff_t>(res.output_produced));
  };

  // 全入力を小さな出力バッファに流すと、出力満杯で止まる
  auto       remaining = std::span{compressed->data(), compressed->size()};
  auto const first     = decompressor.update(remaining, dbuf);
  REQUIRE(first.has_value());
  REQUIRE(first->state == StreamState::OutputBufferFull);
  REQUIRE(first->output_produced == dbuf.size());
  remaining = remaining.subspan(first->input_consumed);
  append(*first);

  // 入力が残っていても、空入力で zxc 内部の未出力分をドレインできる
  auto const drained = decompressor.update({}, dbuf);
  REQUIRE(drained.has_value());
  REQUIRE(drained->output_produced > 0);
  append(*drained);

  while (true) {
    auto const res = decompressor.update(remaining, dbuf);
    REQUIRE(res.has_value());
    remaining = remaining.subspan(res->input_consumed);
    append(*res);

    if (res->state == StreamState::OutputBufferFull) {
      REQUIRE(res->output_produced == dbuf.size());
    }
    if (res->state == StreamState::Completed) {
      break;
    }
  }

  REQUIRE(std::ranges::equal(src, restored));
}

TEST_CASE("StreamCompressor returns OutputBufferFull only when the output buffer is full") {
  auto const src        = sample_data(12300);
  auto       compressor = StreamCompressor{};
  auto       cbuf       = std::array<std::uint8_t, 256>{};
  auto       compressed = std::vector<std::uint8_t>{};

  auto output_buffer_full_hit = false;
  auto check                  = [&](StreamResult const& res) {
    compressed.insert(compressed.end(), cbuf.begin(),
                      cbuf.begin() + static_cast<std::ptrdiff_t>(res.output_produced));
    if (res.state == StreamState::OutputBufferFull) {
      REQUIRE(res.output_produced == cbuf.size());
      output_buffer_full_hit = true;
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

  // finish 前でも、空入力で内部の未出力分をドレインできる
  SECTION("empty input drains pending output before finish") {
    auto       c   = StreamCompressor{};
    auto       buf = std::array<std::uint8_t, 256>{};
    auto const first = c.update(std::span{src.data(), 4096}, buf);
    REQUIRE(first.has_value());
    REQUIRE(first->state == StreamState::OutputBufferFull);
    REQUIRE(first->output_produced == buf.size());

    auto produced = std::size_t{0};
    while (true) {
      auto const res = c.update({}, buf);
      REQUIRE(res.has_value());
      REQUIRE(res->input_consumed == 0);
      produced += res->output_produced;
      if (res->state != StreamState::OutputBufferFull) {
        break;
      }
    }
    REQUIRE(produced > 0);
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

  REQUIRE(output_buffer_full_hit);

  auto const restored = zxcpp::decompress(compressed);
  REQUIRE(restored.has_value());
  REQUIRE(std::ranges::equal(src, restored.value()));
}
