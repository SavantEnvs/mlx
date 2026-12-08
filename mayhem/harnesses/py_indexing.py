"""Decode fuzz bytes into an mx.array index expression and apply it (see fuzz_py_indexing.cpp).

Index kinds: ints, slices with wide/negative bounds and steps, None, Ellipsis, lists of ints and
int mx.arrays, alone or in a tuple, used with __getitem__, __setitem__ and .at[...].add/.multiply.

MLX does no bounds checking on integer and array indices ("Indexing does not perform bounds
checking. Indexing out of bounds is undefined behavior.", docs/src/usage/indexing.rst), so, like a
well-behaved caller, ints are kept in [-m, m) and array/list entries in [0, m), where m is the
smallest axis of the source array; no int or array index is made when m == 0. Slice bounds are left
unconstrained: python/src/indexing.cpp clamps them itself (fix 9c3d3557).
"""

import mlx.core as mx

mx.set_default_device(mx.cpu)

DTYPES = (mx.int32, mx.float32, mx.int8, mx.uint16, mx.bool_, mx.float16, mx.int64)
EXPECTED = (ValueError, IndexError, TypeError, RuntimeError, OverflowError)


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def u8(self):
        if self.pos >= len(self.data):
            return 0
        self.pos += 1
        return self.data[self.pos - 1]

    def s8(self, lo, hi):
        return lo + self.u8() % (hi - lo + 1)


def slice_bound(r):
    k = r.u8() % 6
    if k == 0:
        return None
    if k == 1:
        return ((r.u8() << 8) | r.u8()) - 32768  # wide bounds, clamped by indexing.cpp
    return r.s8(-12, 12)


def index_item(r, m):
    k = r.u8() % 8
    if k in (0, 1) and m > 0:
        return r.s8(-m, m - 1)
    if k == 2:
        step = r.u8() % 7
        step = None if step == 0 else step - 4  # -3..2, 0 included (upstream raises)
        return slice(slice_bound(r), slice_bound(r), step)
    if k == 3:
        return None
    if k == 4:
        return Ellipsis
    if k == 5 and m > 0:
        n = r.u8() % 4
        return [r.u8() % m for _ in range(n)]
    if k == 6 and m > 0:
        rows, cols = 1 + r.u8() % 3, 1 + r.u8() % 3
        vals = [r.u8() % m for _ in range(rows * cols)]
        arr = mx.array(vals, dtype=mx.int32)
        return arr.reshape(rows, cols) if r.u8() & 1 else arr
    return slice(None)


def fuzz(data):
    r = Reader(data)
    ndim = r.u8() % 5
    shape = [r.u8() % 5 for _ in range(ndim)]
    n = 1
    for d in shape:
        n *= d
    dtype = DTYPES[r.u8() % len(DTYPES)]
    a = mx.arange(n, dtype=mx.int32).reshape(shape).astype(dtype)
    m = min(shape) if shape else 0

    nidx = r.u8() % 6
    items = [index_item(r, m) for _ in range(max(nidx, 1))]
    idx = items[0] if nidx == 0 else tuple(items)

    op = r.u8() % 5
    try:
        if op == 0:
            mx.eval(a[idx])
        elif op == 1:
            a[idx] = r.s8(-4, 4)
            mx.eval(a)
        elif op == 2:
            v = a[idx]
            a[idx] = v + 1
            mx.eval(a)
        elif op == 3:
            mx.eval(a.at[idx].add(r.s8(-4, 4)))
        else:
            mx.eval(a.at[idx].multiply(mx.array([2, 3], dtype=dtype)))
    except EXPECTED:
        pass
