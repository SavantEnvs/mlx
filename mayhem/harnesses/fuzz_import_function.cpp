// .mlxfn graph deserializer: mlx::core::import_function(path) (mlx/export.cpp) — header,
// deserialize<T> of strings/vectors/shapes/dtypes/arrays, PrimitiveFactory::load of every
// primitive's state, tape rebuild and constants. The API takes only a path.
#include "fuzz_common.h"
namespace mx = mlx::core;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  fuzzh::TempFile f(data, size, ".mlxfn");
  try {
    auto fn = mx::import_function(f.path());
    (void)fn;
  } catch (const std::exception&) {
  }
  return 0;
}
