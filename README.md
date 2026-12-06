# So2Dll

Header-only C++ library for loading a Windows DLL from a `.so` running inside a Wine process.

## Usage

```cpp
#include "So2Dll.hpp"

std::string error;
if (!So2Dll::Inject("/path/to/library.dll", error)) {
    // error contains the reason
}
```

`So2Dll::Inject` converts the Linux path to a Wine `Z:\...` path, resolves `LoadLibraryA` inside the current process, and loads the DLL on a Windows thread.

## Notes

- Header-only, no build step.
- No automatic injection; call `Inject` when you want.
- The DLL loads asynchronously.
- Requires an x86-64 Wine process.
