// Python indexing: mx.array.__getitem__ / __setitem__ / .at[...] in the mlx.core extension
// (python/src/indexing.cpp, the code upstream fixes 9c3d3557 and 99e45f71 change). This is a plain
// libFuzzer target that embeds CPython and imports the real nanobind extension, built with the
// sanitizers and SanCov by mayhem/build.sh, so coverage and ASan/UBSan reports come from MLX's own
// binding code. The input is decoded into an index expression by py_indexing.py (fuzz(data)).
//
// State kept across inputs, on purpose: the interpreter and the imported mlx.core module (importing
// per input would cost ~100 ms). fuzz() builds a fresh array per input and touches no globals.
#include <Python.h>

#include <cstdio>
#include <cstdlib>

#ifndef PY_PATHS
#error "build with -DPY_PATHS=\"dir1:dir2:...\""
#endif

static PyObject* g_fuzz = nullptr;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  // Route every Python allocation through malloc so ASan sees it (no pymalloc arenas).
  PyPreConfig pre;
  PyPreConfig_InitIsolatedConfig(&pre);
  pre.allocator = PYMEM_ALLOCATOR_MALLOC;
  PyStatus st = Py_PreInitialize(&pre);
  if (PyStatus_Exception(st)) Py_ExitStatusException(st);

  PyConfig cfg;
  PyConfig_InitIsolatedConfig(&cfg);
  cfg.install_signal_handlers = 0;  // leave SIGSEGV/SIGINT etc. to libFuzzer and the sanitizers
  cfg.site_import = 0;
  cfg.write_bytecode = 0;  // no __pycache__ in the source tree (or the read-only image)
  st = Py_InitializeFromConfig(&cfg);
  PyConfig_Clear(&cfg);
  if (PyStatus_Exception(st)) Py_ExitStatusException(st);

  PyObject* sys_path = PySys_GetObject("path");  // borrowed
  PyObject* paths = PyUnicode_FromString(PY_PATHS);
  PyObject* parts = PyUnicode_Split(paths, PyUnicode_FromString(":"), -1);
  for (Py_ssize_t i = PyList_Size(parts) - 1; i >= 0; i--)
    PyList_Insert(sys_path, 0, PyList_GetItem(parts, i));
  Py_DECREF(parts);
  Py_DECREF(paths);

  PyObject* mod = PyImport_ImportModule("py_indexing");
  if (!mod) {
    PyErr_Print();
    abort();
  }
  g_fuzz = PyObject_GetAttrString(mod, "fuzz");
  if (!g_fuzz) {
    PyErr_Print();
    abort();
  }
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  PyObject* b = PyBytes_FromStringAndSize(reinterpret_cast<const char*>(data), size);
  PyObject* r = PyObject_CallOneArg(g_fuzz, b);
  Py_DECREF(b);
  if (!r) {
    // fuzz() swallows the exceptions MLX documents for bad indices (ValueError, IndexError,
    // TypeError, ...). Anything else (e.g. SystemError from the binding) is a defect.
    PyErr_Print();
    abort();
  }
  Py_DECREF(r);
  return 0;
}
