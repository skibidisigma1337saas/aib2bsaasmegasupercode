#include <core/pch.hpp>
#include <core/settings.hpp>
#include <game/systems.hpp>
#include <d3dcompiler.h>
#include <ui/postprocess.hpp>

namespace rendering::postprocess {
	namespace {
		using compile_fn = HRESULT (WINAPI*) (LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
		struct alignas(16) constants_t {
			float time, width, height, chromatic;
			float saturation, contrast, warmth, glass_strength;
			float glass_scale, mb_enabled, mb_strength, mb_yaw_delta;
			float mb_pitch_delta, mb_roll_delta, rain_trails, rain_size;
			float rain_opacity, rain_blur, pad0, pad1;
		};
		struct state_t {
			ID3D11Device* device{};
			ID3D11VertexShader* vs{};
			ID3D11PixelShader* ps{};
			ID3D11Buffer* constants{};
			ID3D11SamplerState* sampler{};
			ID3D11Texture2D* copy{};
			ID3D11ShaderResourceView* srv{};
			UINT width{}, height{};
		} state;

		template<class T> void release (T*& p) { if (p) { p->Release(); p = nullptr; } }

		void release_copy () {
			release (state.srv);
			release (state.copy);
			state.width = state.height = 0;
		}

		constexpr char shader[] = R"HLSL(
// Heartfelt rain-on-glass, adapted from GLSL to a DX11 fullscreen pass.
cbuffer Params : register(b0) {
 float time; float width; float height; float chromatic;
 float saturation; float contrast; float warmth; float glass_strength;
 float glass_scale; float mb_enabled; float mb_strength; float mb_yaw_delta;
 float mb_pitch_delta; float mb_roll_delta; float rain_trails; float rain_size;
 float rain_opacity; float rain_blur; float2 pad2;
};
Texture2D image : register(t0); SamplerState samp : register(s0);
struct V { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; };
V VS(uint id:SV_VertexID) {
 V o; o.uv=float2((id<<1)&2,id&2); o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1); return o;
}
float S(float a,float b,float x) { float v=saturate((x-a)/(b-a)); return v*v*(3.0-2.0*v); }
float3 N13(float p) {
 float3 q=frac(p*float3(0.1031,0.11369,0.13787));
 q+=dot(q,q.yzx+19.19);
 return frac(float3((q.x+q.y)*q.z,(q.x+q.z)*q.y,(q.y+q.z)*q.x));
}
float N(float t) { return frac(sin(t*12345.564)*7658.76); }
float Saw(float b,float t) { return S(0.0,b,t)*(1.0-S(b,1.0,t)); }
float2 DropLayer2(float2 uv,float t) {
 float2 UV=uv;
 // DX11 UVs have their origin at the top-left; negative Y motion is downward.
 uv.y-=t*0.75;
 float2 a=float2(6.0,1.0)/max(rain_size,0.25), grid=a*2.0;
 float2 id=floor(uv*grid);
 uv.y+=N(id.x);
 id=floor(uv*grid);
 float3 n=N13(id.x*35.2+id.y*2376.1);
 float2 st=frac(uv*grid)-float2(0.5,0.0);
 float x=n.x-0.5;
 float y=UV.y*20.0;
 float wiggle=sin(y+sin(y));
 x+=wiggle*(0.5-abs(x))*(n.z-0.5);
 x*=0.7;
 // Monotonic fall through the cell; the old Saw() path eased drops back
 // upward during the second half of each cycle.
 y=frac(t+n.z);
 float2 p=float2(x,y);
 float d=length((st-p)*a.yx);
 float mainDrop=S(0.4,0.0,d);
 float r=sqrt(S(1.0,y,st.y));
 float cd=abs(st.x-x);
 float trail=S(0.23*r,0.15*r*r,cd);
 float trailFront=S(-0.02,0.02,st.y-y);
 trail*=trailFront*r*r;
 y=UV.y;
 float trail2=S(0.2*r,0.0,cd);
 float droplets=max(0.0,(sin(y*(1.0-y)*120.0)-st.y))*trail2*trailFront*n.z;
 y=frac(y*10.0)+(st.y-0.5);
 float dd=length(st-float2(x,y));
 droplets=S(0.3,0.0,dd);
 return float2(mainDrop+droplets*r*trailFront,trail*rain_trails);
}
float StaticDrops(float2 uv,float t) {
 uv*=40.0/max(rain_size,0.25);
 float2 id=floor(uv);
 uv=frac(uv)-0.5;
 float3 n=N13(id.x*107.45+id.y*3543.654);
 float2 p=(n.xy-0.5)*0.7;
 float d=length(uv-p);
 float fade=Saw(0.025,frac(t+n.z));
 return S(0.3,0.0,d)*frac(n.z*10.0)*fade;
}
float2 Drops(float2 uv,float t,float l0,float l1,float l2) {
 float s=StaticDrops(uv,t)*l0;
 float2 m1=DropLayer2(uv,t)*l1;
 float2 m2=DropLayer2(uv*1.85,t)*l2;
 float c=S(0.3,1.0,s+m1.x+m2.x);
 return float2(c,max(m1.y*l0,m2.y*l1));
}
float4 PS(V i):SV_TARGET {
 float2 uv=i.uv, radial=uv-0.5; float d=length(radial);
 float2 shift=normalize(radial+1e-5)*(saturate(chromatic/20.0)*0.018*d);
 float3 c=float3(image.SampleLevel(samp,uv+shift,0).r,image.SampleLevel(samp,uv,0).g,image.SampleLevel(samp,uv-shift,0).b);

 if (mb_enabled > 0.5) {
  float2 p = uv - 0.5;
  float2 roll_vel = float2(-p.y * (height / width), p.x * (width / height)) * mb_roll_delta;
  float2 vel = (float2(-mb_yaw_delta, -mb_pitch_delta) + roll_vel) * mb_strength;
  float len = length(vel);
  if (len > 0.09) { vel = (vel / len) * 0.09; len = 0.09; }
  if (len > 0.0005) {
   float3 mb_accum = 0;
   const int SAMPLES = 12;
   [unroll]
   for (int s = 0; s < SAMPLES; ++s) {
    float t = ((float)s / (float)(SAMPLES - 1)) - 0.5;
    float2 suv = saturate(uv + vel * t);
    float2 s_rad = suv - 0.5; float s_d = length(s_rad);
    float2 s_shift = normalize(s_rad + 1e-5) * (saturate(chromatic / 20.0) * 0.018 * s_d);
    mb_accum += float3(image.SampleLevel(samp, suv + s_shift, 0).r, image.SampleLevel(samp, suv, 0).g, image.SampleLevel(samp, suv - s_shift, 0).b);
   }
   c = mb_accum / (float)SAMPLES;
  }
 }

 float l=dot(c,float3(0.2126,0.7152,0.0722)); c=lerp(l.xxx,c,clamp(saturation,0.0,2.0));
 c=(c-0.5)*clamp(contrast,0.5,1.5)+0.5; c.r+=warmth*0.08; c.b-=warmth*0.08;
  if(glass_strength>0.001) {
   float2 rainUV=(uv-0.5)*float2(width/height,1.0);
   float T=time*clamp(glass_scale,0.0,3.0);
   float t=T*0.2;
   float amount=saturate(glass_strength);
   float staticDrops=S(-0.5,1.0,amount)*2.0;
   float layer1=S(0.25,0.75,amount);
   float layer2=S(0.0,0.5,amount);
   float2 drops=Drops(rainUV,t,staticDrops,layer1,layer2);
   float2 e=float2(0.001,0.0);
   float cx=Drops(rainUV+e,t,staticDrops,layer1,layer2).x;
   float cy=Drops(rainUV+e.yx,t,staticDrops,layer1,layer2).x;
   float2 n=float2(cx-drops.x,cy-drops.x);
   n*=float2(height/width,1.0);
   // Source mip-LOD blur replicated with a weighted screen-space kernel.
   float focus=lerp(lerp(3.0,6.0,amount)-drops.y*5.0,2.0,S(0.1,0.2,drops.x));
   float radius=max(0.0,focus)*amount*max(rain_blur,0.0);
   float2 texel=1.0/float2(width,height);
   float2 sampleUV=saturate(uv+n);
   float3 blurred=image.SampleLevel(samp,sampleUV,0).rgb*0.20;
   blurred+=image.SampleLevel(samp,saturate(sampleUV+float2(texel.x,0)*radius),0).rgb*0.12;
   blurred+=image.SampleLevel(samp,saturate(sampleUV-float2(texel.x,0)*radius),0).rgb*0.12;
   blurred+=image.SampleLevel(samp,saturate(sampleUV+float2(0,texel.y)*radius),0).rgb*0.12;
   blurred+=image.SampleLevel(samp,saturate(sampleUV-float2(0,texel.y)*radius),0).rgb*0.12;
   blurred+=image.SampleLevel(samp,saturate(sampleUV+texel*radius*0.7),0).rgb*0.08;
   blurred+=image.SampleLevel(samp,saturate(sampleUV-texel*radius*0.7),0).rgb*0.08;
   blurred+=image.SampleLevel(samp,saturate(sampleUV+float2(texel.x,-texel.y)*radius*0.7),0).rgb*0.08;
   blurred+=image.SampleLevel(samp,saturate(sampleUV-float2(texel.x,-texel.y)*radius*0.7),0).rgb*0.08;
   c=lerp(c,blurred,saturate((amount*0.72+drops.y*0.7)*(1.0-drops.x*0.35))*saturate(rain_opacity));
  }
 return float4(saturate(c),1);
}
)HLSL";
	}

	bool initialize (ID3D11Device* device) {
		if (state.device == device && state.vs && state.ps) return true;
		shutdown();
		if (!device) return false;
		const auto compiler = LoadLibraryW (L"d3dcompiler_47.dll");
		if (!compiler) return false;
		const auto compile = reinterpret_cast<compile_fn> (GetProcAddress (compiler, "D3DCompile"));
		if (!compile) { FreeLibrary (compiler); return false; }
		ID3DBlob *vs_blob{}, *ps_blob{}, *errors{};
		constexpr UINT optimization_level_3 = 1u << 15;
		auto hr_vs = compile (shader, sizeof(shader)-1, nullptr, nullptr, nullptr, "VS", "vs_5_0", optimization_level_3, 0, &vs_blob, &errors);
		release (errors);
		auto hr_ps = compile (shader, sizeof(shader)-1, nullptr, nullptr, nullptr, "PS", "ps_5_0", optimization_level_3, 0, &ps_blob, &errors);
		release (errors);
		FreeLibrary (compiler);
		if (FAILED(hr_vs) || FAILED(hr_ps) || !vs_blob || !ps_blob) { release(vs_blob); release(ps_blob); return false; }
		auto created_vs = SUCCEEDED(device->CreateVertexShader(vs_blob->GetBufferPointer(),vs_blob->GetBufferSize(),nullptr,&state.vs));
		auto created_ps = SUCCEEDED(device->CreatePixelShader(ps_blob->GetBufferPointer(),ps_blob->GetBufferSize(),nullptr,&state.ps));
		release(vs_blob); release(ps_blob);
		if (!created_vs || !created_ps) { shutdown(); return false; }
		D3D11_BUFFER_DESC bd{}; bd.ByteWidth=sizeof(constants_t); bd.Usage=D3D11_USAGE_DYNAMIC; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
		D3D11_SAMPLER_DESC sd{}; sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD=D3D11_FLOAT32_MAX;
		if (FAILED(device->CreateBuffer(&bd,nullptr,&state.constants)) || FAILED(device->CreateSamplerState(&sd,&state.sampler))) { shutdown(); return false; }
		state.device=device; device->AddRef(); return true;
	}

	void render (ID3D11DeviceContext* ctx, IDXGISwapChain* swap_chain) {
		const auto& scene=settings::g_world.m_scene;
		const bool ca=scene.chromatic_aberration.value, cc=scene.color_correction.value, rain=scene.screen_rain.value, mb=scene.motion_blur.value;
		if ((!ca&&!cc&&!rain&&!mb)||!ctx||!swap_chain||!state.vs||!state.ps) return;
		ID3D11Texture2D* bb{}; if (FAILED(swap_chain->GetBuffer(0,IID_PPV_ARGS(&bb)))) return;
		D3D11_TEXTURE2D_DESC desc{}; bb->GetDesc(&desc);
		if (!state.copy||state.width!=desc.Width||state.height!=desc.Height) {
			release_copy(); desc.BindFlags=D3D11_BIND_SHADER_RESOURCE; desc.CPUAccessFlags=0; desc.MiscFlags=0; desc.Usage=D3D11_USAGE_DEFAULT;
			if (FAILED(state.device->CreateTexture2D(&desc,nullptr,&state.copy))) { bb->Release(); return; }
			D3D11_SHADER_RESOURCE_VIEW_DESC sd{}; sd.Format=desc.Format; sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels=desc.MipLevels;
			if (FAILED(state.device->CreateShaderResourceView(state.copy,&sd,&state.srv))) { bb->Release(); release_copy(); return; }
			state.width=desc.Width; state.height=desc.Height;
		}
		ctx->CopyResource(state.copy,bb); bb->Release();

		static float smooth_yaw_delta_uv = 0.0f;
		static float smooth_pitch_delta_uv = 0.0f;
		float yaw_delta_uv = 0.0f;
		float pitch_delta_uv = 0.0f;

		if (mb && systems::g_view.has_camera()) {
			const auto m = systems::g_view.matrix();

			const float fwd_x = -m[2][0];
			const float fwd_y = -m[2][1];
			const float fwd_z = -m[2][2];

			const float yaw = std::atan2(fwd_y, fwd_x) * (180.0f / 3.14159265f);
			const float pitch = -std::atan2(fwd_z, std::sqrtf(fwd_x * fwd_x + fwd_y * fwd_y)) * (180.0f / 3.14159265f);

			static float last_yaw = 0.0f;
			static float last_pitch = 0.0f;
			static bool has_last = false;

			if (has_last) {
				float dyaw = yaw - last_yaw;
				while (dyaw > 180.0f) dyaw -= 360.0f;
				while (dyaw < -180.0f) dyaw += 360.0f;

				const float dpitch = pitch - last_pitch;

				if (std::abs(dyaw) <= 45.0f && std::abs(dpitch) <= 45.0f) {

					float fov = systems::g_view.fov();
					if (fov < 20.0f || fov > 150.0f || !std::isfinite(fov)) fov = 90.0f;
					const float aspect = (state.height > 0) ? (static_cast<float>(state.width) / static_cast<float>(state.height)) : (16.0f / 9.0f);
					yaw_delta_uv = dyaw / fov;
					pitch_delta_uv = dpitch / (fov / aspect);
				}
			}

			last_yaw = yaw;
			last_pitch = pitch;
			has_last = true;
		} else {

			smooth_yaw_delta_uv *= 0.5f;
			smooth_pitch_delta_uv *= 0.5f;
		}

		static unsigned long long last_present_tick = 0;
		const unsigned long long now_tick = GetTickCount64();
		const float dt_ms = last_present_tick ? static_cast<float>(now_tick - last_present_tick) : 16.6f;
		last_present_tick = now_tick;
		const float norm = std::clamp(16.6f / std::clamp(dt_ms, 1.0f, 100.0f), 0.25f, 4.0f);
		yaw_delta_uv *= norm;
		pitch_delta_uv *= norm;

		smooth_yaw_delta_uv += (yaw_delta_uv - smooth_yaw_delta_uv) * 0.25f;
		smooth_pitch_delta_uv += (pitch_delta_uv - smooth_pitch_delta_uv) * 0.25f;
		yaw_delta_uv = smooth_yaw_delta_uv;
		pitch_delta_uv = smooth_pitch_delta_uv;

		D3D11_MAPPED_SUBRESOURCE mapped{}; if (FAILED(ctx->Map(state.constants,0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return;
		static const auto start=GetTickCount64();
		*static_cast<constants_t*>(mapped.pData)={
			static_cast<float>(GetTickCount64()-start)*0.001f,
			static_cast<float>(state.width),
			static_cast<float>(state.height),
			ca?scene.chromatic_aberration_value.value:0.0f,
			cc?scene.color_correction_saturation.value:1.0f,
			cc?scene.color_correction_contrast.value:1.0f,
			cc?scene.color_correction_warmth.value:0.0f,
			rain?scene.screen_rain_amount.value:0.0f,
			scene.screen_rain_speed.value,
			mb?1.0f:0.0f,
			scene.motion_blur_strength.value,
			yaw_delta_uv,
			pitch_delta_uv,
			0.0f,
			rain ? scene.screen_rain_trails.value : 0.0f,
			rain ? scene.screen_rain_size.value : 1.0f,
			rain ? scene.screen_rain_opacity.value : 1.0f,
			rain ? scene.screen_rain_blur.value : 1.0f,
			0.0f, 0.0f
		};
		ctx->Unmap(state.constants,0);

		ID3D11RenderTargetView *rtv{}; ID3D11DepthStencilView* dsv{}; ctx->OMGetRenderTargets(1,&rtv,&dsv);
		ID3D11VertexShader *old_vs{}; ID3D11PixelShader *old_ps{}; ID3D11InputLayout* layout{}; ID3D11Buffer *vs_cb{},*ps_cb{}; ID3D11SamplerState* old_sampler{}; ID3D11ShaderResourceView* old_srv{}; ID3D11DepthStencilState* depth{}; UINT stencil{}; D3D11_PRIMITIVE_TOPOLOGY topology{};
		ctx->VSGetShader(&old_vs,nullptr,nullptr); ctx->PSGetShader(&old_ps,nullptr,nullptr); ctx->IAGetInputLayout(&layout); ctx->VSGetConstantBuffers(0,1,&vs_cb); ctx->PSGetConstantBuffers(0,1,&ps_cb); ctx->PSGetSamplers(0,1,&old_sampler); ctx->PSGetShaderResources(0,1,&old_srv); ctx->OMGetDepthStencilState(&depth,&stencil); ctx->IAGetPrimitiveTopology(&topology);
		ID3D11Buffer* cb=state.constants; ID3D11SamplerState* sampler=state.sampler; ID3D11ShaderResourceView* srv=state.srv;
		ctx->IASetInputLayout(nullptr); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->IASetVertexBuffers(0,0,nullptr,nullptr,nullptr); ctx->VSSetShader(state.vs,nullptr,0); ctx->PSSetShader(state.ps,nullptr,0); ctx->VSSetConstantBuffers(0,1,&cb); ctx->PSSetConstantBuffers(0,1,&cb); ctx->PSSetSamplers(0,1,&sampler); ctx->PSSetShaderResources(0,1,&srv); ctx->OMSetDepthStencilState(nullptr,0); ctx->Draw(3,0);
		ctx->PSSetShaderResources(0,1,&old_srv); ctx->PSSetSamplers(0,1,&old_sampler); ctx->VSSetConstantBuffers(0,1,&vs_cb); ctx->PSSetConstantBuffers(0,1,&ps_cb); ctx->VSSetShader(old_vs,nullptr,0); ctx->PSSetShader(old_ps,nullptr,0); ctx->IASetInputLayout(layout); ctx->IASetPrimitiveTopology(topology); ctx->OMSetDepthStencilState(depth,stencil); ctx->OMSetRenderTargets(1,&rtv,dsv);
		release(rtv); release(dsv); release(old_vs); release(old_ps); release(layout); release(vs_cb); release(ps_cb); release(old_sampler); release(old_srv); release(depth);
	}

	void on_resize () { release_copy(); }
	void shutdown () { release_copy(); release(state.sampler); release(state.constants); release(state.ps); release(state.vs); release(state.device); }
}
