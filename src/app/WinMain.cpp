//======================================================================
// INCLUDE
//======================================================================
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "resource.h"
#include "ewhm/ewhm.h"
#include "ewhm/Effect.h"
#include "render/AppRenderer.h"
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <memory>

#pragma comment(lib,"comdlg32.lib")
#include <commctrl.h>
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")


namespace {

const float kPi           = 3.1415926535897932384626433832795f;
const float kTwoPi        = kPi * 2.0f;
const float kAspectRatio  = 16.f / 9.f;
const char* const kAppName   = "EwhM ver0.1";
const char* const kClassName = "Model Test";

// 旧 WinMain.cpp のファイルスコープ変数をすべて保持するアプリ状態
struct AppState {
    ewhm::EngineConfig engineConfig;
    ewhm::Scene scene;
    std::shared_ptr<ewhm::ModelAsset> pcAsset;
    std::shared_ptr<ewhm::ModelAsset> npcAsset;
    ewhm::ModelInstance* pcInst = nullptr;
    ewhm::ModelInstance* npcInst = nullptr;
    ewhm::PcLoadout pcLoadout;
    ewhm::NpcDef npcDef;
    ewhm::MotionSet pcMotionSet = ewhm::MotionSet::Default;
    ewhm::MotionSet pcScheduleSet = ewhm::MotionSet::Default;
    app::AppRenderer renderer;
    bool rendererReady = false;
    bool animPaused = false;
    std::unique_ptr<ewhm::EffectSystem> effects;
    std::string effectListPath = "effect_renew.txt";
    std::string effectStatus;
    bool effectUpdating = false;    // Effect タブのプログラム更新中の再入防止
    int effectBoneIndex = -1;       // エフェクト追従ボーン（-1: モデルルート/インスタンス Transform）

    bool dispToon = true;
    bool dispToon2 = true;
    bool dispBackFace = true;
    bool dispBoth = false;
    bool pcActive = true;       // true: PC をアクティブ表示 / false: NPC

    int screenWidth = 1280;
    int screenHeight = 720;
    bool isFullscreen = false;
    RECT windowedRect = {};
    DWORD windowedStyle = 0;

    std::string execDir;
    HWND dialog = nullptr;

    // カメラ・ライト操作の状態
    float eyeScale = 1.f, eyeAlph = 0.f, eyeBeta = 0.f;
    float lightAlph = 0.f, lightBeta = 0.f;
    D3DXVECTOR3 eyeBase{ 3.f, 0.f, 0.f };
    D3DXVECTOR3 lightBaseDir{ -0.3f, 1.f, 0.3f };

    // マウスドラッグの前回位置
    short mousePrevX = -1;
    short mousePrevY = -1;
};

} // namespace

//======================================================================
// PROTOTYPE
//======================================================================
LRESULT CALLBACK WinProc( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam );
LRESULT CALLBACK Dlg2Proc( HWND,UINT,WPARAM,LPARAM);
static void UpdateAnimControlState( AppState& app, HWND hWnd );

static const	LPCTSTR		ListRace[] = {
	"1-27-82,ヒューム♂","1-32-58,ヒューム♀",
	"1-37-31,エルヴァーン♂","1-42-4,エルヴァーン♀",
	"1-46-93,タルタル♂","1-46-93,タルタル♀",
	"1-51-89,ミスラ","1-56-59,ガルカ","1-0-0,なし" };

//======================================================================
//
//		各種関数
//
//======================================================================
static void LoadInitFile( std::string& meshPath, std::string& texPath, std::string& effectPath )
{
	std::ifstream ifs( ".ini" );
	if ( !ifs.is_open() ) return;
	std::string line;
	while ( std::getline( ifs, line ) ) {
		const size_t pos = line.find( '=' );
		if ( pos == std::string::npos ) continue;
		std::string key = line.substr( 0, pos );
		std::string val = line.substr( pos + 1 );
		key.erase( key.find_last_not_of( " \t\r\n" ) + 1 );
		key.erase( 0, key.find_first_not_of( " \t\r\n" ) );
		val.erase( val.find_last_not_of( " \t\r\n" ) + 1 );
		val.erase( 0, val.find_first_not_of( " \t\r\n" ) );
		if ( key == "MESH_PATH" ) meshPath = val;
		else if ( key == "TEX_PATH" ) texPath = val;
		else if ( key == "EFFECT_PATH" ) effectPath = val;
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
	ewhm::Dno dno = 0;
	if ( !ewhm::ParseDno( buf, &dno ) ) return 0;
	return dno;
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
		std::string comboString = ewhm::FormatDno( dno ) + ",";
		LRESULT n = SendMessage( GetDlgItem(dlg, entries[i].id), CB_FINDSTRING, 0, (LPARAM)comboString.c_str() );
		if ( n < 0 ) {
			SendMessage( GetDlgItem(dlg, entries[i].id), CB_SETCURSEL, 0, 0 );
			char buf[128] = {};
			GetWindowText( GetDlgItem(dlg, entries[i].id), buf, sizeof(buf) );
			ewhm::Dno parsed = 0;
			if ( ewhm::ParseDno( buf, &parsed ) ) *entries[i].field = parsed;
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

static ewhm::ModelInstance* GetActiveInstance( AppState& app )
{
	return app.pcActive ? app.pcInst : app.npcInst;
}

static ewhm::AnimationPlayer* GetActivePlayer( AppState& app )
{
	ewhm::ModelInstance* inst = GetActiveInstance( app );
	return inst ? &inst->animation() : nullptr;
}

// 再生コントロールの対象プレイヤーを集める。同時表示時は両方、それ以外はアクティブ側。
static void GetSliderTargetPlayers( AppState& app, std::vector<ewhm::AnimationPlayer*>& out )
{
	out.clear();
	if ( app.dispBoth ) {
		if ( app.pcInst )  out.push_back( &app.pcInst->animation() );
		if ( app.npcInst ) out.push_back( &app.npcInst->animation() );
	} else if ( ewhm::AnimationPlayer* anim = GetActivePlayer( app ) ) {
		out.push_back( anim );
	}
}

// 対象プレイヤーすべてを指定秒へシークする。
// ループ再生のプレイヤーは Seek 時に fmod で折り返すため、各プレイヤーの尺でクランプしてから渡す。
static void SeekAllTargets( AppState& app, double seconds )
{
	std::vector<ewhm::AnimationPlayer*> targets;
	GetSliderTargetPlayers( app, targets );
	for ( ewhm::AnimationPlayer* anim : targets ) {
		// 尺ちょうどはループ再生で先頭へ戻るため、1 ティック(1/3000 秒)手前を上限にする
		const double duration = anim->GetDuration();
		const double limit = duration > 1.0 / 3000.0 ? duration - 1.0 / 3000.0 : 0.0;
		const double clamped = seconds < limit ? seconds : limit;	// windows.h の min マクロ回避
		anim->Seek( clamped );
	}
}

// 同時表示チェックは PC / NPC の両インスタンスが揃っている場合のみ有効にする
static void UpdateBothCheckEnabled( AppState& app, HWND dlg )
{
	const BOOL canBoth = ( app.pcInst && app.npcInst ) ? TRUE : FALSE;
	EnableWindow( GetDlgItem( dlg, IDC_CHECK4 ), canBoth );
	if ( !canBoth ) {
		app.dispBoth = false;
		SendDlgItemMessage( dlg, IDC_CHECK4, BM_SETCHECK, (WPARAM)BST_UNCHECKED, 0L );
	}
}

// データ基準（手前 +X、上 -Y、画面右 -Z）。eyeBase=(3,0,0) の正面位置から
// yaw はワールド Y 軸、pitch はワールド Z 軸（画面右軸）回りに回す。
// yaw の符号は反転しない（RH ビューで画面右は +Z）。
// eyeMat = matS * matZ * matY; eye = TransformNormal(eyebase, eyeMat) + at
static void UpdateAppCameraEye( AppState& app )
{
	if ( !app.rendererReady ) return;
	D3DXMATRIX matY, matZ, matS;
	D3DXMatrixRotationY( &matY, app.eyeAlph );
	D3DXMatrixRotationZ( &matZ, app.eyeBeta );
	D3DXMatrixScaling( &matS, app.eyeScale, app.eyeScale, app.eyeScale );
	D3DXMATRIX eyeMat = matS * matZ * matY;
	D3DXVECTOR3 eye;
	D3DXVec3TransformNormal( &eye, &app.eyeBase, &eyeMat );
	eye += app.renderer.camera.at;
	app.renderer.camera.eye = eye;
}

static void UpdateAppLightDirection( AppState& app )
{
	if ( !app.rendererReady ) return;
	D3DXMATRIX matY, matZ;
	D3DXMatrixRotationY( &matY, app.lightAlph );
	D3DXMatrixRotationZ( &matZ, app.lightBeta );
	D3DXMATRIX mat = matZ * matY;
	D3DXVECTOR3 dir;
	D3DXVec3TransformNormal( &dir, &app.lightBaseDir, &mat );
	D3DXVec3Normalize( &dir, &dir );
	app.renderer.light.direction = dir;
}

// 旧 Create3DSpace / InitRender の初期値（カメラ・ライト・描画オプション）
static void InitAppRendererState( AppState& app )
{
	if ( !app.rendererReady ) return;

	app.renderer.camera.at    = D3DXVECTOR3( 0.f, -1.1f, 0.f );
	app.renderer.camera.up    = D3DXVECTOR3( 0.f, -1.f, 0.f );
	app.renderer.camera.fovY  = kPi / 4.f;
	app.renderer.camera.nearZ = 0.1f;
	app.renderer.camera.farZ  = 400.f;
	UpdateAppCameraEye( app );

	D3DXVECTOR3 dir( -0.3f, 1.0f, 0.3f );
	D3DXVec3Normalize( &app.lightBaseDir, &dir );
	app.renderer.light.direction = app.lightBaseDir;
	const float diffuse[4]  = { 0.8f, 0.8f, 0.8f, 1.0f };
	const float ambient[4]  = { 0.5f, 0.5f, 0.5f, 1.0f };
	const float specular[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
	for ( int i = 0; i < 4; ++i ) {
		app.renderer.light.diffuse[i]  = diffuse[i];
		app.renderer.light.ambient[i]  = ambient[i];
		app.renderer.light.specular[i] = specular[i];
	}

	// WM_INITDIALOG で false にしている既存挙動を維持
	app.renderer.options.outline     = app.dispToon2;
	app.renderer.options.toon        = app.dispToon;
	app.renderer.options.doubleSided = app.dispBackFace;
}

static bool PlayPcMotion( AppState& app, const std::string& name, bool schedule = false )
{
	if ( !app.pcInst || name.empty() ) return false;
	const ewhm::MotionSet set = schedule ? app.pcScheduleSet : app.pcMotionSet;
	// AltanaView と同様、Schedule は 1 回のみ（最終ポーズ保持）、Motion はループ。
	const bool loop = !schedule;
	if ( !app.pcInst->animation().Play( name, ewhm::PlayOptions{ set, loop, 1.0f, schedule } ) )
		return false;
	if ( app.animPaused ) app.pcInst->animation().SetSpeed( 0.0f );
	return true;
}

// 0x3C ターゲットスケジュール開始時に PC モデルの同名スケジュールを 1 回再生する
// （非ループで最終ポーズを保持。PC スケジュールセットに無い名前は false）
static bool PlayPcScheduleOnce( AppState& app, const std::string& name )
{
	if ( !app.pcInst || name.empty() ) return false;
	if ( !app.pcInst->animation().Play( name, ewhm::PlayOptions{ app.pcScheduleSet, false, 1.0f, true } ) )
		return false;
	if ( app.animPaused ) app.pcInst->animation().SetSpeed( 0.0f );
	return true;
}

static bool PlayNpcMotion( AppState& app, const std::string& name, bool schedule = false )
{
	if ( !app.npcInst || name.empty() ) return false;
	// AltanaView と同様、Schedule は 1 回のみ（最終ポーズ保持）、Motion はループ。
	const bool loop = !schedule;
	if ( !app.npcInst->animation().Play( name, ewhm::PlayOptions{ ewhm::MotionSet::Default, loop, 1.0f, schedule } ) )
		return false;
	if ( app.animPaused ) app.npcInst->animation().SetSpeed( 0.0f );
	return true;
}

// Schedule 再生に連動して PC / NPC スロットのスケジュールエフェクトを開始・停止する。
// カタログに無い・エフェクト無しのスケジュールは失敗するが無視する（モーションのみ継続）。
// StartScheduleEffect はカタログ非掲載時に停止せず失敗するため、先にスロットを停止して
// 前のスケジュールのエフェクトが残らないようにする。
static bool PlayPcScheduleEffect( AppState& app, const std::string& scheduleName )
{
	if ( !app.effects || !app.pcAsset ) return false;
	app.effects->StopScheduleEffect( true );
	const ewhm::Result r =
		app.effects->StartScheduleEffect( app.pcAsset->GetBaseDatPath().c_str(), scheduleName.c_str(), true );
	return r.ok;
}

static void StopPcScheduleEffect( AppState& app )
{
	if ( app.effects ) app.effects->StopScheduleEffect( true );
}

static bool PlayNpcScheduleEffect( AppState& app, const std::string& scheduleName )
{
	if ( !app.effects || !app.npcAsset ) return false;
	app.effects->StopScheduleEffect( false );
	const ewhm::Result r =
		app.effects->StartScheduleEffect( app.npcAsset->GetBaseDatPath().c_str(), scheduleName.c_str(), false );
	return r.ok;
}

static void StopNpcScheduleEffect( AppState& app )
{
	if ( app.effects ) app.effects->StopScheduleEffect( false );
}

// DNO → ffxiDir 相対 DAT パス（PC パーツ/武器の 0x57 コンテキスト用）
static std::string RelDatPathFromDno( ewhm::Dno dno )
{
	const unsigned rom = (unsigned)HIWORD( dno );
	const unsigned low = (unsigned)LOWORD( dno );
	if ( rom < 1 || rom > 9 ) return std::string();
	char prefix[16];
	if ( rom == 1 ) strcpy( prefix, "ROM" );
	else sprintf( prefix, "ROM%u", rom );
	char buf[64];
	sprintf( buf, "%s\\%u\\%u.DAT", prefix, low / 0x80u, low % 0x80u );
	return std::string( buf );
}

// PC のロード済みパーツ/武器 DAT をモデル Schedule の 0x57 解決コンテキストとして設定する。
// SetScheduleContextDats は PC スロットを停止してから差し替えるため、再読込時は停止後に呼ぶ。
static void UpdatePcScheduleContextDats( AppState& app )
{
	if ( !app.effects ) return;
	const ewhm::Dno dnos[] = {
		app.pcLoadout.race, app.pcLoadout.face, app.pcLoadout.head, app.pcLoadout.body,
		app.pcLoadout.hands, app.pcLoadout.legs, app.pcLoadout.feet,
		app.pcLoadout.weaponR, app.pcLoadout.weaponL, app.pcLoadout.weaponRanged
	};
	std::vector<std::string> paths;
	for ( size_t i = 0; i < sizeof( dnos ) / sizeof( dnos[0] ); ++i ) {
		std::string rel = RelDatPathFromDno( dnos[i] );
		if ( rel.empty() ) continue;
		if ( std::find( paths.begin(), paths.end(), rel ) == paths.end() )
			paths.push_back( rel );
	}
	std::vector<const char*> ptrs;
	for ( size_t i = 0; i < paths.size(); ++i ) ptrs.push_back( paths[i].c_str() );
	app.effects->SetScheduleContextDats( ptrs.empty() ? NULL : &ptrs[0], (int)ptrs.size() );
}

// 表示状態を dispBoth / pcActive から反映する。
// 同時表示時は 2 体が並んで見えるように Z 方向へ配置する（RH ビューで画面右は +Z なので PC は -Z 側＝画面左、NPC は +Z 側＝画面右）。
static void ApplyInstanceVisibility( AppState& app )
{
	const bool both = app.dispBoth && app.pcInst && app.npcInst;
	if ( app.pcInst ) {
		app.pcInst->SetVisible( both || app.pcActive );
		app.pcInst->transform.pos.z = both ? -1.125f : 0.0f;
		app.pcInst->transform.pos.x = 0.0f;
	}
	if ( app.npcInst ) {
		app.npcInst->SetVisible( both || !app.pcActive );
		app.npcInst->transform.pos.z = both ? 1.125f : 0.0f;
		app.npcInst->transform.pos.x = 0.0f;
	}
}

// 一時停止状態を再生プレイヤーへ反映する。同時表示時は双方を対象にする。
static void ApplyPauseSpeedToPlayers( AppState& app )
{
	const float spd = app.animPaused ? 0.0f : 1.0f;
	if ( app.dispBoth ) {
		if ( app.pcInst ) app.pcInst->animation().SetSpeed( spd );
		if ( app.npcInst ) app.npcInst->animation().SetSpeed( spd );
	} else if ( ewhm::AnimationPlayer* anim = GetActivePlayer( app ) ) {
		anim->SetSpeed( spd );
	}
}

// ---- Action パネル（スケジュール・モーション）ヘルパー ----

// 種別コンボへ (Basic)/(Battle)/(Emote)/(WS) を一度だけ追加し先頭を選択する
static void FillMotionSetCombo( HWND dlg, int comboId )
{
	HWND combo = GetDlgItem( dlg, comboId );
	if ( !combo ) return;
	if ( SendMessage( combo, CB_GETCOUNT, 0, 0L ) != 0 ) {
		SendMessage( combo, CB_SETCURSEL, 0, 0L );
		return;
	}
	static const char* const kLabels[] = { "(Basic)", "(Battle)", "(Emote)", "(WS)" };
	for ( int i = 0; i < 4; ++i ) {
		SendMessage( combo, CB_ADDSTRING, 0, (LPARAM)kLabels[i] );
	}
	SendMessage( combo, CB_SETCURSEL, 0, 0L );
}

static ewhm::MotionSet MotionSetFromComboSel( int sel )
{
	switch ( sel ) {
	case 1: return ewhm::MotionSet::Battle;
	case 2: return ewhm::MotionSet::Emote;
	case 3: return ewhm::MotionSet::WeaponSkill;
	default: return ewhm::MotionSet::Default;
	}
}

static int ComboSelFromMotionSet( ewhm::MotionSet set )
{
	switch ( set ) {
	case ewhm::MotionSet::Battle: return 1;
	case ewhm::MotionSet::Emote: return 2;
	case ewhm::MotionSet::WeaponSkill: return 3;
	default: return 0;
	}
}

// スケジュールコンボの再構築（振る舞いは RebuildMotionCombo と同じ）
static std::string RebuildScheduleCombo( HWND dlg, int comboId, const std::vector<std::string>& names,
                                         const std::string& desired )
{
	return RebuildMotionCombo( dlg, comboId, names, desired );
}

static void UpdateActionCount( HWND dlg, int countId, int count )
{
	char buf[32];
	wsprintfA( buf, "/ %d", count );
	SetWindowText( GetDlgItem( dlg, countId ), buf );
}

// PC タブの Action コンボ・件数・Schedule 行の有効状態を現在の pcMotionSet / pcScheduleSet に合わせて更新する
static void UpdatePcActionCombos( AppState& app, HWND dlg )
{
	if ( !app.pcAsset ) {
		RebuildMotionCombo( dlg, IDC_COMBO8, std::vector<std::string>(), std::string() );
		RebuildScheduleCombo( dlg, IDC_COMBO_SCHED_PC, std::vector<std::string>(), std::string() );
		UpdateActionCount( dlg, IDC_STATIC_MOTION_COUNT_PC, 0 );
		UpdateActionCount( dlg, IDC_STATIC_SCHED_COUNT_PC, 0 );
		EnableWindow( GetDlgItem( dlg, IDC_RADIO_SCHEDULE_PC ), FALSE );
		EnableWindow( GetDlgItem( dlg, IDC_COMBO_SCHED_PC ), FALSE );
		EnableWindow( GetDlgItem( dlg, IDC_BTN_SCHED_PLAY_PC ), FALSE );
		CheckRadioButton( dlg, IDC_RADIO_SCHEDULE_PC, IDC_RADIO_MOTION_PC, IDC_RADIO_MOTION_PC );
		return;
	}

	SendMessage( GetDlgItem( dlg, IDC_COMBO_SCHEDULESET ), CB_SETCURSEL,
	             (WPARAM)ComboSelFromMotionSet( app.pcScheduleSet ), 0L );

	const std::string desiredMotion = GetComboText( dlg, IDC_COMBO8 );
	const std::string desiredSched  = GetComboText( dlg, IDC_COMBO_SCHED_PC );
	app.pcAsset->EnsureMotionSet( app.pcMotionSet );	// 失敗は無視
	app.pcAsset->EnsureScheduleSet( app.pcScheduleSet );	// 失敗は無視
	std::vector<std::string> motions = app.pcAsset->GetMotionNames( app.pcMotionSet );
	std::vector<std::string> scheds  = app.pcAsset->GetScheduleNames( app.pcScheduleSet );
	RebuildMotionCombo( dlg, IDC_COMBO8, motions, desiredMotion );
	RebuildScheduleCombo( dlg, IDC_COMBO_SCHED_PC, scheds, desiredSched );
	UpdateActionCount( dlg, IDC_STATIC_MOTION_COUNT_PC, (int)motions.size() );
	UpdateActionCount( dlg, IDC_STATIC_SCHED_COUNT_PC, (int)scheds.size() );

	const BOOL hasSched = scheds.empty() ? FALSE : TRUE;
	EnableWindow( GetDlgItem( dlg, IDC_RADIO_SCHEDULE_PC ), hasSched );
	EnableWindow( GetDlgItem( dlg, IDC_COMBO_SCHED_PC ), hasSched );
	EnableWindow( GetDlgItem( dlg, IDC_BTN_SCHED_PLAY_PC ), hasSched );
	if ( !hasSched ) {
		CheckRadioButton( dlg, IDC_RADIO_SCHEDULE_PC, IDC_RADIO_MOTION_PC, IDC_RADIO_MOTION_PC );
	}
}

// NPC タブの Action コンボ・件数・Schedule 行の有効状態を更新する（NPC は Default 固定）
static void UpdateNpcActionCombos( AppState& app, HWND dlg )
{
	if ( !app.npcAsset ) {
		RebuildMotionCombo( dlg, IDC_COMBO9, std::vector<std::string>(), std::string() );
		RebuildScheduleCombo( dlg, IDC_COMBO_SCHED_NPC, std::vector<std::string>(), std::string() );
		UpdateActionCount( dlg, IDC_STATIC_MOTION_COUNT_NPC, 0 );
		UpdateActionCount( dlg, IDC_STATIC_SCHED_COUNT_NPC, 0 );
		EnableWindow( GetDlgItem( dlg, IDC_RADIO_SCHEDULE_NPC ), FALSE );
		EnableWindow( GetDlgItem( dlg, IDC_COMBO_SCHED_NPC ), FALSE );
		EnableWindow( GetDlgItem( dlg, IDC_BTN_SCHED_PLAY_NPC ), FALSE );
		CheckRadioButton( dlg, IDC_RADIO_SCHEDULE_NPC, IDC_RADIO_MOTION_NPC, IDC_RADIO_MOTION_NPC );
		return;
	}

	const std::string desiredMotion = GetComboText( dlg, IDC_COMBO9 );
	const std::string desiredSched  = GetComboText( dlg, IDC_COMBO_SCHED_NPC );
	app.npcAsset->EnsureMotionSet( ewhm::MotionSet::Default );	// 失敗は無視
	app.npcAsset->EnsureScheduleSet( ewhm::MotionSet::Default );	// 失敗は無視
	std::vector<std::string> motions = app.npcAsset->GetMotionNames( ewhm::MotionSet::Default );
	std::vector<std::string> scheds  = app.npcAsset->GetScheduleNames( ewhm::MotionSet::Default );
	RebuildMotionCombo( dlg, IDC_COMBO9, motions, desiredMotion );
	RebuildScheduleCombo( dlg, IDC_COMBO_SCHED_NPC, scheds, desiredSched );
	UpdateActionCount( dlg, IDC_STATIC_MOTION_COUNT_NPC, (int)motions.size() );
	UpdateActionCount( dlg, IDC_STATIC_SCHED_COUNT_NPC, (int)scheds.size() );

	const BOOL hasSched = scheds.empty() ? FALSE : TRUE;
	EnableWindow( GetDlgItem( dlg, IDC_RADIO_SCHEDULE_NPC ), hasSched );
	EnableWindow( GetDlgItem( dlg, IDC_COMBO_SCHED_NPC ), hasSched );
	EnableWindow( GetDlgItem( dlg, IDC_BTN_SCHED_PLAY_NPC ), hasSched );
	if ( !hasSched ) {
		CheckRadioButton( dlg, IDC_RADIO_SCHEDULE_NPC, IDC_RADIO_MOTION_NPC, IDC_RADIO_MOTION_NPC );
	}
}

// 選択中の行（Schedule / Motion）の項目を再生し、一時停止を解除して再開する。
// 再生に失敗した場合は一時停止状態を変更せず、ラジオも切り替えない。
static void PlayPcItem( AppState& app, bool schedule )
{
	if ( !app.dialog ) return;
	const std::string name = GetComboText( app.dialog, schedule ? IDC_COMBO_SCHED_PC : IDC_COMBO8 );
	if ( name.empty() ) return;
	if ( schedule ) {
		// モーションキューを持たない Schedule（音声・エフェクトのみ等）でも
		// エフェクトを開始できれば再生成功として扱う。
		const bool motionOk = PlayPcMotion( app, name, true );
		const bool effectOk = PlayPcScheduleEffect( app, name );
		if ( !motionOk && !effectOk ) return;
	} else {
		if ( !PlayPcMotion( app, name, false ) ) return;
		StopPcScheduleEffect( app );
	}
	CheckRadioButton( app.dialog, IDC_RADIO_SCHEDULE_PC, IDC_RADIO_MOTION_PC,
	                  schedule ? IDC_RADIO_SCHEDULE_PC : IDC_RADIO_MOTION_PC );
	app.animPaused = false;
	ApplyPauseSpeedToPlayers( app );
	UpdateAnimControlState( app, app.dialog );
}

static void PlayNpcItem( AppState& app, bool schedule )
{
	if ( !app.dialog ) return;
	const std::string name = GetComboText( app.dialog, schedule ? IDC_COMBO_SCHED_NPC : IDC_COMBO9 );
	if ( name.empty() ) return;
	if ( schedule ) {
		// モーションキューを持たない Schedule（音声・エフェクトのみ等）でも
		// エフェクトを開始できれば再生成功として扱う。
		const bool motionOk = PlayNpcMotion( app, name, true );
		const bool effectOk = PlayNpcScheduleEffect( app, name );
		if ( !motionOk && !effectOk ) return;
	} else {
		if ( !PlayNpcMotion( app, name, false ) ) return;
		StopNpcScheduleEffect( app );
	}
	CheckRadioButton( app.dialog, IDC_RADIO_SCHEDULE_NPC, IDC_RADIO_MOTION_NPC,
	                  schedule ? IDC_RADIO_SCHEDULE_NPC : IDC_RADIO_MOTION_NPC );
	app.animPaused = false;
	ApplyPauseSpeedToPlayers( app );
	UpdateAnimControlState( app, app.dialog );
}

// タブページ
enum TabPage { TAB_PC = 0, TAB_NPC = 1, TAB_DISPLAY = 2, TAB_EFFECT = 3 };

static const int kTabPcControls[] = {
	IDC_GRP_PC_EQUIP,
	IDC_STATIC_PC_RACE, IDC_STATIC_PC_FACE, IDC_STATIC_PC_HEAD, IDC_STATIC_PC_BODY,
	IDC_STATIC_PC_HANDS, IDC_STATIC_PC_LEGS, IDC_STATIC_PC_FEET,
	IDC_COMBO1, IDC_COMBO2, IDC_COMBO3, IDC_COMBO4, IDC_COMBO5, IDC_COMBO6, IDC_COMBO7,
	IDC_GRP_PC_WEAPON,
	IDC_STATIC_PC_WEAPON_R, IDC_STATIC_PC_WEAPON_L, IDC_STATIC_PC_WEAPON_RANGED,
	IDC_COMBO10, IDC_COMBO11, IDC_COMBO12,
	IDC_GRP_PC_ACTION,
	IDC_COMBO_SCHEDULESET,
	IDC_RADIO_SCHEDULE_PC, IDC_COMBO_SCHED_PC, IDC_STATIC_SCHED_COUNT_PC, IDC_BTN_SCHED_PLAY_PC,
	IDC_RADIO_MOTION_PC, IDC_COMBO8, IDC_STATIC_MOTION_COUNT_PC, IDC_BTN_MOTION_PLAY_PC,
	IDC_BTN_STOP_PC, IDC_BTN_RESET_PC,
};

static const int kTabNpcControls[] = {
	IDC_GRP_NPC_BODY, IDC_STATIC_NPC_BODY, IDC_COMBO31,
	IDC_GRP_NPC_ACTION,
	IDC_RADIO_SCHEDULE_NPC, IDC_COMBO_SCHED_NPC, IDC_STATIC_SCHED_COUNT_NPC, IDC_BTN_SCHED_PLAY_NPC,
	IDC_RADIO_MOTION_NPC, IDC_COMBO9, IDC_STATIC_MOTION_COUNT_NPC, IDC_BTN_MOTION_PLAY_NPC,
	IDC_BTN_STOP_NPC, IDC_BTN_RESET_NPC,
};

static const int kTabDisplayControls[] = {
	IDC_GRP_DISPLAY,
	IDC_CHECK4, IDC_CHECK1, IDC_CHECK2, IDC_CHECK3,
	IDC_GRP_PLAYBACK,
	IDC_STATIC_ANIM_TARGET, IDC_BTN_PAUSE_ALL, IDC_SLIDER_ANIM, IDC_STATIC_ANIM_TIME,
};

static const int kTabEffectControls[] = {
	IDC_STATIC_EFFECT_CATEGORY, IDC_COMBO_EFFECT_CATEGORY,
	IDC_STATIC_EFFECT_LIST, IDC_LIST_EFFECT,
	IDC_STATIC_EFFECT_BONE, IDC_COMBO_EFFECT_BONE,
	IDC_STATIC_EFFECT_SCHEDULE, IDC_COMBO_EFFECT_SCHEDULE,
	IDC_BTN_EFFECT_RESET, IDC_BTN_EFFECT_STOP, IDC_STATIC_EFFECT_STATUS,
};

// 対象ページのコントロールのみ表示し、タブに応じて pcActive を更新する
static void ShowTabPage( AppState& app, HWND dlg, int page )
{
	if ( page < TAB_PC || page > TAB_EFFECT ) return;
	const int* pages[]   = { kTabPcControls, kTabNpcControls, kTabDisplayControls, kTabEffectControls };
	const size_t counts[] = {
		sizeof(kTabPcControls) / sizeof(kTabPcControls[0]),
		sizeof(kTabNpcControls) / sizeof(kTabNpcControls[0]),
		sizeof(kTabDisplayControls) / sizeof(kTabDisplayControls[0]),
		sizeof(kTabEffectControls) / sizeof(kTabEffectControls[0]),
	};
	for ( int p = TAB_PC; p <= TAB_EFFECT; ++p ) {
		for ( size_t i = 0; i < counts[p]; ++i ) {
			HWND ctl = GetDlgItem( dlg, pages[p][i] );
			if ( ctl ) ShowWindow( ctl, p == page ? SW_SHOW : SW_HIDE );
		}
	}
	// 該当インスタンスが無い場合は存在する側の表示を維持する
	if ( page == TAB_PC ) {
		app.pcActive = ( app.pcInst != nullptr ) || ( app.npcInst == nullptr );
	} else if ( page == TAB_NPC ) {
		app.pcActive = ( app.npcInst == nullptr ) && ( app.pcInst != nullptr );
	}
	ApplyInstanceVisibility( app );
	ApplyPauseSpeedToPlayers( app );
	UpdateAnimControlState( app, dlg );
}

static void InitMainTabs( HWND dlg )
{
	HWND tab = GetDlgItem( dlg, IDC_TAB_MAIN );
	if ( !tab ) return;
	static const char* const kTitles[] = { "PC", "NPC", "表示", "Effect" };
	for ( int i = 0; i < 4; ++i ) {
		TCITEM tie = {};
		tie.mask = TCIF_TEXT;
		tie.pszText = const_cast<char*>( kTitles[i] );
		TabCtrl_InsertItem( tab, i, &tie );
	}
}

//----------------------------------------------------------------------
// Effect タブ
//----------------------------------------------------------------------

// リスト表示文字列: Palladium パネル同様 "DAT パス(.DAT を除く) 名前"
static std::string BuildEffectListText( const ewhm::EffectEntryInfo& entry )
{
	std::string display = entry.path;
	const size_t len = display.size();
	if ( len > 4 && _stricmp( display.c_str() + len - 4, ".dat" ) == 0 ) {
		display.erase( len - 4 );
	}
	display += ' ';
	display += entry.name;
	return display;
}

// カテゴリ選択とリスト行から一覧全体のエントリインデックスを求める。
// カテゴリが 1 つも無い一覧ではカテゴリ外エントリ全件をリストに並べるため、
// カテゴリ選択 -1 のときは行番号がそのままエントリインデックスになる。
static bool EffectListEntryIndex( const ewhm::EffectSystem& effects, int cat, int row, int& outIndex )
{
	if ( row < 0 ) return false;
	const int catCount = effects.GetCategoryCount();
	if ( cat >= 0 && cat < catCount ) {
		const ewhm::EffectCategoryInfo info = effects.GetCategory( cat );
		if ( row >= info.count ) return false;
		const int index = info.first + row;
		if ( index < 0 || index >= effects.GetEffectCount() ) return false;
		outIndex = index;
		return true;
	}
	if ( cat < 0 && catCount == 0 ) {
		if ( row >= effects.GetEffectCount() ) return false;
		outIndex = row;
		return true;
	}
	return false;
}

// 指定カテゴリのエントリでエフェクトリストを再構築し、選択を解除する
static void PopulateEffectList( AppState& app, HWND dlg, int cat )
{
	HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
	if ( !list ) return;
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;
	SendMessageA( list, LB_RESETCONTENT, 0, 0 );
	if ( app.effects ) {
		const int catCount = app.effects->GetCategoryCount();
		int first = 0;
		int count = 0;
		if ( cat >= 0 && cat < catCount ) {
			const ewhm::EffectCategoryInfo info = app.effects->GetCategory( cat );
			first = info.first;
			count = info.count;
		} else if ( cat < 0 && catCount == 0 ) {
			first = 0;
			count = app.effects->GetEffectCount();
		}
		for ( int i = 0; i < count; ++i ) {
			const int index = first + i;
			if ( index < 0 || index >= app.effects->GetEffectCount() ) break;
			const std::string text = BuildEffectListText( app.effects->GetEffect( index ) );
			SendMessageA( list, LB_ADDSTRING, 0, (LPARAM)text.c_str() );
		}
	}
	SendMessageA( list, LB_SETCURSEL, (WPARAM)-1, 0 );
	app.effectUpdating = prevUpdating;
}

// Bone コンボ: 先頭 "Root (Transform)"（インスタンス Transform 追従）、
// 以降は PC/NPC の最大ボーン数分の "Bone %d"。両インスタンス無し、または
// エフェクト一覧が利用できない（未初期化/読込失敗）場合は空＋無効化。
static void UpdateEffectBoneCombo( AppState& app, HWND dlg )
{
	HWND combo = GetDlgItem( dlg, IDC_COMBO_EFFECT_BONE );
	if ( !combo ) return;
	const int pcBones = ( app.pcInst && app.pcInst->GetAsset() ) ? app.pcInst->GetAsset()->GetBoneCount() : 0;
	const int npcBones = ( app.npcInst && app.npcInst->GetAsset() ) ? app.npcInst->GetAsset()->GetBoneCount() : 0;
	const int maxBones = pcBones > npcBones ? pcBones : npcBones;
	const bool listAvailable = app.effects && app.effects->GetEffectCount() > 0;
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;
	SendMessageA( combo, CB_RESETCONTENT, 0, 0 );
	if ( !listAvailable || maxBones <= 0 ) {
		SendMessageA( combo, CB_SETCURSEL, (WPARAM)-1, 0 );
		EnableWindow( combo, FALSE );
		app.effectBoneIndex = -1;
		app.effectUpdating = prevUpdating;
		return;
	}
	EnableWindow( combo, TRUE );
	SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)"Root (Transform)" );
	for ( int i = 0; i < maxBones; ++i ) {
		char label[32];
		wsprintfA( label, "Bone %d", i );
		SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)label );
	}
	int sel = 0;
	if ( app.effectBoneIndex >= 0 && app.effectBoneIndex < maxBones ) {
		sel = app.effectBoneIndex + 1;
	} else {
		app.effectBoneIndex = -1;
	}
	SendMessageA( combo, CB_SETCURSEL, (WPARAM)sel, 0 );
	app.effectUpdating = prevUpdating;
}

static void ClearEffectScheduleCombo( AppState& app, HWND dlg )
{
	HWND combo = GetDlgItem( dlg, IDC_COMBO_EFFECT_SCHEDULE );
	if ( !combo ) return;
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;
	SendMessageA( combo, CB_RESETCONTENT, 0, 0 );
	SendMessageA( combo, CB_SETCURSEL, (WPARAM)-1, 0 );
	app.effectUpdating = prevUpdating;
}

// 指定ハンドルのスケジュール一覧をコンボへ入れ、選択中スケジュールを選ぶ（0 は空）
static void UpdateEffectScheduleCombo( AppState& app, HWND dlg, ewhm::EffectHandle handle )
{
	HWND combo = GetDlgItem( dlg, IDC_COMBO_EFFECT_SCHEDULE );
	if ( !combo ) return;
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;
	SendMessageA( combo, CB_RESETCONTENT, 0, 0 );
	int sel = -1;
	if ( app.effects && handle != 0 ) {
		const std::vector<std::string> schedules = app.effects->GetSchedules( handle );
		const std::string selected = app.effects->GetSelectedSchedule( handle );
		for ( size_t i = 0; i < schedules.size(); ++i ) {
			SendMessageA( combo, CB_ADDSTRING, 0, (LPARAM)schedules[i].c_str() );
			if ( schedules[i] == selected ) sel = (int)i;
		}
	}
	SendMessageA( combo, CB_SETCURSEL, (WPARAM)sel, 0 );
	app.effectUpdating = prevUpdating;
}

static void SetEffectStatus( AppState& app, HWND dlg, const std::string& text )
{
	app.effectStatus = text;
	if ( dlg ) SetDlgItemTextA( dlg, IDC_STATIC_EFFECT_STATUS, text.c_str() );
}

// フォーカスされている選択行（LB_GETCURSEL）を返す。無ければ最初の選択行、選択も無ければ -1
static int FocusedEffectRow( HWND dlg )
{
	HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
	if ( !list ) return -1;
	const int cur = (int)SendMessageA( list, LB_GETCURSEL, 0, 0 );
	if ( cur >= 0 && SendMessageA( list, LB_GETSEL, (WPARAM)cur, 0 ) > 0 ) return cur;
	const int count = (int)SendMessageA( list, LB_GETCOUNT, 0, 0 );
	for ( int i = 0; i < count; ++i ) {
		if ( SendMessageA( list, LB_GETSEL, (WPARAM)i, 0 ) > 0 ) return i;
	}
	return -1;
}

// 行番号に対応する再生中インスタンスのハンドルを返す（無ければ 0）
static ewhm::EffectHandle ActiveEffectHandleForRow( const AppState& app, HWND dlg, int row )
{
	if ( !app.effects || row < 0 ) return 0;
	const int cat = (int)SendMessageA( GetDlgItem( dlg, IDC_COMBO_EFFECT_CATEGORY ), CB_GETCURSEL, 0, 0 );
	int index = -1;
	if ( !EffectListEntryIndex( *app.effects, cat, row, index ) ) return 0;
	const std::vector<ewhm::ActiveEffectInfo> active = app.effects->GetActiveEffects();
	for ( size_t i = 0; i < active.size(); ++i ) {
		if ( active[i].effectIndex == index ) return active[i].handle;
	}
	return 0;
}

// リストの選択行と再生中インスタンスを突き合わせ、選択状態を再生状態へ反映する
static void SyncEffectSelection( AppState& app, HWND dlg )
{
	HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
	if ( !list || !app.effects ) return;
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;

	const int cat = (int)SendMessageA( GetDlgItem( dlg, IDC_COMBO_EFFECT_CATEGORY ), CB_GETCURSEL, 0, 0 );
	const int rowCount = (int)SendMessageA( list, LB_GETCOUNT, 0, 0 );

	// 選択行 → エフェクトインデックス
	struct SelectedRow { int row; int index; };
	std::vector<SelectedRow> selected;
	for ( int row = 0; row < rowCount; ++row ) {
		if ( SendMessageA( list, LB_GETSEL, (WPARAM)row, 0 ) <= 0 ) continue;
		int index = -1;
		if ( EffectListEntryIndex( *app.effects, cat, row, index ) )
			selected.push_back( SelectedRow{ row, index } );
	}

	// 選択されなくなったインスタンスを解除
	std::vector<ewhm::ActiveEffectInfo> active = app.effects->GetActiveEffects();
	for ( size_t i = 0; i < active.size(); ++i ) {
		bool wanted = false;
		for ( size_t j = 0; j < selected.size(); ++j ) {
			if ( selected[j].index == active[i].effectIndex ) { wanted = true; break; }
		}
		if ( !wanted ) app.effects->RemoveEffect( active[i].handle );
	}
	active = app.effects->GetActiveEffects();

	// 未ロードの選択行を追加（失敗した行は選択解除してエラーを保持）
	std::string error;
	for ( size_t j = 0; j < selected.size(); ++j ) {
		const int index = selected[j].index;
		bool loaded = false;
		for ( size_t k = 0; k < active.size(); ++k ) {
			if ( active[k].effectIndex == index ) { loaded = true; break; }
		}
		if ( loaded ) continue;
		ewhm::EffectHandle handle = 0;
		const ewhm::Result r = app.effects->AddEffect( index, &handle );
		if ( r.ok ) {
			ewhm::ActiveEffectInfo info;
			info.handle = handle;
			info.effectIndex = index;
			info.name = app.effects->GetEffect( index ).name;
			active.push_back( info );
		} else {
			SendMessageA( list, LB_SETSEL, FALSE, (LPARAM)selected[j].row );
			if ( error.empty() ) error = r.message;
		}
	}

	// フォーカス行のスケジュールコンボを更新
	const ewhm::EffectHandle focusHandle = ActiveEffectHandleForRow( app, dlg, FocusedEffectRow( dlg ) );
	UpdateEffectScheduleCombo( app, dlg, focusHandle );

	// ステータス: エラー優先、無ければ名前連結（0 件は未選択）
	if ( !error.empty() ) {
		SetEffectStatus( app, dlg, error );
	} else if ( active.empty() ) {
		SetEffectStatus( app, dlg, "未選択" );
	} else {
		std::string status;
		for ( size_t i = 0; i < active.size(); ++i ) {
			if ( !status.empty() ) status += ", ";
			status += active[i].name;
		}
		SetEffectStatus( app, dlg, status );
	}
	app.effectUpdating = prevUpdating;
}

// リスト選択・スケジュールコンボ・ステータスを未選択状態にする
// （再生中インスタンスの解除は呼び出し側で行う）
static void ClearEffectSelectionUI( AppState& app, HWND dlg )
{
	HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
	if ( list ) {
		const bool prevUpdating = app.effectUpdating;
		app.effectUpdating = true;
		SendMessageA( list, LB_SETSEL, FALSE, (LPARAM)-1 );
		SendMessageA( list, LB_SETCURSEL, (WPARAM)-1, 0 );
		app.effectUpdating = prevUpdating;
	}
	ClearEffectScheduleCombo( app, dlg );
	SetEffectStatus( app, dlg, "未選択" );
}

// Effect タブの操作系コントロール（カテゴリ・リスト・スケジュール・Reset・停止）の有効/無効を切り替える
static void SetEffectControlsEnabled( HWND dlg, bool enable )
{
	const int ids[] = {
		IDC_COMBO_EFFECT_CATEGORY,
		IDC_LIST_EFFECT,
		IDC_COMBO_EFFECT_SCHEDULE,
		IDC_BTN_EFFECT_RESET,
		IDC_BTN_EFFECT_STOP,
	};
	for ( size_t i = 0; i < sizeof( ids ) / sizeof( ids[0] ); ++i ) {
		HWND ctl = GetDlgItem( dlg, ids[i] );
		if ( ctl ) EnableWindow( ctl, enable ? TRUE : FALSE );
	}
}

// Effect タブの初期内容（カテゴリ・先頭カテゴリのリスト・ステータス）を構築する
static void InitEffectTab( AppState& app, HWND dlg )
{
	HWND catCombo = GetDlgItem( dlg, IDC_COMBO_EFFECT_CATEGORY );
	HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
	const bool prevUpdating = app.effectUpdating;
	app.effectUpdating = true;
	if ( catCombo ) SendMessageA( catCombo, CB_RESETCONTENT, 0, 0 );
	if ( list ) SendMessageA( list, LB_RESETCONTENT, 0, 0 );
	if ( catCombo ) SendMessageA( catCombo, CB_SETCURSEL, (WPARAM)-1, 0 );
	if ( list ) SendMessageA( list, LB_SETCURSEL, (WPARAM)-1, 0 );
	app.effectUpdating = prevUpdating;
	ClearEffectScheduleCombo( app, dlg );
	UpdateEffectBoneCombo( app, dlg );

	if ( !app.effects || app.effects->GetEffectCount() == 0 ) {
		SetEffectControlsEnabled( dlg, false );
		HWND boneCombo = GetDlgItem( dlg, IDC_COMBO_EFFECT_BONE );
		if ( boneCombo ) EnableWindow( boneCombo, FALSE );
		std::string msg;
		if ( app.effects && !app.effectStatus.empty() ) {
			// 一覧の読み込みに失敗した（EffectSystem は初期化済みだが一覧が空）
			msg = std::string( "一覧を読み込めません\n" ) + app.effectStatus;
		} else if ( app.effectStatus.empty() ) {
			msg = "エフェクトを利用できません";
		} else {
			msg = app.effectStatus;
		}
		SetEffectStatus( app, dlg, msg );
		return;
	}

	SetEffectControlsEnabled( dlg, true );
	const int catCount = app.effects->GetCategoryCount();
	if ( catCombo ) {
		app.effectUpdating = true;
		for ( int i = 0; i < catCount; ++i ) {
			const std::string name = app.effects->GetCategory( i ).name;
			SendMessageA( catCombo, CB_ADDSTRING, 0, (LPARAM)name.c_str() );
		}
		if ( catCount > 0 ) SendMessageA( catCombo, CB_SETCURSEL, 0, 0 );
		app.effectUpdating = prevUpdating;
	}
	PopulateEffectList( app, dlg, catCount > 0 ? 0 : -1 );
	const std::string status = app.effectStatus.empty() ? std::string( "未選択" ) : app.effectStatus;
	SetEffectStatus( app, dlg, status );
}

// 出力パス末尾に拡張子が無ければ補う（Export API 側の補正と同じ規則・大文字小文字を区別しない）
static std::string EnsureExportPath( const char* path, const char* ext )
{
	std::string p = path ? path : "";
	const size_t extLen = ext ? strlen( ext ) : 0;
	if ( !p.empty() && extLen > 0 && ( p.size() < extLen || _stricmp( p.c_str() + p.size() - extLen, ext ) != 0 ) ) {
		p += ext;
	}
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

static void ShutdownApp( AppState& app )
{
	std::vector<ewhm::ModelInstance*> instances = app.scene.GetInstances();
	for ( size_t i = 0; i < instances.size(); ++i ) {
		if ( instances[i] ) app.scene.RemoveInstance( *instances[i] );
	}
	app.pcInst = nullptr;
	app.npcInst = nullptr;
	app.pcAsset.reset();
	app.npcAsset.reset();
	if ( app.effects ) {
		app.effects->Shutdown();
		app.effects.reset();
	}
	app.renderer.Shutdown();
	app.rendererReady = false;
}

//======================================================================
//
//		WinMain関数
//
//======================================================================
int __stdcall WinMain( HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show )
{
	AppState app;

	HKEY hKey;
	char dirBuf[512] = {};
	GetCurrentDirectory( sizeof(dirBuf), dirBuf );
	app.execDir = dirBuf;
	std::string meshPath, texPath, effectPath = "effect_renew.txt";
	LoadInitFile( meshPath, texPath, effectPath );
	app.effectListPath = effectPath;

	std::string ffxiDir;
	{
		char regBuf[512] = {};
		if ( ERROR_SUCCESS == RegOpenKeyEx( HKEY_LOCAL_MACHINE,
			"SOFTWARE\\PlayOnline\\InstallFolder", 0, KEY_READ | KEY_WOW64_32KEY, &hKey ) ) {
			DWORD dwData = sizeof( regBuf );
			DWORD dwType = REG_SZ;
			RegQueryValueEx( hKey, "0001", NULL, &dwType, (LPBYTE)regBuf, &dwData );
			RegCloseKey( hKey );
			regBuf[sizeof(regBuf) - 1] = '\0';
			ffxiDir = regBuf;
		}
		if ( ffxiDir.empty() ) {
			MessageBox( NULL, "FinalFantasyXIをインストールしているPCで起動してください。！", "FF XI がインストールされてません", MB_OK );
			return -1;
		}
	}
	if ( ffxiDir.back() != '\\' ) ffxiDir.push_back( '\\' );
	app.engineConfig.ffxiDir          = ffxiDir;
	app.engineConfig.listDir          = app.execDir + "\\List";
	app.engineConfig.meshRedirectPath = meshPath;
	app.engineConfig.texRedirectPath  = texPath;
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
	wc.lpszClassName	= kClassName;
	if ( RegisterClass( &wc ) == NULL ) return false;

	//============================================================
	// ウィンドウサイズ取得
	//============================================================
	long window_w = app.screenWidth + GetSystemMetrics(SM_CXEDGE) + GetSystemMetrics(SM_CXBORDER) + GetSystemMetrics(SM_CXDLGFRAME);
	long window_h = app.screenHeight + GetSystemMetrics(SM_CYEDGE) + GetSystemMetrics(SM_CYBORDER) + GetSystemMetrics(SM_CYDLGFRAME) + GetSystemMetrics(SM_CYCAPTION);

	//============================================================
	// ウィンドウ生成
	//============================================================
	HWND hWindow = CreateWindowEx(
				WS_EX_APPWINDOW,
				kClassName,
				kAppName,
				WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_SIZEBOX | WS_VISIBLE ,
				GetSystemMetrics(SM_CXSCREEN)/2 - window_w/2,
				GetSystemMetrics(SM_CYSCREEN)/2 - window_h/2,
				window_w,
				window_h,
				NULL,
				NULL,
				inst,
				&app );
	// ダイアログ２作成
	HWND hDlg2 = CreateDialogParam( (HINSTANCE)GetWindowLongPtr(hWindow,GWLP_HINSTANCE), MAKEINTRESOURCE(IDD_DIALOG2), NULL, (DLGPROC)Dlg2Proc, (LPARAM)&app );
	app.dialog = hDlg2;
	InvalidateRect(hDlg2, NULL, TRUE);
	SetWindowPos( hDlg2,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE );
	ShowWindow( hDlg2,SW_HIDE );
	ShowWindow( hWindow,SW_SHOW );
	//============================================================
	// AppRenderer 初期化
	//============================================================
	if ( !app.renderer.Initialize( hWindow, app.screenWidth, app.screenHeight ) ) {
		MessageBox( NULL, "Direct3D の初期化に失敗しました。", "Error", MB_OK | MB_ICONERROR );
		ShutdownApp( app );
		timeEndPeriod( 1 );
		return false;
	}
	app.rendererReady = true;
	InitAppRendererState( app );

	//============================================================
	// モデルデータ初期化（公開 API）
	//============================================================
	ewhm::Result res;
	LoadPcLoadoutFromUI( hDlg2, app.pcLoadout );
	app.pcAsset = ewhm::ModelAsset::LoadPC( app.engineConfig, app.pcLoadout, &res );
	if ( !app.pcAsset ) {
		std::string msg = res.message.empty() ? std::string( "PCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( NULL, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONERROR );
		ShutdownApp( app );
		timeEndPeriod( 1 );
		return false;
	}

	app.npcDef.body = ReadComboDno( hDlg2, IDC_COMBO31 );
	res = ewhm::Result{};
	app.npcAsset = ewhm::ModelAsset::LoadNPC( app.engineConfig, app.npcDef, &res );
	if ( !app.npcAsset ) {
		// NPC の読み込み失敗は致命的にしない（PC のみで起動継続）
		std::string msg = res.message.empty() ? std::string( "NPCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( NULL, msg.c_str(), "モデル読み込み警告", MB_OK | MB_ICONWARNING );
		app.npcAsset.reset();
	}

	app.pcInst  = &app.scene.AddInstance( app.pcAsset, {} );
	app.npcInst = app.npcAsset ? &app.scene.AddInstance( app.npcAsset, {} ) : nullptr;
	UpdateBothCheckEnabled( app, hDlg2 );
	// 初期状態は PC 表示（pcActive は WM_INITDIALOG で true）
	ApplyInstanceVisibility( app );

	// モーションコンボ構築と初期モーション再生（"idl" が無ければ先頭）
	app.pcMotionSet = ewhm::MotionSet::Default;
	app.pcAsset->EnsureMotionSet( app.pcMotionSet );
	{
		std::vector<std::string> names = app.pcAsset->GetMotionNames( app.pcMotionSet );
		std::string sel = RebuildMotionCombo( hDlg2, IDC_COMBO8, names, "idl" );
		if ( !sel.empty() ) PlayPcMotion( app, sel );
	}
	if ( app.npcAsset ) {
		app.npcAsset->EnsureMotionSet( ewhm::MotionSet::Default );
		std::vector<std::string> names = app.npcAsset->GetMotionNames( ewhm::MotionSet::Default );
		std::string sel = RebuildMotionCombo( hDlg2, IDC_COMBO9, names, "idl" );
		if ( !sel.empty() ) PlayNpcMotion( app, sel );
	}
	// アセット生成後に Action コンボ・件数・Schedule 行の有効状態を反映する
	// （WM_INITDIALOG 時点ではアセット未生成のため）
	UpdatePcActionCombos( app, hDlg2 );
	UpdateNpcActionCombos( app, hDlg2 );
	// 初期ラジオ選択は初期再生（モーション）に合わせて Motion 行にする
	CheckRadioButton( hDlg2, IDC_RADIO_SCHEDULE_PC, IDC_RADIO_MOTION_PC, IDC_RADIO_MOTION_PC );
	CheckRadioButton( hDlg2, IDC_RADIO_SCHEDULE_NPC, IDC_RADIO_MOTION_NPC, IDC_RADIO_MOTION_NPC );
	UpdateAnimControlState( app, hDlg2 );

	//============================================================
	// エフェクト初期化（公開 API: EffectSystem）
	//============================================================
	if ( !app.engineConfig.onLog ) {
		app.engineConfig.onLog = []( ewhm::LogLevel level, const char* msg ) {
			const char* levelTag = "Info";
			switch ( level ) {
			case ewhm::LogLevel::Warning: levelTag = "Warning"; break;
			case ewhm::LogLevel::Error:   levelTag = "Error";   break;
			default: break;
			}
			std::string line = std::string( "[Effect][" ) + levelTag + "] " + ( msg ? msg : "" ) + "\n";
			OutputDebugStringA( line.c_str() );
		};
	}
	app.effects = std::make_unique<ewhm::EffectSystem>();
	{
		ewhm::Result er = app.effects->Initialize( app.engineConfig, app.renderer.Device(), app.renderer.Context() );
		if ( !er.ok ) {
			app.effectStatus = er.message;
			app.effects.reset();
		} else {
			ewhm::Result lr = app.effects->LoadEffectList( app.effectListPath.c_str() );
			if ( !lr.ok ) app.effectStatus = lr.message;
			// モデルスケジュール用エフェクトカタログ（ファイル不在・0 件は無視してモーションのみ動作）
			const std::string schedEffectDir = app.execDir + "\\List\\Effect\\ScheduleEffects\\";
			app.effects->AppendScheduleEffectList( ( schedEffectDir + "pc_schedules.txt" ).c_str() );
			app.effects->AppendScheduleEffectList( ( schedEffectDir + "npc_schedules.txt" ).c_str() );
		}
	}
	if ( app.effects && app.pcAsset ) {
		// ターゲットスケジュール DAT は PC ベース DAT から解決する（失敗は onLog で警告済み）
		app.effects->SetTargetScheduleDat( app.pcAsset->GetBaseDatPath().c_str() );
		UpdatePcScheduleContextDats( app );
	}
	app.renderer.SetEffectPass( [&app]( ID3D11DeviceContext*, const D3DXMATRIX&, const D3DXMATRIX& ) {
		if ( app.effects ) app.effects->Render();
	} );
	InitEffectTab( app, hDlg2 );

	//============================================================
	// メッセージループ
	//============================================================
	DWORD cnt = 0, BeforeTime = timeGetTime();
	DWORD LastFrameTime = BeforeTime;
	unsigned long polygons = 0;
	unsigned long fps = 0;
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
			DWORD NowTime = timeGetTime();
			int		x,y,z;

			// シーン更新（dt = 前フレームからの経過秒）
			double dt = (double)(NowTime - LastFrameTime) / 1000.0;
			LastFrameTime = NowTime;
			app.scene.Update( dt );

			D3DXMATRIX pcTarget, npcTarget;
			D3DXMatrixIdentity( &pcTarget );
			D3DXMatrixIdentity( &npcTarget );
			if ( app.pcInst ) {
				if ( app.effectBoneIndex < 0 || !app.pcInst->GetBoneWorldMatrix( app.effectBoneIndex, &pcTarget ) )
					pcTarget = app.pcInst->GetWorldMatrix();
			}
			if ( app.npcInst ) {
				if ( app.effectBoneIndex < 0 || !app.npcInst->GetBoneWorldMatrix( app.effectBoneIndex, &npcTarget ) )
					npcTarget = app.npcInst->GetWorldMatrix();
			}
			if ( app.effects ) app.effects->SetTargetTransforms( pcTarget, npcTarget );

			D3DXMATRIX effectView, effectProj;
			app.renderer.GetViewProj( &effectView, &effectProj );
			if ( app.effects ) {
				app.effects->SetViewProj( effectView, effectProj );
				app.effects->Update( (float)dt );
				const std::vector<std::string> targetSchedules = app.effects->TakeTargetScheduleEvents();
				for ( const std::string& scheduleName : targetSchedules )
					PlayPcScheduleOnce( app, scheduleName );
			}

			if ( (NowTime - BeforeTime-25*cnt) >= 25 ) {
				cnt++;
			}
			if ( NowTime - BeforeTime >= 500 ) {
				char FpsStr[128];
				D3DXVECTOR3 PosPC = app.pcInst ? app.pcInst->transform.pos : D3DXVECTOR3( 0.f, 0.f, 0.f );
				x = (int)PosPC.x; y = (int)PosPC.y; z = (int)PosPC.z;
				sprintf( FpsStr, "%s  [ POS : %4d %4d %4d ] [ FPS : %03d/s ] [ %upolygon/sec ]", kAppName,
				x,y,z,fps*2, polygons*2 );
				SetWindowText( hWindow, FpsStr);
				BeforeTime = NowTime;
				polygons = 0;
				fps = 0;
				cnt = 0;
			}

			fps++;

			//======================================
			// Direct3Dの描画（AppRenderer 経由）
			//======================================
			float clearColor[4] = { 200/255.f, 200/255.f, 255/255.f, 1.f };
			app.renderer.Clear( clearColor );

			polygons += app.renderer.Render( app.scene );
			app.renderer.Present();
		}
	}

	//============================================================
	// 解放（ModelAsset / インスタンス / AppRenderer）
	//============================================================
	ShutdownApp( app );

	//============================================================
	// おしまい
	//============================================================
	timeEndPeriod( 1 );

	return msg.wParam;
}

bool ChangeInventory( HWND in_hWnd, const char* execDir, char* RaceName ) 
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
static void UpdateAnimControlState( AppState& app, HWND hWnd ) {
	std::vector<ewhm::AnimationPlayer*> targets;
	GetSliderTargetPlayers( app, targets );
	if (targets.empty()) return;
	// 範囲・時刻表示はアクティブなキャラの尺を基準にする（対象外なら先頭へフォールバック）
	ewhm::AnimationPlayer* anim = GetActivePlayer( app );
	if (!anim) anim = targets.front();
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
	const char* targetLabel = app.dispBoth ? "対象: PC + NPC" : (app.pcActive ? "対象: PC" : "対象: NPC");
	SetWindowText(GetDlgItem(hWnd, IDC_STATIC_ANIM_TARGET), targetLabel);
	SetWindowText(GetDlgItem(hWnd, IDC_BTN_PAUSE_ALL), app.animPaused ? "再開" : "一時停止");
	SendDlgItemMessage(hWnd, IDC_SLIDER_ANIM, TBM_SETRANGE, TRUE, MAKELPARAM(0, sliderMax));
	SendDlgItemMessage(hWnd, IDC_SLIDER_ANIM, TBM_SETPOS,   TRUE, (LPARAM)(int)viewT);
	char buf[64];
	wsprintfA(buf, "%d / %d", (int)viewT, (int)maxT);
	SetWindowText(GetDlgItem(hWnd, IDC_STATIC_ANIM_TIME), buf);
}

// PC アセット再生成（装備・種族変更）
static void ReloadPcAsset( AppState& app, HWND dlg )
{
	if ( !app.pcInst ) return;
	LoadPcLoadoutFromUI( dlg, app.pcLoadout );
	const std::string desiredMotion = GetComboText( dlg, IDC_COMBO8 );
	const std::string desiredSched  = GetComboText( dlg, IDC_COMBO_SCHED_PC );
	const bool wantSchedule = ( IsDlgButtonChecked( dlg, IDC_RADIO_SCHEDULE_PC ) == BST_CHECKED );
	const bool animWasPlaying = app.pcInst->animation().IsPlaying();

	ewhm::Result res;
	std::shared_ptr<ewhm::ModelAsset> newAsset = ewhm::ModelAsset::LoadPC( app.engineConfig, app.pcLoadout, &res );
	if ( !newAsset ) {
		std::string msg = res.message.empty() ? std::string( "PCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( dlg, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONWARNING );
		return;	// 旧アセットを維持
	}
	newAsset->EnsureMotionSet( app.pcMotionSet );		// 失敗は無視
	newAsset->EnsureScheduleSet( app.pcScheduleSet );	// 失敗は無視
	app.scene.ReplaceAsset( *app.pcInst, newAsset );
	app.pcAsset = newAsset;
	// 旧アセットの baseDat で再生中のスケジュールエフェクトを停止する。
	// Schedule 選択中なら下の再再生経路で新しい baseDat を使って開始し直す。
	StopPcScheduleEffect( app );
	UpdatePcScheduleContextDats( app );

	if ( app.effects ) {
		// 新アセットのベース DAT にターゲットスケジュール DAT を差し替える
		// （パスが変わる場合は実行中のエフェクトがクリアされる）
		app.effects->SetTargetScheduleDat( app.pcAsset->GetBaseDatPath().c_str() );
		if ( app.effects->GetEffectCount() > 0 && app.effects->GetActiveEffects().empty() ) {
			// DAT 差し替えで全解除された場合、UI の選択状態も解除する
			HWND list = GetDlgItem( dlg, IDC_LIST_EFFECT );
			bool anySelected = false;
			if ( list ) {
				const int count = (int)SendMessageA( list, LB_GETCOUNT, 0, 0 );
				for ( int i = 0; i < count; ++i ) {
					if ( SendMessageA( list, LB_GETSEL, (WPARAM)i, 0 ) > 0 ) { anySelected = true; break; }
				}
			}
			if ( anySelected ) ClearEffectSelectionUI( app, dlg );
		}
	}

	UpdateEffectBoneCombo( app, dlg );
	UpdatePcActionCombos( app, dlg );

	// ラジオが Schedule で、新アセットにもスケジュールがあるならスケジュールを維持／再生する
	const bool schedSelected = ( IsDlgButtonChecked( dlg, IDC_RADIO_SCHEDULE_PC ) == BST_CHECKED );
	const std::string selSched = schedSelected ? GetComboText( dlg, IDC_COMBO_SCHED_PC ) : std::string();
	if ( wantSchedule && schedSelected && !selSched.empty() ) {
		if ( app.animPaused ) {
			if ( selSched != desiredSched ||
			     ( animWasPlaying && !app.pcInst->animation().IsPlaying() ) ) {
				// ReplaceAsset が現在のスケジュールを維持できなかった場合は選択中のスケジュールを再生
				PlayPcMotion( app, selSched, true );
			}
		} else if ( selSched != desiredSched || animWasPlaying ) {
			// 再生中だった（または選択が変わった）場合のみ、新しい baseDat で
			// モーションとエフェクトを先頭から再生し直す。1 回再生が終了して
			// 停止したスケジュール（IsPlaying() == false）は音声も再開しない。
			if ( PlayPcMotion( app, selSched, true ) )
				PlayPcScheduleEffect( app, selSched );
		}
	} else {
		const std::string sel = GetComboText( dlg, IDC_COMBO8 );
		if ( !sel.empty() ) {
			if ( sel != desiredMotion || !app.pcInst->animation().IsPlaying() ) {
				// ReplaceAsset が現在のモーションを維持できなかった場合は先頭を再生
				PlayPcMotion( app, sel );
			}
		}
	}
	UpdateAnimControlState( app, dlg );
}

// NPC アセット再生成（本体変更）
static void ReloadNpcAsset( AppState& app, HWND dlg )
{
	if ( !app.npcInst ) return;
	app.npcDef.body = ReadComboDno( dlg, IDC_COMBO31 );
	const std::string desiredMotion = GetComboText( dlg, IDC_COMBO9 );
	const std::string desiredSched  = GetComboText( dlg, IDC_COMBO_SCHED_NPC );
	const bool wantSchedule = ( IsDlgButtonChecked( dlg, IDC_RADIO_SCHEDULE_NPC ) == BST_CHECKED );
	const bool animWasPlaying = app.npcInst->animation().IsPlaying();

	ewhm::Result res;
	std::shared_ptr<ewhm::ModelAsset> newAsset = ewhm::ModelAsset::LoadNPC( app.engineConfig, app.npcDef, &res );
	if ( !newAsset ) {
		std::string msg = res.message.empty() ? std::string( "NPCモデルの読み込みに失敗しました。" ) : res.message;
		MessageBox( dlg, msg.c_str(), "モデル読み込みエラー", MB_OK | MB_ICONWARNING );
		return;	// 旧アセットを維持
	}
	newAsset->EnsureMotionSet( ewhm::MotionSet::Default );		// 失敗は無視
	newAsset->EnsureScheduleSet( ewhm::MotionSet::Default );	// 失敗は無視
	app.scene.ReplaceAsset( *app.npcInst, newAsset );
	app.npcAsset = newAsset;
	// 旧アセットの baseDat で再生中のスケジュールエフェクトを停止する。
	// Schedule 選択中なら下の再再生経路で新しい baseDat を使って開始し直す。
	StopNpcScheduleEffect( app );

	UpdateEffectBoneCombo( app, dlg );
	UpdateNpcActionCombos( app, dlg );

	// ラジオが Schedule で、新アセットにもスケジュールがあるならスケジュールを維持／再生する
	const bool schedSelected = ( IsDlgButtonChecked( dlg, IDC_RADIO_SCHEDULE_NPC ) == BST_CHECKED );
	const std::string selSched = schedSelected ? GetComboText( dlg, IDC_COMBO_SCHED_NPC ) : std::string();
	if ( wantSchedule && schedSelected && !selSched.empty() ) {
		if ( app.animPaused ) {
			if ( selSched != desiredSched ||
			     ( animWasPlaying && !app.npcInst->animation().IsPlaying() ) ) {
				// ReplaceAsset が現在のスケジュールを維持できなかった場合は選択中のスケジュールを再生
				PlayNpcMotion( app, selSched, true );
			}
		} else if ( selSched != desiredSched || animWasPlaying ) {
			// 再生中だった（または選択が変わった）場合のみ、新しい baseDat で
			// モーションとエフェクトを先頭から再生し直す。1 回再生が終了して
			// 停止したスケジュール（IsPlaying() == false）は音声も再開しない。
			if ( PlayNpcMotion( app, selSched, true ) )
				PlayNpcScheduleEffect( app, selSched );
		}
	} else {
		const std::string sel = GetComboText( dlg, IDC_COMBO9 );
		if ( !sel.empty() ) {
			if ( sel != desiredMotion || !app.npcInst->animation().IsPlaying() ) {
				PlayNpcMotion( app, sel );
			}
		}
	}
	UpdateAnimControlState( app, dlg );
}

LRESULT CALLBACK Dlg2Proc( HWND in_hWnd, UINT in_Message, WPARAM in_wParam, LPARAM in_lParam )
{
	if ( in_Message == WM_INITDIALOG ) {
		SetWindowLongPtr( in_hWnd, DWLP_USER, (LONG_PTR)in_lParam );
	}
	AppState* app = reinterpret_cast<AppState*>( GetWindowLongPtr( in_hWnd, DWLP_USER ) );
	if ( !app ) return FALSE;

	char	ComboString[128],RaceName[32];
	int		i,dum1,dum2,dum3;
	FILE			*fd;
	char	ListName[2048];

	switch( in_Message ) {
        case WM_INITDIALOG:
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK1), BM_SETCHECK, (WPARAM)0, 0L);
			app->dispToon2 = false;
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK2), BM_SETCHECK, (WPARAM)0, 0L);
			app->dispToon = false;
            SendMessage(GetDlgItem(in_hWnd, IDC_CHECK3), BM_SETCHECK, (WPARAM)1, 0L);
			app->dispBackFace = true;
			SendMessage(GetDlgItem(in_hWnd, IDC_CHECK4), BM_SETCHECK, (WPARAM)0, 0L);
			app->dispBoth = false;
			EnableWindow(GetDlgItem(in_hWnd, IDC_CHECK4), FALSE);	// アセット生成後に UpdateBothCheckEnabled で有効化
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
			ChangeInventory( in_hWnd, app->execDir.c_str(), RaceName );
			// ラジオの初期選択は Schedule 行
			SendMessage(GetDlgItem(in_hWnd, IDC_RADIO_SCHEDULE_PC), BM_SETCHECK, BST_CHECKED, 0L);
			SendMessage(GetDlgItem(in_hWnd, IDC_RADIO_SCHEDULE_NPC), BM_SETCHECK, BST_CHECKED, 0L);
			sprintf(ListName,"%s\\List\\NPC_ROM1.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) == NULL) return false;
			strcpy(ComboString,"1-");
			i=0;
			while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
				if( ComboString[2]==';' ) continue;
				SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
				i++;
			}
			fclose(fd);
			sprintf(ListName,"%s\\List\\NPC_ROM2.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL) {
				strcpy(ComboString,"2-");
				while ( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM3.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"3-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM4.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"4-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM5.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"5-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM6.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"6-");
				while ( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName,"%s\\List\\NPC_ROM7.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL ) {
				strcpy(ComboString,"7-");
				while( fgets(&ComboString[2],sizeof(ComboString),fd) ) {
					if( ComboString[2]==';' ) continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName, "%s\\List\\NPC_ROM8.lst", app->execDir.c_str() );
			if ((fd = fopen(ListName, "r")) != NULL) {
				strcpy(ComboString, "8-");
				while (fgets(&ComboString[2], sizeof(ComboString), fd)) {
					if (ComboString[2] == ';') continue;
					SendMessage(GetDlgItem(in_hWnd, IDC_COMBO31), CB_INSERTSTRING, (WPARAM)i, (LPARAM)ComboString);
					i++;
				}
				fclose(fd);
			}
			sprintf(ListName, "%s\\List\\NPC_ROM9.lst", app->execDir.c_str() );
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
			FillMotionSetCombo(in_hWnd, IDC_COMBO_SCHEDULESET);
			UpdatePcActionCombos(*app, in_hWnd);
			UpdateNpcActionCombos(*app, in_hWnd);
			SetTimer(in_hWnd, IDC_TIMER_ANIM, 100, NULL);
			InitMainTabs(in_hWnd);
			ShowTabPage(*app, in_hWnd, TAB_PC);
			break;
		case WM_TIMER:
			if (in_wParam == IDC_TIMER_ANIM)
				UpdateAnimControlState( *app, in_hWnd );
			return 0;
 		case WM_COMMAND:
			switch( LOWORD(in_wParam ) ) {
				case IDC_COMBO1:
					if( HIWORD(in_wParam) == CBN_SELCHANGE ) {
						//	種族の設定
						GetWindowText(GetDlgItem(in_hWnd, IDC_COMBO1), ComboString, sizeof(ComboString));
						sscanf(ComboString,"%d-%d-%d,%s",&dum1,&dum2,&dum3,RaceName);
						ChangeInventory( in_hWnd, app->execDir.c_str(), RaceName );
						ReloadPcAsset( *app, in_hWnd );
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
						ReloadPcAsset( *app, in_hWnd );
					}
					break;
				case IDC_COMBO_SCHEDULESET:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						// PC の Action 種別（Schedule / Motion 共通の 1 コンボ）
						const int setSel = (int)SendMessage(GetDlgItem(in_hWnd, IDC_COMBO_SCHEDULESET), CB_GETCURSEL, 0, 0L);
						app->pcScheduleSet = MotionSetFromComboSel(setSel);
						app->pcMotionSet = app->pcScheduleSet;
						UpdatePcActionCombos(*app, in_hWnd);
						const bool schedule = (IsDlgButtonChecked(in_hWnd, IDC_RADIO_SCHEDULE_PC) == BST_CHECKED);
						if (!GetComboText(in_hWnd, schedule ? IDC_COMBO_SCHED_PC : IDC_COMBO8).empty())
							PlayPcItem(*app, schedule);
						UpdateAnimControlState(*app, in_hWnd);
					}
					break;
				case IDC_RADIO_SCHEDULE_PC:
				case IDC_RADIO_MOTION_PC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						// 通知元のラジオで再生行を判定する（クリック時のチェック状態に依存しない）
						PlayPcItem(*app, LOWORD(in_wParam) == IDC_RADIO_SCHEDULE_PC);
					}
					break;
				case IDC_BTN_SCHED_PLAY_PC:
					if (HIWORD(in_wParam) == BN_CLICKED) PlayPcItem(*app, true);
					break;
				case IDC_BTN_MOTION_PLAY_PC:
					if (HIWORD(in_wParam) == BN_CLICKED) PlayPcItem(*app, false);
					break;
				case IDC_BTN_STOP_PC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						StopPcScheduleEffect(*app);
						app->animPaused = true;
						ApplyPauseSpeedToPlayers(*app);
						UpdateAnimControlState(*app, in_hWnd);
					}
					break;
				case IDC_BTN_RESET_PC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						const bool schedule = (IsDlgButtonChecked(in_hWnd, IDC_RADIO_SCHEDULE_PC) == BST_CHECKED);
						if (!app->animPaused && schedule) {
							// 1 回再生の終了で停止しているスケジュールもモーションから再生し直す
							const std::string name = GetComboText(in_hWnd, IDC_COMBO_SCHED_PC);
							if (!name.empty() && PlayPcMotion(*app, name, true))
								PlayPcScheduleEffect(*app, name);
							else if (app->pcInst)
								app->pcInst->animation().Seek(0.0);
						} else if (app->pcInst) {
							app->pcInst->animation().Seek(0.0);
						}
						UpdateAnimControlState(*app, in_hWnd);
					}
					break;
				case IDC_COMBO8:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	PCのモーション設定
						const std::string name = GetComboText(in_hWnd, IDC_COMBO8);
						if (PlayPcMotion( *app, name, false )) StopPcScheduleEffect(*app);
						UpdateAnimControlState( *app, in_hWnd );
					}
					break;
				case IDC_COMBO_SCHED_PC:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	PCのスケジュール設定
						const std::string name = GetComboText(in_hWnd, IDC_COMBO_SCHED_PC);
						// モーションキューが無いスケジュールは PlayPcMotion が失敗し旧アニメーションが残るが、
						// スロットは PlayPcMotion の成否に依らず選択中スケジュールへ合わせる
						// （非対応・非掲載なら停止、一時停止中も停止したままにする）
						PlayPcMotion( *app, name, true );
						if (!app->animPaused) PlayPcScheduleEffect(*app, name);
						else                 StopPcScheduleEffect(*app);
						UpdateAnimControlState( *app, in_hWnd );
					}
					break;
				case IDC_RADIO_SCHEDULE_NPC:
				case IDC_RADIO_MOTION_NPC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						// 通知元のラジオで再生行を判定する（クリック時のチェック状態に依存しない）
						PlayNpcItem(*app, LOWORD(in_wParam) == IDC_RADIO_SCHEDULE_NPC);
					}
					break;
				case IDC_BTN_SCHED_PLAY_NPC:
					if (HIWORD(in_wParam) == BN_CLICKED) PlayNpcItem(*app, true);
					break;
				case IDC_BTN_MOTION_PLAY_NPC:
					if (HIWORD(in_wParam) == BN_CLICKED) PlayNpcItem(*app, false);
					break;
				case IDC_BTN_STOP_NPC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						StopNpcScheduleEffect(*app);
						app->animPaused = true;
						ApplyPauseSpeedToPlayers(*app);
						UpdateAnimControlState(*app, in_hWnd);
					}
					break;
				case IDC_BTN_RESET_NPC:
					if (HIWORD(in_wParam) == BN_CLICKED) {
						const bool schedule = (IsDlgButtonChecked(in_hWnd, IDC_RADIO_SCHEDULE_NPC) == BST_CHECKED);
						if (!app->animPaused && schedule) {
							// 1 回再生の終了で停止しているスケジュールもモーションから再生し直す
							const std::string name = GetComboText(in_hWnd, IDC_COMBO_SCHED_NPC);
							if (!name.empty() && PlayNpcMotion(*app, name, true))
								PlayNpcScheduleEffect(*app, name);
							else if (app->npcInst)
								app->npcInst->animation().Seek(0.0);
						} else if (app->npcInst) {
							app->npcInst->animation().Seek(0.0);
						}
						UpdateAnimControlState(*app, in_hWnd);
					}
					break;
				case IDC_COMBO9:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	NPCのモーション設定
						const std::string name = GetComboText(in_hWnd, IDC_COMBO9);
						if (PlayNpcMotion( *app, name, false )) StopNpcScheduleEffect(*app);
						UpdateAnimControlState( *app, in_hWnd );
					}
					break;
				case IDC_COMBO_SCHED_NPC:
					if (HIWORD(in_wParam) == CBN_SELCHANGE) {
						//	NPCのスケジュール設定
						const std::string name = GetComboText(in_hWnd, IDC_COMBO_SCHED_NPC);
						// モーションキューが無いスケジュールは PlayNpcMotion が失敗し旧アニメーションが残るが、
						// スロットは PlayNpcMotion の成否に依らず選択中スケジュールへ合わせる
						// （非対応・非掲載なら停止、一時停止中も停止したままにする）
						PlayNpcMotion( *app, name, true );
						if (!app->animPaused) PlayNpcScheduleEffect(*app, name);
						else                 StopNpcScheduleEffect(*app);
						UpdateAnimControlState( *app, in_hWnd );
					}
					break;
				case IDC_COMBO31:
					if( HIWORD(in_wParam) == CBN_SELCHANGE ) {
						//	NPCデータ設定
						ReloadNpcAsset( *app, in_hWnd );
						SetFocus(GetDlgItem(in_hWnd, IDC_COMBO31));
					}
					break;
				case IDC_CHECK4:
					// PC と NPC を同時表示する（再生コントロールの対象は pcActive が維持する）
					if( HIWORD(in_wParam) == BN_CLICKED ) {
						app->dispBoth = (IsDlgButtonChecked(in_hWnd, IDC_CHECK4) == BST_CHECKED);
						ApplyInstanceVisibility( *app );
						ApplyPauseSpeedToPlayers( *app );
						UpdateAnimControlState( *app, in_hWnd );
					}
					break;
				case IDC_CHECK1:
					app->dispToon2 = app->dispToon2?false:true;
					if ( app->rendererReady ) app->renderer.options.outline = app->dispToon2;
					break;
				case IDC_CHECK2:
					app->dispToon = app->dispToon?false:true;
					if ( app->rendererReady ) app->renderer.options.toon = app->dispToon;
					break;
				case IDC_CHECK3:
					// BN_SETFOCUS/BN_KILLFOCUS でも通知が来るためクリック時のみ反応
					if( HIWORD(in_wParam) == BN_CLICKED ) {
						app->dispBackFace = app->dispBackFace?false:true;
						if ( app->rendererReady ) app->renderer.options.doubleSided = app->dispBackFace;
					}
					break;
				case IDC_EDIT1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&dum1);
					if( dum1>0 && dum1<128 ) {
						if( app->pcAsset ) {
							dum2 = app->pcAsset->GetBoneParent( dum1 );
							sprintf(ComboString,"%d",dum2);
							SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
						}
					}
					break;
				case IDC_SPIN1:
					GetWindowText(GetDlgItem(in_hWnd, IDC_EDIT1), ComboString, sizeof(ComboString));
					sscanf(ComboString,"%d",&dum1);
					if( app->pcAsset ) {
						dum2 = app->pcAsset->GetBoneParent( dum1 );
						sprintf(ComboString,"%d",dum2);
						SetDlgItemText(in_hWnd,IDC_EDIT2,(LPCTSTR)ComboString);
					}
					break;
				case IDC_BTN_PAUSE_ALL:
					app->animPaused = !app->animPaused;
					ApplyPauseSpeedToPlayers( *app );
					UpdateAnimControlState( *app, in_hWnd );
					break;
				case IDC_COMBO_EFFECT_CATEGORY:
					if (HIWORD(in_wParam) == CBN_SELCHANGE && !app->effectUpdating) {
						// カテゴリ変更: 再生中エフェクトを全解除し、リストを差し替える
						if (app->effects) app->effects->RemoveAllEffects();
						const int cat = (int)SendMessageA(GetDlgItem(in_hWnd, IDC_COMBO_EFFECT_CATEGORY), CB_GETCURSEL, 0, 0);
						PopulateEffectList(*app, in_hWnd, cat);
						ClearEffectSelectionUI(*app, in_hWnd);
					}
					break;
				case IDC_LIST_EFFECT:
					if (HIWORD(in_wParam) == LBN_SELCHANGE && !app->effectUpdating && app->effects) {
						SyncEffectSelection(*app, in_hWnd);
					}
					break;
				case IDC_COMBO_EFFECT_SCHEDULE:
					if (HIWORD(in_wParam) == CBN_SELCHANGE && !app->effectUpdating && app->effects) {
						HWND combo = GetDlgItem(in_hWnd, IDC_COMBO_EFFECT_SCHEDULE);
						const int sel = (int)SendMessageA(combo, CB_GETCURSEL, 0, 0);
						if (sel < 0) break;
						const int row = FocusedEffectRow(in_hWnd);
						const ewhm::EffectHandle handle = ActiveEffectHandleForRow(*app, in_hWnd, row);
						if (handle == 0) {
							UpdateEffectScheduleCombo(*app, in_hWnd, 0);
							break;
						}
						char schedText[64] = {};
						SendMessageA(combo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)schedText);
						const ewhm::Result r = app->effects->SetEffectSchedule(handle, schedText);
						if (r.ok) {
							SyncEffectSelection(*app, in_hWnd);
						} else {
							// 失敗したインスタンスは破棄されるため、該当行を選択解除して再同期する
							HWND list = GetDlgItem(in_hWnd, IDC_LIST_EFFECT);
							if (list && row >= 0) {
								app->effectUpdating = true;
								SendMessageA(list, LB_SETSEL, FALSE, (LPARAM)row);
								app->effectUpdating = false;
							}
							SyncEffectSelection(*app, in_hWnd);
							SetEffectStatus(*app, in_hWnd, r.message);
						}
					}
					break;
				case IDC_COMBO_EFFECT_BONE:
					if (HIWORD(in_wParam) == CBN_SELCHANGE && !app->effectUpdating) {
						const int sel = (int)SendMessageA(GetDlgItem(in_hWnd, IDC_COMBO_EFFECT_BONE), CB_GETCURSEL, 0, 0);
						if (sel >= 0) app->effectBoneIndex = (sel <= 0) ? -1 : sel - 1;
					}
					break;
				case IDC_BTN_EFFECT_RESET:
					// 一覧が利用できない場合は無効化されている想定。エラー表示を上書きしないよう何もしない
					if (HIWORD(in_wParam) == BN_CLICKED && !app->effectUpdating && app->effects && app->effects->GetEffectCount() > 0) {
						const ewhm::Result r = app->effects->RestartAllEffects();
						SyncEffectSelection(*app, in_hWnd);
						if (!r.ok) SetEffectStatus(*app, in_hWnd, r.message);
					}
					break;
				case IDC_BTN_EFFECT_STOP:
					if (HIWORD(in_wParam) == BN_CLICKED && !app->effectUpdating && app->effects && app->effects->GetEffectCount() > 0) {
						app->effects->RemoveAllEffects();
						ClearEffectSelectionUI(*app, in_hWnd);
					}
					break;
				case IDOK:
					ShowWindow(in_hWnd,SW_HIDE);
					break;
			}
			break;
		case WM_HSCROLL:
			if ((HWND)in_lParam == GetDlgItem(in_hWnd, IDC_SLIDER_ANIM)) {
				int pos = (int)SendMessage((HWND)in_lParam, TBM_GETPOS, 0, 0);
				SeekAllTargets( *app, pos / 3000.0 );
				UpdateAnimControlState( *app, in_hWnd );
			}
			return 0;
		case WM_NOTIFY:
			if (in_lParam && ((NMHDR*)in_lParam)->idFrom == IDC_TAB_MAIN && ((NMHDR*)in_lParam)->code == TCN_SELCHANGE) {
				int sel = TabCtrl_GetCurSel(GetDlgItem(in_hWnd, IDC_TAB_MAIN));
				ShowTabPage(*app, in_hWnd, sel);
			}
			break;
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
static void ToggleFullscreen( AppState& app, HWND hWnd )
{
	if ( !app.isFullscreen ) {
		// ウィンドウモード → ボーダーレス全画面
		GetWindowRect( hWnd, &app.windowedRect );
		app.windowedStyle = GetWindowLong( hWnd, GWL_STYLE );

		int sw = GetSystemMetrics( SM_CXSCREEN );
		int sh = GetSystemMetrics( SM_CYSCREEN );

		SetWindowLong( hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE );
		SetWindowPos( hWnd, HWND_TOP, 0, 0, sw, sh, SWP_FRAMECHANGED );
		app.isFullscreen = true;
	} else {
		// ボーダーレス全画面 → ウィンドウモード復元
		SetWindowLong( hWnd, GWL_STYLE, app.windowedStyle );
		SetWindowPos( hWnd, nullptr,
			app.windowedRect.left,
			app.windowedRect.top,
			app.windowedRect.right  - app.windowedRect.left,
			app.windowedRect.bottom - app.windowedRect.top,
			SWP_FRAMECHANGED );
		app.isFullscreen = false;
	}
}


//========================================================================
//
//		メッセージ処理
//
//========================================================================
LRESULT CALLBACK WinProc( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam )
{
	AppState* app = nullptr;
	if ( msg == WM_NCCREATE ) {
		CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>( lParam );
		app = static_cast<AppState*>( cs->lpCreateParams );
		SetWindowLongPtr( hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>( app ) );
	} else {
		app = reinterpret_cast<AppState*>( GetWindowLongPtr( hWnd, GWLP_USERDATA ) );
	}
	if ( !app ) return DefWindowProc( hWnd, msg, wParam, lParam );
	D3DXVECTOR3 Pos,Post;
	D3DXMATRIX	mm,m1,m2;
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
				cw = (int)(ch * kAspectRatio);
			} else {
				ch = (int)(cw / kAspectRatio);
			}
			if ( cw < 320 ) { cw = 320; ch = (int)(cw / kAspectRatio); }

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
			if ( wParam != SIZE_MINIMIZED && app->rendererReady ) {
				int nw = LOWORD(lParam);
				int nh = HIWORD(lParam);
				if ( nw > 0 && nh > 0 ) {
					app->screenWidth  = nw;
					app->screenHeight = nh;
					app->renderer.Resize( nw, nh );
				}
			}
			break;
		//==============================================
		//	F11：全画面（ボーダーレス）切り替え
		//==============================================
		case WM_KEYDOWN:
			if ( wParam == VK_F11 ) ToggleFullscreen( *app, hWnd );
			break;
		//==============================================
		//	終了時
		//==============================================
		case WM_DESTROY:
			PostQuitMessage( 0 );
			break;
		case WM_MOUSEWHEEL:
			if ( !app->rendererReady ) break;
			if( wParam==0x00780000 ) {
				if (app->eyeScale <= 0.1f) break;
				if (GetKeyState(VK_CONTROL) & 0x8000){
					app->eyeScale -= 0.125f * 10.f;
				} else {
					app->eyeScale -= 0.125f;
				}
				UpdateAppCameraEye( *app );
			} else if( wParam == 0xff880000 ) {
				if( GetKeyState(VK_CONTROL)&0x8000 ){
					app->eyeScale += 0.125f * 10.f;
				} else {
					app->eyeScale += 0.125f;
				}
				UpdateAppCameraEye( *app );
			}
			break;

 		case WM_MOUSEMOVE: {
			short x2 = LOWORD(lParam), y2 = HIWORD(lParam);
			if ( app->rendererReady ) {
				if( wParam & MK_LBUTTON ) {
					if( abs(x2-app->mousePrevX)<20 && abs(y2-app->mousePrevY) <20 ) {
						app->eyeAlph += (float)(x2-app->mousePrevX)/(float)app->screenWidth*2.f*kPi;
						app->eyeBeta += (float)(app->mousePrevY-y2)/(float)app->screenWidth*2.f*kPi;
						app->eyeAlph = (app->eyeAlph>kTwoPi)?(app->eyeAlph-kTwoPi):app->eyeAlph;
						app->eyeAlph = (app->eyeAlph<-kTwoPi)?(app->eyeAlph+kTwoPi):app->eyeAlph;
						app->eyeBeta = (app->eyeBeta>(kPi/2.f))?(kPi/2.f-0.02f):app->eyeBeta;
						app->eyeBeta = (app->eyeBeta<(-kPi/2.f))?(-kPi/2.f+0.02f):app->eyeBeta;
						UpdateAppCameraEye( *app );
					}
				} else if( wParam & MK_MBUTTON ) {
					if( abs( y2-app->mousePrevY) <20 ) {
						app->renderer.camera.at.y -= (y2-app->mousePrevY)/100.f;
						UpdateAppCameraEye( *app );
					}
				} else if( wParam & MK_RBUTTON ) {
					if( abs(x2-app->mousePrevX)<20 && abs(y2-app->mousePrevY) <20 ) {
						app->lightAlph += (float)(x2-app->mousePrevX)/(float)app->screenWidth*2.f*kPi;
						app->lightBeta += (float)(app->mousePrevY-y2)/(float)app->screenWidth*2.f*kPi;
						app->lightAlph = (app->lightAlph>kTwoPi)?(app->lightAlph-kTwoPi):app->lightAlph;
						app->lightAlph = (app->lightAlph<-kTwoPi)?(app->lightAlph+kTwoPi):app->lightAlph;
						app->lightBeta = (app->lightBeta>(kPi/2.f))?(kPi/2.f-0.02f):app->lightBeta;
						app->lightBeta = (app->lightBeta<(-kPi/2.f))?(-kPi/2.f+0.02f):app->lightBeta;
						UpdateAppLightDirection( *app );
					}
				}
			}
			app->mousePrevX = x2; app->mousePrevY = y2;
			break;
		}
		case WM_COMMAND:
			if (LOWORD(wParam) == ID_MNU_SAVE) {
				if (app->pcActive) {
					if (GetSaveFileName(&sfn)) {
						const std::string outPath = EnsureExportPath(szFPath, ".mqo");
						if (!app->pcAsset) {
							wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPath);
							MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
						} else if (ConfirmExportOverwrite(outPath)) {
							ewhm::Result r = ewhm::ExportMqo(*app->pcAsset, szFPath);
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
					std::shared_ptr<ewhm::ModelAsset> asset = app->pcActive ? app->pcAsset : app->npcAsset;
					if (!asset) {
						wsprintf(strmsg, "ファイル %s　は正しく処理できませんでした", szFPathfbx);
						MessageBox(NULL, strmsg, "セーブファイルオープン", MB_OK | MB_ICONINFORMATION);
					} else {
						ewhm::FbxExportOptions opt;
						if (MessageBox(NULL, "FBX asciiで出力しますか?\nasciiはblenderにインポートできません", "FBX ascii or FBXbinary出力", MB_YESNO | MB_ICONQUESTION) == IDYES) {
							opt.ascii = true;
						}
						opt.withAnimation = withAnim;
						opt.motionSet = app->pcActive ? app->pcMotionSet : ewhm::MotionSet::Default;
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
					std::shared_ptr<ewhm::ModelAsset> asset = app->pcActive ? app->pcAsset : app->npcAsset;
					ewhm::MotionSet set = app->pcActive ? app->pcMotionSet : ewhm::MotionSet::Default;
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
					if ( app->rendererReady && app->renderer.SaveOrthographicViews( app->scene, outDir ) ) {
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
				ShowWindow( app->dialog,SW_SHOW );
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

