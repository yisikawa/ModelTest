//======================================================================
// ScenarioSample
//   EwhM_Scenario（ScenarioRunner）と AppRenderer を使った検証用最小ホスト。
//   リポジトリルートをカレントディレクトリにして起動する。
//======================================================================
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "ewhm/Scenario.h"
#include "AppRenderer.h"

namespace {

const char* const kClassName = "EwhMScenarioSample";

HWND          g_hwnd = nullptr;
app::AppRenderer* g_renderer = nullptr;
bool          g_rendererReady = false;
bool          g_running = false;
std::vector<WPARAM> g_keys;

//----------------------------------------------------------------------
// コマンドライン（lpCmdLine）を空白区切りで分解する。ダブルクォート対応。
//----------------------------------------------------------------------
std::vector<std::string> SplitCommandLine( const char* cmd )
{
	std::vector<std::string> args;
	if ( !cmd ) return args;
	const char* p = cmd;
	while ( *p ) {
		while ( *p == ' ' || *p == '\t' ) ++p;
		if ( !*p ) break;
		std::string arg;
		bool inQuote = false;
		while ( *p ) {
			const char c = *p;
			if ( c == '"' ) {
				inQuote = !inQuote;
				++p;
			} else if ( !inQuote && ( c == ' ' || c == '\t' ) ) {
				break;
			} else {
				arg.push_back( c );
				++p;
			}
		}
		args.push_back( arg );
	}
	return args;
}

std::string Trim( const std::string& s )
{
	const size_t first = s.find_first_not_of( " \t\r\n" );
	if ( first == std::string::npos ) return std::string();
	const size_t last = s.find_last_not_of( " \t\r\n" );
	return s.substr( first, last - first + 1 );
}

//----------------------------------------------------------------------
// .ini の MESH_PATH / TEX_PATH を読む（無ければ空）
//----------------------------------------------------------------------
void LoadRedirectPaths( std::string* meshPath, std::string* texPath )
{
	meshPath->clear();
	texPath->clear();
	std::ifstream ifs( ".ini" );
	if ( !ifs.is_open() ) return;
	std::string line;
	while ( std::getline( ifs, line ) ) {
		const size_t pos = line.find( '=' );
		if ( pos == std::string::npos ) continue;
		const std::string key = Trim( line.substr( 0, pos ) );
		const std::string val = Trim( line.substr( pos + 1 ) );
		if ( key == "MESH_PATH" ) *meshPath = val;
		else if ( key == "TEX_PATH" ) *texPath = val;
	}
}

//----------------------------------------------------------------------
// レジストリから FFXI インストール先を取得（ModelTest の WinMain と同じ）
//----------------------------------------------------------------------
std::string ReadRegistryFfxiDir()
{
	char buf[1024] = {};
	HKEY hKey = nullptr;
	if ( RegOpenKeyExA( HKEY_LOCAL_MACHINE, "SOFTWARE\\PlayOnline\\InstallFolder", 0,
	                    KEY_READ | KEY_WOW64_32KEY, &hKey ) == ERROR_SUCCESS ) {
		DWORD size = sizeof( buf );
		DWORD type = REG_SZ;
		const LONG err = RegQueryValueExA( hKey, "0001", nullptr, &type,
		                                   reinterpret_cast<LPBYTE>( buf ), &size );
		RegCloseKey( hKey );
		if ( err != ERROR_SUCCESS ) buf[0] = '\0';
	}
	std::string dir( buf );
	if ( !dir.empty() && dir.back() != '\\' ) dir.push_back( '\\' );
	return dir;
}

LRESULT CALLBACK WndProc( HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
	switch ( msg ) {
	case WM_KEYDOWN:
		g_keys.push_back( wParam );
		return 0;
	case WM_SIZE:
		if ( g_rendererReady && g_renderer && wParam != SIZE_MINIMIZED ) {
			const int w = LOWORD( lParam );
			const int h = HIWORD( lParam );
			if ( w > 0 && h > 0 ) g_renderer->Resize( w, h );
		}
		return 0;
	case WM_CLOSE:
		DestroyWindow( hwnd );
		return 0;
	case WM_DESTROY:
		g_running = false;
		PostQuitMessage( 0 );
		return 0;
	default:
		break;
	}
	return DefWindowProcA( hwnd, msg, wParam, lParam );
}

void ShowFatal( const char* message, const char* title )
{
	MessageBoxA( nullptr, message, title, MB_OK | MB_ICONERROR );
}

} // namespace

int __stdcall WinMain( HINSTANCE inst, HINSTANCE, LPSTR lpCmdLine, int )
{
	//------------------------------------------------------------------
	// 引数解析
	//------------------------------------------------------------------
	std::string ffxiArg;
	std::string listArg;
	std::string scenarioPath = "samples/scenario.json";
	bool havePositionalScenario = false;

	const std::vector<std::string> args = SplitCommandLine( lpCmdLine );
	for ( size_t i = 0; i < args.size(); ++i ) {
		const std::string& a = args[i];
		if ( a == "--ffxi" && i + 1 < args.size() ) {
			ffxiArg = args[++i];
		} else if ( a == "--list" && i + 1 < args.size() ) {
			listArg = args[++i];
		} else if ( a == "--scenario" && i + 1 < args.size() ) {
			scenarioPath = args[++i];
			havePositionalScenario = true;
		} else if ( !a.empty() && a[0] != '-' && !havePositionalScenario ) {
			scenarioPath = a;
			havePositionalScenario = true;
		}
	}

	//------------------------------------------------------------------
	// EngineConfig 構築
	//------------------------------------------------------------------
	ewhm::EngineConfig cfg;
	cfg.onLog = []( ewhm::LogLevel level, const char* msg ) {
		const char* tag = level == ewhm::LogLevel::Error ? "error"
		                : level == ewhm::LogLevel::Warning ? "warning" : "info";
		std::string line = std::string( "ScenarioSample [" ) + tag + "] " + ( msg ? msg : "" ) + "\n";
		OutputDebugStringA( line.c_str() );
	};

	if ( !ffxiArg.empty() ) {
		cfg.ffxiDir = ffxiArg;
		if ( !cfg.ffxiDir.empty() && cfg.ffxiDir.back() != '\\' ) cfg.ffxiDir.push_back( '\\' );
	} else {
		cfg.ffxiDir = ReadRegistryFfxiDir();
	}
	if ( cfg.ffxiDir.empty() ) {
		ShowFatal( "FinalFantasyXI のインストール先が見つかりません。--ffxi <dir> を指定してください。",
		           "ScenarioSample" );
		return 1;
	}

	if ( !listArg.empty() ) {
		cfg.listDir = listArg;
	} else {
		char cwd[MAX_PATH] = {};
		GetCurrentDirectoryA( sizeof( cwd ), cwd );
		cfg.listDir = std::string( cwd ) + "\\List";
	}
	LoadRedirectPaths( &cfg.meshRedirectPath, &cfg.texRedirectPath );

	//------------------------------------------------------------------
	// ウィンドウ作成（クライアント領域 1280x720、リサイズ可）
	//------------------------------------------------------------------
	const int width = 1280;
	const int height = 720;

	WNDCLASSA wc = {};
	wc.style         = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc   = WndProc;
	wc.hInstance     = inst;
	wc.hIcon         = LoadIconA( nullptr, IDI_APPLICATION );
	wc.hCursor       = LoadCursorA( nullptr, IDC_ARROW );
	wc.hbrBackground = reinterpret_cast<HBRUSH>( GetStockObject( BLACK_BRUSH ) );
	wc.lpszClassName = kClassName;
	if ( !RegisterClassA( &wc ) ) {
		ShowFatal( "ウィンドウクラスの登録に失敗しました。", "ScenarioSample" );
		return 1;
	}

	RECT rc = { 0, 0, width, height };
	AdjustWindowRectEx( &rc, WS_OVERLAPPEDWINDOW, FALSE, 0 );
	const int winW = rc.right - rc.left;
	const int winH = rc.bottom - rc.top;
	const int scrW = GetSystemMetrics( SM_CXSCREEN );
	const int scrH = GetSystemMetrics( SM_CYSCREEN );
	g_hwnd = CreateWindowExA( 0, kClassName, "ScenarioSample", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
	                          ( scrW - winW ) / 2, ( scrH - winH ) / 2, winW, winH,
	                          nullptr, nullptr, inst, nullptr );
	if ( !g_hwnd ) {
		ShowFatal( "ウィンドウの作成に失敗しました。", "ScenarioSample" );
		return 1;
	}

	app::AppRenderer renderer;
	g_renderer = &renderer;
	if ( !renderer.Initialize( g_hwnd, width, height ) ) {
		ShowFatal( "Direct3D の初期化に失敗しました。", "ScenarioSample" );
		g_renderer = nullptr;
		return 1;
	}
	g_rendererReady = true;

	renderer.camera.eye   = D3DXVECTOR3( 0.f, 1.6f, 4.5f );
	renderer.camera.at    = D3DXVECTOR3( 0.f, 1.0f, 0.f );
	renderer.camera.up    = D3DXVECTOR3( 0.f, 1.f, 0.f );
	renderer.camera.fovY  = 3.1415926535f / 4.f;
	renderer.camera.nearZ = 0.1f;
	renderer.camera.farZ  = 400.f;
	renderer.options.toon        = true;
	renderer.options.outline     = true;
	renderer.options.doubleSided = false;
	renderer.options.shadows     = true;
	renderer.options.floorShadow = true;

	//------------------------------------------------------------------
	// シナリオ読み込み
	//------------------------------------------------------------------
	ewhm::Scene scene;
	ewhm::ScenarioRunner runner( scene, cfg );

	std::string lastEvent;
	std::string errorText;
	runner.SetEventCallback( [&lastEvent]( const char* actor, const char* name ) {
		lastEvent = name ? name : "";
		std::string line = "ScenarioSample event: ";
		if ( actor && *actor ) {
			line += actor;
			line += " -> ";
		}
		line += lastEvent;
		line += "\n";
		OutputDebugStringA( line.c_str() );
	} );

	const ewhm::Result loadResult = runner.LoadFile( scenarioPath.c_str() );
	if ( !loadResult.ok ) {
		std::string msg = "シナリオの読み込みに失敗しました:\n" + scenarioPath;
		if ( !loadResult.message.empty() ) {
			msg += "\n\n";
			msg += loadResult.message;
		}
		g_rendererReady = false;
		renderer.Shutdown();
		g_renderer = nullptr;
		ShowFatal( msg.c_str(), "ScenarioSample" );
		return 1;
	}

	runner.Play();
	bool paused = false;
	double localTime = 0.0;

	//------------------------------------------------------------------
	// メインループ
	//------------------------------------------------------------------
	using Clock = std::chrono::steady_clock;
	auto prev = Clock::now();
	g_running = true;

	char lastTitle[512] = {};
	while ( g_running ) {
		MSG msg;
		while ( PeekMessageA( &msg, nullptr, 0, 0, PM_REMOVE ) ) {
			if ( msg.message == WM_QUIT ) {
				g_running = false;
				break;
			}
			TranslateMessage( &msg );
			DispatchMessageA( &msg );
		}
		if ( !g_running ) break;

		const auto now = Clock::now();
		double dt = std::chrono::duration<double>( now - prev ).count();
		prev = now;
		if ( !( dt > 0.0 ) ) dt = 0.0;
		if ( dt > 0.1 ) dt = 0.1;

		// キー処理
		std::vector<WPARAM> keys;
		keys.swap( g_keys );
		for ( WPARAM key : keys ) {
			switch ( key ) {
			case 'R':
			case VK_F5: {
				const ewhm::Result r = runner.Reload();
				if ( r.ok ) {
					errorText.clear();
					runner.Seek( localTime );
					if ( paused ) runner.Pause();
					else runner.Play();
				} else {
					errorText = r.message.empty() ? "reload failed" : r.message;
				}
				break;
			}
			case VK_SPACE:
				paused = !paused;
				if ( paused ) runner.Pause();
				else runner.Play();
				break;
			case VK_LEFT:
				localTime = (std::max)( 0.0, localTime - 0.5 );
				runner.Seek( localTime );
				break;
			case VK_RIGHT:
				localTime += 0.5;
				runner.Seek( localTime );
				break;
			case VK_HOME:
				localTime = 0.0;
				runner.Seek( 0.0 );
				break;
			case VK_ESCAPE:
				g_running = false;
				break;
			default:
				break;
			}
		}
		if ( !g_running ) break;

		if ( !paused ) localTime += dt;
		runner.Update( dt );

		const float clearColor[4] = { 200.f / 255.f, 200.f / 255.f, 255.f / 255.f, 1.f };
		renderer.Clear( clearColor );
		renderer.Render( scene );
		renderer.Present();

		char title[512];
		if ( errorText.empty() ) {
			std::snprintf( title, sizeof( title ), "ScenarioSample t=%.2f [%s] event=%s",
			               localTime, paused ? "pause" : "play", lastEvent.c_str() );
		} else {
			std::snprintf( title, sizeof( title ), "ScenarioSample t=%.2f [%s] event=%s error=%s",
			               localTime, paused ? "pause" : "play", lastEvent.c_str(), errorText.c_str() );
		}
		if ( std::strcmp( title, lastTitle ) != 0 ) {
			SetWindowTextA( g_hwnd, title );
			std::strncpy( lastTitle, title, sizeof( lastTitle ) - 1 );
			lastTitle[sizeof( lastTitle ) - 1] = '\0';
		}
	}

	//------------------------------------------------------------------
	// 終了（renderer を先に Shutdown してから runner / scene を破棄）
	//------------------------------------------------------------------
	g_rendererReady = false;
	renderer.Shutdown();
	g_renderer = nullptr;
	if ( g_hwnd && IsWindow( g_hwnd ) ) DestroyWindow( g_hwnd );
	g_hwnd = nullptr;
	return 0;
}
