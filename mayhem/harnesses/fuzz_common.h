// Shared helpers for the MLX fuzz harnesses (mayhem/ layer, not upstream code).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

#include "mlx/mlx.h"

namespace fuzzh {

// In-memory implementation of mlx::core::io::Reader (mlx/io/load.h) over one fuzz input, so the
// public load(std::shared_ptr<io::Reader>) / load_safetensors(...) APIs read the bytes directly.
// Reading past the end throws, like a short file would make ParallelFileReader fail.
class MemReader : public mlx::core::io::Reader {
 public:
  MemReader(const uint8_t* d, size_t n) : buf_(d, d + n) {}
  bool is_open() const override { return true; }
  bool good() const override { return good_; }
  size_t tell() override { return pos_; }
  void seek(int64_t off, std::ios_base::seekdir way) override {
    int64_t base = way == std::ios_base::beg ? 0
        : way == std::ios_base::end          ? (int64_t)buf_.size()
                                             : (int64_t)pos_;
    int64_t p = base + off;
    if (p < 0 || p > (int64_t)buf_.size()) {
      good_ = false;
      return;
    }
    pos_ = (size_t)p;
  }
  void read(char* data, size_t n) override {
    read(data, n, pos_);
    pos_ += n;
  }
  void read(char* data, size_t n, size_t offset) override {
    if (offset > buf_.size() || n > buf_.size() - offset) {
      good_ = false;
      throw std::runtime_error("[fuzz MemReader] read past end of input");
    }
    if (n) memcpy(data, buf_.data() + offset, n);
  }
  std::string label() const override { return "fuzz input"; }

 private:
  std::vector<uint8_t> buf_;
  size_t pos_ = 0;
  bool good_ = true;
};

// Path-only APIs (load_gguf mmaps, import_function opens by name): write the input to a private
// temp file under $TMPDIR, removed again before returning.
class TempFile {
 public:
  TempFile(const uint8_t* d, size_t n, const char* suffix) {
    const char* t = getenv("TMPDIR");
    path_ = std::string(t && *t ? t : "/tmp") + "/mlxfuzz-XXXXXX" + suffix;
    std::vector<char> p(path_.begin(), path_.end());
    p.push_back('\0');
    int fd = mkstemps(p.data(), (int)strlen(suffix));
    if (fd < 0) abort();
    path_ = p.data();
    size_t off = 0;
    while (off < n) {
      ssize_t w = write(fd, d + off, n - off);
      if (w <= 0) abort();
      off += (size_t)w;
    }
    close(fd);
  }
  ~TempFile() { unlink(path_.c_str()); }
  const std::string& path() const { return path_; }

 private:
  std::string path_;
};

} // namespace fuzzh
