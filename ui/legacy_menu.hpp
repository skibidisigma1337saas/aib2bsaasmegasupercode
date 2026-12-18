#pragma once

#include <cstdint>

namespace legacy_ui {

	void initialize( void* device, void* context, void* hwnd );
	void shutdown( );
	void on_resize_before( );
	void on_resize_after( );
	void new_frame( );
	void present( );
	bool wndproc( void* hwnd, unsigned msg, std::uintptr_t wp, std::intptr_t lp );

}

namespace legacy_menu {

	void draw( bool& open );

}
