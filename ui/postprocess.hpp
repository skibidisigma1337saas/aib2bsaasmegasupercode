#pragma once

namespace rendering::postprocess {
	bool initialize (ID3D11Device* device);
	void render (ID3D11DeviceContext* context, IDXGISwapChain* swap_chain);
	void on_resize ();
	void shutdown ();
}
