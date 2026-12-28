#pragma once
#include <d3d9.h>

namespace p4fm::win {
// Hooks Direct3DCreate9(Ex) -> device creation -> Present/Reset. This is the
// same non-invasive vtable hook used by the Improvement Mod, with no game code
// patching and no mode-dependent overlay window.
void hookDirect3D9(IDirect3D9* d3d, bool isEx);
}  // namespace p4fm::win
