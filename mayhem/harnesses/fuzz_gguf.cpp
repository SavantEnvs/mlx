// GGUF loader: mlx::core::load_gguf(path) (mlx/io/gguf.cpp, gguf_quants.cpp, gguflib.c) —
// key/value metadata walk, tensor headers, Q4_0/Q4_1/Q8_0 unpacking. The API takes only a path
// (gguflib mmaps it), so the input is written to a temp file.
#include "fuzz_common.h"
namespace mx = mlx::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  fuzzh::TempFile f(data, size, ".gguf");
  try {
    auto [arrays, meta] = mx::load_gguf(f.path(), mx::Device::cpu);
    std::vector<mx::array> outs;
    for (auto& [k, v] : arrays) outs.push_back(v);
    for (auto& [k, v] : meta)
      if (auto* a = std::get_if<mx::array>(&v)) outs.push_back(*a);
    mx::eval(outs);
  } catch (const std::exception&) {
  }
  return 0;
}
