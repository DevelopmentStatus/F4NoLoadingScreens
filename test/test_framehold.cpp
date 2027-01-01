// Offline check of FrameHold on a software GPU and a hidden window, with the swap chain types a game can use.
#include "FadeCallback.h"
#include "FrameHold.h"

#include <d3d11.h>
#include <wrl/client.h>
#include <cstdio>
#include <initializer_list>

using Microsoft::WRL::ComPtr;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { ++g_failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static ComPtr<ID3D11Device> g_device;
static ComPtr<ID3D11DeviceContext> g_context;

static void Paint(IDXGISwapChain* chain, float r, float g, float b)
{
    ComPtr<ID3D11Texture2D> buffer;
    ComPtr<ID3D11RenderTargetView> view;
    chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    g_device->CreateRenderTargetView(buffer.Get(), nullptr, &view);
    const float color[] = { r, g, b, 1 };
    g_context->ClearRenderTargetView(view.Get(), color);
}

static unsigned Pixel(IDXGISwapChain* chain)  // last pixel, 0xRRGGBB
{
    ComPtr<ID3D11Texture2D> buffer, copy;
    chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    D3D11_TEXTURE2D_DESC desc;
    buffer->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    g_device->CreateTexture2D(&desc, nullptr, &copy);
    g_context->CopyResource(copy.Get(), buffer.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(g_context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return 0xBAD;
    const auto* p = static_cast<const unsigned char*>(map.pData) + (desc.Height - 1) * map.RowPitch + (desc.Width - 1) * 4;
    const unsigned rgb = p[0] << 16 | p[1] << 8 | p[2];
    g_context->Unmap(copy.Get(), 0);
    return rgb;
}

struct Callback : FadeCallback
{
    int runs = 0, destroyed = 0;
    void Destroy(unsigned int) override { ++destroyed; }
    void Run() override { ++runs; }
};

int main()
{
    HWND window = CreateWindowA("STATIC", "", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, nullptr, nullptr);
    for (DXGI_SWAP_EFFECT effect : { DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_FLIP_DISCARD }) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc = { 320, 200, {}, DXGI_FORMAT_R8G8B8A8_UNORM };
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = effect;
        ComPtr<IDXGISwapChain> chain;
        const HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
            &desc, &chain, &g_device, nullptr, &g_context);
        CHECK(SUCCEEDED(hr));
        if (FAILED(hr)) return 1;

        Paint(chain.Get(), 0, 0, 0);
        CHECK(!FrameHold::Restore(chain.Get()));  // nothing saved on this device yet
        CHECK(Pixel(chain.Get()) == 0x000000);

        Paint(chain.Get(), 1, 0, 0);              // the game
        CHECK(FrameHold::Capture(chain.Get()));
        CHECK(Pixel(chain.Get()) == 0xFF0000);    // saving leaves the picture alone
        chain->Present(0, 0);
        for (int i = 0; i < 5; ++i) {             // the loading screen
            Paint(chain.Get(), 0, 0, 0);
            CHECK(FrameHold::Restore(chain.Get()));
            CHECK(Pixel(chain.Get()) == 0xFF0000);
            chain->Present(0, 0);
        }
        Paint(chain.Get(), 0, 1, 0);              // the new place
        CHECK(FrameHold::Capture(chain.Get()));
        chain->Present(0, 0);
        Paint(chain.Get(), 0, 0, 0);
        CHECK(FrameHold::Restore(chain.Get()));
        CHECK(Pixel(chain.Get()) == 0x00FF00);

        g_context->ClearState();
        g_context->Flush();
        CHECK(SUCCEEDED(chain->ResizeBuffers(2, 640, 360, DXGI_FORMAT_UNKNOWN, 0)));  // fails if we kept a reference
        Paint(chain.Get(), 0, 0, 1);
        CHECK(!FrameHold::Restore(chain.Get()));  // the saved frame has the old size
        CHECK(Pixel(chain.Get()) == 0x0000FF);
        CHECK(FrameHold::Capture(chain.Get()));
        Paint(chain.Get(), 0, 0, 0);
        CHECK(FrameHold::Restore(chain.Get()));
        CHECK(Pixel(chain.Get()) == 0x0000FF);
        std::printf("ok frame hold, swap effect %d\n", effect);
        g_context->ClearState();
        g_context->Flush();
    }

    Callback fresh, shared;
    fresh.refs = 0;
    shared.refs = 1;
    RunNow(&fresh);
    RunNow(&shared);
    CHECK(fresh.runs == 1 && fresh.destroyed == 1);
    CHECK(shared.runs == 1 && shared.destroyed == 0 && shared.refs == 1);
    std::puts("ok fade callback runs once and is released like the game does");

    std::puts(g_failed ? "FAILED" : "ALL PASSED");
    return g_failed != 0;
}
