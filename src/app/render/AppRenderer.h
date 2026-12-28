#pragma once

//======================================================================
// INCLUDE
//======================================================================
#include <windows.h>
#include <functional>
#include <memory>

#include "ewhm/ewhm.h"

struct ID3D11Device;
struct ID3D11DeviceContext;


namespace app {

//======================================================================
// カメラ（現行 Render.cpp の g_mFov / g_mEye / g_mAt / g_mUp 相当）
//======================================================================
struct Camera {
	D3DXVECTOR3 eye{ 3.f, -1.1f, 0.f };
	D3DXVECTOR3 at{ 0.f, -1.1f, 0.f };
	D3DXVECTOR3 up{ 0.f, -1.f, 0.f };
	float fovY  = 0.785398f;
	float nearZ = 0.1f;
	float farZ  = 400.f;
};

//======================================================================
// ライト（direction は光の進行方向。正規化して CB へ入れる）
//======================================================================
struct Light {
	D3DXVECTOR3 direction{ -0.3f, 1.f, 0.3f };
	float diffuse[4]{ 0.8f, 0.8f, 0.8f, 1.f };
	float ambient[4]{ 0.5f, 0.5f, 0.5f, 1.f };
	float specular[4]{ 0.5f, 0.5f, 0.5f, 1.f };
};

//======================================================================
// 描画オプション
//======================================================================
struct RenderOptions {
	bool toon = true;
	bool outline = true;
	bool doubleSided = false;
	bool shadows = true;
	bool floorShadow = true;
};

//======================================================================
// 参照レンダラ（公開 API ewhm::Scene だけを使って描画する）
//======================================================================
class AppRenderer {
public:
	AppRenderer();
	~AppRenderer();
	bool Initialize( HWND hwnd, int width, int height );
	void Shutdown();
	bool Resize( int width, int height );
	void Clear( const float clearColor[4] );
	unsigned long Render( ewhm::Scene& scene );
	void Present();
	bool SaveOrthographicViews( ewhm::Scene& scene, const char* outDir );
	int Width() const;
	int Height() const;

	// エフェクトパス統合用フック（Device/Context/ビュー射影行列の取得とコールバック設定）
	ID3D11Device* Device() const;
	ID3D11DeviceContext* Context() const;
	void GetViewProj( D3DXMATRIX* outView, D3DXMATRIX* outProj ) const;
	using EffectPassCallback = std::function<void( ID3D11DeviceContext* context, const D3DXMATRIX& view, const D3DXMATRIX& proj )>;
	void SetEffectPass( EffectPassCallback callback );

	Camera        camera;
	Light         light;
	RenderOptions options;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

} // namespace app
