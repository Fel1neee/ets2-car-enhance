#include "dx11_blur.h"
#include "assets_loader.h"
#include "config.h"
#include "github_updater.h"
#include "telemetry.h"
#include "ui_menu.h"
#include "MinHook.h"

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <mmsystem.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

typedef HRESULT(WINAPI* PresentFn)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(WINAPI* ResizeBuffersFn)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
typedef HRESULT(WINAPI* D3DCompileFn)(
    LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
    LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
typedef BOOL (WINAPI* SetCursorPosFn)(int X, int Y);
typedef BOOL (WINAPI* ClipCursorFn)(const RECT* lpRect);
typedef UINT (WINAPI* GetRawInputDataFn)(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader);

PresentFn         oPresent            = nullptr;
ResizeBuffersFn   oResizeBuffers      = nullptr;
SetCursorPosFn    oSetCursorPos       = nullptr;
ClipCursorFn      oClipCursor         = nullptr;
GetRawInputDataFn oGetRawInputData    = nullptr;

void* g_presentAddr    = nullptr;
void* g_resizeAddr     = nullptr;
void* g_setCursorAddr  = nullptr;
void* g_clipCursorAddr = nullptr;
void* g_rawInputAddr   = nullptr;

CRITICAL_SECTION  g_cs{};
std::atomic<bool> g_csReady{false};
std::atomic<bool> g_stopFlag{false};
std::atomic<bool> g_hooked{false};
HANDLE            g_initThread = nullptr;

ID3D11Device*             g_dev      = nullptr;
ID3D11DeviceContext*      g_ctx      = nullptr;
ID3D11VertexShader*       g_vs       = nullptr;
ID3D11PixelShader*        g_ps       = nullptr;
ID3D11SamplerState*       g_sampler  = nullptr;
ID3D11Buffer*             g_cb       = nullptr;
ID3D11RasterizerState*    g_rs       = nullptr;
ID3D11BlendState*         g_blend    = nullptr;
ID3D11DepthStencilState*  g_dss      = nullptr;

ID3D11Texture2D*          g_copyTex  = nullptr;
ID3D11ShaderResourceView* g_copySRV  = nullptr;
UINT                      g_texW     = 0;
UINT                      g_texH     = 0;
DXGI_FORMAT               g_texFmt   = DXGI_FORMAT_UNKNOWN;

// Cached RTV to avoid CreateRenderTargetView on every Present frame
ID3D11Texture2D*          g_cachedBB  = nullptr;
ID3D11RenderTargetView*   g_cachedRTV = nullptr;

// Win32 / ImGui state
HWND    g_hwnd         = nullptr;
WNDPROC oWndProc       = nullptr;
bool    g_wndIsUnicode = false;
bool    g_imguiInit    = false;

bool    g_prevF6    = false;
bool    g_prevIns   = false;
bool     g_prevF9         = false;
bool     g_prevF10        = false;
uint32_t g_prevWheelBtnSeq = 0;

DWORD   g_prevJoyBtns[4] = {0, 0, 0, 0};
bool    g_joyPrimed[4]   = {false, false, false, false};
ULONGLONG g_lastWinMmPollMs = 0;

struct alignas(16) BlurCB {
    float speedFactor;
    float strength;
    float clearRadius;
    float aspect;
    float vignette;
    int   samples;
    float pad[2];
};

static const char* kVSCode = R"(
struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv  = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

static const char* kPSCode = R"(
Texture2D    sceneTex : register(t0);
SamplerState samp     : register(s0);

cbuffer BlurParams : register(b0) {
    float speedFactor;
    float strength;
    float clearRadius;
    float aspect;
    float vignette;
    int   samples;
    float2 pad;
};

struct PSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn i) : SV_TARGET {
    float2 center = float2(0.5, 0.52);
    float2 dir = i.uv - center;
    float2 adir = float2(dir.x * aspect, dir.y);
    float dist = length(adir);

    float edgeMask = smoothstep(clearRadius, clearRadius + 0.45, dist);
    float blurAmt = strength * speedFactor * edgeMask;

    if (blurAmt < 0.00025) {
        return sceneTex.Sample(samp, i.uv);
    }

    float4 accum = float4(0.0, 0.0, 0.0, 0.0);
    float totalW = 0.0;
    int n = clamp(samples, 4, 16);
    float invN = 1.0 / (float)(n - 1);

    [loop]
    for (int s = 0; s < n; ++s) {
        float t = (float)s * invN;
        float w = 1.0 - 0.55 * t;
        float2 sampleUV = saturate(i.uv - dir * (blurAmt * t));
        accum += sceneTex.Sample(samp, sampleUV) * w;
        totalW += w;
    }

    float4 col = accum / totalW;

    if (vignette > 0.0001) {
        float vig = 1.0 - vignette * speedFactor * edgeMask * edgeMask;
        col.rgb *= vig;
    }
    return col;
}
)";

template <typename T>
void safe_release(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

void release_cached_rtv() {
    safe_release(g_cachedRTV);
    g_cachedBB = nullptr;
}

void release_copy_resources() {
    release_cached_rtv();
    safe_release(g_copySRV);
    safe_release(g_copyTex);
    g_texW = 0;
    g_texH = 0;
    g_texFmt = DXGI_FORMAT_UNKNOWN;
}

void shutdown_imgui() {
    if (g_hwnd && oWndProc) {
        LONG_PTR curProc = g_wndIsUnicode
            ? GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC)
            : GetWindowLongPtrA(g_hwnd, GWLP_WNDPROC);
        if (curProc != 0 && curProc != reinterpret_cast<LONG_PTR>(oWndProc)) {
            if (g_wndIsUnicode) SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oWndProc));
            else                SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oWndProc));
        }
        oWndProc = nullptr;
    }
    if (g_imguiInit) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imguiInit = false;
    }
    g_hwnd = nullptr;
}

void release_all_d3d() {
    plugin_assets::release_all_textures();
    shutdown_imgui();
    release_copy_resources();
    safe_release(g_dss);
    safe_release(g_blend);
    safe_release(g_rs);
    safe_release(g_cb);
    safe_release(g_sampler);
    safe_release(g_ps);
    safe_release(g_vs);
    safe_release(g_ctx);
    safe_release(g_dev);
}

D3DCompileFn load_d3dcompile() {
    HMODULE h = LoadLibraryA("d3dcompiler_47.dll");
    if (!h) h = LoadLibraryA("d3dcompiler_43.dll");
    if (!h) return nullptr;
    return reinterpret_cast<D3DCompileFn>(GetProcAddress(h, "D3DCompile"));
}

BOOL WINAPI hkSetCursorPos(int X, int Y) {
    if (ui_menu::g_ui.menu_open) return TRUE;
    return oSetCursorPos ? oSetCursorPos(X, Y) : FALSE;
}

BOOL WINAPI hkClipCursor(const RECT* lpRect) {
    if (ui_menu::g_ui.menu_open) return oClipCursor ? oClipCursor(nullptr) : TRUE;
    return oClipCursor ? oClipCursor(lpRect) : FALSE;
}

UINT WINAPI hkGetRawInputData(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader) {
    UINT ret = oGetRawInputData ? oGetRawInputData(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader) : 0;
    if (ui_menu::g_ui.menu_open && uiCommand == RID_INPUT && pData != nullptr && ret != static_cast<UINT>(-1) && ret >= sizeof(RAWINPUTHEADER)) {
        auto* raw = reinterpret_cast<RAWINPUT*>(pData);
        if (raw->header.dwType == RIM_TYPEMOUSE) {
            raw->data.mouse.lLastX = 0;
            raw->data.mouse.lLastY = 0;
            raw->data.mouse.usButtonFlags = 0;
            raw->data.mouse.usButtonData  = 0;
        }
    }
    return ret;
}

LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE)) {
        if (ui_menu::g_ui.menu_open) {
            ui_menu::g_ui.menu_open = false;
            ui_menu::g_ui.binding_joy_btn = false;
            g_tel.block_di_keyboard.store(false, std::memory_order_relaxed);
            if (oClipCursor) oClipCursor(nullptr);
            save_config();
        }
        if (g_imguiInit) {
            ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
        }
    } else if (msg == WM_SETFOCUS && g_imguiInit) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
    } else if (g_imguiInit && ui_menu::g_ui.menu_open) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);

        // Allow hotkeys (Insert / Alt+F6) through hotkey poller cleanly, block game mouse & typing keys
        if (msg == WM_SETCURSOR) {
            SetCursor(nullptr);
            return TRUE;
        }
        switch (msg) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
            case WM_MOUSEWHEEL:  case WM_MOUSEHWHEEL:
            case WM_INPUT:
            case WM_CHAR:
                return TRUE;
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_SYSKEYDOWN:
            case WM_SYSKEYUP:
                if (wParam != VK_INSERT && wParam != VK_F6 && wParam != VK_F9 && wParam != VK_F10) {
                    return TRUE;
                }
                break;
        }
    }
    return g_wndIsUnicode
        ? CallWindowProcW(oWndProc, hWnd, msg, wParam, lParam)
        : CallWindowProcA(oWndProc, hWnd, msg, wParam, lParam);
}

void init_imgui(IDXGISwapChain* sc) {
    if (g_imguiInit || !g_dev || !g_ctx) return;

    DXGI_SWAP_CHAIN_DESC desc = {};
    if (FAILED(sc->GetDesc(&desc)) || !desc.OutputWindow) return;

    g_hwnd = desc.OutputWindow;
    g_wndIsUnicode = (IsWindowUnicode(g_hwnd) != FALSE);
    oWndProc = reinterpret_cast<WNDPROC>(
        g_wndIsUnicode
            ? SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc))
            : SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc)));

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    ImGui::StyleColorsDark();
    ui_menu::apply_hydrogen_theme(g_cfg.ui_theme);

    char winDir[MAX_PATH] = {0};
    if (GetWindowsDirectoryA(winDir, MAX_PATH) > 0) {
        char fontPath[MAX_PATH];
        std::snprintf(fontPath, sizeof(fontPath), "%s\\Fonts\\segoeui.ttf", winDir);
        if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
            io.Fonts->AddFontFromFileTTF(fontPath, 16.5f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
        } else {
            std::snprintf(fontPath, sizeof(fontPath), "%s\\Fonts\\arial.ttf", winDir);
            if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
                io.Fonts->AddFontFromFileTTF(fontPath, 16.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
            }
        }
        std::snprintf(fontPath, sizeof(fontPath), "%s\\Fonts\\segoeuib.ttf", winDir);
        if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
            ui_menu::g_ui.font_big_modern = io.Fonts->AddFontFromFileTTF(fontPath, 38.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        }
        std::snprintf(fontPath, sizeof(fontPath), "%s\\Fonts\\bahnschrift.ttf", winDir);
        if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
            ui_menu::g_ui.font_big_bosch = io.Fonts->AddFontFromFileTTF(fontPath, 36.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        }
        std::snprintf(fontPath, sizeof(fontPath), "%s\\Fonts\\consolab.ttf", winDir);
        if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
            ui_menu::g_ui.font_med_bosch = io.Fonts->AddFontFromFileTTF(fontPath, 18.0f, nullptr, io.Fonts->GetGlyphRangesDefault());
        }
    }

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    plugin_assets::load_all_textures(g_dev);
    g_imguiInit = true;
}

bool ensure_copy_tex(const D3D11_TEXTURE2D_DESC& bbDesc) {
    if (g_copyTex && g_copySRV && g_texW == bbDesc.Width && g_texH == bbDesc.Height && g_texFmt == bbDesc.Format) {
        return true;
    }
    safe_release(g_copySRV);
    safe_release(g_copyTex);

    D3D11_TEXTURE2D_DESC td = bbDesc;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.CPUAccessFlags = 0;
    td.MiscFlags = 0;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;

    if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &g_copyTex)) || !g_copyTex) return false;
    if (FAILED(g_dev->CreateShaderResourceView(g_copyTex, nullptr, &g_copySRV)) || !g_copySRV) {
        safe_release(g_copySRV);
        safe_release(g_copyTex);
        return false;
    }
    g_texW = bbDesc.Width;
    g_texH = bbDesc.Height;
    g_texFmt = bbDesc.Format;
    return true;
}

void apply_blur_to_target(ID3D11Texture2D* backbuf, ID3D11RenderTargetView* rtv, float kmh) {
    if (!g_dev || !g_ctx || !g_vs || !g_ps || !backbuf || !rtv) return;

    D3D11_TEXTURE2D_DESC bbDesc = {};
    backbuf->GetDesc(&bbDesc);
    if (!ensure_copy_tex(bbDesc)) return;

    if (bbDesc.SampleDesc.Count > 1) {
        g_ctx->ResolveSubresource(g_copyTex, 0, backbuf, 0, bbDesc.Format);
    } else {
        g_ctx->CopyResource(g_copyTex, backbuf);
    }

    float denom = (g_cfg.max_kmh > g_cfg.start_kmh + 1.0f) ? (g_cfg.max_kmh - g_cfg.start_kmh) : 100.0f;
    float t = clamp_cfg_f((kmh - g_cfg.start_kmh) / denom, 0.0f, 1.0f);
    float speedFactor = t * t * (3.0f - 2.0f * t);

    int effSamples = clamp_cfg_i(g_cfg.samples, 4, 16);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(g_ctx->Map(g_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = static_cast<BlurCB*>(mapped.pData);
        cb->speedFactor = speedFactor;
        cb->strength    = g_cfg.strength;
        cb->clearRadius = g_cfg.clear_radius;
        cb->aspect      = (bbDesc.Height > 0) ? (static_cast<float>(bbDesc.Width) / static_cast<float>(bbDesc.Height)) : 1.777f;
        cb->vignette    = g_cfg.vignette;
        cb->samples     = effSamples;
        cb->pad[0] = cb->pad[1] = 0.0f;
        g_ctx->Unmap(g_cb, 0);
    }

    ID3D11RenderTargetView* oldRTVs[8] = {};
    ID3D11DepthStencilView* oldDSV = nullptr;
    g_ctx->OMGetRenderTargets(8, oldRTVs, &oldDSV);

    UINT numVP = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT oldVPs[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    g_ctx->RSGetViewports(&numVP, oldVPs);

    ID3D11RasterizerState*   oldRS = nullptr;
    g_ctx->RSGetState(&oldRS);
    ID3D11BlendState*        oldBlend = nullptr;
    FLOAT                    oldBlendFactor[4] = {};
    UINT                     oldSampleMask = 0;
    g_ctx->OMGetBlendState(&oldBlend, oldBlendFactor, &oldSampleMask);
    ID3D11DepthStencilState* oldDSS = nullptr;
    UINT                     oldStencilRef = 0;
    g_ctx->OMGetDepthStencilState(&oldDSS, &oldStencilRef);
    D3D11_PRIMITIVE_TOPOLOGY oldTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    g_ctx->IAGetPrimitiveTopology(&oldTopo);
    ID3D11InputLayout*       oldIL = nullptr;
    g_ctx->IAGetInputLayout(&oldIL);
    ID3D11VertexShader*      oldVS = nullptr;
    ID3D11PixelShader*       oldPS = nullptr;
    ID3D11GeometryShader*    oldGS = nullptr;
    g_ctx->VSGetShader(&oldVS, nullptr, nullptr);
    g_ctx->PSGetShader(&oldPS, nullptr, nullptr);
    g_ctx->GSGetShader(&oldGS, nullptr, nullptr);
    ID3D11ShaderResourceView* oldSRV = nullptr;
    ID3D11SamplerState*       oldSamp = nullptr;
    ID3D11Buffer*             oldCB = nullptr;
    g_ctx->PSGetShaderResources(0, 1, &oldSRV);
    g_ctx->PSGetSamplers(0, 1, &oldSamp);
    g_ctx->PSGetConstantBuffers(0, 1, &oldCB);

    D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(bbDesc.Width), static_cast<float>(bbDesc.Height), 0.0f, 1.0f };
    g_ctx->OMSetRenderTargets(1, &rtv, nullptr);
    g_ctx->RSSetViewports(1, &vp);
    g_ctx->RSSetState(g_rs);
    FLOAT zeroFactor[4] = {0, 0, 0, 0};
    g_ctx->OMSetBlendState(g_blend, zeroFactor, 0xFFFFFFFF);
    g_ctx->OMSetDepthStencilState(g_dss, 0);
    g_ctx->IASetInputLayout(nullptr);
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_ctx->VSSetShader(g_vs, nullptr, 0);
    g_ctx->PSSetShader(g_ps, nullptr, 0);
    g_ctx->GSSetShader(nullptr, nullptr, 0);
    g_ctx->PSSetShaderResources(0, 1, &g_copySRV);
    g_ctx->PSSetSamplers(0, 1, &g_sampler);
    g_ctx->PSSetConstantBuffers(0, 1, &g_cb);

    g_ctx->Draw(3, 0);

    ID3D11ShaderResourceView* nullSRV = nullptr;
    g_ctx->PSSetShaderResources(0, 1, &nullSRV);

    g_ctx->OMSetRenderTargets(8, oldRTVs, oldDSV);
    g_ctx->RSSetViewports(numVP, oldVPs);
    g_ctx->RSSetState(oldRS);
    g_ctx->OMSetBlendState(oldBlend, oldBlendFactor, oldSampleMask);
    g_ctx->OMSetDepthStencilState(oldDSS, oldStencilRef);
    g_ctx->IASetPrimitiveTopology(oldTopo);
    g_ctx->IASetInputLayout(oldIL);
    g_ctx->VSSetShader(oldVS, nullptr, 0);
    g_ctx->PSSetShader(oldPS, nullptr, 0);
    g_ctx->GSSetShader(oldGS, nullptr, 0);
    g_ctx->PSSetShaderResources(0, 1, &oldSRV);
    g_ctx->PSSetSamplers(0, 1, &oldSamp);
    g_ctx->PSSetConstantBuffers(0, 1, &oldCB);

    safe_release(oldCB);
    safe_release(oldSamp);
    safe_release(oldSRV);
    safe_release(oldGS);
    safe_release(oldPS);
    safe_release(oldVS);
    safe_release(oldIL);
    safe_release(oldDSS);
    safe_release(oldBlend);
    safe_release(oldRS);
    safe_release(oldDSV);
    for (int i = 0; i < 8; ++i) safe_release(oldRTVs[i]);
}

bool ensure_pipeline(IDXGISwapChain* sc) {
    DXGI_SWAP_CHAIN_DESC scDesc{};
    bool hasScDesc = SUCCEEDED(sc->GetDesc(&scDesc));

    if (g_dev && g_vs && g_ps) {
        if (g_dev->GetDeviceRemovedReason() != S_OK) {
            release_all_d3d();
            return false;
        }
        bool sameHwnd = (!hasScDesc || !scDesc.OutputWindow || !g_hwnd || scDesc.OutputWindow == g_hwnd);
        ID3D11Device* scDev = nullptr;
        if (sameHwnd && SUCCEEDED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&scDev))) && scDev) {
            bool same = (scDev == g_dev);
            scDev->Release();
            if (same) return true;
        }
        release_all_d3d();
    }

    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_dev))) || !g_dev) {
        return false;
    }
    if (g_dev->GetDeviceRemovedReason() != S_OK) {
        safe_release(g_dev);
        return false;
    }
    g_dev->GetImmediateContext(&g_ctx);
    if (!g_ctx) {
        release_all_d3d();
        return false;
    }

    D3DCompileFn compileFn = load_d3dcompile();
    if (!compileFn) {
        plugin_log(SCS_LOG_TYPE_error, "[ets2_car_enhance] d3dcompiler_47.dll not found");
        release_all_d3d();
        return false;
    }

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    ID3DBlob* errBlob = nullptr;

    HRESULT hr = compileFn(kVSCode, strlen(kVSCode), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        if (errBlob) {
            plugin_log(SCS_LOG_TYPE_error, static_cast<const char*>(errBlob->GetBufferPointer()));
            errBlob->Release();
        }
        release_all_d3d();
        return false;
    }
    safe_release(errBlob);

    hr = compileFn(kPSCode, strlen(kPSCode), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, &errBlob);
    if (FAILED(hr) || !psBlob) {
        if (errBlob) {
            plugin_log(SCS_LOG_TYPE_error, static_cast<const char*>(errBlob->GetBufferPointer()));
            errBlob->Release();
        }
        safe_release(vsBlob);
        release_all_d3d();
        return false;
    }
    safe_release(errBlob);

    hr = g_dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_vs);
    safe_release(vsBlob);
    if (FAILED(hr)) { safe_release(psBlob); release_all_d3d(); return false; }

    hr = g_dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_ps);
    safe_release(psBlob);
    if (FAILED(hr)) { release_all_d3d(); return false; }

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(g_dev->CreateSamplerState(&sd, &g_sampler))) { release_all_d3d(); return false; }

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(BlurCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_dev->CreateBuffer(&cbd, nullptr, &g_cb))) { release_all_d3d(); return false; }

    D3D11_RASTERIZER_DESC rsd = {};
    rsd.FillMode = D3D11_FILL_SOLID;
    rsd.CullMode = D3D11_CULL_NONE;
    rsd.DepthClipEnable = FALSE;
    if (FAILED(g_dev->CreateRasterizerState(&rsd, &g_rs))) { release_all_d3d(); return false; }

    D3D11_BLEND_DESC bld = {};
    bld.RenderTarget[0].BlendEnable = FALSE;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(g_dev->CreateBlendState(&bld, &g_blend))) { release_all_d3d(); return false; }

    D3D11_DEPTH_STENCIL_DESC dsd = {};
    dsd.DepthEnable = FALSE;
    dsd.StencilEnable = FALSE;
    if (FAILED(g_dev->CreateDepthStencilState(&dsd, &g_dss))) { release_all_d3d(); return false; }

    init_imgui(sc);
    plugin_log(SCS_LOG_TYPE_message, "[ets2_car_enhance] DX11 + Hydrogen ImGui overlay ready");
    return true;
}

void poll_joy_and_hotkeys() {
    if (g_hwnd && GetForegroundWindow() != g_hwnd) return;
    bool wasOpen = ui_menu::g_ui.menu_open;

    if (g_tel.config_dirty_async.exchange(false, std::memory_order_acquire)) {
        save_config();
    }

    bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    bool alt  = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    bool f6   = (GetAsyncKeyState(VK_F6) & 0x8000) != 0;
    bool ins  = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    if (((f6 && alt && !ctrl) && !g_prevF6) || (ins && !alt && !ctrl && !g_prevIns)) {
        ui_menu::g_ui.menu_open = !ui_menu::g_ui.menu_open;
        if (!ui_menu::g_ui.menu_open) {
            ui_menu::g_ui.binding_joy_btn = false;
            ui_menu::g_ui.binding_downshift_btn = false;
        }
    }
    g_prevF6  = f6;
    g_prevIns = ins;

    bool f9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    if (f9 && alt && !ctrl && !g_prevF9) {
        g_cfg.blur_enabled = !g_cfg.blur_enabled;
        save_config();
        plugin_log(SCS_LOG_TYPE_message, g_cfg.blur_enabled
            ? "[ets2_car_enhance] Speed blur ON (Alt+F9)"
            : "[ets2_car_enhance] Speed blur OFF (Alt+F9)");
    }
    g_prevF9 = f9;

    bool f10 = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
    if (f10 && alt && !ctrl && !g_prevF10) {
        load_config();
        if (g_tel.detected_class.load(std::memory_order_relaxed) != static_cast<int>(CarClass::Truck)) {
            char slug[96];
            get_car_slug(slug, sizeof(slug));
            load_car_profile(slug);
        }
        g_tel.config_gen.fetch_add(1, std::memory_order_release);
        plugin_log(SCS_LOG_TYPE_message, "[ets2_car_enhance] Reloaded ets2_car_enhance.ini (Alt+F10)");
    }
    g_prevF10 = f10;

    // Primary zero-overhead wheel button capture from DirectInput8 hook (1..128 buttons, sequence-latched)
    uint32_t btnSeq = g_tel.wheel_btn_seq.load(std::memory_order_acquire);
    if (btnSeq != g_prevWheelBtnSeq) {
        g_prevWheelBtnSeq = btnSeq;
        int diBtn = g_tel.dbg_last_wheel_btn.load(std::memory_order_relaxed);
        if (diBtn > 0) {
            if (ui_menu::g_ui.menu_open && ui_menu::g_ui.binding_joy_btn) {
                g_cfg.menu_joy_btn = diBtn;
                ui_menu::g_ui.binding_joy_btn = false;
                save_config();
            } else if (ui_menu::g_ui.menu_open && ui_menu::g_ui.binding_downshift_btn) {
                g_cfg.seq_down_joy_btn = diBtn;
                g_cfg.seq_down_dik = 0;
                g_tel.active_seq_down_btn.store(diBtn, std::memory_order_relaxed);
                g_tel.active_seq_down_dev.store(g_tel.last_di_joy_dev.load(std::memory_order_relaxed), std::memory_order_relaxed);
                g_tel.active_seq_down_dik.store(0, std::memory_order_relaxed);
                ui_menu::g_ui.binding_downshift_btn = false;
                save_config();
            } else if (g_cfg.menu_joy_btn == diBtn) {
                ui_menu::g_ui.menu_open = !ui_menu::g_ui.menu_open;
                if (!ui_menu::g_ui.menu_open) {
                    ui_menu::g_ui.binding_joy_btn = false;
                    ui_menu::g_ui.binding_downshift_btn = false;
                }
            }
        }
    }

    // Optional keyboard capture when binding sequential downshift key in UI
    if (ui_menu::g_ui.menu_open && ui_menu::g_ui.binding_downshift_btn) {
        ULONGLONG kbMs = g_tel.last_di_kbd_ms.load(std::memory_order_acquire);
        int kbOfs = g_tel.last_di_kbd_ofs.load(std::memory_order_relaxed);
        if (kbOfs > 0 && kbMs > 0) {
            g_cfg.seq_down_dik = kbOfs;
            g_cfg.seq_down_joy_btn = 0;
            g_tel.active_seq_down_dik.store(kbOfs, std::memory_order_relaxed);
            g_tel.active_seq_down_btn.store(0, std::memory_order_relaxed);
            g_tel.active_seq_down_dev.store(nullptr, std::memory_order_relaxed);
            ui_menu::g_ui.binding_downshift_btn = false;
            save_config();
        }
    }

    // WinMM fallback (~30ms) remains active until at least one DI8 wheel button event arrives (avoids double-toggle)
    if (g_tel.wheel_btn_seq.load(std::memory_order_relaxed) == 0) {
        ULONGLONG nowMs = GetTickCount64();
        if (nowMs - g_lastWinMmPollMs >= 32) {
            g_lastWinMmPollMs = nowMs;

            for (UINT id = 0; id < 4; ++id) {
                JOYINFOEX j = {};
                j.dwSize  = sizeof(j);
                j.dwFlags = JOY_RETURNBUTTONS;
                if (joyGetPosEx(id, &j) == JOYERR_NOERROR) {
                    if (!g_joyPrimed[id]) {
                        g_prevJoyBtns[id] = j.dwButtons;
                        g_joyPrimed[id] = true;
                        continue;
                    }
                    DWORD newlyPressed = j.dwButtons & ~g_prevJoyBtns[id];
                    g_prevJoyBtns[id] = j.dwButtons;
                    if (newlyPressed != 0) {
                        if (ui_menu::g_ui.menu_open && ui_menu::g_ui.binding_joy_btn) {
                            for (int b = 0; b < 32; ++b) {
                                if (newlyPressed & (1u << b)) {
                                    g_cfg.menu_joy_btn = b + 1;
                                    ui_menu::g_ui.binding_joy_btn = false;
                                    save_config();
                                    break;
                                }
                            }
                        } else if (ui_menu::g_ui.menu_open && ui_menu::g_ui.binding_downshift_btn) {
                            for (int b = 0; b < 32; ++b) {
                                if (newlyPressed & (1u << b)) {
                                    g_cfg.seq_down_joy_btn = b + 1;
                                    g_cfg.seq_down_dik = 0;
                                    g_tel.active_seq_down_btn.store(b + 1, std::memory_order_relaxed);
                                    g_tel.active_seq_down_dev.store(nullptr, std::memory_order_relaxed);
                                    g_tel.active_seq_down_dik.store(0, std::memory_order_relaxed);
                                    ui_menu::g_ui.binding_downshift_btn = false;
                                    save_config();
                                    break;
                                }
                            }
                        } else if (g_cfg.menu_joy_btn >= 1 && g_cfg.menu_joy_btn <= 32) {
                            if (newlyPressed & (1u << (g_cfg.menu_joy_btn - 1))) {
                                ui_menu::g_ui.menu_open = !ui_menu::g_ui.menu_open;
                                if (!ui_menu::g_ui.menu_open) {
                                    ui_menu::g_ui.binding_joy_btn = false;
                                    ui_menu::g_ui.binding_downshift_btn = false;
                                }
                            }
                        }
                    }
                } else {
                    g_prevJoyBtns[id] = 0;
                    g_joyPrimed[id] = false;
                }
            }
        }
    }

    if (!wasOpen && ui_menu::g_ui.menu_open && oClipCursor) {
        oClipCursor(nullptr);
    } else if (wasOpen && !ui_menu::g_ui.menu_open) {
        ui_menu::g_ui.binding_joy_btn = false;
        ui_menu::g_ui.binding_downshift_btn = false;
        g_tel.block_di_keyboard.store(false, std::memory_order_relaxed);
        save_config();
    }
}

void draw_imgui_frame(ID3D11RenderTargetView* rtv, bool paused, float kmh) {
    if (!g_imguiInit) return;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ImGuiIO& io = ImGui::GetIO();
    ui_menu::draw_hud_and_menu(paused, kmh, io.DisplaySize.x, io.DisplaySize.y, log_uptime_sec());

    ImGui::Render();
    g_ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

HRESULT WINAPI hkPresent(IDXGISwapChain* sc, UINT syncInterval, UINT flags) {
    if (flags & DXGI_PRESENT_TEST) {
        return oPresent(sc, syncInterval, flags);
    }
    if (!g_stopFlag.load(std::memory_order_acquire) && g_csReady.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_cs);

        poll_joy_and_hotkeys();

        bool paused = g_tel.paused.load(std::memory_order_relaxed);
        float kmh = std::fabs(g_tel.speed_mps.load(std::memory_order_relaxed)) * 3.6f;
        bool doBlur = g_cfg.blur_enabled && !paused && kmh > g_cfg.start_kmh && g_cfg.strength > 0.0001f;

        if (ensure_pipeline(sc)) {
            bool showMiniHud = g_cfg.mini_hud_enabled && !paused;
            bool needImGui   = ui_menu::g_ui.menu_open || showMiniHud || (github_upd::g_available.load(std::memory_order_relaxed) && !github_upd::g_dismissed.load(std::memory_order_relaxed) && !paused);

            ID3D11Texture2D* backbuf = nullptr;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backbuf))) && backbuf) {
                if (g_cachedBB != backbuf || !g_cachedRTV) {
                    release_cached_rtv();
                    if (SUCCEEDED(g_dev->CreateRenderTargetView(backbuf, nullptr, &g_cachedRTV)) && g_cachedRTV) {
                        g_cachedBB = backbuf;
                    }
                }

                if (g_cachedRTV) {
                    ID3D11RenderTargetView* oldRTV = nullptr;
                    ID3D11DepthStencilView* oldDSV = nullptr;
                    g_ctx->OMGetRenderTargets(1, &oldRTV, &oldDSV);

                    if (doBlur) {
                        apply_blur_to_target(backbuf, g_cachedRTV, kmh);
                    }

                    if (needImGui) {
                        draw_imgui_frame(g_cachedRTV, paused, kmh);
                    } else if (g_imguiInit) {
                        ImGui::GetIO().MouseDrawCursor = false;
                        g_tel.block_di_keyboard.store(false, std::memory_order_relaxed);
                    }

                    g_ctx->OMSetRenderTargets(1, &oldRTV, oldDSV);
                    safe_release(oldDSV);
                    safe_release(oldRTV);
                }
                backbuf->Release();
            }
        }

        LeaveCriticalSection(&g_cs);
    }

    return oPresent(sc, syncInterval, flags);
}

HRESULT WINAPI hkResizeBuffers(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    if (g_csReady.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_cs);
        release_copy_resources();
        // NOTE: Do NOT call ImGui_ImplDX11_InvalidateDeviceObjects here as it would wipe embedded PNG SRVs;
        // ImGui font texture handles ResizeBuffers cleanly without invalidating custom SRVs.
        LeaveCriticalSection(&g_cs);
    }
    return oResizeBuffers(sc, count, w, h, fmt, flags);
}

DWORD WINAPI init_thread_proc(LPVOID) {
    for (int i = 0; i < 100 && !g_stopFlag.load(); ++i) {
        if (GetModuleHandleA("d3d11.dll") && GetModuleHandleA("dxgi.dll")) break;
        Sleep(100);
    }
    if (g_stopFlag.load()) return 0;

    WNDCLASSEXA wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "ETS2CarEnhanceDummyDX11";
    RegisterClassExA(&wc);

    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW,
                                0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        return 0;
    }

    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* dummySC = nullptr;
    ID3D11Device* dummyDev = nullptr;
    ID3D11DeviceContext* dummyCtx = nullptr;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &fl, 1, D3D11_SDK_VERSION, &sd, &dummySC, &dummyDev, nullptr, &dummyCtx);

    if (SUCCEEDED(hr) && dummySC) {
        void** vtable = *reinterpret_cast<void***>(dummySC);
        g_presentAddr = vtable[8];
        g_resizeAddr  = vtable[13];

        dummySC->Release();
        dummyDev->Release();
        dummyCtx->Release();

        if (!g_stopFlag.load()) {
            if (MH_CreateHook(g_presentAddr, reinterpret_cast<void*>(&hkPresent), reinterpret_cast<void**>(&oPresent)) == MH_OK &&
                MH_CreateHook(g_resizeAddr, reinterpret_cast<void*>(&hkResizeBuffers), reinterpret_cast<void**>(&oResizeBuffers)) == MH_OK) {
                if (MH_EnableHook(g_presentAddr) == MH_OK && MH_EnableHook(g_resizeAddr) == MH_OK) {
                    g_hooked.store(true);
                    plugin_log(SCS_LOG_TYPE_message, "[ets2_car_enhance] DX11 Present hook installed");
                }
            }
            if (MH_CreateHookApiEx(L"user32", "SetCursorPos", reinterpret_cast<void*>(&hkSetCursorPos), reinterpret_cast<void**>(&oSetCursorPos), &g_setCursorAddr) == MH_OK && g_setCursorAddr) {
                MH_EnableHook(g_setCursorAddr);
            }
            if (MH_CreateHookApiEx(L"user32", "ClipCursor", reinterpret_cast<void*>(&hkClipCursor), reinterpret_cast<void**>(&oClipCursor), &g_clipCursorAddr) == MH_OK && g_clipCursorAddr) {
                MH_EnableHook(g_clipCursorAddr);
            }
            if (MH_CreateHookApiEx(L"user32", "GetRawInputData", reinterpret_cast<void*>(&hkGetRawInputData), reinterpret_cast<void**>(&oGetRawInputData), &g_rawInputAddr) == MH_OK && g_rawInputAddr) {
                MH_EnableHook(g_rawInputAddr);
            }
        }
    } else {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] Dummy DX11 device creation failed");
    }

    DestroyWindow(hwnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return 0;
}

} // namespace

void dx11_blur_start() {
    g_stopFlag.store(false, std::memory_order_release);
    if (!g_csReady.load(std::memory_order_acquire)) {
        InitializeCriticalSection(&g_cs);
        g_csReady.store(true, std::memory_order_release);
    }
    g_initThread = CreateThread(nullptr, 0, init_thread_proc, nullptr, 0, nullptr);
    github_upd::start();
}

void dx11_blur_stop() {
    g_stopFlag.store(true, std::memory_order_release);
    if (g_initThread) {
        WaitForSingleObject(g_initThread, 3000);
        CloseHandle(g_initThread);
        g_initThread = nullptr;
    }
    if (g_hooked.load()) {
        if (g_presentAddr)    { MH_DisableHook(g_presentAddr);    MH_RemoveHook(g_presentAddr);    }
        if (g_resizeAddr)     { MH_DisableHook(g_resizeAddr);     MH_RemoveHook(g_resizeAddr);     }
        if (g_setCursorAddr)  { MH_DisableHook(g_setCursorAddr);  MH_RemoveHook(g_setCursorAddr);  }
        if (g_clipCursorAddr) { MH_DisableHook(g_clipCursorAddr); MH_RemoveHook(g_clipCursorAddr); }
        if (g_rawInputAddr)   { MH_DisableHook(g_rawInputAddr);   MH_RemoveHook(g_rawInputAddr);   }
        g_hooked.store(false);
    }
    Sleep(30); // Let any in-flight Present/WndProc call exit cleanly before stopping workers & releasing D3D objects
    github_upd::stop();
    if (g_csReady.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_cs);
        release_all_d3d();
        LeaveCriticalSection(&g_cs);
    }
}
