// CPU ops API: builds one or two small arrays from the input (integer and float dtypes, rank 0-3,
// dims 0-6 so empty axes occur), applies a chain of ops chosen by the input, and evaluates on the
// CPU backend. Reaches mlx/ops.cpp shape/axis validation and the CPU kernels in
// mlx/backend/cpu (sort.cpp, scan.cpp, binary ops incl. integer divide/remainder, reduce.cpp,
// indexing.cpp) — the code upstream fix e5e76ddd (integer div-by-zero in sort/scan/binary ops)
// changes.
#include <fuzzer/FuzzedDataProvider.h>

#include "fuzz_common.h"
namespace mx = mlx::core;

static const mx::Dtype kDtypes[] = {mx::int8,   mx::int16,  mx::int32, mx::int64,
                                    mx::uint8,  mx::uint16, mx::uint32, mx::uint64,
                                    mx::bool_,  mx::float32, mx::float16, mx::bfloat16};

static mx::array make_array(FuzzedDataProvider& fdp) {
  int rank = fdp.ConsumeIntegralInRange<int>(0, 3);
  mx::Shape shape;
  size_t n = 1;
  for (int i = 0; i < rank; i++) {
    int d = fdp.ConsumeIntegralInRange<int>(0, 6);
    shape.push_back(d);
    n *= d;
  }
  std::vector<int32_t> vals(n);
  for (auto& v : vals) v = fdp.ConsumeIntegralInRange<int32_t>(-8, 8);
  mx::Dtype dt = fdp.PickValueInArray(kDtypes);
  return mx::astype(mx::array(vals.begin(), shape, mx::int32), dt);
}

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  mx::set_default_device(mx::Device::cpu);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  FuzzedDataProvider fdp(data, size);
  try {
    mx::array a = make_array(fdp);
    mx::array b = make_array(fdp);
    int nops = fdp.ConsumeIntegralInRange<int>(1, 4);
    for (int i = 0; i < nops && fdp.remaining_bytes() > 0; i++) {
      int axis = fdp.ConsumeIntegralInRange<int>(-4, 3);
      int k = fdp.ConsumeIntegralInRange<int>(-3, 6);
      bool f1 = fdp.ConsumeBool(), f2 = fdp.ConsumeBool();
      int op = fdp.ConsumeIntegralInRange<int>(0, 23);
      switch (op) {
        case 0: a = mx::sort(a, axis); break;
        case 1: a = mx::argsort(a, axis); break;
        case 2: a = mx::partition(a, k, axis); break;
        case 3: a = mx::argpartition(a, k, axis); break;
        case 4: a = mx::cumsum(a, axis, f1, f2); break;
        case 5: a = mx::cumprod(a, axis, f1, f2); break;
        case 6: a = mx::cummax(a, axis, f1, f2); break;
        case 7: a = mx::cummin(a, axis, f1, f2); break;
        case 8: a = mx::divide(a, b); break;
        case 9: a = mx::floor_divide(a, b); break;
        case 10: a = mx::remainder(a, b); break;
        case 11: { auto qr = mx::divmod(a, b); a = qr[f1 ? 1 : 0]; break; }
        case 12:
        case 13: {
          // MLX does no bounds checking on gather indices: out-of-range indices are undefined
          // behaviour by contract (docs/src/usage/indexing.rst: "Indexing does not perform bounds
          // checking. Indexing out of bounds is undefined behavior."). A well-behaved caller passes
          // in-range indices, so wrap them into [0, a.shape(axis)) first. An invalid axis is still
          // passed through so ops.cpp's own axis validation runs.
          mx::array idx = mx::astype(b, mx::int32);
          int ax = axis < 0 ? axis + static_cast<int>(a.ndim()) : axis;
          if (ax >= 0 && ax < static_cast<int>(a.ndim())) {
            if (a.shape(ax) == 0) break;  // no valid index exists into an empty axis
            idx = mx::remainder(idx, mx::array(a.shape(ax), mx::int32));
          }
          a = (op == 12) ? mx::take(a, idx, axis) : mx::take_along_axis(a, idx, axis);
          break;
        }
        case 14: a = mx::sum(a, axis, f1); break;
        case 15: a = mx::argmax(a, axis, f1); break;
        case 16: a = mx::max(a, axis, f1); break;
        case 17: a = mx::topk(a, k, axis); break;
        case 18: {
          mx::Shape st, sp, sd;
          for (int d = 0; d < a.ndim(); d++) {
            st.push_back(fdp.ConsumeIntegralInRange<int>(-8, 8));
            sp.push_back(fdp.ConsumeIntegralInRange<int>(-8, 8));
            int s = fdp.ConsumeIntegralInRange<int>(-3, 3);
            sd.push_back(s == 0 ? 1 : s);
          }
          a = mx::slice(a, st, sp, sd);
          break;
        }
        case 19: a = mx::concatenate({a, b}, axis); break;
        case 20: a = mx::multiply(a, b); break;
        case 21: a = mx::power(a, b); break;
        case 22: a = mx::left_shift(a, b); break;
        case 23: a = mx::logsumexp(a, axis, f1); break;
      }
      if (fdp.ConsumeBool()) mx::eval(a);
    }
    mx::eval(a);
  } catch (const std::exception&) {
  }
  return 0;
}
