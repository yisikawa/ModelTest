//======================================================================
// AppRenderer.cpp
//   旧 Dx.cpp / Render.cpp / CModel::Rendering / CModel::ShadowRendering
//   の描画処理を、Core 公開 API（ewhm::Scene）だけを使って再編した
//   参照レンダラ。
//======================================================================
#define _CRT_SECURE_NO_WARNINGS
#include "AppRenderer.h"

#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <DirectXTex.h>
#include <wincodec.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "DirectXTex.lib")


namespace {

// MSAA サンプル数（D3D11 では 4x が全レンダーターゲットフォーマットで保証される）
const UINT kMsaaSampleCount = 4;
const UINT kShadowMapSize   = 2048;

//======================================================================
// 定数バッファ レイアウト（旧 Dx.h と同一）
//======================================================================
struct CBPerFrame
{
	XMFLOAT4X4 matView;
	XMFLOAT4X4 matProj;
	XMFLOAT4   lightDir;      // ワールド空間ライト方向（正規化済み、光源へ向かう方向）
	XMFLOAT4   lightDiffuse;
	XMFLOAT4   lightAmbient;
	XMFLOAT4   lightSpecular;
	XMFLOAT4   eyePos;        // ワールド空間カメラ位置
	XMFLOAT4X4 matLightView;  // ライトビュー行列（シャドウマップ用）
	XMFLOAT4X4 matLightProj;  // ライト射影行列（シャドウマップ用）
};

struct CBPerObject
{
	XMFLOAT4X4 matWorld;
	XMFLOAT4X4 boneMatrices[128];
};

//======================================================================
// シェーダー / toon_ramp.bmp の探索パス
//   旧来のカレントディレクトリ直下を最優先し、最終配置の src/app/shaders/ と
//   実行ファイルからの相対位置（x64\Release、Release、samples\bin\x64\Release 等）
//   を順に試す。リポジトリルートを cwd にして起動する運用を維持する。
//======================================================================
std::vector<std::wstring> ShaderSearchDirs()
{
	std::vector<std::wstring> dirs;
	wchar_t buf[MAX_PATH] = {};
	if ( GetCurrentDirectoryW( MAX_PATH, buf ) > 0 ) {
		dirs.push_back( buf );
		dirs.push_back( std::wstring( buf ) + L"\\src\\app\\shaders" );
	}
	if ( GetModuleFileNameW( nullptr, buf, MAX_PATH ) > 0 ) {
		std::wstring dir( buf );
		const size_t slash = dir.find_last_of( L"\\/" );
		if ( slash != std::wstring::npos ) dir.resize( slash );
		dirs.push_back( dir );
		std::wstring up = dir;
		for ( int i = 0; i < 4; ++i ) {
			up += L"\\..";
			dirs.push_back( up + L"\\src\\app\\shaders" );
		}
	}
	return dirs;
}

bool ResolveShaderPath( const wchar_t* name, std::wstring* outPath )
{
	const std::vector<std::wstring> dirs = ShaderSearchDirs();
	for ( size_t i = 0; i < dirs.size(); ++i ) {
		const std::wstring candidate = dirs[i] + L"\\" + name;
		if ( GetFileAttributesW( candidate.c_str() ) != INVALID_FILE_ATTRIBUTES ) {
			*outPath = candidate;
			return true;
		}
	}
	return false;
}

//======================================================================
// シェーダーコンパイル（失敗時はコンパイラメッセージをデバッグ出力）
//======================================================================
bool CompileShaderBlob( const wchar_t* file, const char* entry, const char* profile,
                        const D3D_SHADER_MACRO* defines, ID3DBlob** outBlob )
{
	std::wstring resolved;
	if ( !ResolveShaderPath( file, &resolved ) ) {
		OutputDebugStringW( L"AppRenderer: shader not found: " );
		OutputDebugStringW( file );
		OutputDebugStringW( L"\n" );
		return false;
	}
	UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
	compileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
	ID3DBlob* pErrBlob = nullptr;
	HRESULT hr = D3DCompileFromFile( resolved.c_str(), defines, nullptr, entry, profile,
	                                 compileFlags, 0, outBlob, &pErrBlob );
	if ( FAILED( hr ) ) {
		if ( pErrBlob ) {
			OutputDebugStringA( static_cast<const char*>( pErrBlob->GetBufferPointer() ) );
			OutputDebugStringA( "\n" );
			pErrBlob->Release();
		}
		return false;
	}
	if ( pErrBlob ) pErrBlob->Release();
	return true;
}

// ライト進行方向を正規化（ゼロベクトルは真下にフォールバック。データ基準で下は +Y）
D3DXVECTOR3 NormalizeLightDirection( const app::Light& light )
{
	D3DXVECTOR3 dir = light.direction;
	if ( D3DXVec3LengthSq( &dir ) > 1e-12f ) {
		D3DXVec3Normalize( &dir, &dir );
	} else {
		dir = D3DXVECTOR3( 0.f, 1.f, 0.f );
	}
	return dir;
}

// ewhm::Topology → D3D11 プリミティブトポロジー
D3D11_PRIMITIVE_TOPOLOGY ToD3D11Topology( ewhm::Topology topology )
{
	return topology == ewhm::Topology::TriangleStrip
		? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP
		: D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
}

} // namespace


//======================================================================
// Impl
//======================================================================
struct app::AppRenderer::Impl
{
	AppRenderer* owner = nullptr;

	int width  = 0;
	int height = 0;

	ID3D11Device*        device    = nullptr;
	ID3D11DeviceContext* context   = nullptr;
	IDXGISwapChain*      swapChain = nullptr;

	ID3D11RenderTargetView* rtv = nullptr;
	ID3D11DepthStencilView* dsv = nullptr;

	// ---- シェーダー・レイアウト・定数バッファ ----
	ID3D11InputLayout*  inputLayout = nullptr;
	ID3D11VertexShader* vsMain      = nullptr;
	ID3D11PixelShader*  psMain      = nullptr;
	ID3D11PixelShader*  psToon      = nullptr;
	ID3D11ShaderResourceView* toonRampSRV = nullptr;
	ID3D11SamplerState* clampSampler  = nullptr;
	ID3D11VertexShader* vsOutline     = nullptr;
	ID3D11PixelShader*  psOutline     = nullptr;
	ID3D11Buffer*       cbPerFrame    = nullptr;
	ID3D11Buffer*       cbPerObject   = nullptr;
	ID3D11SamplerState* linearSampler = nullptr;

	// ---- ラスタライザステート ----
	ID3D11RasterizerState* rasterizerNormal              = nullptr;
	ID3D11RasterizerState* rasterizerFlipped             = nullptr;
	ID3D11RasterizerState* rasterizerFrontCull           = nullptr;
	ID3D11RasterizerState* rasterizerFrontCullFlipped    = nullptr;
	ID3D11RasterizerState* rasterizerFloor               = nullptr;
	ID3D11RasterizerState* rasterizerDoubleSided         = nullptr;
	ID3D11RasterizerState* rasterizerDoubleSidedFlipped  = nullptr;

	// ---- シャドウ ----
	ID3D11DepthStencilView*   shadowDSV     = nullptr;
	ID3D11ShaderResourceView* shadowSRV     = nullptr;
	ID3D11VertexShader*       shadowVS      = nullptr;
	ID3D11SamplerState*       shadowSampler = nullptr;
	// 影無効時用の 1x1 深度1.0 SRV（旧 SaveOrthographicViews と同じ手段）
	ID3D11ShaderResourceView* whiteDepthSRV = nullptr;

	// ---- 床シャドウキャッチャー ----
	ID3D11VertexShader*   floorVS          = nullptr;
	ID3D11PixelShader*    floorPS          = nullptr;
	ID3D11InputLayout*    floorInputLayout = nullptr;
	ID3D11Buffer*         floorVB          = nullptr;
	ID3D11BlendState*     blendAlpha       = nullptr;

	// 直近フレームのライト行列（4面図描画時も CBPerFrame へ入れる）
	D3DXMATRIX lightView;
	D3DXMATRIX lightProj;

	// エフェクトパス統合用コールバック（DrawFloorShadow の直後に呼ぶ）
	EffectPassCallback effectPass;

	//==================================================================
	// GPU リソースキャッシュ（ModelAsset 単位、weak_ptr で失効検知）
	//==================================================================
	struct MeshGpu {
		ID3D11Buffer* vb1 = nullptr;
		ID3D11Buffer* vb2 = nullptr;
		ID3D11Buffer* ib  = nullptr;
		std::vector<ewhm::SubsetView> subsets;
		std::vector<uint16_t>         boneTable;
		bool          mirrored  = false;
		bool          valid     = false;
		unsigned long faceCount = 0;
	};

	struct AssetGpu {
		std::weak_ptr<ewhm::ModelAsset> asset;
		std::vector<MeshGpu> meshes;
		std::vector<ID3D11ShaderResourceView*> textures;
	};

	std::unordered_map<const ewhm::ModelAsset*, AssetGpu> cache;

	//==================================================================
	// 初期化
	//==================================================================
	bool Initialize( HWND hwnd, int w, int h )
	{
		width  = w;
		height = h;

		//==============================================================================
		// スワップチェーン設定
		//==============================================================================
		DXGI_SWAP_CHAIN_DESC sd               = {};
		sd.BufferCount                        = 1;
		sd.BufferDesc.Width                   = (UINT)w;
		sd.BufferDesc.Height                  = (UINT)h;
		sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
		sd.BufferDesc.RefreshRate.Numerator   = 60;
		sd.BufferDesc.RefreshRate.Denominator = 1;
		sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		sd.OutputWindow                       = hwnd;
		sd.SampleDesc.Count                   = kMsaaSampleCount;
		sd.SampleDesc.Quality                 = 0;
		sd.Windowed                           = TRUE;
		sd.SwapEffect                         = DXGI_SWAP_EFFECT_DISCARD;

		//==============================================================================
		// 対応フィーチャーレベル（DX11 → DX10.1 → DX10 の順）
		//==============================================================================
		D3D_FEATURE_LEVEL featureLevels[] = {
			D3D_FEATURE_LEVEL_11_0,
			D3D_FEATURE_LEVEL_10_1,
			D3D_FEATURE_LEVEL_10_0,
		};
		D3D_FEATURE_LEVEL featureLevel;

		UINT createFlags = 0;
#ifdef _DEBUG
		createFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

		//==============================================================================
		// デバイス・コンテキスト・スワップチェーン生成
		//==============================================================================
		HRESULT hr = D3D11CreateDeviceAndSwapChain(
			nullptr,
			D3D_DRIVER_TYPE_HARDWARE,
			nullptr,
			createFlags,
			featureLevels,
			ARRAYSIZE(featureLevels),
			D3D11_SDK_VERSION,
			&sd,
			&swapChain,
			&device,
			&featureLevel,
			&context
		);
		if ( FAILED( hr ) ) {
			OutputDebugStringA( "AppRenderer: D3D11CreateDeviceAndSwapChain failed\n" );
			return false;
		}

		if ( !InitRenderTarget() ) {
			OutputDebugStringA( "AppRenderer: InitRenderTarget failed\n" );
			return false;
		}
		if ( !InitShaders() ) {
			OutputDebugStringA( "AppRenderer: InitShaders failed\n" );
			return false;
		}

		// 初回描画前でも CBPerFrame 用のライト行列を有効にしておく
		const D3DXVECTOR3 lightDir = NormalizeLightDirection( owner->light );
		ComputeFallbackLightMatrices( lightDir, lightView, lightProj );
		return true;
	}

	//==================================================================
	// レンダーターゲット・深度バッファ初期化
	//==================================================================
	bool InitRenderTarget()
	{
		HRESULT hr;

		//==============================================================================
		// バックバッファから RenderTargetView を作成
		//==============================================================================
		ID3D11Texture2D* pBackBuffer = nullptr;
		hr = swapChain->GetBuffer( 0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer );
		if ( FAILED( hr ) ) return false;

		hr = device->CreateRenderTargetView( pBackBuffer, nullptr, &rtv );
		pBackBuffer->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 深度ステンシルテクスチャ・ビューを作成
		//==============================================================================
		D3D11_TEXTURE2D_DESC depthDesc = {};
		depthDesc.Width              = (UINT)width;
		depthDesc.Height             = (UINT)height;
		depthDesc.MipLevels          = 1;
		depthDesc.ArraySize          = 1;
		depthDesc.Format             = DXGI_FORMAT_D24_UNORM_S8_UINT;
		depthDesc.SampleDesc.Count   = kMsaaSampleCount;
		depthDesc.SampleDesc.Quality = 0;
		depthDesc.Usage              = D3D11_USAGE_DEFAULT;
		depthDesc.BindFlags          = D3D11_BIND_DEPTH_STENCIL;

		ID3D11Texture2D* pDepthTex = nullptr;
		hr = device->CreateTexture2D( &depthDesc, nullptr, &pDepthTex );
		if ( FAILED( hr ) ) return false;

		hr = device->CreateDepthStencilView( pDepthTex, nullptr, &dsv );
		pDepthTex->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// RTV・DSV をパイプラインに設定
		//==============================================================================
		context->OMSetRenderTargets( 1, &rtv, dsv );

		//==============================================================================
		// ビューポートの設定
		//==============================================================================
		D3D11_VIEWPORT vp = {};
		vp.Width    = (FLOAT)width;
		vp.Height   = (FLOAT)height;
		vp.MinDepth = 0.f;
		vp.MaxDepth = 1.f;
		vp.TopLeftX = 0.f;
		vp.TopLeftY = 0.f;
		context->RSSetViewports( 1, &vp );

		return true;
	}

	//==================================================================
	// リサイズ
	//==================================================================
	bool Resize( int w, int h )
	{
		if ( !context || !swapChain || w <= 0 || h <= 0 ) return false;

		// 既存の RTV/DSV を解放してからバッファをリサイズする
		context->OMSetRenderTargets( 0, nullptr, nullptr );
		if ( rtv ) { rtv->Release(); rtv = nullptr; }
		if ( dsv ) { dsv->Release(); dsv = nullptr; }

		HRESULT hr = swapChain->ResizeBuffers( 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0 );
		if ( FAILED( hr ) ) return false;

		width  = w;
		height = h;
		return InitRenderTarget();
	}

	//==================================================================
	// シェーダー・インプットレイアウト・定数バッファ初期化
	//==================================================================
	bool InitShaders()
	{
		HRESULT hr;

		//==============================================================================
		// 頂点シェーダーのコンパイル
		//==============================================================================
		ID3DBlob* pVSBlob = nullptr;
		if ( !CompileShaderBlob( L"skinning_vs.hlsl", "main", "vs_4_0", nullptr, &pVSBlob ) )
			return false;

		//==============================================================================
		// インプットレイアウト（SkinVertex 40 バイト / VB1・VB2 の 2 スロット）
		//==============================================================================
		D3D11_INPUT_ELEMENT_DESC layout[] = {
			// Slot 0: VB1 (bone1)
			{ "POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,   0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BLENDWEIGHT",  0, DXGI_FORMAT_R32_FLOAT,          0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,     0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT,   0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,      0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			// Slot 1: VB2 (bone2)
			{ "POSITION",     1, DXGI_FORMAT_R32G32B32_FLOAT,   1,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BLENDWEIGHT",  1, DXGI_FORMAT_R32_FLOAT,          1, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BLENDINDICES", 1, DXGI_FORMAT_R8G8B8A8_UINT,     1, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL",       1, DXGI_FORMAT_R32G32B32_FLOAT,   1, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};
		hr = device->CreateInputLayout(
			layout, ARRAYSIZE(layout),
			pVSBlob->GetBufferPointer(), pVSBlob->GetBufferSize(),
			&inputLayout );
		if ( FAILED( hr ) ) { pVSBlob->Release(); return false; }

		hr = device->CreateVertexShader(
			pVSBlob->GetBufferPointer(), pVSBlob->GetBufferSize(),
			nullptr, &vsMain );
		pVSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// ピクセルシェーダーのコンパイル
		//==============================================================================
		ID3DBlob* pPSBlob = nullptr;
		if ( !CompileShaderBlob( L"basic_ps.hlsl", "main", "ps_4_0", nullptr, &pPSBlob ) )
			return false;
		hr = device->CreatePixelShader(
			pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize(),
			nullptr, &psMain );
		pPSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// トゥーン版ピクセルシェーダーのコンパイル（TOON マクロ有効）
		//==============================================================================
		static const D3D_SHADER_MACRO toonDefines[] = { { "TOON", "1" }, { nullptr, nullptr } };
		if ( !CompileShaderBlob( L"basic_ps.hlsl", "main", "ps_4_0", toonDefines, &pPSBlob ) )
			return false;
		hr = device->CreatePixelShader(
			pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize(),
			nullptr, &psToon );
		pPSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 輪郭線用頂点シェーダーのコンパイル（OUTLINE マクロ有効、レイアウトは既存を共用）
		//==============================================================================
		static const D3D_SHADER_MACRO outlineDefines[] = { { "OUTLINE", "1" }, { nullptr, nullptr } };
		ID3DBlob* pOutlineVSBlob = nullptr;
		if ( !CompileShaderBlob( L"skinning_vs.hlsl", "main", "vs_4_0", outlineDefines, &pOutlineVSBlob ) )
			return false;
		hr = device->CreateVertexShader(
			pOutlineVSBlob->GetBufferPointer(), pOutlineVSBlob->GetBufferSize(),
			nullptr, &vsOutline );
		pOutlineVSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 輪郭線用ピクセルシェーダーのコンパイル
		//==============================================================================
		if ( !CompileShaderBlob( L"outline_ps.hlsl", "main", "ps_4_0", nullptr, &pPSBlob ) )
			return false;
		hr = device->CreatePixelShader(
			pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize(),
			nullptr, &psOutline );
		pPSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// トゥーン用ランプテクスチャ読み込み（256x1 BMP、横軸=N・L、暗部→明部）
		//==============================================================================
		{
			std::wstring rampPath;
			if ( !ResolveShaderPath( L"toon_ramp.bmp", &rampPath ) ) rampPath = L"toon_ramp.bmp";
			HBITMAP hBmp = (HBITMAP)LoadImageW( nullptr, rampPath.c_str(), IMAGE_BITMAP,
			                                    0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION );
			if ( hBmp == nullptr ) {
				OutputDebugStringA( "AppRenderer: toon_ramp.bmp load failed\n" );
				return false;
			}
			DIBSECTION dib = {};
			GetObject( hBmp, sizeof(dib), &dib );
			int w   = dib.dsBm.bmWidth;
			int h   = dib.dsBm.bmHeight;
			int bpp = dib.dsBm.bmBitsPixel;
			if ( h != 1 || ( bpp != 24 && bpp != 32 ) || dib.dsBm.bmBits == nullptr ) {
				DeleteObject( hBmp );
				OutputDebugStringA( "AppRenderer: toon_ramp.bmp format invalid\n" );
				return false;
			}
			// BGR(A) → RGBA 変換
			const unsigned char* pSrc = (const unsigned char*)dib.dsBm.bmBits;
			std::vector<unsigned char> rgba( (size_t)w * 4 );
			for ( int x = 0; x < w; x++ ) {
				const unsigned char* s = pSrc + x * ( bpp / 8 );
				rgba[x*4+0] = s[2];
				rgba[x*4+1] = s[1];
				rgba[x*4+2] = s[0];
				rgba[x*4+3] = 255;
			}
			D3D11_TEXTURE2D_DESC td = {};
			td.Width            = (UINT)w;
			td.Height           = 1;
			td.MipLevels        = 1;
			td.ArraySize        = 1;
			td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
			td.SampleDesc.Count = 1;
			td.Usage            = D3D11_USAGE_IMMUTABLE;
			td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
			D3D11_SUBRESOURCE_DATA initData = {};
			initData.pSysMem     = rgba.data();
			initData.SysMemPitch = (UINT)( w * 4 );
			ID3D11Texture2D* pTex = nullptr;
			hr = device->CreateTexture2D( &td, &initData, &pTex );
			DeleteObject( hBmp );
			if ( FAILED( hr ) ) return false;
			hr = device->CreateShaderResourceView( pTex, nullptr, &toonRampSRV );
			pTex->Release();
			if ( FAILED( hr ) ) return false;
		}

		//==============================================================================
		// 定数バッファ生成
		//==============================================================================
		D3D11_BUFFER_DESC cbd = {};
		cbd.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
		cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		cbd.Usage          = D3D11_USAGE_DYNAMIC;

		cbd.ByteWidth = sizeof(CBPerFrame);
		hr = device->CreateBuffer( &cbd, nullptr, &cbPerFrame );
		if ( FAILED( hr ) ) return false;

		cbd.ByteWidth = sizeof(CBPerObject);
		hr = device->CreateBuffer( &cbd, nullptr, &cbPerObject );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// リニアサンプラー生成
		//==============================================================================
		D3D11_SAMPLER_DESC sd2 = {};
		sd2.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sd2.AddressU       = D3D11_TEXTURE_ADDRESS_WRAP;
		sd2.AddressV       = D3D11_TEXTURE_ADDRESS_WRAP;
		sd2.AddressW       = D3D11_TEXTURE_ADDRESS_WRAP;
		sd2.MaxAnisotropy  = 1;
		sd2.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
		sd2.MaxLOD         = D3D11_FLOAT32_MAX;
		hr = device->CreateSamplerState( &sd2, &linearSampler );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// クランプサンプラー生成（ランプテクスチャ用）
		//==============================================================================
		D3D11_SAMPLER_DESC sd3 = {};
		sd3.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sd3.AddressU       = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd3.AddressV       = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd3.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd3.MaxAnisotropy  = 1;
		sd3.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
		sd3.MaxLOD         = D3D11_FLOAT32_MAX;
		hr = device->CreateSamplerState( &sd3, &clampSampler );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// ラスタライザーステート生成（通常 / ミラーメッシュ用）
		//==============================================================================
		D3D11_RASTERIZER_DESC rd = {};
		rd.FillMode        = D3D11_FILL_SOLID;
		rd.CullMode        = D3D11_CULL_BACK;
		rd.DepthClipEnable = TRUE;
		rd.FrontCounterClockwise = FALSE;
		hr = device->CreateRasterizerState( &rd, &rasterizerNormal );
		if ( FAILED( hr ) ) return false;
		context->RSSetState( rasterizerNormal );

		rd.FrontCounterClockwise = TRUE;
		hr = device->CreateRasterizerState( &rd, &rasterizerFlipped );
		if ( FAILED( hr ) ) return false;

		rd.FrontCounterClockwise = FALSE;
		rd.CullMode              = D3D11_CULL_FRONT;
		hr = device->CreateRasterizerState( &rd, &rasterizerFrontCull );
		if ( FAILED( hr ) ) return false;

		rd.FrontCounterClockwise = TRUE;
		hr = device->CreateRasterizerState( &rd, &rasterizerFrontCullFlipped );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 床専用ラスタライザーステート（CULL_NONE）
		//==============================================================================
		rd.FrontCounterClockwise = FALSE;
		rd.CullMode              = D3D11_CULL_NONE;
		hr = device->CreateRasterizerState( &rd, &rasterizerFloor );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 両面描画用ラスタライザーステート（CULL_NONE）
		//==============================================================================
		rd.FillMode              = D3D11_FILL_SOLID;
		rd.DepthClipEnable       = TRUE;
		rd.CullMode              = D3D11_CULL_NONE;
		rd.FrontCounterClockwise = FALSE;
		hr = device->CreateRasterizerState( &rd, &rasterizerDoubleSided );
		if ( FAILED( hr ) ) return false;

		rd.FrontCounterClockwise = TRUE;
		hr = device->CreateRasterizerState( &rd, &rasterizerDoubleSidedFlipped );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// シャドウパス用頂点シェーダーのコンパイル
		//==============================================================================
		ID3DBlob* pShadowVSBlob = nullptr;
		if ( !CompileShaderBlob( L"shadow_vs.hlsl", "main", "vs_4_0", nullptr, &pShadowVSBlob ) )
			return false;
		hr = device->CreateVertexShader(
			pShadowVSBlob->GetBufferPointer(), pShadowVSBlob->GetBufferSize(),
			nullptr, &shadowVS );
		pShadowVSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// シャドウマップ用テクスチャ / DSV / SRV 生成（2048x2048）
		//==============================================================================
		D3D11_TEXTURE2D_DESC shadowTexDesc = {};
		shadowTexDesc.Width            = kShadowMapSize;
		shadowTexDesc.Height           = kShadowMapSize;
		shadowTexDesc.MipLevels        = 1;
		shadowTexDesc.ArraySize        = 1;
		shadowTexDesc.Format           = DXGI_FORMAT_R32_TYPELESS;
		shadowTexDesc.SampleDesc.Count = 1;
		shadowTexDesc.Usage            = D3D11_USAGE_DEFAULT;
		shadowTexDesc.BindFlags        = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;

		ID3D11Texture2D* pShadowTex = nullptr;
		hr = device->CreateTexture2D( &shadowTexDesc, nullptr, &pShadowTex );
		if ( FAILED( hr ) ) return false;

		D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
		dsvDesc.Format        = DXGI_FORMAT_D32_FLOAT;
		dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		hr = device->CreateDepthStencilView( pShadowTex, &dsvDesc, &shadowDSV );
		if ( FAILED( hr ) ) { pShadowTex->Release(); return false; }

		D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Format                    = DXGI_FORMAT_R32_FLOAT;
		srvDesc.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels       = 1;
		hr = device->CreateShaderResourceView( pShadowTex, &srvDesc, &shadowSRV );
		pShadowTex->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 比較サンプラー生成（PCF用）
		//==============================================================================
		D3D11_SAMPLER_DESC sdShadow = {};
		sdShadow.Filter         = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
		sdShadow.AddressU       = D3D11_TEXTURE_ADDRESS_BORDER;
		sdShadow.AddressV       = D3D11_TEXTURE_ADDRESS_BORDER;
		sdShadow.AddressW       = D3D11_TEXTURE_ADDRESS_BORDER;
		sdShadow.BorderColor[0] = sdShadow.BorderColor[1] = sdShadow.BorderColor[2] = sdShadow.BorderColor[3] = 1.0f;
		sdShadow.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
		sdShadow.MaxLOD         = D3D11_FLOAT32_MAX;
		hr = device->CreateSamplerState( &sdShadow, &shadowSampler );
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 影無効時用の 1x1 深度1.0 テクスチャ SRV
		// （旧 SaveOrthographicViews と同じ: 深度値 1.0 → 常に影なし）
		//==============================================================================
		{
			float whiteDepth = 1.0f;
			D3D11_TEXTURE2D_DESC wdesc = {};
			wdesc.Width            = 1;
			wdesc.Height           = 1;
			wdesc.MipLevels        = 1;
			wdesc.ArraySize        = 1;
			wdesc.Format           = DXGI_FORMAT_R32_FLOAT;
			wdesc.SampleDesc.Count = 1;
			wdesc.Usage            = D3D11_USAGE_IMMUTABLE;
			wdesc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

			D3D11_SUBRESOURCE_DATA wInit = { &whiteDepth, sizeof(float), 0 };
			ID3D11Texture2D* pWhiteTex = nullptr;
			hr = device->CreateTexture2D( &wdesc, &wInit, &pWhiteTex );
			if ( FAILED( hr ) ) return false;
			hr = device->CreateShaderResourceView( pWhiteTex, nullptr, &whiteDepthSRV );
			pWhiteTex->Release();
			if ( FAILED( hr ) ) return false;
		}

		//==============================================================================
		// シャドウキャッチャー床用 頂点シェーダーのコンパイル
		//==============================================================================
		ID3DBlob* pFloorVSBlob = nullptr;
		if ( !CompileShaderBlob( L"floor_vs.hlsl", "main", "vs_4_0", nullptr, &pFloorVSBlob ) )
			return false;

		//==============================================================================
		// 床用インプットレイアウト（POSITION float3 のみ）
		//==============================================================================
		D3D11_INPUT_ELEMENT_DESC floorLayout[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};
		hr = device->CreateInputLayout(
			floorLayout, ARRAYSIZE(floorLayout),
			pFloorVSBlob->GetBufferPointer(), pFloorVSBlob->GetBufferSize(),
			&floorInputLayout );
		if ( FAILED( hr ) ) { pFloorVSBlob->Release(); return false; }

		hr = device->CreateVertexShader(
			pFloorVSBlob->GetBufferPointer(), pFloorVSBlob->GetBufferSize(),
			nullptr, &floorVS );
		pFloorVSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// シャドウキャッチャー床用 ピクセルシェーダーのコンパイル
		//==============================================================================
		if ( !CompileShaderBlob( L"floor_ps.hlsl", "main", "ps_4_0", nullptr, &pPSBlob ) )
			return false;
		hr = device->CreatePixelShader(
			pPSBlob->GetBufferPointer(), pPSBlob->GetBufferSize(),
			nullptr, &floorPS );
		pPSBlob->Release();
		if ( FAILED( hr ) ) return false;

		//==============================================================================
		// 床用頂点バッファ生成（y≒0 のクアッド、TRIANGLESTRIP用、POSITIONのみ）
		// データ基準では上は -Y なので、地面 y=0 のわずかに下（+Y 側）に置く
		//==============================================================================
		{
			const float floorY = 0.001f;
			// 大型モデル（翼を広げた大鳥など）の影が床からはみ出さないよう±10単位
			float floorVerts[4][3] = {
				{ -10.0f, floorY, -10.0f },
				{ -10.0f, floorY,  10.0f },
				{  10.0f, floorY, -10.0f },
				{  10.0f, floorY,  10.0f },
			};
			D3D11_BUFFER_DESC vbd = {};
			vbd.ByteWidth = sizeof(floorVerts);
			vbd.Usage     = D3D11_USAGE_IMMUTABLE;
			vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
			D3D11_SUBRESOURCE_DATA vbInit = {};
			vbInit.pSysMem = floorVerts;
			hr = device->CreateBuffer( &vbd, &vbInit, &floorVB );
			if ( FAILED( hr ) ) return false;
		}

		//==============================================================================
		// アルファブレンドステート生成（床の半透明シャドウ描画用）
		//==============================================================================
		D3D11_BLEND_DESC blendDesc = {};
		blendDesc.RenderTarget[0].BlendEnable           = TRUE;
		blendDesc.RenderTarget[0].SrcBlend              = D3D11_BLEND_SRC_ALPHA;
		blendDesc.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
		blendDesc.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
		blendDesc.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ONE;
		blendDesc.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ZERO;
		blendDesc.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
		blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		hr = device->CreateBlendState( &blendDesc, &blendAlpha );
		if ( FAILED( hr ) ) return false;

		return true;
	}

	//==================================================================
	// GPU キャッシュ操作
	//==================================================================
	static void ReleaseMeshGpu( MeshGpu& m )
	{
		if ( m.vb1 ) { m.vb1->Release(); m.vb1 = nullptr; }
		if ( m.vb2 ) { m.vb2->Release(); m.vb2 = nullptr; }
		if ( m.ib )  { m.ib->Release();  m.ib  = nullptr; }
		m.valid = false;
	}

	static void ReleaseAssetGpu( AssetGpu& gpu )
	{
		for ( MeshGpu& m : gpu.meshes ) {
			if ( m.vb1 ) { m.vb1->Release(); m.vb1 = nullptr; }
			if ( m.vb2 ) { m.vb2->Release(); m.vb2 = nullptr; }
			if ( m.ib )  { m.ib->Release();  m.ib  = nullptr; }
		}
		for ( ID3D11ShaderResourceView*& srv : gpu.textures ) {
			if ( srv ) { srv->Release(); srv = nullptr; }
		}
		gpu.meshes.clear();
		gpu.textures.clear();
	}

	void PruneCache()
	{
		for ( auto it = cache.begin(); it != cache.end(); ) {
			if ( it->second.asset.expired() ) {
				ReleaseAssetGpu( it->second );
				it = cache.erase( it );
			} else {
				++it;
			}
		}
	}

	HRESULT CreateImmutableBuffer( D3D11_BIND_FLAG bindFlags, const void* data,
	                               UINT byteWidth, ID3D11Buffer** out )
	{
		if ( !data || byteWidth == 0 || !out ) return E_FAIL;
		D3D11_BUFFER_DESC bd = {};
		bd.ByteWidth = byteWidth;
		bd.Usage     = D3D11_USAGE_IMMUTABLE;
		bd.BindFlags = bindFlags;
		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = data;
		return device->CreateBuffer( &bd, &initData, out );
	}

	ID3D11ShaderResourceView* CreateTextureSrv( const ewhm::TextureView& tv )
	{
		if ( !tv.pixels || tv.width <= 0 || tv.height <= 0 ) return nullptr;

		DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
		int pitch = 0;
		int rows  = tv.height;
		switch ( tv.format ) {
		case ewhm::TextureFormat::BC1:
			fmt   = DXGI_FORMAT_BC1_UNORM;
			pitch = ( ( tv.width + 3 ) / 4 ) * 8;
			rows  = ( tv.height + 3 ) / 4;
			break;
		case ewhm::TextureFormat::BC2:
			fmt   = DXGI_FORMAT_BC2_UNORM;
			pitch = ( ( tv.width + 3 ) / 4 ) * 16;
			rows  = ( tv.height + 3 ) / 4;
			break;
		case ewhm::TextureFormat::BGRA8:
		default:
			fmt   = DXGI_FORMAT_B8G8R8A8_UNORM;
			pitch = tv.width * 4;
			rows  = tv.height;
			break;
		}
		const size_t required = (size_t)pitch * (size_t)rows;
		if ( tv.size < required ) return nullptr;

		D3D11_TEXTURE2D_DESC td = {};
		td.Width            = (UINT)tv.width;
		td.Height           = (UINT)tv.height;
		td.MipLevels        = 1;
		td.ArraySize        = 1;
		td.Format           = fmt;
		td.SampleDesc.Count = 1;
		td.Usage            = D3D11_USAGE_IMMUTABLE;
		td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem          = tv.pixels;
		initData.SysMemPitch      = (UINT)pitch;
		initData.SysMemSlicePitch = 0;

		ID3D11Texture2D* pTex = nullptr;
		if ( FAILED( device->CreateTexture2D( &td, &initData, &pTex ) ) ) return nullptr;

		ID3D11ShaderResourceView* srv = nullptr;
		HRESULT hr = device->CreateShaderResourceView( pTex, nullptr, &srv );
		pTex->Release();
		if ( FAILED( hr ) ) return nullptr;
		return srv;
	}

	void BuildAssetGpu( const ewhm::ModelAsset& asset, AssetGpu& gpu )
	{
		const int meshCount = asset.GetMeshCount();
		gpu.meshes.reserve( meshCount > 0 ? (size_t)meshCount : 0 );
		for ( int i = 0; i < meshCount; ++i ) {
			ewhm::MeshView mv = asset.GetMesh( i );
			MeshGpu mg;
			mg.mirrored = mv.mirrored;
			mg.subsets  = mv.subsets;
			if ( mv.boneTable && mv.boneTableCount > 0 ) {
				mg.boneTable.assign( mv.boneTable, mv.boneTable + mv.boneTableCount );
			}
			mg.faceCount = 0;
			for ( const ewhm::SubsetView& sv : mg.subsets ) {
				if ( sv.topology == ewhm::Topology::TriangleStrip ) {
					if ( sv.indexCount >= 2 ) mg.faceCount += (unsigned long)( sv.indexCount - 2 );
				} else {
					mg.faceCount += (unsigned long)( sv.indexCount / 3 );
				}
			}

			bool ok = true;
			if ( mv.vertexCount > 0 && mv.vertices1 && mv.vertices2 ) {
				const UINT vbBytes = mv.vertexCount * (UINT)sizeof( ewhm::SkinVertex );
				if ( FAILED( CreateImmutableBuffer( D3D11_BIND_VERTEX_BUFFER, mv.vertices1, vbBytes, &mg.vb1 ) ) )
					ok = false;
				if ( FAILED( CreateImmutableBuffer( D3D11_BIND_VERTEX_BUFFER, mv.vertices2, vbBytes, &mg.vb2 ) ) )
					ok = false;
			} else {
				ok = false;
			}
			if ( mv.indexCount > 0 && mv.indices ) {
				const UINT ibBytes = mv.indexCount * (UINT)sizeof( uint16_t );
				if ( FAILED( CreateImmutableBuffer( D3D11_BIND_INDEX_BUFFER, mv.indices, ibBytes, &mg.ib ) ) )
					ok = false;
			} else {
				ok = false;
			}

			mg.valid = ok && !mg.subsets.empty();
			if ( !mg.valid ) {
				// 使えないメッシュのバッファは残さない
				if ( mg.vb1 ) { mg.vb1->Release(); mg.vb1 = nullptr; }
				if ( mg.vb2 ) { mg.vb2->Release(); mg.vb2 = nullptr; }
				if ( mg.ib )  { mg.ib->Release();  mg.ib  = nullptr; }
			}
			gpu.meshes.push_back( std::move( mg ) );
		}

		const int texCount = asset.GetTextureCount();
		gpu.textures.reserve( texCount > 0 ? (size_t)texCount : 0 );
		for ( int i = 0; i < texCount; ++i ) {
			ewhm::TextureView tv = asset.GetTexture( i );
			gpu.textures.push_back( CreateTextureSrv( tv ) );
		}
	}

	AssetGpu* FindOrCreateAssetGpu( const std::shared_ptr<ewhm::ModelAsset>& asset )
	{
		if ( !asset ) return nullptr;
		const ewhm::ModelAsset* key = asset.get();
		auto it = cache.find( key );
		if ( it != cache.end() ) {
			if ( !it->second.asset.expired() ) return &it->second;
			ReleaseAssetGpu( it->second );
			cache.erase( it );
		}
		AssetGpu gpu;
		gpu.asset = asset;
		BuildAssetGpu( *asset, gpu );
		auto inserted = cache.emplace( key, std::move( gpu ) );
		return &inserted.first->second;
	}

	//==================================================================
	// ライト行列
	//==================================================================
	void ComputeFallbackLightMatrices( const D3DXVECTOR3& lightDir,
	                                   D3DXMATRIX& outView, D3DXMATRIX& outProj ) const
	{
		const Camera& cam = owner->camera;
		D3DXVECTOR3 lightPos = cam.at + 1.5f * ( -lightDir );
		XMStoreFloat4x4( &outView, XMMatrixLookAtRH( XMLoadFloat3( &lightPos ), XMLoadFloat3( &cam.at ), XMLoadFloat3( &cam.up ) ) );
		XMStoreFloat4x4( static_cast<XMFLOAT4X4*>( &outProj ),
		                 XMMatrixOrthographicRH( 4.0f, 4.0f, 0.1f, 10.0f ) );
	}

	void ComputeShadowLightMatrices( const std::vector<ewhm::ModelInstance*>& visible,
	                                 const D3DXVECTOR3& lightDir,
	                                 D3DXMATRIX& outView, D3DXMATRIX& outProj ) const
	{
		bool any = false;
		D3DXVECTOR3 vMin(  FLT_MAX,  FLT_MAX,  FLT_MAX );
		D3DXVECTOR3 vMax( -FLT_MAX, -FLT_MAX, -FLT_MAX );
		for ( ewhm::ModelInstance* inst : visible ) {
			if ( !inst ) continue;
			D3DXVECTOR3 bmin, bmax;
			if ( inst->GetBoneBounds( &bmin, &bmax ) ) {
				if ( bmin.x < vMin.x ) vMin.x = bmin.x;
				if ( bmin.y < vMin.y ) vMin.y = bmin.y;
				if ( bmin.z < vMin.z ) vMin.z = bmin.z;
				if ( bmax.x > vMax.x ) vMax.x = bmax.x;
				if ( bmax.y > vMax.y ) vMax.y = bmax.y;
				if ( bmax.z > vMax.z ) vMax.z = bmax.z;
				any = true;
			}
		}
		if ( !any ) {
			// フォールバック: 従来の固定視錐台（4x4単位・距離1.5）
			ComputeFallbackLightMatrices( lightDir, outView, outProj );
			return;
		}

		// ボーン位置AABBは頂点（羽先・髪など）を含まないため余白を加える
		D3DXVECTOR3 ext = vMax - vMin;
		float maxExt = ext.x > ext.y ? ext.x : ext.y;
		maxExt = maxExt > ext.z ? maxExt : ext.z;
		float pad = maxExt * 0.35f;
		pad = pad > 0.5f ? pad : 0.5f;
		vMin -= D3DXVECTOR3( pad, pad, pad );
		vMax += D3DXVECTOR3( pad, pad, pad );

		// AABBを包含する境界球
		D3DXVECTOR3 center = ( vMin + vMax ) * 0.5f;
		D3DXVECTOR3 half   = ( vMax - vMin ) * 0.5f;
		float radius = D3DXVec3Length( &half );

		// ライト視点: 境界球の外側 (radius + 1.0) からモデル中心を見る
		float dist = radius + 1.0f;
		D3DXVECTOR3 lightPos = center + dist * ( -lightDir );

		// ライトがほぼ真下向きだと up=(0,1,0) と視線が平行になり
		// LookAt が退化するため、そのときは Z 軸を up に使う
		const D3DXVECTOR3 up = ( fabsf( lightDir.y ) > 0.99f )
			? D3DXVECTOR3( 0.f, 0.f, 1.f )
			: owner->camera.up;
		XMStoreFloat4x4( &outView, XMMatrixLookAtRH( XMLoadFloat3( &lightPos ), XMLoadFloat3( &center ), XMLoadFloat3( &up ) ) );

		// far: 中心の先 radius 分に加え、床(y=0)まで届く距離と余白を確保
		// 床までの距離は lightDir に沿った符号付き距離で求める
		float floorDist = 0.f;
		if ( fabsf( lightDir.y ) > 1e-4f ) {
			floorDist = -center.y / lightDir.y;
			if ( floorDist < 0.f ) floorDist = 0.f;
		}
		float farZ = dist + radius + floorDist + 2.0f;
		XMStoreFloat4x4( static_cast<XMFLOAT4X4*>( &outProj ),
		                 XMMatrixOrthographicRH( radius * 2.0f, radius * 2.0f, 0.1f, farZ ) );
	}

	//==================================================================
	// 定数バッファのアップロード
	//==================================================================
	void UploadPerFrame( const D3DXMATRIX& view, const D3DXMATRIX& proj,
	                     const D3DXVECTOR3& eye, const D3DXVECTOR3& lightDir,
	                     const D3DXMATRIX& lv, const D3DXMATRIX& lp )
	{
		D3D11_MAPPED_SUBRESOURCE msr = {};
		if ( SUCCEEDED( context->Map( cbPerFrame, 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
			CBPerFrame* pF    = static_cast<CBPerFrame*>( msr.pData );
			const Light& l    = owner->light;
			pF->matView       = static_cast<const XMFLOAT4X4&>( view );
			pF->matProj       = static_cast<const XMFLOAT4X4&>( proj );
			pF->lightDir      = XMFLOAT4( lightDir.x, lightDir.y, lightDir.z, 0.f );
			pF->lightDiffuse  = XMFLOAT4( l.diffuse[0],  l.diffuse[1],  l.diffuse[2],  l.diffuse[3] );
			pF->lightAmbient  = XMFLOAT4( l.ambient[0],  l.ambient[1],  l.ambient[2],  l.ambient[3] );
			pF->lightSpecular = XMFLOAT4( l.specular[0], l.specular[1], l.specular[2], l.specular[3] );
			pF->eyePos        = XMFLOAT4( eye.x, eye.y, eye.z, 1.f );
			pF->matLightView  = static_cast<const XMFLOAT4X4&>( lv );
			pF->matLightProj  = static_cast<const XMFLOAT4X4&>( lp );
			context->Unmap( cbPerFrame, 0 );
		}
		ID3D11Buffer* cbf = cbPerFrame;
		context->VSSetConstantBuffers( 0, 1, &cbf );
		context->PSSetConstantBuffers( 0, 1, &cbf );
	}

	void UploadPerObject( const D3DXMATRIX& world,
	                      const std::vector<D3DXMATRIX>& skin,
	                      const MeshGpu& mg )
	{
		D3D11_MAPPED_SUBRESOURCE msr = {};
		if ( SUCCEEDED( context->Map( cbPerObject, 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
			CBPerObject* pO = static_cast<CBPerObject*>( msr.pData );
			pO->matWorld = static_cast<const XMFLOAT4X4&>( world );

			// 未使用スロットを単位行列で埋めて NaN 混入を防ぐ
			D3DXMATRIX ident;
			D3DXMatrixIdentity( &ident );
			for ( int i = 0; i < 128; ++i ) {
				pO->boneMatrices[i] = static_cast<const XMFLOAT4X4&>( ident );
			}
			const int count = mg.boneTable.size() < 128 ? (int)mg.boneTable.size() : 128;
			for ( int i = 0; i < count; ++i ) {
				const uint16_t g = mg.boneTable[(size_t)i];
				if ( (size_t)g < skin.size() ) {
					pO->boneMatrices[i] = static_cast<const XMFLOAT4X4&>( skin[(size_t)g] );
				}
			}
			context->Unmap( cbPerObject, 0 );
		}
		ID3D11Buffer* cbo = cbPerObject;
		context->VSSetConstantBuffers( 1, 1, &cbo );
	}

	//==================================================================
	// 描画ヘルパー
	//==================================================================
	ID3D11RasterizerState* PickRasterizer( bool mirrored, bool doubleSided ) const
	{
		if ( doubleSided ) {
			return mirrored ? rasterizerDoubleSidedFlipped : rasterizerDoubleSided;
		}
		return mirrored ? rasterizerFlipped : rasterizerNormal;
	}

	void BindMesh( const MeshGpu& mg )
	{
		UINT strides[2] = { (UINT)sizeof( ewhm::SkinVertex ), (UINT)sizeof( ewhm::SkinVertex ) };
		UINT offsets[2] = { 0, 0 };
		ID3D11Buffer* vbs[2] = { mg.vb1, mg.vb2 };
		context->IASetVertexBuffers( 0, 2, vbs, strides, offsets );
		context->IASetIndexBuffer( mg.ib, DXGI_FORMAT_R16_UINT, 0 );
	}

	ID3D11ShaderResourceView* GetSubsetSrv( const AssetGpu& gpu, const ewhm::SubsetView& sv ) const
	{
		if ( sv.texture < 0 || (size_t)sv.texture >= gpu.textures.size() ) return nullptr;
		return gpu.textures[(size_t)sv.texture];
	}

	void BeginShadowPass()
	{
		// シャドウSRVをPS slot1から外す（同時バインド防止）
		ID3D11ShaderResourceView* pNullSRV = nullptr;
		context->PSSetShaderResources( 1, 1, &pNullSRV );

		// カラーターゲットなしでシャドウDSVのみセット
		ID3D11RenderTargetView* pNullRTV = nullptr;
		context->OMSetRenderTargets( 1, &pNullRTV, shadowDSV );
		context->ClearDepthStencilView( shadowDSV, D3D11_CLEAR_DEPTH, 1.0f, 0 );

		D3D11_VIEWPORT vp = {};
		vp.Width    = (FLOAT)kShadowMapSize;
		vp.Height   = (FLOAT)kShadowMapSize;
		vp.MaxDepth = 1.0f;
		context->RSSetViewports( 1, &vp );
	}

	void EndShadowPass()
	{
		context->OMSetRenderTargets( 1, &rtv, dsv );

		D3D11_VIEWPORT vp = {};
		vp.Width    = (FLOAT)width;
		vp.Height   = (FLOAT)height;
		vp.MaxDepth = 1.0f;
		context->RSSetViewports( 1, &vp );
	}

	void DrawShadow( const std::vector<ewhm::ModelInstance*>& visible )
	{
		context->VSSetShader( shadowVS, nullptr, 0 );
		context->PSSetShader( nullptr, nullptr, 0 );
		context->IASetInputLayout( inputLayout );
		ID3D11Buffer* cbf = cbPerFrame;
		context->VSSetConstantBuffers( 0, 1, &cbf );

		for ( ewhm::ModelInstance* inst : visible ) {
			if ( !inst ) continue;
			const std::shared_ptr<ewhm::ModelAsset>& asset = inst->GetAsset();
			AssetGpu* gpu = FindOrCreateAssetGpu( asset );
			if ( !gpu ) continue;

			const D3DXMATRIX world = inst->GetWorldMatrix();
			const std::vector<D3DXMATRIX>& skin = inst->GetSkinMatrices();
			for ( const MeshGpu& mg : gpu->meshes ) {
				if ( !mg.valid ) continue;
				UploadPerObject( world, skin, mg );
				context->RSSetState( PickRasterizer( mg.mirrored, owner->options.doubleSided ) );
				BindMesh( mg );
				for ( const ewhm::SubsetView& sv : mg.subsets ) {
					if ( sv.indexCount == 0 ) continue;
					context->IASetPrimitiveTopology( ToD3D11Topology( sv.topology ) );
					context->DrawIndexed( sv.indexCount, sv.indexStart, 0 );
				}
			}
		}
	}

	unsigned long DrawMain( const std::vector<ewhm::ModelInstance*>& visible,
	                        ID3D11ShaderResourceView* shadowSrv )
	{
		unsigned long polys = 0;
		const RenderOptions& opt = owner->options;

		// ---- 固定シェーダー設定 ----
		context->VSSetShader( vsMain, nullptr, 0 );
		context->PSSetShader( opt.toon ? psToon : psMain, nullptr, 0 );
		context->IASetInputLayout( inputLayout );
		ID3D11SamplerState* smp = linearSampler;
		context->PSSetSamplers( 0, 1, &smp );
		ID3D11ShaderResourceView* ramp = toonRampSRV;
		context->PSSetShaderResources( 2, 1, &ramp );
		ID3D11SamplerState* clampSmp = clampSampler;
		context->PSSetSamplers( 2, 1, &clampSmp );
		context->PSSetShaderResources( 1, 1, &shadowSrv );
		ID3D11SamplerState* shadowSmp = shadowSampler;
		context->PSSetSamplers( 1, 1, &shadowSmp );

		for ( ewhm::ModelInstance* inst : visible ) {
			if ( !inst ) continue;
			const std::shared_ptr<ewhm::ModelAsset>& asset = inst->GetAsset();
			AssetGpu* gpu = FindOrCreateAssetGpu( asset );
			if ( !gpu ) continue;

			const D3DXMATRIX world = inst->GetWorldMatrix();
			const std::vector<D3DXMATRIX>& skin = inst->GetSkinMatrices();
			for ( const MeshGpu& mg : gpu->meshes ) {
				if ( !mg.valid ) continue;

				// ---- CBPerObject: ワールド行列 + ボーンパレット ----
				UploadPerObject( world, skin, mg );

				// ---- カリング方向（ミラーメッシュは反転、両面表示時はCULL_NONE） ----
				context->RSSetState( PickRasterizer( mg.mirrored, opt.doubleSided ) );

				// ---- IA バインド (VB1 = bone1, VB2 = bone2) ----
				BindMesh( mg );

				for ( const ewhm::SubsetView& sv : mg.subsets ) {
					if ( sv.indexCount == 0 ) continue;
					context->IASetPrimitiveTopology( ToD3D11Topology( sv.topology ) );
					ID3D11ShaderResourceView* srv = GetSubsetSrv( *gpu, sv );
					context->PSSetShaderResources( 0, 1, &srv );
					context->DrawIndexed( sv.indexCount, sv.indexStart, 0 );
				}

				// ---- 輪郭線パス(背面法): 押し出しVS + 前面カリングで背面のみ描画 ----
				if ( opt.outline ) {
					context->VSSetShader( vsOutline, nullptr, 0 );
					context->PSSetShader( psOutline, nullptr, 0 );
					context->RSSetState( mg.mirrored ? rasterizerFrontCullFlipped : rasterizerFrontCull );

					for ( const ewhm::SubsetView& sv : mg.subsets ) {
						if ( sv.indexCount == 0 ) continue;
						context->IASetPrimitiveTopology( ToD3D11Topology( sv.topology ) );
						ID3D11ShaderResourceView* srv = GetSubsetSrv( *gpu, sv );
						context->PSSetShaderResources( 0, 1, &srv );
						context->DrawIndexed( sv.indexCount, sv.indexStart, 0 );
					}
					// 通常シェーダーへ復帰 (RS は次メッシュ先頭で再設定される)
					context->VSSetShader( vsMain, nullptr, 0 );
					context->PSSetShader( opt.toon ? psToon : psMain, nullptr, 0 );
				}

				polys += mg.faceCount;
			}
		}
		return polys;
	}

	void DrawFloorShadow( ID3D11ShaderResourceView* shadowSrv )
	{
		// ---- 入力レイアウト・頂点バッファ・プリミティブトポロジ ----
		context->IASetInputLayout( floorInputLayout );
		UINT stride = sizeof( float ) * 3;
		UINT offset = 0;
		context->IASetVertexBuffers( 0, 1, &floorVB, &stride, &offset );
		context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP );

		// ---- 床用VS/PS設定 ----
		context->VSSetShader( floorVS, nullptr, 0 );
		context->PSSetShader( floorPS, nullptr, 0 );

		// ---- CBPerFrame（VS/PS 両方にバインド） ----
		ID3D11Buffer* cbf = cbPerFrame;
		context->VSSetConstantBuffers( 0, 1, &cbf );
		context->PSSetConstantBuffers( 0, 1, &cbf );

		// ---- シャドウマップ（t1/s1）を明示バインド ----
		context->PSSetShaderResources( 1, 1, &shadowSrv );
		ID3D11SamplerState* shadowSmp = shadowSampler;
		context->PSSetSamplers( 1, 1, &shadowSmp );

		// ---- ラスタライザ（両面描画のCULL_NONEを使用） ----
		context->RSSetState( rasterizerFloor );

		// ---- アルファブレンド有効化して描画、終了後は不透明描画に復帰 ----
		context->OMSetBlendState( blendAlpha, nullptr, 0xffffffff );
		context->Draw( 4, 0 );
		context->OMSetBlendState( nullptr, nullptr, 0xffffffff );

		// ---- ラスタライザを通常状態に復帰 ----
		context->RSSetState( rasterizerNormal );
	}

	//==================================================================
	// ビュー・射影行列計算（Render と GetViewProj の共通経路）
	//==================================================================
	void ComputeViewProj( D3DXMATRIX& view, D3DXMATRIX& proj ) const
	{
		const Camera& cam = owner->camera;
		XMStoreFloat4x4( &view, XMMatrixLookAtRH( XMLoadFloat3( &cam.eye ), XMLoadFloat3( &cam.at ), XMLoadFloat3( &cam.up ) ) );
		const float aspect = ( height > 0 ) ? (float)width / (float)height : 1.f;
		XMStoreFloat4x4( &proj, XMMatrixPerspectiveFovRH( cam.fovY, aspect, cam.nearZ, cam.farZ ) );
	}

	//==================================================================
	// フレーム描画
	//==================================================================
	unsigned long Render( ewhm::Scene& scene )
	{
		if ( !device || !context || !rtv || !dsv ) return 0;

		// 失効したアセットの GPU リソースを解放
		PruneCache();

		std::vector<ewhm::ModelInstance*> visible;
		for ( ewhm::ModelInstance* inst : scene.GetInstances() ) {
			if ( inst && inst->IsVisible() ) visible.push_back( inst );
		}

		const Camera& cam = owner->camera;
		D3DXMATRIX view, proj;
		ComputeViewProj( view, proj );

		const D3DXVECTOR3 lightDir = NormalizeLightDirection( owner->light );
		if ( owner->options.shadows ) {
			ComputeShadowLightMatrices( visible, lightDir, lightView, lightProj );
		} else {
			ComputeFallbackLightMatrices( lightDir, lightView, lightProj );
		}

		UploadPerFrame( view, proj, cam.eye, lightDir, lightView, lightProj );

		// Pass1: シャドウパス
		if ( owner->options.shadows ) {
			BeginShadowPass();
			DrawShadow( visible );
			EndShadowPass();
		}

		// Pass2: メインパス（影無効時は深度1.0の白テクスチャで影なし）
		ID3D11ShaderResourceView* shadowSrv =
			owner->options.shadows ? shadowSRV : whiteDepthSRV;
		unsigned long polys = DrawMain( visible, shadowSrv );

		// Pass3: シャドウキャッチャー床
		if ( owner->options.floorShadow ) {
			DrawFloorShadow( shadowSrv );
		}

		// Pass4: 外部エフェクトパス（未設定なら何もしない）
		if ( effectPass ) effectPass( context, view, proj );
		return polys;
	}

	//==================================================================
	// 4面図保存（旧 Render.cpp:SaveOrthographicViews 相当）
	//==================================================================
	bool SaveOrthographicViews( ewhm::Scene& scene, const char* outDir )
	{
		if ( !device || !context || !rtv || !dsv || !outDir ) return false;

		// 対象: 可視インスタンス
		std::vector<ewhm::ModelInstance*> visible;
		for ( ewhm::ModelInstance* inst : scene.GetInstances() ) {
			if ( inst && inst->IsVisible() && inst->GetAsset() ) visible.push_back( inst );
		}
		if ( visible.empty() ) return false;

		// バインドポーズで描くため一時シーンへアセットと Transform をコピーして追加
		ewhm::Scene tmpScene;
		for ( ewhm::ModelInstance* src : visible ) {
			tmpScene.AddInstance( src->GetAsset(), src->transform );
		}

		PruneCache();

		// 状態退避
		const Camera savedCamera = owner->camera;
		const RenderOptions savedOptions = owner->options;
		owner->options.shadows = false;
		owner->options.floorShadow = false;

		const int W = 1024, H = 1024;

		//----------------------------------------------------------
		// オフスクリーン カラー RT 作成（RGBA8、PNG保存用）
		//----------------------------------------------------------
		D3D11_TEXTURE2D_DESC tdesc = {};
		tdesc.Width            = W;
		tdesc.Height           = H;
		tdesc.MipLevels        = 1;
		tdesc.ArraySize        = 1;
		tdesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
		tdesc.SampleDesc.Count = 1;
		tdesc.Usage            = D3D11_USAGE_DEFAULT;
		tdesc.BindFlags        = D3D11_BIND_RENDER_TARGET;

		ID3D11Texture2D* pColorTex = nullptr;
		ID3D11RenderTargetView* pRTV = nullptr;
		if ( FAILED( device->CreateTexture2D( &tdesc, nullptr, &pColorTex ) ) ) {
			owner->camera = savedCamera; owner->options = savedOptions;
			return false;
		}
		if ( FAILED( device->CreateRenderTargetView( pColorTex, nullptr, &pRTV ) ) ) {
			pColorTex->Release();
			owner->camera = savedCamera; owner->options = savedOptions;
			return false;
		}

		//----------------------------------------------------------
		// 深度バッファ作成
		//----------------------------------------------------------
		D3D11_TEXTURE2D_DESC ddesc = tdesc;
		ddesc.Format    = DXGI_FORMAT_D32_FLOAT;
		ddesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

		ID3D11Texture2D* pDepthTex = nullptr;
		ID3D11DepthStencilView* pDSV = nullptr;
		if ( FAILED( device->CreateTexture2D( &ddesc, nullptr, &pDepthTex ) ) ) {
			pRTV->Release(); pColorTex->Release();
			owner->camera = savedCamera; owner->options = savedOptions;
			return false;
		}
		if ( FAILED( device->CreateDepthStencilView( pDepthTex, nullptr, &pDSV ) ) ) {
			pDepthTex->Release(); pRTV->Release(); pColorTex->Release();
			owner->camera = savedCamera; owner->options = savedOptions;
			return false;
		}

		//----------------------------------------------------------
		// 正射影行列設定（キャラ全高をカバー）
		//----------------------------------------------------------
		D3DXMATRIX orthoProj;
		XMStoreFloat4x4( static_cast<XMFLOAT4X4*>( &orthoProj ),
		                 XMMatrixOrthographicRH( 2.8f, 2.8f, 0.1f, 20.f ) );

		//----------------------------------------------------------
		// ビューポートをオフスクリーンサイズに設定
		//----------------------------------------------------------
		D3D11_VIEWPORT vp = {};
		vp.Width    = (float)W;
		vp.Height   = (float)H;
		vp.MaxDepth = 1.0f;
		context->RSSetViewports( 1, &vp );

		//----------------------------------------------------------
		// 4方向レンダリング＆PNG保存（RH ビューなのでキャプチャ結果をそのまま保存。水平反転なし）
		//----------------------------------------------------------
		const float atY = owner->camera.at.y;
		const D3DXVECTOR3 orthoAt( 0.f, atY, 0.f );

		struct ViewDef { D3DXVECTOR3 eye; const char* suffix; };
		const ViewDef views[] = {
			{ D3DXVECTOR3(  5.f, atY,  0.f ), "front" },
			{ D3DXVECTOR3( -5.f, atY,  0.f ), "back"  },
			{ D3DXVECTOR3(  0.f, atY,  5.f ), "left"  },
			{ D3DXVECTOR3(  0.f, atY, -5.f ), "right" },
		};

		const D3DXVECTOR3 lightDir = NormalizeLightDirection( owner->light );
		const std::vector<ewhm::ModelInstance*>& tmpInstances = tmpScene.GetInstances();

		bool result = true;
		for ( const ViewDef& v : views ) {
			D3DXMATRIX view;
			XMStoreFloat4x4( &view, XMMatrixLookAtRH( XMLoadFloat3( &v.eye ), XMLoadFloat3( &orthoAt ), XMLoadFloat3( &owner->camera.up ) ) );
			UploadPerFrame( view, orthoProj, v.eye, lightDir, lightView, lightProj );

			context->OMSetRenderTargets( 1, &pRTV, pDSV );
			const float clearColor[] = { 0.f, 0.f, 0.f, 0.f };
			context->ClearRenderTargetView( pRTV, clearColor );
			context->ClearDepthStencilView( pDSV, D3D11_CLEAR_DEPTH, 1.0f, 0 );

			// 影無効（深度1.0の白テクスチャ SRV を t1 へ）
			DrawMain( tmpInstances, whiteDepthSRV );

			char path[MAX_PATH];
			_snprintf( path, sizeof(path), "%s\\%s.png", outDir, v.suffix );
			path[sizeof(path) - 1] = '\0';
			wchar_t wpath[MAX_PATH];
			MultiByteToWideChar( CP_ACP, 0, path, -1, wpath, MAX_PATH );

			DirectX::ScratchImage img;
			if ( SUCCEEDED( DirectX::CaptureTexture( device, context, pColorTex, img ) ) ) {
				if ( FAILED( DirectX::SaveToWICFile( *img.GetImage( 0, 0, 0 ),
				                                     DirectX::WIC_FLAGS_NONE,
				                                     GUID_ContainerFormatPng, wpath ) ) ) {
					result = false;
				}
			} else {
				result = false;
			}
		}

		//----------------------------------------------------------
		// 状態を復元
		//----------------------------------------------------------
		owner->camera  = savedCamera;
		owner->options = savedOptions;

		context->OMSetRenderTargets( 1, &rtv, dsv );

		D3D11_VIEWPORT mainVP = {};
		mainVP.Width    = (float)width;
		mainVP.Height   = (float)height;
		mainVP.MaxDepth = 1.0f;
		context->RSSetViewports( 1, &mainVP );

		ID3D11ShaderResourceView* restoreShadowSrv =
			savedOptions.shadows ? shadowSRV : whiteDepthSRV;
		context->PSSetShaderResources( 1, 1, &restoreShadowSrv );
		ID3D11SamplerState* shadowSmp = shadowSampler;
		context->PSSetSamplers( 1, 1, &shadowSmp );

		//----------------------------------------------------------
		// リソース解放
		//----------------------------------------------------------
		pDSV->Release();
		pDepthTex->Release();
		pRTV->Release();
		pColorTex->Release();

		return result;
	}

	//==================================================================
	// 解放
	//==================================================================
	void Shutdown()
	{
		for ( auto& kv : cache ) {
			ReleaseAssetGpu( kv.second );
		}
		cache.clear();

		auto release = []( auto& p ) {
			if ( p ) { p->Release(); p = nullptr; }
		};
		release( blendAlpha );
		release( floorVB );
		release( floorPS );
		release( floorVS );
		release( floorInputLayout );
		release( rasterizerFloor );
		release( rasterizerDoubleSidedFlipped );
		release( rasterizerDoubleSided );
		release( rasterizerFrontCullFlipped );
		release( rasterizerFrontCull );
		release( rasterizerFlipped );
		release( rasterizerNormal );
		release( shadowSampler );
		release( whiteDepthSRV );
		release( shadowSRV );
		release( shadowDSV );
		release( shadowVS );
		release( linearSampler );
		release( clampSampler );
		release( cbPerObject );
		release( cbPerFrame );
		release( toonRampSRV );
		release( psOutline );
		release( vsOutline );
		release( psToon );
		release( psMain );
		release( vsMain );
		release( inputLayout );
		release( dsv );
		release( rtv );
		release( context );
		release( swapChain );
		release( device );

		width  = 0;
		height = 0;
	}
};


//======================================================================
// AppRenderer
//======================================================================
app::AppRenderer::AppRenderer()
	: m_impl( std::make_unique<Impl>() )
{
	m_impl->owner = this;
}

app::AppRenderer::~AppRenderer()
{
	Shutdown();
}

bool app::AppRenderer::Initialize( HWND hwnd, int width, int height )
{
	if ( !m_impl || !hwnd || width <= 0 || height <= 0 ) return false;
	m_impl->owner = this;
	m_impl->Shutdown();
	const bool ok = m_impl->Initialize( hwnd, width, height );
	if ( !ok ) m_impl->Shutdown();
	return ok;
}

void app::AppRenderer::Shutdown()
{
	if ( m_impl ) m_impl->Shutdown();
}

bool app::AppRenderer::Resize( int width, int height )
{
	if ( !m_impl ) return false;
	return m_impl->Resize( width, height );
}

void app::AppRenderer::Clear( const float clearColor[4] )
{
	if ( !m_impl || !m_impl->context || !m_impl->rtv || !m_impl->dsv ) return;
	m_impl->context->ClearRenderTargetView( m_impl->rtv, clearColor );
	m_impl->context->ClearDepthStencilView( m_impl->dsv,
	                                        D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0 );
}

unsigned long app::AppRenderer::Render( ewhm::Scene& scene )
{
	if ( !m_impl ) return 0;
	return m_impl->Render( scene );
}

void app::AppRenderer::Present()
{
	if ( !m_impl || !m_impl->swapChain ) return;
	m_impl->swapChain->Present( 1, 0 );
}

bool app::AppRenderer::SaveOrthographicViews( ewhm::Scene& scene, const char* outDir )
{
	if ( !m_impl ) return false;
	return m_impl->SaveOrthographicViews( scene, outDir );
}

int app::AppRenderer::Width() const
{
	return m_impl ? m_impl->width : 0;
}

int app::AppRenderer::Height() const
{
	return m_impl ? m_impl->height : 0;
}

ID3D11Device* app::AppRenderer::Device() const
{
	return m_impl ? m_impl->device : nullptr;
}

ID3D11DeviceContext* app::AppRenderer::Context() const
{
	return m_impl ? m_impl->context : nullptr;
}

void app::AppRenderer::GetViewProj( D3DXMATRIX* outView, D3DXMATRIX* outProj ) const
{
	if ( !m_impl ) return;
	D3DXMATRIX view, proj;
	m_impl->ComputeViewProj( view, proj );
	if ( outView ) *outView = view;
	if ( outProj ) *outProj = proj;
}

void app::AppRenderer::SetEffectPass( EffectPassCallback callback )
{
	if ( m_impl ) m_impl->effectPass = std::move( callback );
}
