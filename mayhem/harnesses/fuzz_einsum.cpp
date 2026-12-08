// einsum: mlx::core::einsum_path / einsum (mlx/einsum.cpp) — subscript parser, ellipsis
// expansion, contraction path search, then transpose/reshape/matmul/sum on the CPU backend.
// Input layout: 1 byte operand count (1-3), per operand 1 byte rank + 1 byte per dim (0-4),
// then the rest is the subscripts string.
#include <fuzzer/FuzzedDataProvider.h>

#include "fuzz_common.h"
namespace mx = mlx::core;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  mx::set_default_device(mx::Device::cpu);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  FuzzedDataProvider fdp(data, size);
  int nops = fdp.ConsumeIntegralInRange<int>(1, 3);
  std::vector<mx::array> ops;
  for (int i = 0; i < nops; i++) {
    int rank = fdp.ConsumeIntegralInRange<int>(0, 5);
    mx::Shape shape;
    for (int d = 0; d < rank; d++) shape.push_back(fdp.ConsumeIntegralInRange<int>(0, 4));
    ops.push_back(mx::ones(shape, mx::float32));
  }
  std::string subs = fdp.ConsumeRemainingBytesAsString();
  try {
    auto path = mx::einsum_path(subs, ops);
    (void)path;
    auto r = mx::einsum(subs, ops);
    mx::eval(r);
  } catch (const std::exception&) {
  }
  return 0;
}
