#include <core/pch.hpp>
#include <ui/menu/skin_assets_manager.hpp>
#include <ui/assets/skin_assets_embedded.hpp>
#include <ui/assets/skin_assets_embedded_icons.hpp>
#include <xdraw/xdraw.hpp>
#include <fstream>
#include <unordered_map>

#define STB_IMAGE_STATIC
#define STBI_NO_STDIO

#define STBI_NO_THREAD_LOCALS
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace rendering::skin_assets {

    namespace {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_agent_ct;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_agent_t;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_stickers[3];
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_charm;

        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> create_srv_from_png(
            ID3D11Device* device, const std::uint8_t* png_data, std::size_t png_size, bool flip_vertically = false)
        {
            if (!device || !png_data || png_size == 0)
                return nullptr;

            int width = 0, height = 0, channels = 0;
            unsigned char* rgba = stbi_load_from_memory(
                png_data, static_cast<int>(png_size), &width, &height, &channels, 4);

            if (!rgba || width <= 0 || height <= 0)
            {
                if (rgba) stbi_image_free(rgba);
                return nullptr;
            }

            if (flip_vertically)
            {
                const int row_pitch = width * 4;
                std::vector<unsigned char> row_buf(row_pitch);
                for (int y = 0; y < height / 2; ++y)
                {
                    unsigned char* top = rgba + y * row_pitch;
                    unsigned char* bot = rgba + (height - 1 - y) * row_pitch;
                    std::memcpy(row_buf.data(), top, row_pitch);
                    std::memcpy(top, bot, row_pitch);
                    std::memcpy(bot, row_buf.data(), row_pitch);
                }
            }

            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(width);
            desc.Height = static_cast<UINT>(height);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA sub{};
            sub.pSysMem = rgba;
            sub.SysMemPitch = static_cast<UINT>(width * 4);
            sub.SysMemSlicePitch = 0;

            Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
            HRESULT hr = device->CreateTexture2D(&desc, &sub, &tex);
            stbi_image_free(rgba);

            if (FAILED(hr) || !tex)
                return nullptr;

            D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
            srv_desc.Format = desc.Format;
            srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srv_desc.Texture2D.MostDetailedMip = 0;
            srv_desc.Texture2D.MipLevels = 1;

            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
            hr = device->CreateShaderResourceView(tex.Get(), &srv_desc, &srv);
            if (FAILED(hr) || !srv)
                return nullptr;

            return srv;
        }
    }

    ID3D11ShaderResourceView* get_agent_ct_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        if (!s_agent_ct)
        {
            s_agent_ct = create_srv_from_png(dev, g_agent_ct_body, sizeof(g_agent_ct_body));
        }
        return s_agent_ct.Get();
    }

    ID3D11ShaderResourceView* get_agent_t_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        if (!s_agent_t)
        {
            s_agent_t = create_srv_from_png(dev, g_agent_t_body, sizeof(g_agent_t_body));
        }
        return s_agent_t.Get();
    }

    ID3D11ShaderResourceView* get_sticker_texture(int index)
    {
        if (index < 0 || index >= 3) return nullptr;
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        if (!s_stickers[index])
        {
            if (index == 0)
                s_stickers[0] = create_srv_from_png(dev, g_sticker_0, sizeof(g_sticker_0));
            else if (index == 1)
                s_stickers[1] = create_srv_from_png(dev, g_sticker_1, sizeof(g_sticker_1));
            else if (index == 2)
                s_stickers[2] = create_srv_from_png(dev, g_sticker_2, sizeof(g_sticker_2));
        }
        return s_stickers[index].Get();
    }

    ID3D11ShaderResourceView* get_charm_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        if (!s_charm)
        {
            s_charm = create_srv_from_png(dev, g_charm_0, sizeof(g_charm_0));
        }
        return s_charm.Get();
    }

    ID3D11ShaderResourceView* get_collection_texture(int icon_id)
    {
        if (icon_id < 0) return nullptr;
        auto* dev = xdraw::device();
        if (!dev) return nullptr;

        static std::unordered_map<int, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> s_col_cache;
        auto it = s_col_cache.find(icon_id);
        if (it != s_col_cache.end())
        {
            return it->second.Get();
        }

        char path[260];
        std::snprintf(path, sizeof(path), "ui\\assets\\skin_assets\\collections\\col_%d.png", icon_id);
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file.is_open())
        {
            s_col_cache[icon_id] = nullptr;
            return nullptr;
        }

        const auto size = static_cast<std::size_t>(file.tellg());
        file.seekg(0, std::ios::beg);
        std::vector<std::uint8_t> buf(size);
        file.read(reinterpret_cast<char*>(buf.data()), size);

        auto srv = create_srv_from_png(dev, buf.data(), size);
        s_col_cache[icon_id] = srv;
        return srv.Get();
    }

    ID3D11ShaderResourceView* get_settings_icon_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_settings_icon;
        if (!s_settings_icon)
        {
            s_settings_icon = create_srv_from_png(dev, g_settings_icon, sizeof(g_settings_icon));
        }
        return s_settings_icon.Get();
    }

    ID3D11ShaderResourceView* get_folder_icon_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_folder_icon;
        if (!s_folder_icon)
        {
            s_folder_icon = create_srv_from_png(dev, g_folder_icon, sizeof(g_folder_icon));
        }
        return s_folder_icon.Get();
    }

    ID3D11ShaderResourceView* get_ct_icon_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_ct_icon;
        if (!s_ct_icon)
        {
            s_ct_icon = create_srv_from_png(dev, g_ct_icon, sizeof(g_ct_icon));
        }
        return s_ct_icon.Get();
    }

    ID3D11ShaderResourceView* get_t_icon_texture()
    {
        auto* dev = xdraw::device();
        if (!dev) return nullptr;
        static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_t_icon;
        if (!s_t_icon)
        {
            s_t_icon = create_srv_from_png(dev, g_t_icon, sizeof(g_t_icon));
        }
        return s_t_icon.Get();
    }

}
