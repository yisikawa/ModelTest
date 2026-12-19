//======================================================================
// INCLUDE
//======================================================================
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "WinMain.h"
#include "Model.h"
#include "InternalAccess.h"
#include "resource.h"
#include "ewhm/ewhm.h"
#include "src/app/render/AppRenderer.h"
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <memory>

#pragma comment(lib,"comdlg32.lib")
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")


//======================================================================
// PROTOTYPE
//======================================================================
LRESULT CALLBACK WinProc( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam );
LRESULT CALLBACK Dlg2Proc( HWND,UINT,WPARAM,LPARAM);
DWORD	ConvertStr2Dno( char* DataName );
DWORD	ConvertStr2Dno2( char* DataName );
BOOL GetFileNameFromDir(LPSTR filename,char *DataName );
BOOL GetFileNameFromDir2(LPSTR filename,char *DataName );
static void UpdateAnimControlState(HWND hWnd);
//======================================================================
// GLOBAL
//======================================================================
#define PAI					(3.1415926535897932384626433832795f)
#define PAI2				(PAI*2.0f)
char	ffxidir[512];
char	g_meshPath[512] = "";
char	g_texPath[512] = "";
bool	g_mDispToon = true,g_mDispToon2 = true,g_mDispBone = false;
bool	g_mDispBackFace = false;	// ポリゴン両面表示（true: CULL_NONE＋裏面法線反転）
//								hum m   hum f   el m    el f    tar m   tar f   M       G
int		g_mShlBoneTbl[8][2]={ {64,78},{60,45},{ 0, 0},{ 0, 0},{ 0, 0},{ 0, 0},{ 0, 0},{ 0, 0}};
int		g_mDispBoneNo=1,g_mShlBoneNoR=g_mShlBoneTbl[0][0],g_mShlBoneNoL=g_mShlBoneTbl[0][1];
CPC		*pPC = nullptr;
CNPC	*pNPC = nullptr;
bool		g_mPCFlag = true;
		int				g_mPCMotion = 0;	// 0:default 1:attack 2:emotion 3:WS
		ewhm::EngineConfig	g_engineConfig;	// モデルデータ層のパス設定
		long			g_mScreenWidth	= 1280;
		long			g_mScreenHeight	= 720;
static	bool			g_isFullscreen	= false;
static	RECT			g_windowedRect	= {};
static	DWORD			g_windowedStyle	= 0;
static const float		ASPECT_RATIO	= 16.f / 9.f;
static	char			*AppName = "EwhM ver0.1";
static	char			*ClassName = "Model Test";
static	DWORD			FPS;

//======================================================================
// アプリ状態（公開 API のシーン / アセット / インスタンス）
//======================================================================
ewhm::Scene						g_scene;
std::shared_ptr<ewhm::ModelAsset>	g_pcAsset, g_npcAsset;
ewhm::ModelInstance*				g_pcInst = nullptr;
ewhm::ModelInstance*				g_npcInst = nullptr;
ewhm::PcLoadout						g_pcLoadout;
ewhm::NpcDef						g_npcDef;
ewhm::MotionSet						g_pcMotionSet = ewhm::MotionSet::Default;
app::AppRenderer*					g_appRenderer = nullptr;

static	bool				g_animPaused = false;
static	std::string			g_pcMotionName;
static	std::string			g_npcMotionName;

// カメラ・ライトのアプリ側状態（AppRenderer の camera / light へ反映する）
static	float				g_mEyeScale = 1.f, g_mEyeAlph = 0.f, g_mEyeBeta = 0.f;
static	float				g_mLightAlph = 0.f, g_mLightBeta = 0.f;
static	D3DXVECTOR3			g_mEyebase( 0.f, 0.f, 3.f );
static	D3DXVECTOR3			g_mLightBaseDir( -0.3f, -1.f, -0.3f );

HWND hWindow;				// ウィンドウハンドル
HWND hDlg2;					// ダイアログ２

extern	int				g_mMotionSpeed;
		unsigned long	Polygons;

static const	LPCTSTR		ListRace[] = {
	"1-27-82,ヒューム♂","1-32-58,ヒューム♀",
	"1-37-31,エルヴァーン♂","1-42-4,エルヴァーン♀",
	"1-46-93,タルタル♂","1-46-93,タルタル♀",
	"1-51-89,ミスラ","1-56-59,ガルカ","1-0-0,なし" };


char	execDir[512];

//======================================================================
//
//		各種関数
//
//======================================================================
long GetScreenWidth( void ) { return g_mScreenWidth; }
long GetScreenHeight( void ) { return g_mScreenHeight; }
HWND GetWindow( void ) { return hWindow; }
void AdDrawPolygons( unsigned long polys ) { Polygons += polys; }

DWORD	ConvertStr2Dno2( char* DataName )
{
	int		Dno,Type,Hi,Lo;
	Type = 1;
	sscanf(DataName,"%d-%d-%d,",&Type,&Hi,&Lo);
	Dno = Type*0x10000 + Hi*0x80 + Lo%0x80;
	return Dno ;
}

DWORD	ConvertStr2Dno( char* DataName )
{
	int		Dno,Type,Hi,Lo;
	Type = 1;
	sscanf(DataName,"%d-%d,",&Hi,&Lo);
	Dno = Type*0x10000 + Hi*0x80 + Lo%0x80;
	return Dno ;
}

DWORD _GetFileNameFromIDsub(DWORD dwV,DWORD dwID)
{
  HANDLE hFile;
  char fname[512];
  DWORD dwRead;
  BYTE v;
  WORD f;
 
 // if( dwID>=51439 ) return 0;
  if( dwV!=1 && dwV!=2 ) return 0;
  // ROM2を調べる
  lstrcpy(fname,ffxidir);
  if( dwV==1 ) lstrcat(fname,"VTABLE.DAT");
  else if( dwV==2 ) lstrcat(fname,"ROM2\\VTABLE2.DAT");
  else if( dwV==3 ) lstrcat(fname,"ROM3\\VTABLE2.DAT");
  else if( dwV==4 ) lstrcat(fname,"ROM4\\VTABLE2.DAT");
  else if( dwV==5 ) lstrcat(fname,"ROM5\\VTABLE2.DAT");
  else if( dwV==6 ) lstrcat(fname,"ROM6\\VTABLE2.DAT");
  else if (dwV == 7) lstrcat(fname, "ROM7\\VTABLE2.DAT");
  else if (dwV == 8) lstrcat(fname, "ROM8\\VTABLE2.DAT");
  else  lstrcat(fname, "ROM9\\VTABLE2.DAT");
  hFile = CreateFile(fname,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
  if( hFile==INVALID_HANDLE_VALUE ) return 0;
  SetFilePointer(hFile,dwID,NULL,FILE_BEGIN);
  ReadFile(hFile,&v,1,&dwRead,NULL);
  CloseHandle(hFile);
  if(dwRead!=1) return 0;
  if( v==0 ) return 0;
  lstrcpy(fname,ffxidir);
  if( dwV==1 ) lstrcat(fname,"FTABLE.DAT");
  else if( dwV==2 ) lstrcat(fname,"ROM2\\FTABLE2.DAT");
  else if( dwV==3 ) lstrcat(fname,"ROM3\\FTABLE2.DAT");
  else if( dwV==4 ) lstrcat(fname,"ROM4\\FTABLE2.DAT");
  else if( dwV==5 ) lstrcat(fname,"ROM5\\VTABLE2.DAT");
  else if( dwV==6 ) lstrcat(fname,"ROM6\\VTABLE2.DAT");
  else if (dwV == 7) lstrcat(fname, "ROM7\\VTABLE2.DAT");
  else if (dwV == 8) lstrcat(fname, "ROM8\\VTABLE2.DAT");
  else  lstrcat(fname, "ROM9\\VTABLE2.DAT");
  hFile = CreateFile(fname,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
  if( hFile==INVALID_HANDLE_VALUE ) return 0;
  SetFilePointer(hFile,dwID*2,NULL,FILE_BEGIN);
  ReadFile(hFile,&f,2,&dwRead,NULL);
  CloseHandle(hFile);
  if(dwRead!=2) return 0;
  return (DWORD)MAKELONG(f,v);
}


BOOL GetFileNameFromDir(LPSTR filename,char *DataName )
{
	int		Type,Hi,Lo;

	Type = 1;
	sscanf(DataName,"%d-%d,",&Hi,&Lo);
	if(  Type==1 ) wsprintf(filename,"%sROM\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==2 ) wsprintf(filename,"%sROM2\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==3 ) wsprintf(filename,"%sROM3\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==4 ) wsprintf(filename,"%sROM4\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==5 ) wsprintf(filename,"%sROM5\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==6 ) wsprintf(filename,"%sROM6\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if (Type == 7) wsprintf(filename, "%sROM7\\%d\\%d.dat", ffxidir, Hi, Lo);
	else if (Type == 8) wsprintf(filename, "%sROM8\\%d\\%d.dat", ffxidir, Hi, Lo);
	else wsprintf(filename, "%sROM9\\%d\\%d.dat", ffxidir, Hi, Lo);
	return TRUE;
}

BOOL  GetFileNameFromDir2(LPSTR filename,char *DataName )
{
	int		Type,Hi,Lo;

	Type = 1;
	sscanf(DataName,"%d-%d-%d,",&Type,&Hi,&Lo);
	if(  Type==1 ) wsprintf(filename,"%sROM\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==2 )  wsprintf(filename,"%sROM2\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==3 )  wsprintf(filename,"%sROM3\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==4 )  wsprintf(filename,"%sROM4\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==5 ) wsprintf(filename,"%sROM5\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if( Type==6 ) wsprintf(filename,"%sROM6\\%d\\%d.dat",ffxidir,Hi,Lo);
	else if (Type == 7) wsprintf(filename, "%sROM7\\%d\\%d.dat", ffxidir, Hi, Lo);
	else if (Type == 8) wsprintf(filename, "%sROM8\\%d\\%d.dat", ffxidir, Hi, Lo);
	else wsprintf(filename, "%sROM9\\%d\\%d.dat", ffxidir, Hi, Lo);
	return TRUE;
}

void LoadInitFile() {
	std::ifstream ifs(".ini");
	if (!ifs.is_open()) return;
	std::string line;
	while (std::getline(ifs, line)) {
		size_t pos = line.find('=');
		if (pos != std::string::npos) {
			std::string key = line.substr(0, pos);
			std::string val = line.substr(pos + 1);
			// Trim whitespace and newlines
			key.erase(key.find_last_not_of(" \t\r\n") + 1);
			key.erase(0, key.find_first_not_of(" \t\r\n"));
			val.erase(val.find_last_not_of(" \t\r\n") + 1);
			val.erase(0, val.find_first_not_of(" \t\r\n"));

			if (key == "MESH_PATH") {
				strncpy(g_meshPath, val.c_str(), sizeof(g_meshPath) - 1);
				strncpy(ffxidir, val.c_str(), sizeof(ffxidir) - 1);
			}
			else if (key == "TEX_PATH") {
				strncpy(g_texPath, val.c_str(), sizeof(g_texPath) - 1);
			}
		}
	}
}

//======================================================================
//
//		アプリ側ヘルパー（公開 API / AppRenderer）
//
//======================================================================
static ewhm::Dno ReadComboDno( HWND dlg, int id )
{
	char buf[128] = {};
	GetWindowText( GetDlgItem(dlg, id), buf, sizeof(buf) );
	return (ewhm::Dno)ConvertStr2Dno2( buf );
}

static std::string GetComboText( HWND dlg, int id )
{
	char buf[128] = {};
	GetWindowText( GetDlgItem(dlg, id), buf, sizeof(buf) );
	return std::string(buf);
}

// 旧 Inventory_init 相当：UI のコンボから PcLoadout を構築する
static void LoadPcLoadoutFromUI( HWND dlg, ewhm::PcLoadout& lo )
{
	lo.type         = (int)(DWORD)SendMessage( GetDlgItem(dlg, IDC_COMBO1), CB_GETCURSEL, 0L, 0L );
	lo.race         = ReadComboDno( dlg, IDC_COMBO1 );
	lo.face         = ReadComboDno( dlg, IDC_COMBO2 );
	lo.head         = ReadComboDno( dlg, IDC_COMBO3 );
	lo.body         = ReadComboDno( dlg, IDC_COMBO4 );
	lo.hands        = ReadComboDno( dlg, IDC_COMBO5 );
	lo.legs         = ReadComboDno( dlg, IDC_COMBO6 );
	lo.feet         = ReadComboDno( dlg, IDC_COMBO7 );
	lo.weaponR      = ReadComboDno( dlg, IDC_COMBO10 );
	lo.weaponL      = ReadComboDno( dlg, IDC_COMBO11 );
	lo.weaponRanged = ReadComboDno( dlg, IDC_COMBO12 );
}

// 旧 InventoryReverce 相当：PcLoadout の各 Dno を UI のコンボへ反映する
static void ApplyPcLoadoutToUI( HWND dlg, ewhm::PcLoadout& lo )
{
	struct Entry { int id; ewhm::Dno* field; };
	Entry entries[] = {
		{ IDC_COMBO2,  &lo.face },
		{ IDC_COMBO3,  &lo.head },
		{ IDC_COMBO4,  &lo.body },
		{ IDC_COMBO5,  &lo.hands },
		{ IDC_COMBO6,  &lo.legs },
		{ IDC_COMBO7,  &lo.feet },
		{ IDC_COMBO10, &lo.weaponR },
		{ IDC_COMBO11, &lo.weaponL },
		{ IDC_COMBO12, &lo.weaponRanged },
	};
	for ( size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i ) {
		ewhm::Dno dno = *entries[i].field;
		char comboString[128];
		sprintf( comboString, "%d-%d-%d,",
			(int)HIWORD(dno), (int)(LOWORD(dno) / 0x80), (int)(LOWORD(dno) % 0x80) );
		LRESULT n = SendMessage( GetDlgItem(dlg, entries[i].id), CB_FINDSTRING, 0, (LPARAM)comboString );
		if ( n < 0 ) {
			SendMessage( GetDlgItem(dlg, entries[i].id), CB_SETCURSEL, 0, 0 );
			GetWindowText( GetDlgItem(dlg, entries[i].id), comboString, sizeof(comboString) );
			*entries[i].field = (ewhm::Dno)ConvertStr2Dno2( comboString );
		} else {
			SendMessage( GetDlgItem(dlg, entries[i].id), CB_SETCURSEL, n, 0 );
		}
	}
}

// モーションコンボを names で再構築し、desired があれば選択する。
// 無ければ先頭を選択する。空なら空文字を返す。
static std::string RebuildMotionCombo( HWND dlg, int comboId, const std::vector<std::string>& names,
                                       const std::string& desired )
{
	HWND combo = GetDlgItem( dlg, comboId );
	SendMessage( combo, CB_RESETCONTENT, 0, 0L );
	for ( size_t i = 0; i < names.size(); ++i ) {
		SendMessage( combo, CB_ADDSTRING, 0, (LPARAM)names[i].c_str() );
	}
	if ( names.empty() ) return std::string();

	// モーションコンボは CBS_SORT のため、文字列で目的の項目を探す
	int sel = 0;
	if ( !desired.empty() ) {
		LRESULT found = SendMessage( combo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)desired.c_str() );
		if ( found != CB_ERR ) sel = (int)found;
	}
	SendMessage( combo, CB_SETCURSEL, (WPARAM)sel, 0L );

	// 並べ替え後の実際の選択テキストを返す
	char buf[128] = {};
	GetWindowText( combo, buf, sizeof(buf) );
	return std::string(buf);
}

static ewhm::ModelInstance* GetActiveInstance()
{
	return g_mPCFlag ? g_pcInst : g_npcInst;
}

static ewhm::AnimationPlayer* GetActivePlayer()
{
	ewhm::ModelInstance* inst = GetActiveInstance();
	return inst ? &inst->animation() : nullptr;
}

// eyeMat = matS * matX * matY; eye = TransformNormal(eyebase, eyeMat) + at（旧 WinMain と同じ式）
static void UpdateAppCameraEye()
{
	if ( !g_appRenderer ) return;
	D3DXMATRIX matY, matX, matS;
	D3DXMatrixRotationY( &matY, g_mEyeAlph );
	D3DXMatrixRotationX( &matX, g_mEyeBeta );
	D3DXMatrixScaling( &matS, g_mEyeScale, g_mEyeScale, g_mEyeScale );
	D3DXMATRIX eyeMat = matS * matX * matY;
	D3DXVECTOR3 eye;
	D3DXVec3TransformNormal( &eye, &g_mEyebase, &eyeMat );
	eye += g_appRenderer->camera.at;
	g_appRenderer->camera.eye = eye;
}

static void UpdateAppLightDirection()
{
	if ( !g_appRenderer ) return;
	D3DXMATRIX matY, matX;
	D3DXMatrixRotationY( &matY, g_mLightAlph );
	D3DXMatrixRotationX( &matX, g_mLightBeta );
	D3DXMATRIX mat = matX * matY;
	D3DXVECTOR3 dir;
	D3DXVec3TransformNormal( &dir, &g_mLightBaseDir, &mat );
	D3DXVec3Normalize( &dir, &dir );
	g_appRenderer->light.direction = dir;
}

// 旧 Create3DSpace / InitRender の初期値（カメラ・ライト・描画オプション）
static void InitAppRendererState()
{
	if ( !g_appRenderer ) return;

	g_appRenderer->camera.at    = D3DXVECTOR3( 0.f, 1.1f, 0.f );
	g_appRenderer->camera.up    = D3DXVECTOR3( 0.f, 1.f, 0.f );
	g_appRenderer->camera.fovY  = PAI / 4.f;
	g_appRenderer->camera.nearZ = 0.1f;
	g_appRenderer->camera.farZ  = 400.f;
	UpdateAppCameraEye();

	D3DXVECTOR3 dir( -0.3f, -1.0f, -0.3f );
	D3DXVec3Normalize( &g_mLightBaseDir, &dir );
	g_appRenderer->light.direction = g_mLightBaseDir;
	const float diffuse[4]  = { 0.8f, 0.8f, 0.8f, 1.0f };
	const float ambient[4]  = { 0.5f, 0.5f, 0.5f, 1.0f };
	const float specular[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
	for ( int i = 0; i < 4; ++i ) {
		g_appRenderer->light.diffuse[i]  = diffuse[i];
		g_appRenderer->light.ambient[i]  = ambient[i];
		g_appRenderer->light.specular[i] = specular[i];
	}

	// WM_INITDIALOG で false にしている既存挙動を維持
	g_appRenderer->options.outline     = g_mDispToon2;
	g_appRenderer->options.toon        = g_mDispToon;
	g_appRenderer->options.doubleSided = g_mDispBackFace;
}

static void PlayPcMotion( const std::string& name )
{
	if ( !g_pcInst || name.empty() ) return;
	if ( g_pcInst->animation().Play( name, ewhm::PlayOptions{ g_pcMotionSet, true, 1.0f } ) ) {
		g_pcMotionName = name;
		if ( g_animPaused ) g_pcInst->animation().SetSpeed( 0.0f );
	}
}

static void PlayNpcMotion( const std::string& name )
{
	if ( !g_npcInst || name.empty() ) return;
	if ( g_npcInst->animation().Play( name, ewhm::PlayOptions{ ewhm::MotionSet::Default, true, 1.0f } ) ) {
		g_npcMotionName = name;
		if ( g_animPaused ) g_npcInst->animation().SetSpeed( 0.0f );
	}
}

// 出力パスに拡張子が含まれていなければ補う（Export API 側の補正と同じ規則）
static std::string EnsureExportPath( const char* path, const char* ext )
{
	std::string p = path ? path : "";
	if ( !p.empty() && p.find( ext ) == std::string::npos ) p += ext;
	return p;
}

// 上書き確認（出力先が存在する場合のみ MessageBox を表示）
static bool ConfirmExportOverwrite( const std::string& targetPath )
{
	if ( GetFileAttributesA( targetPath.c_str() ) == INVALID_FILE_ATTRIBUTES ) return true;
	char msg[600];
	wsprintf( msg, "ファイル %s　を上書きしますか？", targetPath.c_str() );
	return MessageBox( NULL, msg, "セーブファイル上書き", MB_YESNO | MB_ICONQUESTION ) != IDNO;
}

static void ShutdownApp()
{
	std::vector<ewhm::ModelInstance*> instances = g_scene.GetInstances();
	for ( size_t i = 0; i < instances.size(); ++i ) {
		if ( instances[i] ) g_scene.RemoveInstance( *instances[i] );
	}
	g_pcInst = nullptr;
	g_npcInst = nullptr;
	g_pcAsset.reset();
	g_npcAsset.reset();
	pPC = nullptr;
	pNPC = nullptr;
	if ( g_appRenderer ) {
		g_appRenderer->Shutdown();
		delete g_appRenderer;
		g_appRenderer = nullptr;
	}
}

//======================================================================
//
//		WinMain関数
//
//======================================================================
int __stdcall WinMain( HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show )
{
	HKEY hKey;
	GetCurrentDirectory(sizeof(execDir),execDir);
	LoadInitFile();
#if 0
	strcpy(ffxidir,"C:\\cross1");
#else
	ffxidir[0]=0;
	if( ERROR_SUCCESS==RegOpenKeyEx(HKEY_LOCAL_MACHINE,
		"SOFTWARE\\PlayOnline\\InstallFolder",0,KEY_READ | KEY_WOW64_32KEY,&hKey) ){
		DWORD dwData = sizeof(ffxidir);
		DWORD dwType = REG_SZ;
		RegQueryValueEx(hKey,"0001",NULL,&dwType,(LPBYTE)ffxidir,&dwData);
		RegCloseKey( hKey );
	}
	if( !*ffxidir ){
		MessageBox(NULL,"FinalFantasyXIをインストールしているPCで起動してください。！","FF XI がインストールされてません",MB_OK);
		GetCurrentDirectory(sizeof(ffxidir),ffxidir);
		return -1;
	}
#endif
	if( lstrlen(ffxidir)>0 ){
		if( ffxidir[lstrlen(ffxidir)-1]!='\\' ){
			lstrcat(ffxidir,"\\");
		}
	}
	g_engineConfig.ffxiDir          = ffxidir;
	g_engineConfig.listDir          = std::string(execDir) + "\\List";
	g_engineConfig.meshRedirectPath = g_meshPath;
	g_engineConfig.texRedirectPath  = g_texPath;
	timeBeginPeriod( 1 );

	//============================================================
	// ウィンドウクラス登録
	//============================================================
	WNDCLASS wc;
	wc.style			= CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
	wc.lpfnWndProc		= WinProc; 
	wc.cbClsExtra		= 0;
	wc.cbWndExtra		= 0;
	wc.hInstance		= inst;
	wc.hIcon			= LoadIcon(inst, MAKEINTRESOURCE(IDI_ICON1));
	wc.hCursor			= LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground	= ( HBRUSH )GetStockObject( BLACK_BRUSH );
	wc.lpszMenuName		= MAKEINTRESOURCE(IDR_MENU1);
	wc.lpszClassName	= ClassName;
	if ( RegisterClass( &wc ) == NULL ) return false;
	
	//============================================================
	// ウィンドウサイズ取得
	//============================================================
	long window_w = g_mScreenWidth + GetSystemMetrics(SM_CXEDGE) + GetSystemMetrics(SM_CXBORDER) + GetSystemMetrics(SM_CXDLGFRAME);
	long window_h = g_mScreenHeight + GetSystemMetrics(SM_CYEDGE) + GetSystemMetrics(SM_CYBORDER) + GetSystemMetrics(SM_CYDLGFRAME) + GetSystemMetrics(SM_CYCAPTION);

	//============================================================
	// ウィンドウ生成
	//============================================================
	hWindow = CreateWindowEx(
				WS_EX_APPWINDOW,
				ClassName,
				AppName,
				WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX | WS_VISIBLE ,
				GetSystemMetrics(SM_CXSCREEN)/2 - window_w/2,
				GetSystemMetrics(SM_CYSCREEN)/2 - window_h/2,
				window_w,
				window_h,
				NULL,
				NULL,
				inst,
				NULL );
	// ダイアログ２作成
	hDlg2 = CreateDialog((HINSTANCE)GetWindowLongPtr(hWindow,GWLP_HINSTANCE),MAKEINTRESOURCE(IDD_DIALOG2),NULL,(DLGPROC)Dlg2Proc);
	InvalidateRect(hDlg2, NULL, TRUE);
	SetWindowPos( hDlg2,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE );
	ShowWindow( hDlg2,SW_HIDE );
	ShowWindow( hWindow,SW_SHOW );
	//============================================================
	// AppRenderer 初期化
	//============================================================
	g_appRenderer = new app::AppRenderer();
	if ( !g_appRenderer->Initialize( hWindow, (int)g_mScreenWidth, (int)g_mScreenHeight ) ) {
		MessageBox( NULL, "Direct3D の初期化に失敗しました。", "Error", MB_OK | MB_ICONERROR );
		ShutdownApp();
		timeEndPeriod( 1 );
		return false;
	}
	InitAppRendererState();

	//============================================================
	// モデルデータ初期化（公開 API）
	//============================================================
	ewhm::Result res;
	LoadPcLoadoutFromUI( hDlg2, g_pcLoadout );
	g_pcAsset = ewhm::ModelAsset::LoadPC( g_engineConfig, g_pcLoadout, &res );
	if ( !g_pcAsset ) {
		std::string msg = res.message.empty() ? std::string( "PCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( NULL, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONERROR );
		ShutdownApp();
		timeEndPeriod( 1 );
		return false;
	}

	g_npcDef.body = ReadComboDno( hDlg2, IDC_COMBO31 );
	res = ewhm::Result{};
	g_npcAsset = ewhm::ModelAsset::LoadNPC( g_engineConfig, g_npcDef, &res );
	if ( !g_npcAsset ) {
		// NPC の読み込み失敗は致命的にしない（PC のみで起動継続）
		std::string msg = res.message.empty() ? std::string( "NPCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( NULL, msg.c_str(), "モデル読み込み警告", MB_OK | MB_ICONWARNING );
		g_npcAsset.reset();
	}

	pPC = (CPC*)InternalAccess::GetModel( *g_pcAsset );
	pNPC = g_npcAsset ? (CNPC*)InternalAccess::GetModel( *g_npcAsset ) : nullptr;

	g_pcInst  = &g_scene.AddInstance( g_pcAsset, {} );
	g_npcInst = g_npcAsset ? &g_scene.AddInstance( g_npcAsset, {} ) : nullptr;
	// 初期状態は PC 表示（g_mPCFlag は WM_INITDIALOG で true）
	g_pcInst->SetVisible( true );
	if ( g_npcInst ) g_npcInst->SetVisible( false );

	// モーションコンボ構築と初期モーション再生（"idl" が無ければ先頭）
	g_pcMotionSet = ewhm::MotionSet::Default;
	g_mPCMotion = 0;
	g_pcAsset->EnsureMotionSet( g_pcMotionSet );
	{
		std::vector<std::string> names = g_pcAsset->GetMotionNames( g_pcMotionSet );
		std::string sel = RebuildMotionCombo( hDlg2, IDC_COMBO8, names, "idl" );
		if ( !sel.empty() ) PlayPcMotion( sel );
	}
	if ( g_npcAsset ) {
		g_npcAsset->EnsureMotionSet( ewhm::MotionSet::Default );
		std::vector<std::string> names = g_npcAsset->GetMotionNames( ewhm::MotionSet::Default );
		std::string sel = RebuildMotionCombo( hDlg2, IDC_COMBO9, names, "idl" );
		if ( !sel.empty() ) PlayNpcMotion( sel );
	} else {
		RebuildMotionCombo( hDlg2, IDC_COMBO9, std::vector<std::string>(), std::string() );
	}
	UpdateAnimControlState( hDlg2 );

	//============================================================
	// メッセージループ
	//============================================================
	MSG msg;
	while ( true )
	{
		//==================================================
		// メッセージ処理
		//==================================================
		if ( PeekMessage( &msg, 0, 0, 0, PM_REMOVE ) ) {
			if( !IsDialogMessage(hDlg2,&msg) ) {
				if ( msg.message == WM_QUIT ) break;
				TranslateMessage( &msg );
				DispatchMessage( &msg );
			}
		}
		//==================================================
		// 他
		//==================================================
		else{
			//======================================
			// FPSの計測
			//======================================
			static DWORD cnt=0,BeforeTime = timeGetTime();
			static DWORD LastFrameTime = BeforeTime;
			DWORD NowTime = timeGetTime();
			int		x,y,z;

			// シーン更新（dt = 前フレームからの経過秒）
			double dt = (double)(NowTime - LastFrameTime) / 1000.0;
			LastFrameTime = NowTime;
			g_scene.Update( dt );

			if ( (NowTime - BeforeTime-25*cnt) >= 25 ) {
				cnt++;
			}
			if ( NowTime - BeforeTime >= 500 ) {
				char FpsStr[128];
				D3DXVECTOR3 PosPC = g_pcInst ? g_pcInst->transform.pos : D3DXVECTOR3( 0.f, 0.f, 0.f );
				x = (int)PosPC.x; y = (int)PosPC.y; z = (int)PosPC.z;
				sprintf( FpsStr, "%s  [ POS : %4d %4d %4d ] [ FPS : %03d/s ] [ %upolygon/sec ]", AppName,
				x,y,z,FPS*2, Polygons*2 );
				SetWindowText( hWindow, FpsStr );
				BeforeTime = NowTime;
				Polygons = 0;
				FPS = 0;
				cnt = 0;
			}

			FPS++;

			//======================================
			// Direct3Dの描画（AppRenderer 経由）
			//======================================
			float clearColor[4] = { 200/255.f, 200/255.f, 255/255.f, 1.f };
			g_appRenderer->Clear( clearColor );

			unsigned long poly = g_appRenderer->Render( g_scene );
			g_appRenderer->Present();
			AdDrawPolygons( poly );
		}
	}

	//============================================================
	// 解放（ModelAsset / インスタンス / AppRenderer）
	//============================================================
	ShutdownApp();

	//============================================================
	// おしまい
	//============================================================
	timeEndPeriod( 1 );

	return msg.wParam;
}

bool ChangeInventory( HWND in_hWnd, char* RaceName ) 
{
	FILE	*fd;
	char	ListName[4096];
	char	ComboString[128];
	int		i;

	//	顔装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO2), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO2), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s顔.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO2), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO2), CB_SETCURSEL, (WPARAM)0, 0L);
	//	頭装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO3), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO3), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s頭.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO3), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO3), CB_SETCURSEL, (WPARAM)0, 0L);
	//	胴装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO4), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO4), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s胴.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO4), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO4), CB_SETCURSEL, (WPARAM)0, 0L);
	//	両手装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO5), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO5), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s両手.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO5), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO5), CB_SETCURSEL, (WPARAM)0, 0L);
	//	両脚装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO6), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO6), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s両脚.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO6), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO6), CB_SETCURSEL, (WPARAM)0, 0L);
	//	両足装備　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO7), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO7), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s両足.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO7), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO7), CB_SETCURSEL, (WPARAM)0, 0L);
	//	右手武器　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO10), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO10), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s武器R.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO10), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO10), CB_SETCURSEL, (WPARAM)0, 0L);
	//	左手武器　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO11), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO11), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s武器L.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO11), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO11), CB_SETCURSEL, (WPARAM)0, 0L);
	//	遠隔武器　
	while( SendMessage(GetDlgItem(in_hWnd, IDC_COMBO12), CB_GETCOUNT, 0, 0) != 0) {
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO12), CB_DELETESTRING, 0, 0);
	}
	sprintf(ListName,"%s\\List\\%s遠隔.lst",execDir,RaceName);
	if ((fd = fopen(ListName, "r")) == NULL) return false;
	for( i=0 ; fgets(ComboString,sizeof(ComboString),fd) ; ) {
		if( strlen(ComboString)<=1 ) continue;
		sprintf(ListName,"1-%s",ComboString);
		SendMessage(GetDlgItem(in_hWnd, IDC_COMBO12), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListName);
		i++;
	}
	fclose(fd);
	SendMessage(GetDlgItem(in_hWnd, IDC_COMBO12), CB_SETCURSEL, (WPARAM)0, 0L);
	return true;
}


 //　種族、装備等　イベント処理
static void UpdateAnimControlState(HWND hWnd) {
	ewhm::AnimationPlayer* anim = GetActivePlayer();
	if (!anim) return;
	// 内部単位（秒×3000）相当で旧表示を維持
	double maxT = anim->GetDuration() * 3000.0;
	double curT = anim->GetTime() * 3000.0;
	double viewT = curT;
	int sliderMax = maxT > 1.0 ? (int)maxT - 1 : 0;
	if (maxT > 0.0) {
		viewT = fmod(curT, maxT);
		if (viewT < 0.0) viewT = 0.0;
		if (viewT > (double)sliderMax) viewT = (double)sliderMax;
	}
	SetWindowText(GetDlgItem(hWnd, IDC_BTN_ANIM_PLAY), g_animPaused ? "Play" : "Pause");
	SendDlgItemMessage(hWnd, IDC_SLIDER_ANIM, TBM_SETRANGE, TRUE, MAKELPARAM(0, sliderMax));
	SendDlgItemMessage(hWnd, IDC_SLIDER_ANIM, TBM_SETPOS,   TRUE, (LPARAM)(int)viewT);
	char buf[64];
	wsprintfA(buf, "%d / %d", (int)viewT, (int)maxT);
	SetWindowText(GetDlgItem(hWnd, IDC_STATIC_ANIM_TIME), buf);
}

// PC アセット再生成（装備・種族変更）
static void ReloadPcAsset(HWND dlg)
{
	if (!g_pcInst) return;
	LoadPcLoadoutFromUI(dlg, g_pcLoadout);
	std::string desired = GetComboText(dlg, IDC_COMBO8);

	ewhm::Result res;
	std::shared_ptr<ewhm::ModelAsset> newAsset = ewhm::ModelAsset::LoadPC(g_engineConfig, g_pcLoadout, &res);
	if (!newAsset) {
		std::string msg = res.message.empty() ? std::string("PCモデルの読み込みに失敗しました。") : res.message;
		MessageBox(dlg, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONWARNING);
		return;	// 旧アセットを維持
	}
	newAsset->EnsureMotionSet(g_pcMotionSet);	// 失敗は無視
	g_scene.ReplaceAsset(*g_pcInst, newAsset);
	g_pcAsset = newAsset;
	pPC = (CPC*)InternalAccess::GetModel(*g_pcAsset);

	std::vector<std::string> names = g_pcAsset->GetMotionNames(g_pcMotionSet);
	std::string sel = RebuildMotionCombo(dlg, IDC_COMBO8, names, desired);
	if (!sel.empty()) {
		if (sel != desired || !g_pcInst->animation().IsPlaying()) {
			// ReplaceAsset が現在のモーションを維持できなかった場合は先頭を再生
			PlayPcMotion(sel);
		} else {
			g_pcMotionName = sel;
		}
	}
	UpdateAnimControlState(dlg);
}

// NPC アセット再生成（本体変更）
static void ReloadNpcAsset(HWND dlg)
{
	if (!g_npcInst) return;
	g_npcDef.body = ReadComboDno(dlg, IDC_COMBO31);
	std::string desired = GetComboText(dlg, IDC_COMBO9);

	ewhm::Result res;
	std::shared_ptr<ewhm::ModelAsset> newAsset = ewhm::ModelAsset::LoadNPC(g_engineConfig, g_npcDef, &res);
	if (!newAsset) {
		std::string msg = res.message.empty() ? std::string("NPCモデルの読み込みに失敗しました。") : res.message;
		MessageBox(dlg, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONWARNING);
		return;	// 旧アセットを維持
	}
	newAsset->EnsureMotionSet(ewhm::MotionSet::Default);	// 失敗は無視
	g_scene.ReplaceAsset(*g_npcInst, newAsset);
	g_npcAsset = newAsset;
	pNPC = (CNPC*)InternalAccess::GetModel(*g_npcAsset);

	std::vector<std::string> names = g_npcAsset->GetMotionNames(ewhm::MotionSet::Default);
	std::string sel = RebuildMotionCombo(dlg, IDC_COMBO9, names, desired);
	if (!sel.empty()) {
		if (sel != desired || !g_npcInst->animation().IsPlaying()) {
			PlayNpcMotion(sel);
		} else {
			g_npcMotionName = sel;
		}
	}
	UpdateAnimControlState(dlg);
}

LRESULT CALLBACK Dlg2Proc(HWND in_hWnd, UINT in_Message,WPARAM in_wParam, LPARAM in_lParam )
{
	char	ComboString[128],RaceName[32];
	int		i,dum1,dum2,dum3;
	FILE			*fd;
	char	ListName[2048];

	switch( in_Message ) {
        case WM_INITDIALOG:
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK1), BM_SETCHECK, (WPARAM)0, 0L);
			g_mDispToon2 = false;
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK2), BM_SETCHECK, (WPARAM)0, 0L);
			g_mDispToon = false;
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK3), BM_SETCHECK, (WPARAM)0, 0L);
			g_mDispBackFace = false;
			//SendMessage(GetDlgItem(in_hWnd, IDC_SPIN1), UDM_SETBUDDY, (WPARAM)GetDlgItem(in_hWnd, IDC_EDIT1), 0);     // 対応するEditBox指定
			//SendMessage(GetDlgItem(in_hWnd, IDC_SPIN1), UDM_SETRANGE, (WPARAM)1, (LPARAM)128);              // 範囲指定
			//SendMessage(GetDlgItem(in_hWnd, IDC_SPIN1), UDM_SETPOS, 0, (LPARAM)1);       // 初期値の指定
			//SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)"0");
			// PC モーション初期値セット
			SendMessage(GetDlgItem(in_hWnd, IDC_COMBO8), CB_INSERTSTRING, (WPARAM)0, (LPARAM)"idl");
			SendMessage(GetDlgItem(in_hWnd, IDC_COMBO8), CB_SETCURSEL, (WPARAM)0, 0L);
			SendMessage(GetDlgItem(in_hWnd, IDC_COMBO9), CB_INSERTSTRING, (WPARAM)0, (LPARAM)"idl");
			SendMessage(GetDlgItem(in_hWnd, IDC_COMBO9), CB_SETCURSEL, (WPARAM)0, 0L);
			for (i = 0; i<9; i++)
		        SendMessage(GetDlgItem(in_hWnd, IDC_COMBO1), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ListRace[i]);
		    SendMessage(GetDlgItem(in_hWnd, IDC_COMBO1), CB_SETCURSEL, (WPARAM)0, 0L);
            SetFocus(GetDlgItem(in_hWnd, IDC_COMBO1));
			GetWindowText(GetDlgItem(in_hWnd, IDC_COMBO1), ComboString, sizeof(ComboString));
			sscanf(ComboString,"%d-%d-%d,%s",&dum1,&dum2,&dum3,RaceName);
			ChangeInventory( in_hWnd, RaceName );
 			SendMessage(GetDlgItem(in_hWnd, IDC_RADIO8), BM_SETCHECK, (WPARAM)1, 0L);
			g_mPCFlag = true;
			sprintf(ListName,"%s\\List\\NPC_ROM1.lst",execDir);
			if ((fd = fopen(ListName, "r")) == NULL) return false;
			strcpy(ComboString,"1-");
			i=0;
			while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
				if( ComboString[2]==';' ) continue;
				SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
				i++;
			}
			fclose(fd);
			sprintf(ListName,"%s\\List\\NPC_ROM2.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL) {
				strcpy(ComboString,"2-");
				while ( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM3.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"3-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM4.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"4-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM5.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"5-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM6.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"6-");
				while ( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM7.lst",execDir);
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"7-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName, "%s\\List\\NPC_ROM8.lst", execDir);
			if ((fd = fopen(ListName, "r")) != NULL) {
				strcpy(ComboString, "8-");
				while (fgets(&ComboString[2], sizeof(ComboString), fd)) {
					if (ComboString[2] == ';') continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName, "%s\\List\\NPC_ROM9.lst", execDir);
			if ((fd = fopen(ListName, "r")) != NULL) {
				strcpy(ComboString, "9-");
				while (fgets(&ComboString[2], sizeof(ComboString), fd)) {
					if (ComboString[2] == ';') continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_SETCURSEL, (WPARAM)0, 0L);
			SetTimer(in_hWnd, IDC_TIMER_ANIM, 100, NULL);
			break;
		case WM_TIMER:
			if (in_wParam == IDC_TIMER_ANIM)
				UpdateAnimControlState(in_hWnd);
			return 0;
 		case WM_COMMAND:
			switch( LOWORD(in_wParam ) ) {
				case IDC_COMBO1:
					if( HIWORD(in_wParam) == CBN_SELCHANGE ) {
						//	種族の設定
						dum1 =SendMessage(GetDlgItem(in_hWnd, IDC_COMBO1), CB_GETCURSEL,(WPARAM)0,(LPARAM)0L);
						if( dum1 >= 0 && dum1 < 8 ) {
							g_mShlBoneNoR = g_mShlBoneTbl[dum1][0];
							g_mShlBoneNoL = g_mShlBoneTbl[dum1][1];
						}
						GetWindowText(GetDlgItem(in_hWnd, IDC_COMBO1), ComboString, sizeof(ComboString));
						sscanf(ComboString,"%d-%d-%d,%s",&dum1,&dum2,&dum3,RaceName);
						ChangeInventory( in_hWnd, RaceName );
						ReloadPcAsset( in_hWnd );
					}
					break;
				case IDC_COMBO2:
				case IDC_COMBO3:
				case IDC_COMBO4:
				case IDC_COMBO5:
				case IDC_COMBO6:
				case IDC_COMBO7:
				case IDC_COMBO10:
				case IDC_COMBO11:
				case IDC_COMBO12:
					if( HIWORD(in_wParam) == CBN_SELCHANGE ) {
						//	顔・頭・胴・手・脚・足・武器・遠隔の設定
						ReloadPcAsset( in_hWnd );
					}
					break;
				case IDC_COMBO8:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	PCのモーション設定
						GetWindowText(GetDlgItem(in_hWnd, IDC_COMBO8), ComboString, sizeof(ComboString));
						PlayPcMotion( ComboString );
						UpdateAnimControlState(in_hWnd);
					}
					break;
				case IDC_COMBO9:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	NPCのモーション設定
						GetWindowText(GetDlgItem(in_hWnd, IDC_COMBO9), ComboString, sizeof(ComboString));
						PlayNpcMotion( ComboString );
						UpdateAnimControlState(in_hWnd);
					}
					break;
				case IDC_COMBO31:
					if( HIWORD(in_wParam) == CBN_SELCHANGE ) {
						//	NPCデータ設定
						ReloadNpcAsset( in_hWnd );
						SetFocus(GetDlgItem(in_hWnd, IDC_COMBO31));
					}
					break;
				case IDC_RADIO1:
				case IDC_RADIO2:
				case IDC_RADIO3:
				case IDC_RADIO4: {
					ewhm::MotionSet newSet = g_pcMotionSet;
					int newPcMotion = g_mPCMotion;
					if (IsDlgButtonChecked(in_hWnd, IDC_RADIO1) == BST_CHECKED) {
						newSet = ewhm::MotionSet::Default;     newPcMotion = 0;
					} else if (IsDlgButtonChecked(in_hWnd, IDC_RADIO2) == BST_CHECKED) {
						newSet = ewhm::MotionSet::Battle;      newPcMotion = 1;
					} else if (IsDlgButtonChecked(in_hWnd, IDC_RADIO3) == BST_CHECKED) {
						newSet = ewhm::MotionSet::Emote;       newPcMotion = 2;
					} else if (IsDlgButtonChecked(in_hWnd, IDC_RADIO4) == BST_CHECKED) {
						newSet = ewhm::MotionSet::WeaponSkill; newPcMotion = 3;
					}
					g_pcMotionSet = newSet;
					g_mPCMotion  = newPcMotion;
					if (g_pcAsset) {
						g_pcAsset->EnsureMotionSet(g_pcMotionSet);
						std::vector<std::string> names = g_pcAsset->GetMotionNames(g_pcMotionSet);
						std::string sel = RebuildMotionCombo(in_hWnd, IDC_COMBO8, names, std::string());
						if (!sel.empty()) PlayPcMotion(sel);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				}
				case IDC_RADIO8:
					if( IsDlgButtonChecked(in_hWnd, IDC_RADIO8) == BST_CHECKED) {
						if (g_pcInst) {
							g_mPCFlag = true;
							g_pcInst->SetVisible(true);
							g_pcInst->animation().SetSpeed(g_animPaused ? 0.0f : 1.0f);
							if (g_npcInst) g_npcInst->SetVisible(false);
						} else if (g_npcInst) {
							// PC が無い場合は NPC 表示を維持する
							g_mPCFlag = false;
							SendMessage(GetDlgItem(in_hWnd, IDC_RADIO8), BM_SETCHECK, BST_UNCHECKED, 0L);
							SendMessage(GetDlgItem(in_hWnd, IDC_RADIO9), BM_SETCHECK, BST_CHECKED, 0L);
							g_npcInst->SetVisible(true);
						}
						UpdateAnimControlState(in_hWnd);
					}
					break;
				case IDC_RADIO9:
					if( IsDlgButtonChecked(in_hWnd, IDC_RADIO9) == BST_CHECKED) {
						if (g_npcInst) {
							g_mPCFlag = false;
							g_npcInst->SetVisible(true);
							g_npcInst->animation().SetSpeed(g_animPaused ? 0.0f : 1.0f);
							if (g_pcInst) g_pcInst->SetVisible(false);
						} else if (g_pcInst) {
							// NPC 未読込の場合は PC 表示を維持し、ラジオを PC に戻す
							g_mPCFlag = true;
							SendMessage(GetDlgItem(in_hWnd, IDC_RADIO9), BM_SETCHECK, BST_UNCHECKED, 0L);
							SendMessage(GetDlgItem(in_hWnd, IDC_RADIO8), BM_SETCHECK, BST_CHECKED, 0L);
							g_pcInst->SetVisible(true);
						}
						UpdateAnimControlState(in_hWnd);
					}
					break;
				case IDC_CHECK1:
					g_mDispToon2 = g_mDispToon2?false:true;
					if (g_appRenderer) g_appRenderer->options.outline = g_mDispToon2;
					break;
				case IDC_CHECK2:
					g_mDispToon = g_mDispToon?false:true;
					if (g_appRenderer) g_appRenderer->options.toon = g_mDispToon;
					break;
				case IDC_CHECK3:
					// BN_SETFOCUS/BN_KILLFOCUS でも通知が来るためクリック時のみ反応
					if( HIWORD(in_wParam) == BN_CLICKED ) {
						g_mDispBackFace = g_mDispBackFace?false:true;
						if (g_appRenderer) g_appRenderer->options.doubleSided = g_mDispBackFace;
					}
					break;
				case IDC_EDIT1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&dum1);
					if( dum1>0 && dum1<128 ) {
						g_mDispBoneNo = dum1;
						if( pPC ) {
							dum2 = pPC->GetBoneParentNo( dum1 );
							sprintf(ComboString,"%d",dum2);
							SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
						}
					}
					break;
				case IDC_SPIN1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&g_mDispBoneNo);
					if( pPC ) {
						dum2 = pPC->GetBoneParentNo( g_mDispBoneNo );
						sprintf(ComboString,"%d",dum2);
						SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
					}
					break;
				case IDC_BTN_ANIM_PLAY:
					g_animPaused = !g_animPaused;
					if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
						anim->SetSpeed(g_animPaused ? 0.0f : 1.0f);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				case IDC_BTN_ANIM_PREV:
					g_animPaused = true;
					if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
						anim->SetSpeed(0.0f);
						anim->Seek(anim->GetTime() - 1.0 / 30.0);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				case IDC_BTN_ANIM_NEXT:
					g_animPaused = true;
					if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
						anim->SetSpeed(0.0f);
						anim->Seek(anim->GetTime() + 1.0 / 30.0);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				case IDC_BTN_ANIM_FIRST:
					g_animPaused = true;
					if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
						anim->SetSpeed(0.0f);
						anim->Seek(0.0);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				case IDC_BTN_ANIM_LAST:
					g_animPaused = true;
					if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
						anim->SetSpeed(0.0f);
						double dur = anim->GetDuration();
						// 旧 maxT - 1 内部単位相当（loop 時は末尾手前で留まる）
						double t = dur > 1.0 / 3000.0 ? dur - 1.0 / 3000.0 : 0.0;
						anim->Seek(t);
					}
					UpdateAnimControlState(in_hWnd);
					break;
				case IDOK:
					ShowWindow(in_hWnd,SW_HIDE);
					break;
			}
			break;
		case WM_HSCROLL:
			if ((HWND)in_lParam == GetDlgItem(in_hWnd, IDC_SLIDER_ANIM)) {
				int pos = (int)SendMessage((HWND)in_lParam, TBM_GETPOS, 0, 0);
				if (ewhm::AnimationPlayer* anim = GetActivePlayer()) {
					anim->Seek(pos / 3000.0);
				}
				UpdateAnimControlState(in_hWnd);
			}
			return 0;
		case WM_CLOSE:
			ShowWindow(in_hWnd,SW_HIDE);
			break;
		case WM_DESTROY:
			PostQuitMessage(0);
			break;
	}
	return 0;
}


//========================================================================
//
//		全画面切り替え（F11：ボーダーレスウィンドウ）
//
//========================================================================
static void ToggleFullscreen( HWND hWnd )
{
	if ( !g_isFullscreen ) {
		// ウィンドウモード → ボーダーレス全画面
		GetWindowRect( hWnd, &g_windowedRect );
		g_windowedStyle = GetWindowLong( hWnd, GWL_STYLE );

		int sw = GetSystemMetrics( SM_CXSCREEN );
		int sh = GetSystemMetrics( SM_CYSCREEN );

		SetWindowLong( hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE );
		SetWindowPos( hWnd, HWND_TOP, 0, 0, sw, sh, SWP_FRAMECHANGED );
		g_isFullscreen = true;
	} else {
		// ボーダーレス全画面 → ウィンドウモード復元
		SetWindowLong( hWnd, GWL_STYLE, g_windowedStyle );
		SetWindowPos( hWnd, nullptr,
			g_windowedRect.left,
			g_windowedRect.top,
			g_windowedRect.right  - g_windowedRect.left,
			g_windowedRect.bottom - g_windowedRect.top,
			SWP_FRAMECHANGED );
		g_isFullscreen = false;
	}
}


//========================================================================
//
//		メッセージ処理
//
//========================================================================
LRESULT CALLBACK WinProc( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
static float	alpha = 0.,beta = 0.;
static float	Delta=0.,Step=0.2f;
	D3DXVECTOR3 Pos,Post;
	D3DXMATRIX	mm,m1,m2;
static bool		lDrag = false,rDrag = false;
static short	x1=-1,y1=-1,x2,y2;
   // ファイルオープンダイアログボックスのテスト
    OPENFILENAME sfn,sfx,sfbx;
    char szFPath[256],szFName[256],strmsg[256];
	char szFPathx[256], szFNamex[256];
	char szFPathfbx[256], szFNamefbx[256];

    lstrcpy(szFPath, "*.mqo");
    ZeroMemory(&sfn, sizeof(sfn));
    sfn.lStructSize = sizeof(sfn);
    sfn.hwndOwner = NULL;
    sfn.lpstrFile = szFPath;
    sfn.nMaxFile = sizeof(szFPath);
    sfn.lpstrFilter = "MQO Format(*.mqo)\0*.mqo\0";
    sfn.nFilterIndex = 1;
    sfn.lpstrFileTitle = szFName;
    sfn.nMaxFileTitle = sizeof(szFName);
	sfn.lpstrTitle = "MQOセーブ";
    sfn.lpstrInitialDir = NULL;
 
	lstrcpy(szFPathx, "*.x");
	ZeroMemory(&sfx, sizeof(sfx));
	sfx.lStructSize = sizeof(sfx);
	sfx.hwndOwner = NULL;
	sfx.lpstrFile = szFPathx;
	sfx.nMaxFile = sizeof(szFPathx);
	sfx.lpstrFilter = "X Format(*.x)\0*.x\0";
	sfx.nFilterIndex = 1;
	sfx.lpstrFileTitle = szFNamex;
	sfx.nMaxFileTitle = sizeof(szFNamex);
	sfx.lpstrTitle = "Xファイル　セーブ";
	sfx.lpstrInitialDir = NULL;

	lstrcpy(szFPathfbx, "*.fbx");
	ZeroMemory(&sfbx, sizeof(sfbx));
	sfbx.lStructSize = sizeof(sfbx);
	sfbx.hwndOwner = NULL;
	sfbx.lpstrFile = szFPathfbx;
	sfbx.nMaxFile = sizeof(szFPathfbx);
	sfbx.lpstrFilter = "FBX Format(*.fbx)\0*.fbx\0";
	sfbx.nFilterIndex = 1;
	sfbx.lpstrFileTitle = szFNamefbx;
	sfbx.nMaxFileTitle = sizeof(szFNamefbx);
	sfbx.lpstrTitle = "FBXファイル　セーブ";
	sfbx.lpstrInitialDir = NULL;
	switch (msg)
	{
		//==============================================
		//	ウィンドウリサイズ中（アスペクト比16:9を強制）
		//==============================================
		case WM_SIZING: {
			RECT* r = (RECT*)lParam;
			RECT frame = {};
			AdjustWindowRectEx( &frame,
				WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX, FALSE, WS_EX_APPWINDOW );
			int fw = frame.right  - frame.left;
			int fh = frame.bottom - frame.top;

			int cw = (r->right  - r->left) - fw;
			int ch = (r->bottom - r->top)  - fh;

			if ( wParam == WMSZ_TOP || wParam == WMSZ_BOTTOM ) {
				cw = (int)(ch * ASPECT_RATIO);
			} else {
				ch = (int)(cw / ASPECT_RATIO);
			}
			if ( cw < 320 ) { cw = 320; ch = (int)(cw / ASPECT_RATIO); }

			// 固定辺を決めてRectを更新
			if ( wParam == WMSZ_LEFT || wParam == WMSZ_TOPLEFT || wParam == WMSZ_BOTTOMLEFT ) {
				r->left = r->right - cw - fw;
			} else {
				r->right = r->left + cw + fw;
			}
			if ( wParam == WMSZ_TOP || wParam == WMSZ_TOPLEFT || wParam == WMSZ_TOPRIGHT ) {
				r->top = r->bottom - ch - fh;
			} else {
				r->bottom = r->top + ch + fh;
			}
			return TRUE;
		}
		//==============================================
		//	ウィンドウリサイズ確定（DirectXバッファ更新）
		//==============================================
		case WM_SIZE:
			if ( wParam != SIZE_MINIMIZED && g_appRenderer != nullptr ) {
				int nw = LOWORD(lParam);
				int nh = HIWORD(lParam);
				if ( nw > 0 && nh > 0 ) {
					g_mScreenWidth  = nw;
					g_mScreenHeight = nh;
					g_appRenderer->Resize( nw, nh );
				}
			}
			break;
		//==============================================
		//	F11：全画面（ボーダーレス）切り替え
		//==============================================
		case WM_KEYDOWN:
			if ( wParam == VK_F11 ) ToggleFullscreen( hWnd );
			break;
		//==============================================
		//	終了時
		//==============================================
		case WM_DESTROY:
			PostQuitMessage( 0 );
			break;
		case WM_MOUSEWHEEL:
			if (!g_appRenderer) break;
			if( wParam==0x00780000 ) {
				if (g_mEyeScale <= 0.1f) break;
				if (GetKeyState(VK_CONTROL) & 0x8000){
					g_mEyeScale -= 0.125f * 10.f;
				} else {
					g_mEyeScale -= 0.125f;
				}
				UpdateAppCameraEye();
			} else if( wParam == 0xff880000 ) {
				if( GetKeyState(VK_CONTROL)&0x8000 ){
					g_mEyeScale += 0.125f * 10.f;
				} else {
					g_mEyeScale += 0.125f;
				}
				UpdateAppCameraEye();
			}
			break;

 		case WM_MOUSEMOVE:
			x2 = LOWORD(lParam);
			y2 = HIWORD(lParam);
			if (g_appRenderer) {
				if( wParam & MK_LBUTTON ) {
					if( abs(x2-x1)<20 && abs(y2-y1) <20 ) {
						g_mEyeAlph += (float)(x2-x1)/(float)g_mScreenWidth*2.f*PAI;
						g_mEyeBeta += (float)(y1-y2)/(float)g_mScreenWidth*2.f*PAI;
						g_mEyeAlph = (g_mEyeAlph>PAI2)?(g_mEyeAlph-PAI2):g_mEyeAlph;
						g_mEyeAlph = (g_mEyeAlph<-PAI2)?(g_mEyeAlph+PAI2):g_mEyeAlph;
						g_mEyeBeta = (g_mEyeBeta>(PAI/2.f))?(PAI/2.f-0.02f):g_mEyeBeta;
						g_mEyeBeta = (g_mEyeBeta<(-PAI/2.f))?(-PAI/2.f+0.02f):g_mEyeBeta;
						UpdateAppCameraEye();
					}
				} else if( wParam & MK_MBUTTON ) {
					if( abs( y2-y1) <20 ) {
						g_appRenderer->camera.at.y += (y2-y1)/100.f;
						UpdateAppCameraEye();
					}
				} else if( wParam & MK_RBUTTON ) {
					if( abs(x2-x1)<20 && abs(y2-y1) <20 ) {
						g_mLightAlph += (float)(x2-x1)/(float)g_mScreenWidth*2.f*PAI;
						g_mLightBeta += (float)(y1-y2)/(float)g_mScreenWidth*2.f*PAI;
						g_mLightAlph = (g_mLightAlph>PAI2)?(g_mLightAlph-PAI2):g_mLightAlph;
						g_mLightAlph = (g_mLightAlph<-PAI2)?(g_mLightAlph+PAI2):g_mLightAlph;
						g_mLightBeta = (g_mLightBeta>(PAI/2.f))?(PAI/2.f-0.02f):g_mLightBeta;
						g_mLightBeta = (g_mLightBeta<(-PAI/2.f))?(-PAI/2.f+0.02f):g_mLightBeta;
						UpdateAppLightDirection();
					}
				}
			}
			x1 = x2; y1 = y2;
			break;
		case WM_COMMAND:
			if (LOWORD(wParam) == ID_MNU_SAVE) {
				if (g_mPCFlag) {
					if (GetSaveFileName(&sfn)) {
						const std::string outPath = EnsureExportPath(szFPath, ".mqo");
						if (!g_pcAsset) {
							wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPath);
							MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
						} else if (ConfirmExportOverwrite(outPath)) {
							ewhm::Result r = ewhm::ExportMqo(*g_pcAsset, szFPath);
							if (!r.ok) {
								wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPath);
								MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
							}
						}
					}
				}
				else {
					wsprintf(strmsg, "NPCは未サポートです");
					MessageBox(NULL, strmsg, "ＷＡＲＮＮＩＮＧ", MB_OK | MB_ICONINFORMATION);
				}
			}
			else if (LOWORD(wParam) == ID_MNU_SAVEFBX) {
				bool withAnim = !(GetKeyState(VK_SHIFT) & 0x8000);
				if (GetSaveFileName(&sfbx)) {
					std::shared_ptr<ewhm::ModelAsset> asset = g_mPCFlag ? g_pcAsset : g_npcAsset;
					if (!asset) {
						wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPathfbx);
						MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
					} else {
						ewhm::FbxExportOptions opt;
						if (MessageBox(NULL, "FBX asciiで出力しますか?\nasciiはblenderにインポートできません", "FBX ascii or FBXbinary出力", MB_YESNO | MB_ICONQUESTION) == IDYES) {
							opt.ascii = true;
						}
						opt.withAnimation = withAnim;
						opt.motionSet = g_mPCFlag ? g_pcMotionSet : ewhm::MotionSet::Default;
						bool motionReady = true;
						if (opt.withAnimation) {
							ewhm::Result mr = asset->EnsureMotionSet(opt.motionSet);
							if (!mr.ok) {
								motionReady = false;
								std::string msg = mr.message.empty() ? std::string("モーションの読み込みに失敗しました") : mr.message;
								MessageBox(NULL, msg.c_str(), "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
							}
						}
						if (motionReady) {
							ewhm::Result r = ewhm::ExportFbx(*asset, szFPathfbx, opt);
							if (!r.ok) {
								wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPathfbx);
								MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
							}
						}
					}
				}
			}
			else if (LOWORD(wParam) == ID_MNU_SAVEX) {
				if (GetSaveFileName(&sfx)) {
					std::shared_ptr<ewhm::ModelAsset> asset = g_mPCFlag ? g_pcAsset : g_npcAsset;
					ewhm::MotionSet set = g_mPCFlag ? g_pcMotionSet : ewhm::MotionSet::Default;
					const std::string outPath = EnsureExportPath(szFPathx, ".x");
					bool showFailure = false;
					if (!asset) {
						showFailure = true;
					} else if (ConfirmExportOverwrite(outPath)) {
						ewhm::Result mr = asset->EnsureMotionSet(set);
						if (!mr.ok) {
							showFailure = true;
						} else {
							ewhm::Result r = ewhm::ExportX(*asset, szFPathx, set);
							if (!r.ok) showFailure = true;
						}
					}
					if (showFailure) {
						wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPathx);
						MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
					}
				}
			} else if( LOWORD(wParam) == ID_MNU_SAVE4VIEW ) {
				char outDir[MAX_PATH] = {};
				BROWSEINFOA bi = {};
				bi.hwndOwner = hWnd;
				bi.lpszTitle = "4面図の保存先フォルダを選択してください";
				bi.ulFlags   = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
				LPITEMIDLIST pidl = SHBrowseForFolderA( &bi );
				if ( pidl ) {
					SHGetPathFromIDListA( pidl, outDir );
					CoTaskMemFree( pidl );
					if ( g_appRenderer && g_appRenderer->SaveOrthographicViews( g_scene, outDir ) ) {
						MessageBox( hWnd,
							"4面図を保存しました。\r\n"
							"  front.png / back.png\r\n"
							"  left.png  / right.png",
							"完了", MB_OK | MB_ICONINFORMATION );
					} else {
						MessageBox( hWnd, "4面図の保存に失敗しました。",
							"エラー", MB_OK | MB_ICONERROR );
					}
				}
			} else if( LOWORD(wParam) == ID_MNU_INVENT ) {
				ShowWindow( hDlg2,SW_SHOW );
			} else if(LOWORD(wParam) == ID_MNU_EXIT) {
				if( MessageBox(NULL, "本当に終了しますか？", "プログラム終了", MB_YESNO | MB_ICONQUESTION ) == IDYES ) {
					SendMessage(hWnd, WM_CLOSE, 0L, 0L);
				}
			}
		default:
			return DefWindowProc( hWnd, msg, wParam, lParam );
	}

	return 0;
}

