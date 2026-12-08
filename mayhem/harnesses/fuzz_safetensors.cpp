// safetensors loader: mlx::core::load_safetensors(std::shared_ptr<io::Reader>)
// (mlx/io/safetensors.cpp) — header length, JSON header, dtype/shape/data_offsets, Load reads.
#include "fuzz_common.h"
namespace mx = mlx::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  try {
    auto [arrays, meta] = mx::load_safetensors(
        std::make_shared<fuzzh::MemReader>(data, size), mx::Device::cpu);
    std::vector<mx::array> outs;
    for (auto& [k, v] : arrays) outs.push_back(v);
    mx::eval(outs);
  } catch (const std::exception&) {
  }
  return 0;
}
