// A stand-in for the game, for exercising the real trainer DLL: a window with a D3D12 swap chain that
// presents frames like a game does (one command list per frame on a DIRECT queue).
//   trainer_host <trainer.dll> <seconds> [--late] [--mp-module <KcdMp_client.dll> <after seconds>]
//                [--resize | --resize1] [--unload]
// --unload calls FreeLibrary on the trainer mid-run, as an "ejector" tool would.
// --resize/--resize1 change the size mid-run with ResizeBuffers/ResizeBuffers1, as a display change does.
// --late injects only after the swap chain has been presenting for a second.
// Set KT_APPDATA first, or the trainer writes into the user's own logs.
#include <d3d12.h>
#include <dxgi1_4.h>
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

#define CHECK_HR(expr)                                                                     \
    do {                                                                                   \
        const HRESULT hr_ = (expr);                                                        \
        if (FAILED(hr_)) {                                                                 \
            std::fprintf(stderr, "host: %s failed 0x%08lx\n", #expr, (unsigned long)hr_); \
            return 2;                                                                      \
        }                                                                                  \
    } while (0)

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 1;
    const wchar_t* dll = argv[1];
    const double seconds = _wtof(argv[2]);
    bool late = false;
    int resize = 0;
    bool unload = false;
    const wchar_t* mp_module = nullptr;
    double mp_after = 0;
    for (int i = 3; i < argc; ++i) {
        if (std::wstring(argv[i]) == L"--late") late = true;
        if (std::wstring(argv[i]) == L"--resize") resize = 1;
        if (std::wstring(argv[i]) == L"--resize1") resize = 2;
        if (std::wstring(argv[i]) == L"--unload") unload = true;
        if (std::wstring(argv[i]) == L"--mp-module" && i + 2 < argc) {
            mp_module = argv[i + 1];
            mp_after = _wtof(argv[i + 2]);
            i += 2;
        }
    }
    if (!late && !LoadLibraryW(dll)) return 3;
    if (!late) Sleep(1500);  // the loader injects into a game that is still starting up

    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"kt_trainer_host";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"trainer host", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr, nullptr,
                              wc.hInstance, nullptr);

    ID3D12Device* device = nullptr;
    CHECK_HR(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, reinterpret_cast<void**>(&device)));
    D3D12_COMMAND_QUEUE_DESC qd{};
    ID3D12CommandQueue* queue = nullptr;
    CHECK_HR(device->CreateCommandQueue(&qd, IID_ID3D12CommandQueue, reinterpret_cast<void**>(&queue)));
    IDXGIFactory4* factory = nullptr;
    CHECK_HR(CreateDXGIFactory2(0, IID_IDXGIFactory4, reinterpret_cast<void**>(&factory)));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = 640;
    sd.Height = 480;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1* chain = nullptr;
    CHECK_HR(factory->CreateSwapChainForHwnd(queue, hwnd, &sd, nullptr, nullptr, &chain));

    ID3D12CommandAllocator* alloc = nullptr;
    CHECK_HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator,
                                            reinterpret_cast<void**>(&alloc)));
    ID3D12GraphicsCommandList* list = nullptr;
    CHECK_HR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr,
                                       IID_ID3D12GraphicsCommandList, reinterpret_cast<void**>(&list)));
    CHECK_HR(list->Close());
    ID3D12Fence* fence = nullptr;
    CHECK_HR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, reinterpret_cast<void**>(&fence)));
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 value = 0;

    const ULONGLONG start = GetTickCount64();
    bool injected = !late, mp_loaded = false;
    unsigned long frames = 0;
    for (;;) {
        const double t = (GetTickCount64() - start) / 1000.0;
        if (t >= seconds) break;
        if (!injected && t >= 1.0) {
            if (!LoadLibraryW(dll)) return 3;
            injected = true;
        }
        if (mp_module && !mp_loaded && t >= mp_after) {
            if (!LoadLibraryW(mp_module)) return 4;
            mp_loaded = true;
            std::printf("host: loaded the multiplayer module at %.1f s\n", t);
        }
        if (resize && t >= seconds / 2) {
            // The GPU is idle here (the previous frame's fence was waited for).
            if (resize == 1) {
                CHECK_HR(chain->ResizeBuffers(2, 800, 600, DXGI_FORMAT_R8G8B8A8_UNORM, 0));
            } else {
                IDXGISwapChain3* three = nullptr;
                CHECK_HR(chain->QueryInterface(IID_IDXGISwapChain3, reinterpret_cast<void**>(&three)));
                const UINT masks[] = {1, 1};
                ID3D12CommandQueue* second = nullptr;  // presents and renders on another queue from now on
                CHECK_HR(device->CreateCommandQueue(&qd, IID_ID3D12CommandQueue, reinterpret_cast<void**>(&second)));
                IUnknown* queues[] = {second, second};
                CHECK_HR(three->ResizeBuffers1(2, 800, 600, DXGI_FORMAT_R8G8B8A8_UNORM, 0, masks, queues));
                three->Release();
                queue = second;
            }
            std::printf("host: resized at %.1f s\n", t);
            resize = 0;
        }
        if (unload && t >= seconds / 2) {
            const HMODULE trainer = GetModuleHandleW(dll);
            if (trainer) FreeLibrary(trainer);
            std::printf("host: FreeLibrary at %.1f s, module still loaded: %s\n", t, GetModuleHandleW(dll) ? "yes" : "no");
            std::fflush(stdout);
            unload = false;
        }
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        CHECK_HR(alloc->Reset());
        CHECK_HR(list->Reset(alloc, nullptr));
        CHECK_HR(list->Close());
        ID3D12CommandList* lists[] = {list};
        queue->ExecuteCommandLists(1, lists);
        CHECK_HR(chain->Present(0, 0));
        CHECK_HR(queue->Signal(fence, ++value));
        if (fence->GetCompletedValue() < value) {
            CHECK_HR(fence->SetEventOnCompletion(value, event));
            WaitForSingleObject(event, 2000);
        }
        ++frames;
        Sleep(16);
    }
    const HRESULT removed = device->GetDeviceRemovedReason();
    std::printf("host: %lu frames, device removed reason 0x%08lx\n", frames, (unsigned long)removed);
    std::fflush(stdout);
    // ExitProcess, not a teardown: the trainer keeps references into these objects (as into a game's).
    ExitProcess(removed == S_OK ? 0 : 5);
}
