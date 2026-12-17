#ifndef __ZXCPP_HPP__
#define __ZXCPP_HPP__

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

extern "C" {
#include "zxc_buffer.h"
#include "zxc_error.h"
#include "zxc_opts.h"
#include "zxc_pstream.h"
}

namespace zxcpp {

/**
 * @brief 1バイト単位の連続したメモリ領域を表すコンセプト
 * @tparam T 判定対象の型
 */
template <typename T>
concept ByteRange = std::ranges::contiguous_range<T>
    && std::is_trivially_copyable_v<std::ranges::range_value_t<T>>
    && sizeof(std::ranges::range_value_t<T>) == 1;

static_assert(ByteRange<std::string_view>);
static_assert(ByteRange<std::string>);
static_assert(ByteRange<std::vector<std::uint8_t>>);
static_assert(ByteRange<std::span<std::byte const>>);
static_assert(!ByteRange<std::vector<int>>);
static_assert(!ByteRange<std::vector<std::uint16_t>>);

enum class Error : std::uint8_t { CompressionFailed, DecompressionFailed, InvalidBufferSize, ChecksumMismatch };

/**
 * @brief zxc の展開エラーコードを zxcpp::Error に変換する
 * @param code zxc_error_t の値 (負)
 * @return チェックサム不一致なら ChecksumMismatch、それ以外は DecompressionFailed
 */
[[nodiscard]] inline auto decompress_error(int const code) noexcept -> Error {
  return code == ZXC_ERROR_BAD_CHECKSUM ? Error::ChecksumMismatch : Error::DecompressionFailed;
}

/**
 * @brief 圧縮後の最大サイズを見積もる
 * @param src_size 入力データサイズ
 * @return 圧縮後の最大サイズ (バイト単位)
 */
[[nodiscard]] inline auto compress_bound(std::size_t const src_size) noexcept -> std::size_t {
  return static_cast<std::size_t>(zxc_compress_bound(src_size));
}

/**
 * @brief データを既存のバッファに圧縮する
 * @param src 圧縮する入力データ
 * @param dst 圧縮結果を書き込むバッファ
 * @param level 圧縮レベル (デフォルト: 3)
 * @param checksum チェックサムを有効にするかどうか (デフォルト: false)
 * @return 書き込まれたデータのサイズ、またはエラー
 */
[[nodiscard]] inline auto compress_into(
    std::span<std::uint8_t const> const src,
    std::span<std::uint8_t> const dst,
    int const level = 3,
    bool const checksum = false) noexcept -> std::expected<std::size_t, Error> {
  if (dst.size() < compress_bound(src.size())) {
    return std::unexpected(Error::InvalidBufferSize);
  }

  auto* const cctx = zxc_create_cctx();
  if (cctx == nullptr) {
    return std::unexpected(Error::CompressionFailed);
  }
  if (zxc_cctx_set_param(cctx, ZXC_C_LEVEL, level) != ZXC_OK ||
      zxc_cctx_set_param(cctx, ZXC_C_CHECKSUM, checksum ? 1 : 0) != ZXC_OK) {
    zxc_free_cctx(cctx);
    return std::unexpected(Error::CompressionFailed);
  }

  auto const result = zxc_compress_cctx(cctx, src.data(), src.size(), dst.data(), dst.size());
  zxc_free_cctx(cctx);
  if (result < 0) {
    return std::unexpected(Error::CompressionFailed);
  }

  return static_cast<std::size_t>(result);
}

/**
 * @brief データを既存のバッファに展開する
 * @param src 展開する入力データ
 * @param dst 展開結果を書き込むバッファ
 * @param checksum チェックサムを検証するかどうか (デフォルト: false)
 * @return 展開されたデータのサイズ、またはエラー
 */
[[nodiscard]] inline auto decompress_into(
    std::span<std::uint8_t const> const src,
    std::span<std::uint8_t> const dst,
    bool const checksum = false) noexcept -> std::expected<std::size_t, Error> {
  auto const original_size = zxc_get_decompressed_size(src.data(), src.size());
  if (dst.size() < original_size) {
    return std::unexpected(Error::InvalidBufferSize);
  }

  auto* const dctx = zxc_create_dctx();
  if (dctx == nullptr) {
    return std::unexpected(Error::DecompressionFailed);
  }
  if (zxc_dctx_set_param(dctx, ZXC_D_CHECKSUM, checksum ? 1 : 0) != ZXC_OK) {
    zxc_free_dctx(dctx);
    return std::unexpected(Error::DecompressionFailed);
  }

  auto const result = zxc_decompress_dctx(dctx, src.data(), src.size(), dst.data(), dst.size());
  zxc_free_dctx(dctx);
  if (result < 0) {
    return std::unexpected(decompress_error(static_cast<int>(result)));
  }

  return static_cast<std::size_t>(result);
}

// 圧縮処理
/**
 * @brief データを圧縮する
 * @tparam R 入力データの型 (ByteRangeを満たすこと)
 * @param src 圧縮する入力データ
 * @param level 圧縮レベル (デフォルト: 3)
 * @param checksum チェックサムを有効にするかどうか (デフォルト: false)
 * @return 圧縮されたデータの vector、またはエラー
 */
template <ByteRange R = std::span<std::uint8_t const>>
[[nodiscard]] inline auto compress(R const& src, int const level = 3, bool const checksum = false)
    -> std::expected<std::vector<std::uint8_t>, Error> {
  auto const src_data = reinterpret_cast<std::uint8_t const*>(std::ranges::data(src));
  auto const src_size = std::ranges::size(src);
  auto       dst      = std::vector<std::uint8_t>(compress_bound(src_size));

  auto const res = compress_into({src_data, src_size}, dst, level, checksum);
  if (!res) {
    return std::unexpected(res.error());
  }

  dst.resize(res.value());
  return dst;
}

// 展開処理
/**
 * @brief データを展開する
 * @tparam R 入力データの型 (ByteRangeを満たすこと)
 * @param src 展開する入力データ
 * @param checksum チェックサムを検証するかどうか (デフォルト: false)
 * @return 展開されたデータの vector、またはエラー
 */
template <ByteRange R = std::span<std::uint8_t const>>
[[nodiscard]] inline auto decompress(R const& src, bool const checksum = false)
    -> std::expected<std::vector<std::uint8_t>, Error> {
  auto const src_data      = reinterpret_cast<std::uint8_t const*>(std::ranges::data(src));
  auto const src_size      = std::ranges::size(src);
  auto const original_size = zxc_get_decompressed_size(src_data, src_size);
  auto       dst           = std::vector<std::uint8_t>(original_size);

  auto const res = decompress_into({src_data, src_size}, dst, checksum);
  if (!res) {
    return std::unexpected(res.error());
  }

  return dst;
}

enum class StreamState : std::uint8_t { Ok, NeedMoreInput, OutputBufferFull, Completed };

struct StreamResult {
  std::size_t input_consumed = 0;
  std::size_t output_produced = 0;
  StreamState state = StreamState::Ok;
};

/**
 * @brief ストリーム圧縮を行うクラス
 * @details zxc の push streaming API (zxc_cstream) を使用して、
 *          入力データをチャンク単位で圧縮します。
 */
class StreamCompressor {
public:
  /**
   * @brief 圧縮オプション
   */
  struct Options {
    std::size_t chunk_size = static_cast<std::size_t>(4u) * 1024u; ///< チャンクサイズ (ブロックサイズ)
    int level = 3;                                                 ///< 圧縮レベル (1-7)
    bool checksum = false;                                         ///< チェックサムを有効にするかどうか
  };

  /**
   * @brief デフォルト設定でコンプレッサを構築する
   */
  StreamCompressor()
      : StreamCompressor(Options{}) {}

  /**
   * @brief 指定されたオプションでコンプレッサを構築する
   * @param options 圧縮オプション
   */
  explicit StreamCompressor(Options const& options)
      : chunk_size_{options.chunk_size}, level_{options.level}, checksum_{options.checksum} {
    auto* const cfg = zxc_create_cctx();
    if (cfg == nullptr) {
      return;
    }
    if (zxc_cctx_set_param(cfg, ZXC_C_LEVEL, level_) != ZXC_OK ||
        zxc_cctx_set_param(cfg, ZXC_C_BLOCK_SIZE, static_cast<std::int64_t>(chunk_size_)) != ZXC_OK ||
        zxc_cctx_set_param(cfg, ZXC_C_CHECKSUM, checksum_ ? 1 : 0) != ZXC_OK) {
      zxc_free_cctx(cfg);
      return;
    }
    cs_ = zxc_cstream_create(cfg);
    zxc_free_cctx(cfg);
  }

  StreamCompressor(StreamCompressor const&) = delete;
  auto operator=(StreamCompressor const&) -> StreamCompressor& = delete;

  StreamCompressor(StreamCompressor&& other) noexcept
      : chunk_size_{other.chunk_size_},
        level_{other.level_},
        checksum_{other.checksum_},
        finishing_{other.finishing_},
        completed_{other.completed_},
        pending_output_{std::move(other.pending_output_)},
        pending_output_offset_{other.pending_output_offset_},
        cs_{other.cs_} {
    other.cs_ = nullptr;
  }

  auto operator=(StreamCompressor&& other) noexcept -> StreamCompressor& {
    if (this == &other) {
      return *this;
    }
    zxc_cstream_free(cs_);
    chunk_size_             = other.chunk_size_;
    level_                  = other.level_;
    checksum_               = other.checksum_;
    finishing_              = other.finishing_;
    completed_              = other.completed_;
    pending_output_         = std::move(other.pending_output_);
    pending_output_offset_  = other.pending_output_offset_;
    cs_                     = other.cs_;
    other.cs_               = nullptr;
    return *this;
  }

  ~StreamCompressor() {
    zxc_cstream_free(cs_);
  }

  /**
   * @brief データを追加して圧縮処理を継続する
   * @tparam R 入力データの型 (ByteRangeを満たすこと)
   * @param input 圧縮する入力データ
   * @param output 圧縮結果を書き込むバッファ
   * @return 処理結果 (消費した入力サイズ、生成した出力サイズ、状態)、またはエラー
   */
  template <ByteRange R = std::span<std::uint8_t const>>
  [[nodiscard]] auto update(R const& input, std::span<std::uint8_t> const output)
      -> std::expected<StreamResult, Error> {
    if (cs_ == nullptr) {
      return std::unexpected(Error::CompressionFailed);
    }
    if (completed_) {
      return StreamResult{0, 0, StreamState::Completed};
    }

    auto const input_size = std::ranges::size(input);
    auto const input_data = reinterpret_cast<std::uint8_t const*>(std::ranges::data(input));

    if (finishing_ && input_size > 0) {
      return std::unexpected(Error::CompressionFailed);
    }

    // pending がある場合は drain する
    auto drained = std::size_t{0};
    if (!pending_output_.empty()) {
      drained = drain_pending(output);
      if (drained == output.size()) {
        return StreamResult{0, drained, StreamState::OutputBufferFull};
      }
    }

    // 出力バッファに余裕があれば新しい入力を処理
    auto consumed = std::size_t{0};
    if (input_size > 0) {
      auto out_sub = output.subspan(drained);
      auto in = zxc_inbuf_t{input_data, input_size, 0};
      auto out = zxc_outbuf_t{out_sub.data(), out_sub.size(), 0};

      auto const result = zxc_cstream_compress(cs_, &out, &in);
      if (result < 0) {
        return std::unexpected(Error::CompressionFailed);
      }

      consumed = in.pos;

      if (result > 0) {
        // 出力バッファが满了、新しいデータを pending に保存
        // caller には drain した分だけ返す (新しいデータは次回の drain で返す)
        pending_output_.assign(out_sub.data(), out_sub.data() + out.pos);
        pending_output_offset_ = 0;
        return StreamResult{consumed, drained, StreamState::OutputBufferFull};
      }

      return StreamResult{consumed, drained + out.pos, StreamState::Ok};
    }

    if (finishing_ && !completed_) {
      auto out_sub = output.subspan(drained);
      auto out = zxc_outbuf_t{out_sub.data(), out_sub.size(), 0};

      auto const result = zxc_cstream_end(cs_, &out);
      if (result < 0) {
        return std::unexpected(Error::CompressionFailed);
      }

      if (result > 0) {
        pending_output_.assign(out_sub.data(), out_sub.data() + out.pos);
        pending_output_offset_ = 0;
        return StreamResult{0, drained, StreamState::OutputBufferFull};
      }

      completed_ = true;
      auto const total = drained + out.pos;
      if (total > 0) {
        return StreamResult{0, total, StreamState::Ok};
      }
      return StreamResult{0, 0, StreamState::Completed};
    }

    if (drained > 0) {
      return StreamResult{0, drained, StreamState::Ok};
    }

    if (finishing_) {
      completed_ = true;
      return StreamResult{0, 0, StreamState::Completed};
    }

    return StreamResult{0, 0, StreamState::NeedMoreInput};
  }

  /**
   * @brief 圧縮ストリームを終了させる
   * @details 以降の update() で残りのデータが書き出され、最終的に Completed 状態になります。
   */
  auto finish() noexcept -> void { finishing_ = true; }

  /**
   * @brief 全てのデータの圧縮と出力が完了したかを確認する
   * @return 完了している場合は true
   */
  [[nodiscard]] auto is_completed() const noexcept -> bool { return completed_; }

private:
  auto drain_pending(std::span<std::uint8_t> const out) noexcept -> std::size_t {
    auto const available = pending_output_.size() - pending_output_offset_;
    auto const writable = std::min(available, out.size());
    if (writable != 0) {
      std::copy_n(pending_output_.data() + static_cast<std::ptrdiff_t>(pending_output_offset_), writable, out.data());
      pending_output_offset_ += writable;
    }

    if (pending_output_offset_ == pending_output_.size()) {
      pending_output_.clear();
      pending_output_offset_ = 0;
    }

    return writable;
  }

  std::size_t chunk_size_ = 4u * 1024u;
  int level_ = 3;
  bool checksum_ = false;

  bool finishing_ = false;
  bool completed_ = false;

  std::vector<std::uint8_t> pending_output_{};
  std::size_t pending_output_offset_ = 0;

  zxc_cstream* cs_ = nullptr;
};

/**
 * @brief ストリーム展開を行うクラス
 * @details zxc の push streaming API (zxc_dstream) を使用して、
 *          圧縮データを逐次展開します。
 */
class StreamDecompressor {
public:
  struct Options {
    bool checksum = false;
  };

  StreamDecompressor()
      : StreamDecompressor(Options{}) {}

  explicit StreamDecompressor(Options const& options)
      : checksum_{options.checksum} {
    auto* const cfg = zxc_create_dctx();
    if (cfg == nullptr) {
      return;
    }
    if (zxc_dctx_set_param(cfg, ZXC_D_CHECKSUM, checksum_ ? 1 : 0) != ZXC_OK) {
      zxc_free_dctx(cfg);
      return;
    }
    ds_ = zxc_dstream_create(cfg);
    zxc_free_dctx(cfg);
  }

  StreamDecompressor(StreamDecompressor const&) = delete;
  auto operator=(StreamDecompressor const&) -> StreamDecompressor& = delete;

  StreamDecompressor(StreamDecompressor&& other) noexcept
      : checksum_{other.checksum_},
        completed_{other.completed_},
        pending_output_{std::move(other.pending_output_)},
        pending_output_offset_{other.pending_output_offset_},
        ds_{other.ds_} {
    other.ds_ = nullptr;
  }

  auto operator=(StreamDecompressor&& other) noexcept -> StreamDecompressor& {
    if (this == &other) {
      return *this;
    }
    zxc_dstream_free(ds_);
    checksum_                = other.checksum_;
    completed_               = other.completed_;
    pending_output_          = std::move(other.pending_output_);
    pending_output_offset_   = other.pending_output_offset_;
    ds_                      = other.ds_;
    other.ds_                = nullptr;
    return *this;
  }

  ~StreamDecompressor() {
    zxc_dstream_free(ds_);
  }

  /**
   * @brief データを追加して展開処理を継続する
   * @tparam R 入力データの型 (ByteRangeを満たすこと)
   * @param input 展開する入力データ
   * @param output 展開結果を書き込むバッファ
   * @return 処理結果 (消費した入力サイズ、生成した出力サイズ、状態)、またはエラー
   */
  template <ByteRange R = std::span<std::uint8_t const>>
  [[nodiscard]] auto update(R const& input, std::span<std::uint8_t> const output)
      -> std::expected<StreamResult, Error> {
    if (ds_ == nullptr) {
      return std::unexpected(Error::DecompressionFailed);
    }

    auto const input_size = std::ranges::size(input);
    auto const input_data = reinterpret_cast<std::uint8_t const*>(std::ranges::data(input));

    if (completed_ && input_size > 0) {
      return std::unexpected(Error::DecompressionFailed);
    }

    if (completed_) {
      return StreamResult{0, 0, StreamState::Completed};
    }

    // pending がある場合は drain する
    auto drained = std::size_t{0};
    if (!pending_output_.empty()) {
      drained = drain_pending(output);
      if (drained == output.size()) {
        return StreamResult{0, drained, StreamState::OutputBufferFull};
      }
    }

    // 出力バッファに余裕があれば新しい入力を処理
    auto consumed = std::size_t{0};
    if (input_size > 0) {
      auto out_sub = output.subspan(drained);
      auto in = zxc_inbuf_t{input_data, input_size, 0};
      auto out = zxc_outbuf_t{out_sub.data(), out_sub.size(), 0};

      auto const result = zxc_dstream_decompress(ds_, &out, &in);
      if (result < 0) {
        return std::unexpected(decompress_error(static_cast<int>(result)));
      }

      consumed = in.pos;

      if (zxc_dstream_finished(ds_)) {
        completed_ = true;
        return StreamResult{consumed, drained + out.pos, StreamState::Completed};
      }

      if (result > 0) {
        pending_output_.assign(out_sub.data(), out_sub.data() + out.pos);
        pending_output_offset_ = 0;
        return StreamResult{consumed, drained, StreamState::OutputBufferFull};
      }

      if (consumed > 0 || out.pos > 0 || drained > 0) {
        return StreamResult{consumed, drained + out.pos, StreamState::Ok};
      }

      return StreamResult{0, 0, StreamState::NeedMoreInput};
    }

    if (drained > 0) {
      return StreamResult{0, drained, StreamState::Ok};
    }

    // 入力なしで進展がないのに完了していない = 切り詰め
    return std::unexpected(Error::DecompressionFailed);
  }

  /**
   * @brief 全てのデータの展開が完了したかを確認する
   * @return 完了している場合は true
   */
  [[nodiscard]] auto is_completed() const noexcept -> bool { return completed_; }

private:
  auto drain_pending(std::span<std::uint8_t> const out) noexcept -> std::size_t {
    auto const available = pending_output_.size() - pending_output_offset_;
    auto const writable = std::min(available, out.size());
    if (writable != 0) {
      std::copy_n(pending_output_.data() + static_cast<std::ptrdiff_t>(pending_output_offset_), writable, out.data());
      pending_output_offset_ += writable;
    }

    if (pending_output_offset_ == pending_output_.size()) {
      pending_output_.clear();
      pending_output_offset_ = 0;
    }

    return writable;
  }

  bool checksum_ = false;
  bool completed_ = false;

  std::vector<std::uint8_t> pending_output_{};
  std::size_t pending_output_offset_ = 0;

  zxc_dstream* ds_ = nullptr;
};

}  // namespace zxcpp

#endif  // __ZXCPP_HPP__
