#define _CRT_SECURE_NO_WARNINGS
#include "ExportInternal.h"

#include <DirectXTex.h>
#include <wincodec.h>
#pragma comment(lib, "DirectXTex.lib")
#pragma comment(lib, "ole32.lib")

namespace {
// WIC (DirectX::SaveToWICFile) は COM 初期化を前提とするため、未初期化のホストでも動くよう
// 初回呼び出し時にこのスレッドで COM を初期化する。DirectXTex は WIC ファクトリをキャッシュ
// するため、プロセス終了まで CoUninitialize はしない。
void EnsureComInitialized()
{
    static thread_local bool s_initialized = false;
    if (s_initialized) return;
    if (SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) s_initialized = true;
}
}

bool SaveTextureToPNG(const char* path, const CPUTextureData& tex)
{
    if (tex.format == CPUTextureFormat::None || tex.pixels.empty()) return true;
    if (path == NULL || *path == '\0') return false;
    EnsureComInitialized();

    DirectX::Image img = {};
    img.width  = (size_t)tex.width;
    img.height = (size_t)tex.height;
    img.rowPitch  = (size_t)tex.pitch;
    img.slicePitch = tex.pixels.size();
    img.pixels = const_cast<uint8_t*>(tex.pixels.data());
    img.format = (tex.format == CPUTextureFormat::BC1) ? DXGI_FORMAT_BC1_UNORM
               : (tex.format == CPUTextureFormat::BC2) ? DXGI_FORMAT_BC2_UNORM
               : DXGI_FORMAT_B8G8R8A8_UNORM;

    DirectX::ScratchImage converted;
    if (tex.format == CPUTextureFormat::BC1 || tex.format == CPUTextureFormat::BC2) {
        if (FAILED(DirectX::Decompress(img, DXGI_FORMAT_R8G8B8A8_UNORM, converted))) return false;
        img = *converted.GetImage(0, 0, 0);
    } else {
        // BGRA8 → RGBA8 変換
        if (FAILED(converted.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, (size_t)tex.width, (size_t)tex.height, 1, 1))) return false;
        const DirectX::Image* dst = converted.GetImage(0, 0, 0);
        if (!dst) return false;
        for (int y = 0; y < tex.height; ++y) {
            const uint8_t* s = tex.pixels.data() + (size_t)y * tex.pitch;
            uint8_t* d = dst->pixels + (size_t)y * dst->rowPitch;
            for (int x = 0; x < tex.width; ++x) {
                d[x*4+0] = s[x*4+2];
                d[x*4+1] = s[x*4+1];
                d[x*4+2] = s[x*4+0];
                d[x*4+3] = s[x*4+3];
            }
        }
        img = *dst;
    }

    wchar_t wpath[MAX_PATH];
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH) == 0) return false;
    HRESULT hr = DirectX::SaveToWICFile(img, DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, wpath);
    return SUCCEEDED(hr);
}
