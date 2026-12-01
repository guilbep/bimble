/* What GPU a Windows machine offers SDL's GPU API (ticket WINAPP, winapp.yml): the DXGI adapters, whether each one
 * (and WARP, the software adapter) creates a Direct3D 12 device at feature level 11_0 (SDL's minimum), its shader
 * model when it does, and whether a Vulkan loader is installed. Prints one line each; exit 0 when a D3D12 device
 * was made on some adapter, 3 when none was.
 * Build (MSYS2 CLANG64): clang -O1 gpu_probe.c -ldxgi -ld3d12 -lole32 -o gpu_probe.exe */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <stdio.h>

static const char *shader_model(ID3D12Device *d) {
    static const D3D_SHADER_MODEL want[] = {D3D_SHADER_MODEL_6_6, D3D_SHADER_MODEL_6_5, D3D_SHADER_MODEL_6_4,
                                            D3D_SHADER_MODEL_6_3, D3D_SHADER_MODEL_6_2, D3D_SHADER_MODEL_6_1,
                                            D3D_SHADER_MODEL_6_0, D3D_SHADER_MODEL_5_1};
    static const char *const name[] = {"6.6", "6.5", "6.4", "6.3", "6.2", "6.1", "6.0", "5.1"};
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        D3D12_FEATURE_DATA_SHADER_MODEL sm = {want[i]};
        if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(d, D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm))) {
            for (size_t j = 0; j < sizeof want / sizeof *want; j++)
                if (want[j] == sm.HighestShaderModel) return name[j];
        }
    }
    return "unknown";
}

static int try_adapter(IDXGIAdapter1 *a, const char *what) {
    DXGI_ADAPTER_DESC1 d;
    IDXGIAdapter1_GetDesc1(a, &d);
    ID3D12Device *dev = NULL;
    HRESULT hr = D3D12CreateDevice((IUnknown *)a, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&dev);
    printf("%s: %ls (vendor 0x%04x device 0x%04x, %s, video memory %llu MB, shared %llu MB): D3D12 FL 11_0 %s",
           what, d.Description, (unsigned)d.VendorId, (unsigned)d.DeviceId,
           (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? "software" : "hardware",
           (unsigned long long)(d.DedicatedVideoMemory >> 20), (unsigned long long)(d.SharedSystemMemory >> 20),
           SUCCEEDED(hr) ? "yes" : "no");
    if (SUCCEEDED(hr)) {
        printf(", shader model %s", shader_model(dev));
        D3D12_FEATURE_DATA_D3D12_OPTIONS o = {0};
        if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o)))
            printf(", resource binding tier %d", (int)o.ResourceBindingTier);
        ID3D12Device_Release(dev);
    } else printf(" (hr 0x%08lx)", (unsigned long)hr);
    printf("\n");
    return SUCCEEDED(hr);
}

int main(void) {
    IDXGIFactory4 *f = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&f))) {
        printf("gpu probe: no DXGI 1.4 factory\n");
        return 3;
    }
    int any = 0;
    IDXGIAdapter1 *a = NULL;
    for (UINT i = 0; IDXGIFactory4_EnumAdapters1(f, i, &a) != DXGI_ERROR_NOT_FOUND; i++) {
        char what[32];
        snprintf(what, sizeof what, "adapter %u", i);
        any |= try_adapter(a, what);
        IDXGIAdapter1_Release(a);
    }
    if (SUCCEEDED(IDXGIFactory4_EnumWarpAdapter(f, &IID_IDXGIAdapter1, (void **)&a))) {
        any |= try_adapter(a, "WARP");
        IDXGIAdapter1_Release(a);
    } else printf("WARP: not available\n");
    IDXGIFactory4_Release(f);
    HMODULE vk = LoadLibraryA("vulkan-1.dll");
    printf("Vulkan loader (vulkan-1.dll): %s\n", vk ? "present" : "absent");
    printf("gpu probe: %s\n", any ? "a D3D12 device can be made" : "no D3D12 device");
    return any ? 0 : 3;
}
