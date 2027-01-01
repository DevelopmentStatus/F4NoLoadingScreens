#include "FrameHold.h"

#include <d3d11.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
    ComPtr<ID3D11Texture2D> g_saved;
    bool                    g_valid = false;

    // References are dropped again before returning, so the game can still resize its swap chain.
    struct Frame
    {
        ComPtr<ID3D11Texture2D>     buffer;
        ComPtr<ID3D11Device>        device;
        ComPtr<ID3D11DeviceContext> context;
        D3D11_TEXTURE2D_DESC        desc{};

        explicit Frame(IDXGISwapChain* swapChain)
        {
            if (!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
                return;
            buffer->GetDesc(&desc);
            buffer->GetDevice(&device);
            device->GetImmediateContext(&context);
        }

        bool FitsSaved() const
        {
            if (!g_saved)
                return false;
            D3D11_TEXTURE2D_DESC saved;
            g_saved->GetDesc(&saved);
            ComPtr<ID3D11Device> owner;
            g_saved->GetDevice(&owner);
            return owner == device && saved.Width == desc.Width && saved.Height == desc.Height && saved.Format == desc.Format &&
                   saved.SampleDesc.Count == desc.SampleDesc.Count && saved.SampleDesc.Quality == desc.SampleDesc.Quality;
        }
    };
}

bool FrameHold::Capture(IDXGISwapChain* swapChain)
{
    const Frame frame(swapChain);
    if (!frame.context)
        return false;
    if (!frame.FitsSaved()) {
        g_valid = false;
        g_saved.Reset();
        D3D11_TEXTURE2D_DESC desc = frame.desc;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = desc.SampleDesc.Count > 1 ? D3D11_BIND_RENDER_TARGET : 0;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        if (FAILED(frame.device->CreateTexture2D(&desc, nullptr, &g_saved)))
            return false;
    }
    frame.context->CopyResource(g_saved.Get(), frame.buffer.Get());
    g_valid = true;
    return true;
}

bool FrameHold::Restore(IDXGISwapChain* swapChain)
{
    if (!g_valid)
        return false;
    const Frame frame(swapChain);
    if (!frame.context || !frame.FitsSaved())
        return false;
    frame.context->CopyResource(frame.buffer.Get(), g_saved.Get());
    return true;
}
