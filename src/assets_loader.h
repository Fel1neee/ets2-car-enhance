#pragma once
#include <d3d11.h>
#include <cstdint>
#include <cstddef>

namespace plugin_assets {

struct UiTextures {
    ID3D11ShaderResourceView* tiles[9]{};
    ID3D11ShaderResourceView* chassis_top = nullptr;
    ID3D11ShaderResourceView* tire_tread  = nullptr;
    ID3D11ShaderResourceView* brake_rotor = nullptr;
    bool loaded = false;
};

inline UiTextures g_tex;

bool load_all_textures(ID3D11Device* dev);
void release_all_textures();

} // namespace plugin_assets
