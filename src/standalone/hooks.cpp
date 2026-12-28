#include "hooks.hpp"

#include <windows.h>

#include "host.hpp"

namespace p4fm::win {
namespace {
constexpr int kD3D9_CreateDevice = 16;
constexpr int kD3D9Ex_CreateDeviceEx = 20;
constexpr int kDev_Reset = 16;
constexpr int kDev_Present = 17;
constexpr int kDevEx_PresentEx = 121;
constexpr int kDevEx_ResetEx = 132;
constexpr int kSwap_Present = 3;

using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
                                                   D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
using CreateDeviceEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD,
                                                     D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*,
                                                     IDirect3DDevice9Ex**);
using Reset_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using PresentEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND,
                                                const RGNDATA*, DWORD);
using ResetEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*);
using SwapPresent_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND,
                                                  const RGNDATA*, DWORD);

CreateDevice_t oCreateDevice = nullptr;
CreateDeviceEx_t oCreateDeviceEx = nullptr;
Reset_t oReset = nullptr;
Present_t oPresent = nullptr;
PresentEx_t oPresentEx = nullptr;
ResetEx_t oResetEx = nullptr;
SwapPresent_t oSwapPresent = nullptr;

thread_local int t_inPresent = 0;

template <typename T>
bool patchVtable(void* obj, int index, T hook, T* orig) {
    void** vt = *reinterpret_cast<void***>(obj);
    if (!vt || vt[index] == reinterpret_cast<void*>(hook)) return false;
    if (*orig != nullptr) return false;
    DWORD old = 0;
    if (!VirtualProtect(&vt[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *orig = reinterpret_cast<T>(vt[index]);
    vt[index] = reinterpret_cast<void*>(hook);
    VirtualProtect(&vt[index], sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), &vt[index], sizeof(void*));
    return true;
}

HRESULT STDMETHODCALLTYPE hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    Host::instance().onDeviceLost();
    const HRESULT hr = oReset(dev, pp);
    if (SUCCEEDED(hr)) Host::instance().onDeviceReset(dev);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkResetEx(IDirect3DDevice9Ex* dev, D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* fm) {
    Host::instance().onDeviceLost();
    const HRESULT hr = oResetEx(dev, pp, fm);
    if (SUCCEEDED(hr)) Host::instance().onDeviceReset(dev);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkPresent(IDirect3DDevice9* dev, const RECT* s, const RECT* d, HWND w, const RGNDATA* r) {
    ++t_inPresent;
    Host::instance().onPresent(dev);
    const HRESULT hr = oPresent(dev, s, d, w, r);
    --t_inPresent;
    return hr;
}

HRESULT STDMETHODCALLTYPE hkPresentEx(IDirect3DDevice9Ex* dev, const RECT* s, const RECT* d, HWND w,
                                      const RGNDATA* r, DWORD f) {
    ++t_inPresent;
    Host::instance().onPresent(dev);
    const HRESULT hr = oPresentEx(dev, s, d, w, r, f);
    --t_inPresent;
    return hr;
}

HRESULT STDMETHODCALLTYPE hkSwapPresent(IDirect3DSwapChain9* sc, const RECT* s, const RECT* d, HWND w,
                                        const RGNDATA* r, DWORD f) {
    if (t_inPresent == 0) {
        IDirect3DDevice9* dev = nullptr;
        if (SUCCEEDED(sc->GetDevice(&dev)) && dev) {
            ++t_inPresent;
            Host::instance().onPresent(dev);
            --t_inPresent;
            dev->Release();
        }
    }
    return oSwapPresent(sc, s, d, w, r, f);
}

void hookDevice(IDirect3DDevice9* dev, bool isEx) {
    patchVtable(dev, kDev_Reset, &hkReset, &oReset);
    patchVtable(dev, kDev_Present, &hkPresent, &oPresent);
    if (isEx) {
        patchVtable(dev, kDevEx_PresentEx, &hkPresentEx, &oPresentEx);
        patchVtable(dev, kDevEx_ResetEx, &hkResetEx, &oResetEx);
    }
    IDirect3DSwapChain9* sc = nullptr;
    if (SUCCEEDED(dev->GetSwapChain(0, &sc)) && sc) {
        patchVtable(sc, kSwap_Present, &hkSwapPresent, &oSwapPresent);
        sc->Release();
    }
    Host::instance().onDeviceCreated(dev);
}

HRESULT STDMETHODCALLTYPE hkCreateDevice(IDirect3D9* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f,
                                         D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    const HRESULT hr = oCreateDevice(d3d, a, t, w, f, pp, out);
    if (SUCCEEDED(hr) && out && *out) hookDevice(*out, false);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkCreateDeviceEx(IDirect3D9Ex* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f,
                                           D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* fm,
                                           IDirect3DDevice9Ex** out) {
    const HRESULT hr = oCreateDeviceEx(d3d, a, t, w, f, pp, fm, out);
    if (SUCCEEDED(hr) && out && *out) hookDevice(*out, true);
    return hr;
}

}  // namespace

void hookDirect3D9(IDirect3D9* d3d, bool isEx) {
    patchVtable(d3d, kD3D9_CreateDevice, &hkCreateDevice, &oCreateDevice);
    if (isEx) patchVtable(d3d, kD3D9Ex_CreateDeviceEx, &hkCreateDeviceEx, &oCreateDeviceEx);
}

}  // namespace p4fm::win
