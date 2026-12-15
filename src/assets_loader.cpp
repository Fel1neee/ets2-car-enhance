#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#include "assets_loader.h"
#include "assets_data.h"
#include "telemetry.h"
#include <cstdio>

namespace plugin_assets {

namespace {

ID3D11ShaderResourceView* create_srv_from_png(ID3D11Device* dev, const uint8_t* bytes, size_t len) {
    if (!dev || !bytes || len == 0) return nullptr;
    int w = 0, h = 0, ch = 0;
    uint8_t* rgba = stbi_load_from_memory(bytes, static_cast<int>(len), &w, &h, &ch, 4);
    if (!rgba || w <= 0 || h <= 0) {
        if (rgba) stbi_image_free(rgba);
        return nullptr;
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init = {};
    init.pSysMem = rgba;
    init.SysMemPitch = static_cast<UINT>(w * 4);

    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    if (SUCCEEDED(dev->CreateTexture2D(&td, &init, &tex)) && tex) {
        D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
        srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(tex, &srvd, &srv);
        tex->Release();
    }

    stbi_image_free(rgba);
    return srv;
}

} // namespace

bool load_all_textures(ID3D11Device* dev) {
    if (!dev) return false;
    if (g_tex.loaded) return true;

    struct Entry { ID3D11ShaderResourceView** dst; const uint8_t* data; size_t len; };
    Entry list[] = {
        { &g_tex.tiles[0],    asset_icon_tires_png,         asset_icon_tires_png_len },
        { &g_tex.tiles[1],    asset_icon_aero_png,          asset_icon_aero_png_len },
        { &g_tex.tiles[2],    asset_icon_brakes_png,        asset_icon_brakes_png_len },
        { &g_tex.tiles[3],    asset_icon_ffb_png,           asset_icon_ffb_png_len },
        { &g_tex.tiles[4],    asset_icon_susp_png,          asset_icon_susp_png_len },
        { &g_tex.tiles[5],    asset_icon_system_png,        asset_icon_system_png_len },
        { &g_tex.tiles[6],    asset_icon_settings_png,      asset_icon_settings_png_len },
        { &g_tex.tiles[7],    asset_icon_updater_png,       asset_icon_updater_png_len },
        { &g_tex.tiles[8],    asset_icon_activities_png,     asset_icon_activities_png_len },
        { &g_tex.chassis_top, asset_scheme_chassis_top_png,  asset_scheme_chassis_top_png_len },
        { &g_tex.tire_tread,  asset_scheme_tire_tread_png,   asset_scheme_tire_tread_png_len },
        { &g_tex.brake_rotor, asset_scheme_brake_rotor_png,  asset_scheme_brake_rotor_png_len },
    };

    int okCnt = 0;
    for (const auto& e : list) {
        *e.dst = create_srv_from_png(dev, e.data, e.len);
        if (*e.dst) ++okCnt;
    }
    g_tex.loaded = (okCnt > 0);

    char lbuf[128];
    std::snprintf(lbuf, sizeof(lbuf), "[UI_ASSETS] Embedded PNG textures loaded: %d / 12", okCnt);
    log_file_line(lbuf, true);
    return g_tex.loaded;
}

void release_all_textures() {
    for (int i = 0; i < 9; ++i) {
        if (g_tex.tiles[i]) { g_tex.tiles[i]->Release(); g_tex.tiles[i] = nullptr; }
    }
    if (g_tex.chassis_top) { g_tex.chassis_top->Release(); g_tex.chassis_top = nullptr; }
    if (g_tex.tire_tread)  { g_tex.tire_tread->Release();  g_tex.tire_tread = nullptr; }
    if (g_tex.brake_rotor) { g_tex.brake_rotor->Release(); g_tex.brake_rotor = nullptr; }
    g_tex.loaded = false;
}

} // namespace plugin_assets
