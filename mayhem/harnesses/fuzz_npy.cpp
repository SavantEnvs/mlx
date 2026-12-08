// .npy loader: mlx::core::load(std::shared_ptr<io::Reader>) (mlx/io/load.cpp) — magic/version,
// header dict (descr, fortran_order, shape), dtype mapping, byte swap, then the lazy Load read.
#include "fuzz_common.h"
namespace mx = mlx::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  try {
    auto a = mx::load(std::make_shared<fuzzh::MemReader>(data, size), mx::Device::cpu);
    mx::eval(a);
  } catch (const std::exception&) {
  }
  return 0;
}
