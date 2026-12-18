#pragma once
#include <d3d11.h>
#include <wrl/client.h>

namespace rendering::skin_assets {

    ID3D11ShaderResourceView* get_agent_ct_texture();
    ID3D11ShaderResourceView* get_agent_t_texture();
    ID3D11ShaderResourceView* get_sticker_texture(int index);
    ID3D11ShaderResourceView* get_charm_texture();
    ID3D11ShaderResourceView* get_collection_texture(int icon_id);
    ID3D11ShaderResourceView* get_settings_icon_texture();
    ID3D11ShaderResourceView* get_folder_icon_texture();
    ID3D11ShaderResourceView* get_ct_icon_texture();
    ID3D11ShaderResourceView* get_t_icon_texture();

}
