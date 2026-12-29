// 公開 API（include/ewhm/ewhm.h）の実装。
// 内部クラス（CModel / CPC / CNPC / CMesh など）とインスタンス状態を橋渡しする。
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include "Model.h"
#include "InternalAccess.h"
#include "PathUtil.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

const double kInternalUnitsPerSecond = 3000.0;
const float  kPi = 3.14159265358979323846f;

void NotifyError( const ewhm::EngineConfig& cfg, const std::string& msg )
{
	if ( cfg.onLog ) cfg.onLog( ewhm::LogLevel::Error, msg.c_str() );
}

void FailResult( ewhm::Result* result, const ewhm::EngineConfig& cfg, const std::string& msg )
{
	if ( result ) {
		result->ok = false;
		result->message = msg;
	}
	NotifyError( cfg, msg );
}

void NotifyWarning( const ewhm::EngineConfig& cfg, const std::string& msg )
{
	if ( cfg.onLog ) cfg.onLog( ewhm::LogLevel::Warning, msg.c_str() );
}

ewhm::TextureFormat ToTextureFormat( CPUTextureFormat fmt )
{
	switch ( fmt ) {
	case CPUTextureFormat::BC1:   return ewhm::TextureFormat::BC1;
	case CPUTextureFormat::BC2:   return ewhm::TextureFormat::BC2;
	case CPUTextureFormat::BGRA8: return ewhm::TextureFormat::BGRA8;
	default:                      return ewhm::TextureFormat::BGRA8;
	}
}

// スキン行列 = inv(バインド) * ボーンワールド
void ComputeSkinMatrices( const CModel& model, const CModelPoseState& state, std::vector<D3DXMATRIX>& out )
{
	int n = model.m_nBone;
	if ( n < 0 ) n = 0;
	out.resize( (size_t)n );
	for ( int i = 0; i < n; i++ ) {
		out[i] = model.m_Bones[i].m_mInvTrans * state.m_boneWorld[i];
	}
}

// モーション配列とボーン状態を素の状態に戻す（モデル無しの場合）
void ResetStateArrays( CModelPoseState& state, std::vector<D3DXMATRIX>& skin )
{
	for ( int i = 0; i < 128; i++ ) {
		state.m_motionArray[i].InitData();
		D3DXMatrixIdentity( &state.m_boneWorld[i] );
	}
	state.m_timeInternal = 0.f;
	skin.clear();
}

// 内部時刻の正規化（loop は正の剰余、非 loop は [0, duration] にクランプ）
double NormalizeTime( double internal, double duration, bool loop )
{
	if ( loop && duration > 0.0 ) {
		internal = std::fmod( internal, duration );
		if ( internal < 0.0 ) internal += duration;
	} else {
		if ( internal < 0.0 ) internal = 0.0;
		if ( internal > duration ) internal = duration;
	}
	return internal;
}

double MaxFinalTime( CMotionElement* array )
{
	double maxTime = 0.0;
	for ( int i = 0; i < 128; i++ ) {
		double t = (double)array[i].GetFinalTime();
		if ( t > maxTime ) maxTime = t;
	}
	return maxTime;
}

// DAT フルパスから ffxiDir 前置部分と先頭の区切り文字を取り除いた相対パスを返す
std::string ToRelativeBaseDatPath( const std::string& full, const std::string& ffxiDir )
{
	std::string p = full;
	if ( !ffxiDir.empty() && p.size() >= ffxiDir.size() &&
	     _strnicmp( p.c_str(), ffxiDir.c_str(), ffxiDir.size() ) == 0 ) {
		p.erase( 0, ffxiDir.size() );
	}
	while ( !p.empty() && ( p[0] == '\\' || p[0] == '/' ) ) p.erase( 0, 1 );
	return p;
}

// スケジュール [07] を展開して得たモーションキュー（時刻は内部単位 = 秒×3000）
struct ScheduleCue {
	double      timeInternal = 0.0;
	std::string motionName;      // ApplyMotionFromSet に渡す 3 文字モーション名
};

} // namespace

namespace ewhm {

//----------------------------------------------------------------------
// ModelAsset::Impl
//----------------------------------------------------------------------
struct ModelAsset::Impl {
	EngineConfig config;                    // 値コピー（SetEngineConfig に渡すアドレスを安定させる）
	std::unique_ptr<CPC>  pc;
	std::unique_ptr<CNPC> npc;
	CModel* model = nullptr;                // pc.get() または npc.get()
	bool isPC = false;
	std::string baseDatPath;                // GetBaseDatPath 用（ffxiDir 相対）
	std::vector<CMaterial*> textures;       // GetTexture 用（有効なテクスチャデータを持つもの）
	std::unordered_map<const CMaterial*, int> textureIndex;
};

ModelAsset::ModelAsset( std::unique_ptr<Impl> impl ) : m_impl( std::move( impl ) ) {}
ModelAsset::~ModelAsset() = default;

std::shared_ptr<ModelAsset> ModelAsset::LoadPC( const EngineConfig& cfg, const PcLoadout& loadout, Result* result )
{
	// 種族番号は 0..7 の固定テーブル（Model.cpp の種族別テーブル）で参照される
	if ( loadout.type < 0 || loadout.type >= 8 ) {
		FailResult( result, cfg, "Unsupported PC type: " + std::to_string( loadout.type ) + " (expected 0-7)" );
		return nullptr;
	}

	auto impl = std::make_unique<Impl>();
	impl->config = cfg;
	impl->pc = std::make_unique<CPC>();
	impl->model = impl->pc.get();
	impl->isPC = true;
	{
		char datPath[512];
		if ( GetFileNameFromDno( datPath, sizeof(datPath), (DWORD)loadout.race, cfg ) )
			impl->baseDatPath = ToRelativeBaseDatPath( datPath, cfg.ffxiDir );
	}

	CPC* pc = impl->pc.get();
	pc->SetEngineConfig( &impl->config );
	pc->SetIsPC( true );
	pc->SetType( loadout.type );
	pc->SetRace( (int)loadout.race );
	pc->SetFace( (int)loadout.face );
	pc->SetHead( (int)loadout.head );
	pc->SetBody( (int)loadout.body );
	pc->SetHand( (int)loadout.hands );
	pc->SetLegs( (int)loadout.legs );
	pc->SetFoot( (int)loadout.feet );
	pc->SetRightWeapon( (int)loadout.weaponR );
	pc->SetLeftWeapon( (int)loadout.weaponL );
	pc->SetRemoteWeapon( (int)loadout.weaponRanged );

	// 現行 InitRender の PC 初期化相当
	pc->InitTransform();
	D3DXVECTOR3 pos, post;
	pc->GetWorldPosition( pos );
	post = pos;
	pc->Translation( 0.f, post.y - pos.y, 0.f );

	if ( !pc->LoadPCParts() ) {
		FailResult( result, cfg, "Failed to load PC parts" );
		return nullptr;
	}
	if ( !pc->EnsureMotionSetLoaded( MotionSet::Default ) ) {
		NotifyWarning( cfg, "Failed to load Default motion set" );
	}
	pc->InitialTransform();
	pc->ConvertMesh();

	// テクスチャ登録（有効な CPU テクスチャデータを持つマテリアル）
	for ( CMaterial* mat = (CMaterial*)pc->m_Materials.Top(); mat != nullptr; mat = (CMaterial*)mat->Next ) {
		if ( mat->GetTextureData().format != CPUTextureFormat::None ) {
			impl->textureIndex[mat] = (int)impl->textures.size();
			impl->textures.push_back( mat );
		}
	}

	if ( result ) {
		result->ok = true;
		result->message.clear();
	}
	return std::shared_ptr<ModelAsset>( new ModelAsset( std::move( impl ) ) );
}

std::shared_ptr<ModelAsset> ModelAsset::LoadNPC( const EngineConfig& cfg, const NpcDef& npcDef, Result* result )
{
	auto impl = std::make_unique<Impl>();
	impl->config = cfg;
	impl->npc = std::make_unique<CNPC>();
	impl->model = impl->npc.get();
	impl->isPC = false;
	{
		char datPath[512];
		if ( GetFileNameFromDno( datPath, sizeof(datPath), (DWORD)npcDef.body, cfg ) )
			impl->baseDatPath = ToRelativeBaseDatPath( datPath, cfg.ffxiDir );
	}

	CNPC* npc = impl->npc.get();
	npc->SetEngineConfig( &impl->config );
	npc->SetIsPC( false );
	npc->SetBody( (int)npcDef.body );

	// 現行 InitRender の NPC 初期化相当
	npc->InitTransform();
	D3DXVECTOR3 pos, post;
	npc->GetWorldPosition( pos );
	post = pos;
	npc->Translation( 0.f, post.y - pos.y, 0.f );

	if ( !npc->LoadNPC() ) {
		FailResult( result, cfg, "Failed to load NPC model" );
		return nullptr;
	}
	if ( !npc->EnsureMotionSetLoaded( MotionSet::Default ) ) {
		NotifyWarning( cfg, "Failed to load Default motion set" );
	}
	npc->InitialTransform();
	npc->ConvertMesh();

	for ( CMaterial* mat = (CMaterial*)npc->m_Materials.Top(); mat != nullptr; mat = (CMaterial*)mat->Next ) {
		if ( mat->GetTextureData().format != CPUTextureFormat::None ) {
			impl->textureIndex[mat] = (int)impl->textures.size();
			impl->textures.push_back( mat );
		}
	}

	if ( result ) {
		result->ok = true;
		result->message.clear();
	}
	return std::shared_ptr<ModelAsset>( new ModelAsset( std::move( impl ) ) );
}

Result ModelAsset::EnsureMotionSet( MotionSet set )
{
	Result r;
	if ( !m_impl || !m_impl->model ) {
		r.ok = false;
		r.message = "ModelAsset is empty";
		return r;
	}
	if ( !m_impl->isPC && set != MotionSet::Default ) {
		r.ok = false;
		r.message = "NPC models only support the Default motion set";
		return r;
	}
	if ( !m_impl->model->EnsureMotionSetLoaded( set ) ) {
		r.ok = false;
		r.message = "Failed to load motion set";
		return r;
	}
	r.ok = true;
	return r;
}

std::vector<std::string> ModelAsset::GetMotionNames( MotionSet set ) const
{
	if ( !m_impl || !m_impl->model ) return {};
	return m_impl->model->GetMotionNamesFromSet( set );
}

Result ModelAsset::EnsureScheduleSet( MotionSet set )
{
	Result r;
	if ( !m_impl || !m_impl->model ) {
		r.ok = false;
		r.message = "ModelAsset is empty";
		return r;
	}
	if ( !m_impl->isPC && set != MotionSet::Default ) {
		r.ok = false;
		r.message = "NPC models only support the Default motion set";
		return r;
	}
	if ( !m_impl->model->EnsureScheduleSetLoaded( set ) ) {
		r.ok = false;
		r.message = "Failed to load schedule set";
		return r;
	}
	r.ok = true;
	return r;
}

std::vector<std::string> ModelAsset::GetScheduleNames( MotionSet set ) const
{
	if ( !m_impl || !m_impl->model ) return {};
	if ( !const_cast<ModelAsset*>( this )->EnsureScheduleSet( set ).ok ) return {};
	return m_impl->model->GetScheduleNamesFromSet( set );
}

int ModelAsset::GetBoneCount() const
{
	return ( m_impl && m_impl->model ) ? m_impl->model->m_nBone : 0;
}

int ModelAsset::GetBoneParent( int boneIndex ) const
{
	return ( m_impl && m_impl->model ) ? m_impl->model->GetBoneParentNo( boneIndex ) : -1;
}

std::string ModelAsset::GetBaseDatPath() const
{
	return m_impl ? m_impl->baseDatPath : std::string();
}

int ModelAsset::GetMeshCount() const
{
	return ( m_impl && m_impl->model ) ? m_impl->model->m_nMesh : 0;
}

MeshView ModelAsset::GetMesh( int index ) const
{
	static_assert( sizeof( CUSTOMVERTEX ) == sizeof( SkinVertex ) && sizeof( CUSTOMVERTEX ) == 40,
		"CUSTOMVERTEX layout must match SkinVertex (40 bytes)" );

	MeshView view{};
	if ( !m_impl || !m_impl->model || index < 0 ) return view;

	CModel* model = m_impl->model;
	CMesh* mesh = nullptr;
	int i = 0;
	for ( CMesh* m = (CMesh*)model->m_Meshs.Top(); m != nullptr; m = (CMesh*)m->Next ) {
		if ( i == index ) { mesh = m; break; }
		i++;
	}
	if ( !mesh ) return view;

	view.vertices1      = reinterpret_cast<const SkinVertex*>( mesh->m_pCPUVertices );
	view.vertices2      = reinterpret_cast<const SkinVertex*>( mesh->m_pCPUVertices2 );
	view.vertexCount    = mesh->m_NumVertices;
	view.indices        = mesh->m_pCPUIndices;
	view.indexCount     = mesh->m_NumIndex;
	view.boneTable      = mesh->m_pBoneTbl;
	view.boneTableCount = mesh->m_mBoneNum;
	view.mirrored       = mesh->m_FlipFlag;

	const int dispCheck = mesh->GetDispCheck();
	for ( CStream* pStream = (CStream*)mesh->m_Streams.Top(); pStream != nullptr; pStream = (CStream*)pStream->Next ) {
		const int dispLevel = pStream->GetDispLevel();
		if ( model->IsPC() && dispLevel != 0 && dispLevel < dispCheck ) continue;

		SubsetView sv;
		sv.topology = pStream->m_PrimitiveType;
		sv.indexStart = (uint32_t)pStream->GetIndexStart();
		sv.indexCount = (uint32_t)( pStream->m_PrimitiveType == Topology::TriangleStrip
			? pStream->GetFaceCount() + 2
			: pStream->GetFaceCount() * 3 );
		sv.texture = -1;
		if ( pStream->m_pMaterial ) {
			auto it = m_impl->textureIndex.find( pStream->m_pMaterial );
			if ( it != m_impl->textureIndex.end() ) sv.texture = it->second;
		}
		view.subsets.push_back( sv );
	}
	return view;
}

int ModelAsset::GetTextureCount() const
{
	return m_impl ? (int)m_impl->textures.size() : 0;
}

TextureView ModelAsset::GetTexture( int index ) const
{
	TextureView tv{ nullptr, 0, 0, TextureFormat::BGRA8, nullptr, 0 };
	if ( !m_impl || index < 0 || index >= (int)m_impl->textures.size() ) return tv;

	CMaterial* mat = m_impl->textures[index];
	const CPUTextureData& data = mat->GetTextureData();
	tv.name   = mat->m_Name;
	tv.width  = data.width;
	tv.height = data.height;
	tv.format = ToTextureFormat( data.format );
	tv.pixels = data.pixels.data();
	tv.size   = data.pixels.size();
	return tv;
}

//----------------------------------------------------------------------
// AnimationPlayer
//----------------------------------------------------------------------
struct AnimationPlayer::Impl {
	ModelInstance::Impl* owner = nullptr;
	MotionSet set = MotionSet::Default;
	std::string motionName;
	bool loop = false;
	float speed = 1.0f;
	bool schedule = false;
	bool playing = false;
	double durationInternal = 0.0;
	// スケジュール再生用（schedule == true のとき有効）
	std::vector<ScheduleCue> cues;      // 時刻昇順
	double scheduleTimeInternal = 0.0;  // スケジュールの現在時刻（内部単位）
	int activeCue = -1;                 // 適用中のキュー番号
};

//----------------------------------------------------------------------
// ModelInstance
//----------------------------------------------------------------------
struct ModelInstance::Impl {
	std::shared_ptr<ModelAsset> asset;
	bool visible = true;
	CModelPoseState state;
	std::vector<D3DXMATRIX> skinMatrices;
	std::unique_ptr<AnimationPlayer> player;

	CModel* Model() const
	{
		return asset ? InternalAccess::GetModel( *asset ) : nullptr;
	}

	void RecomputeSkin( CModel& model )
	{
		ComputeSkinMatrices( model, state, skinMatrices );
	}

	void UpdatePose()
	{
		CModel* model = Model();
		if ( !model ) return;
		model->EvaluatePose( state );
		RecomputeSkin( *model );
	}

	void ResetBindPose()
	{
		CModel* model = Model();
		if ( !model ) {
			ResetStateArrays( state, skinMatrices );
			return;
		}
		model->ComputeBindPose( state );
		RecomputeSkin( *model );
	}
};

ModelInstance::ModelInstance( std::unique_ptr<Impl> impl ) : m_impl( std::move( impl ) )
{
	// ModelInstance は AnimationPlayer の friend
	std::unique_ptr<AnimationPlayer::Impl> playerImpl( new AnimationPlayer::Impl() );
	playerImpl->owner = m_impl.get();
	m_impl->player.reset( new AnimationPlayer( std::move( playerImpl ) ) );
}

ModelInstance::~ModelInstance() = default;

AnimationPlayer& ModelInstance::animation()
{
	return *m_impl->player;
}

const std::shared_ptr<ModelAsset>& ModelInstance::GetAsset() const
{
	return m_impl->asset;
}

void ModelInstance::SetVisible( bool visible )
{
	if ( m_impl ) m_impl->visible = visible;
}

bool ModelInstance::IsVisible() const
{
	return m_impl && m_impl->visible;
}

const std::vector<D3DXMATRIX>& ModelInstance::GetSkinMatrices() const
{
	return m_impl->skinMatrices;
}

D3DXMATRIX ModelInstance::GetWorldMatrix() const
{
	D3DXMATRIX s, r, t;
	D3DXMatrixScaling( &s, transform.scale, transform.scale, transform.scale );
	D3DXMatrixRotationY( &r, transform.rotY * kPi / 180.0f );
	D3DXMatrixTranslation( &t, transform.pos.x, transform.pos.y, transform.pos.z );
	return s * r * t;
}

bool ModelInstance::GetBoneBounds( D3DXVECTOR3* outMin, D3DXVECTOR3* outMax ) const
{
	if ( !m_impl ) return false;
	CModel* model = m_impl->Model();
	if ( !model || model->m_nBone <= 0 ) return false;

	const D3DXMATRIX world = GetWorldMatrix();
	float minX = FLT_MAX, minY = FLT_MAX, minZ = FLT_MAX;
	float maxX = -FLT_MAX, maxY = -FLT_MAX, maxZ = -FLT_MAX;
	for ( int i = 0; i < model->m_nBone; i++ ) {
		const D3DXMATRIX& m = m_impl->state.m_boneWorld[i];
		D3DXVECTOR3 v( m._41, m._42, m._43 ), p;
		D3DXVec3TransformCoord( &p, &v, &world );
		if ( p.x < minX ) minX = p.x;
		if ( p.y < minY ) minY = p.y;
		if ( p.z < minZ ) minZ = p.z;
		if ( p.x > maxX ) maxX = p.x;
		if ( p.y > maxY ) maxY = p.y;
		if ( p.z > maxZ ) maxZ = p.z;
	}
	if ( outMin ) *outMin = D3DXVECTOR3( minX, minY, minZ );
	if ( outMax ) *outMax = D3DXVECTOR3( maxX, maxY, maxZ );
	return true;
}

bool ModelInstance::GetBoneWorldMatrix( int boneIndex, D3DXMATRIX* out ) const
{
	if ( !m_impl || !out ) return false;
	CModel* model = m_impl->Model();
	if ( !model || boneIndex < 0 || boneIndex >= model->m_nBone ) return false;
	*out = m_impl->state.m_boneWorld[boneIndex] * GetWorldMatrix();
	return true;
}

int ModelInstance::GetBoneModelMatrices( D3DXMATRIX* out, int maxCount ) const
{
	if ( !m_impl || !out || maxCount <= 0 ) return 0;
	CModel* model = m_impl->Model();
	if ( !model || model->m_nBone <= 0 ) return 0;
	int n = model->m_nBone;
	if ( n > 128 ) n = 128;
	if ( n > maxCount ) n = maxCount;
	for ( int i = 0; i < n; i++ )
		out[i] = m_impl->state.m_boneWorld[i];
	return n;
}

namespace {

// スケジュール [07] の命令列を再帰展開してモーションキューを構築する。
//   - op 0x57 / op 0x03 の 4 文字名が 0x07 スケジュールに完全一致すれば入れ子として展開する
//     （入れ子は親の delay 進行と並行に同じ時刻から走る。EffectTest のサブタイムラインと同じ）
//   - op 0x03 / op 0x05 の 4 文字名がロード済みモーションに一致すればキューを追加する
//   - その他の命令（エフェクト／サウンド等）はスキップし、delay だけを時間に反映する
//   - 時刻は命令の delay（60fps フレーム）を累積する：命令は加算前の時刻に発火する
void ExpandScheduleCues( const CModel& model, MotionSet set, const ModelSchedule& sched,
                         double startInternal, int depth, int* budget,
                         std::vector<ScheduleCue>& cues, double& maxEndInternal )
{
	const int kMaxScheduleDepth = 8;
	double t = startInternal;
	for ( const ModelScheduleInst& in : sched.insts ) {
		if ( *budget <= 0 ) break;
		--(*budget);
		if ( in.op == 0x00 ) break;

		const bool nestedRef = ( in.op == 0x57 || in.op == 0x03 );
		const bool motionRef = ( in.op == 0x03 || in.op == 0x05 );
		if ( nestedRef ) {
			const ModelSchedule* nested = model.FindScheduleFromSet( set, in.name );
			if ( nested != NULL ) {
				if ( depth < kMaxScheduleDepth )
					ExpandScheduleCues( model, set, *nested, t, depth + 1, budget, cues, maxEndInternal );
			} else if ( motionRef ) {
				std::string key;
				if ( model.ResolveScheduleMotionFromSet( set, in.name, &key ) )
					cues.push_back( ScheduleCue{ t, key } );
			}
		} else if ( motionRef ) {
			std::string key;
			if ( model.ResolveScheduleMotionFromSet( set, in.name, &key ) )
				cues.push_back( ScheduleCue{ t, key } );
		}
		t += (double)in.delay * ( kInternalUnitsPerSecond / 60.0 );
	}
	if ( t > maxEndInternal ) maxEndInternal = t;
}

// スケジュール名（4 文字完全一致）からキューと尺を構築する。
// モーションキューが 1 つも解決できなければ false（空のポーズで成功扱いにしない）。
bool BuildSchedulePlayback( const CModel& model, MotionSet set, const std::string& scheduleName,
                            std::vector<ScheduleCue>* cues, double* durationInternal )
{
	const ModelSchedule* sched = model.FindScheduleFromSet( set, scheduleName.c_str() );
	if ( sched == NULL ) return false;

	cues->clear();
	double maxEnd = 0.0;
	int budget = 100000;
	ExpandScheduleCues( model, set, *sched, 0.0, 0, &budget, *cues, maxEnd );
	if ( cues->empty() ) return false;

	std::stable_sort( cues->begin(), cues->end(),
		[]( const ScheduleCue& a, const ScheduleCue& b ) { return a.timeInternal < b.timeInternal; } );

	// 尺 = max(タイムライン総時間, 各キューの時刻 + そのモーション尺)
	double dur = maxEnd;
	for ( const ScheduleCue& c : *cues ) {
		double motionDur = (double)model.GetMotionFinalTimeFromSet( set, c.motionName.c_str() );
		if ( c.timeInternal + motionDur > dur ) dur = c.timeInternal + motionDur;
	}
	*durationInternal = dur;
	return true;
}

// 指定時刻で適用すべき最新キューを返す。最初のキューより前なら先頭キューを適用する。
int FindCueAt( const std::vector<ScheduleCue>& cues, double scheduleTimeInternal )
{
	if ( cues.empty() ) return -1;
	int idx = -1;
	for ( size_t i = 0; i < cues.size(); ++i ) {
		if ( cues[i].timeInternal <= scheduleTimeInternal ) idx = (int)i;
		else break;
	}
	if ( idx < 0 ) idx = 0;
	return idx;
}

// キューに対応するモーションをアクティブ配列へ適用し、モーション内時刻を設定する
bool ApplyScheduleCue( CModelPoseState& state, CModel* model, MotionSet set,
                       const std::vector<ScheduleCue>& cues, int cueIndex, double scheduleTimeInternal )
{
	if ( model == nullptr || cueIndex < 0 || cueIndex >= (int)cues.size() ) return false;
	if ( !model->ApplyMotionFromSet( set, cues[cueIndex].motionName.c_str(), state.m_motionArray ) )
		return false;
	double motionInternal = scheduleTimeInternal - cues[cueIndex].timeInternal;
	if ( motionInternal < 0.0 ) motionInternal = 0.0;
	state.m_timeInternal = (float)motionInternal;
	return true;
}

} // namespace

//----------------------------------------------------------------------
// AnimationPlayer 実装
//----------------------------------------------------------------------
AnimationPlayer::AnimationPlayer( std::unique_ptr<Impl> impl ) : m_impl( std::move( impl ) ) {}
AnimationPlayer::~AnimationPlayer() = default;

bool AnimationPlayer::Play( std::string_view motionName, const PlayOptions& opt )
{
	if ( !m_impl || !m_impl->owner ) return false;
	ModelInstance::Impl* o = m_impl->owner;
	if ( !o->asset ) return false;

	std::string name( motionName );

	if ( opt.schedule ) {
		Result ensure = o->asset->EnsureScheduleSet( opt.set );
		if ( !ensure.ok ) return false;
		CModel* model = o->Model();
		if ( !model ) return false;

		// スケジュール名（4 文字完全一致）を展開し、モーションキューが 1 つも無ければ失敗扱い
		std::vector<ScheduleCue> cues;
		double durationInternal = 0.0;
		if ( !BuildSchedulePlayback( *model, opt.set, name, &cues, &durationInternal ) )
			return false;

		// 再生状態・ポーズは検証後に更新する
		for ( int i = 0; i < 128; i++ ) o->state.m_motionArray[i].InitData();
		m_impl->set = opt.set;
		m_impl->motionName = name;
		m_impl->loop = opt.loop;
		m_impl->speed = opt.speed;
		m_impl->schedule = true;
		m_impl->cues = std::move( cues );
		m_impl->durationInternal = durationInternal;
		m_impl->scheduleTimeInternal = 0.0;
		m_impl->activeCue = FindCueAt( m_impl->cues, 0.0 );
		if ( !ApplyScheduleCue( o->state, model, m_impl->set, m_impl->cues, m_impl->activeCue, 0.0 ) ) {
			m_impl->playing = false;
			m_impl->schedule = false;
			m_impl->cues.clear();
			m_impl->scheduleTimeInternal = 0.0;
			m_impl->activeCue = -1;
			return false;
		}
		m_impl->playing = true;
		model->EvaluatePose( o->state );
		o->RecomputeSkin( *model );
		return true;
	}

	Result ensure = o->asset->EnsureMotionSet( opt.set );
	if ( !ensure.ok ) return false;

	CModel* model = o->Model();
	if ( !model ) return false;

	// モーションが存在することを先に確認し、無い場合は再生状態・ポーズを変更しない
	std::string key = name.substr( 0, 3 );
	const std::vector<std::string> names = model->GetMotionNamesFromSet( opt.set );
	bool exists = false;
	for ( const std::string& n : names ) {
		if ( n == key ) { exists = true; break; }
	}
	if ( !exists ) return false;

	for ( int i = 0; i < 128; i++ ) o->state.m_motionArray[i].InitData();
	const bool applied = model->ApplyMotionFromSet( opt.set, name.c_str(), o->state.m_motionArray );
	if ( !applied ) return false;

	m_impl->set = opt.set;
	m_impl->motionName = name;
	m_impl->loop = opt.loop;
	m_impl->speed = opt.speed;
	m_impl->schedule = false;
	m_impl->durationInternal = MaxFinalTime( o->state.m_motionArray );
	m_impl->playing = true;
	m_impl->cues.clear();
	m_impl->scheduleTimeInternal = 0.0;
	m_impl->activeCue = -1;

	o->state.m_timeInternal = 0.f;
	model->EvaluatePose( o->state );
	o->RecomputeSkin( *model );
	return true;
}

void AnimationPlayer::Stop()
{
	if ( m_impl ) m_impl->playing = false;
}

void AnimationPlayer::Seek( double seconds )
{
	if ( !m_impl || !m_impl->owner ) return;
	ModelInstance::Impl* o = m_impl->owner;
	double internal = NormalizeTime( seconds * kInternalUnitsPerSecond,
	                                 m_impl->durationInternal, m_impl->loop );
	if ( m_impl->schedule ) {
		if ( m_impl->cues.empty() ) return;
		m_impl->scheduleTimeInternal = internal;
		const int cue = FindCueAt( m_impl->cues, internal );
		if ( cue < 0 ) return;
		if ( cue != m_impl->activeCue ) {
			CModel* model = o->Model();
			if ( !ApplyScheduleCue( o->state, model, m_impl->set, m_impl->cues, cue, internal ) ) return;
			m_impl->activeCue = cue;
		} else {
			double motionInternal = internal - m_impl->cues[cue].timeInternal;
			if ( motionInternal < 0.0 ) motionInternal = 0.0;
			o->state.m_timeInternal = (float)motionInternal;
		}
		o->UpdatePose();
		return;
	}
	o->state.m_timeInternal = (float)internal;
	o->UpdatePose();
}

void AnimationPlayer::Advance( double dt )
{
	if ( !m_impl || !m_impl->owner || !m_impl->playing ) return;
	ModelInstance::Impl* o = m_impl->owner;
	if ( m_impl->schedule ) {
		const double next = m_impl->scheduleTimeInternal + dt * kInternalUnitsPerSecond * (double)m_impl->speed;
		// Non-loop playback stops at the end (final pose is kept).
		const bool reachedEnd = !m_impl->loop && m_impl->durationInternal > 0.0 &&
		                        next >= m_impl->durationInternal;
		double sched = NormalizeTime( next, m_impl->durationInternal, m_impl->loop );
		m_impl->scheduleTimeInternal = sched;
		const int cue = FindCueAt( m_impl->cues, sched );
		if ( cue < 0 ) return;
		const bool cueChanged = ( cue != m_impl->activeCue );
		if ( cueChanged ) {
			CModel* model = o->Model();
			if ( !ApplyScheduleCue( o->state, model, m_impl->set, m_impl->cues, cue, sched ) ) return;
			m_impl->activeCue = cue;
		}
		double motionInternal = sched - m_impl->cues[cue].timeInternal;
		if ( motionInternal < 0.0 ) motionInternal = 0.0;
		const float newTime = (float)motionInternal;
		if ( cueChanged || newTime != o->state.m_timeInternal ) {
			o->state.m_timeInternal = newTime;
			o->UpdatePose();
		}
		if ( reachedEnd ) m_impl->playing = false;
		return;
	}
	const double next = (double)o->state.m_timeInternal + dt * kInternalUnitsPerSecond * (double)m_impl->speed;
	// Non-loop playback stops at the end (final pose is kept).
	const bool reachedEnd = !m_impl->loop && m_impl->durationInternal > 0.0 &&
	                        next >= m_impl->durationInternal;
	double internal = NormalizeTime( next, m_impl->durationInternal, m_impl->loop );
	const float newTime = (float)internal;
	if ( newTime != o->state.m_timeInternal ) {
		o->state.m_timeInternal = newTime;
		o->UpdatePose();
	}
	if ( reachedEnd ) m_impl->playing = false;
}

void AnimationPlayer::SetSpeed( float speed )
{
	if ( m_impl ) m_impl->speed = speed;
}

double AnimationPlayer::GetTime() const
{
	if ( !m_impl || !m_impl->owner ) return 0.0;
	if ( m_impl->schedule )
		return m_impl->scheduleTimeInternal / kInternalUnitsPerSecond;
	return (double)m_impl->owner->state.m_timeInternal / kInternalUnitsPerSecond;
}

double AnimationPlayer::GetDuration() const
{
	return m_impl ? m_impl->durationInternal / kInternalUnitsPerSecond : 0.0;
}

bool AnimationPlayer::IsPlaying() const
{
	return m_impl && m_impl->playing;
}

//----------------------------------------------------------------------
// Scene
//----------------------------------------------------------------------
struct Scene::Impl {
	std::vector<std::unique_ptr<ModelInstance>> owned;
	std::vector<ModelInstance*> ptrs;
};

Scene::Scene() : m_impl( std::make_unique<Impl>() ) {}
Scene::~Scene() = default;

ModelInstance& Scene::AddInstance( std::shared_ptr<ModelAsset> asset, const Transform& transform )
{
	auto impl = std::make_unique<ModelInstance::Impl>();
	impl->asset = std::move( asset );
	impl->visible = true;
	impl->ResetBindPose();

	std::unique_ptr<ModelInstance> holder( new ModelInstance( std::move( impl ) ) );
	holder->transform = transform;
	ModelInstance* ptr = holder.get();
	m_impl->ptrs.push_back( ptr );
	m_impl->owned.push_back( std::move( holder ) );
	return *ptr;
}

void Scene::RemoveInstance( ModelInstance& instance )
{
	auto it = std::find( m_impl->ptrs.begin(), m_impl->ptrs.end(), &instance );
	if ( it == m_impl->ptrs.end() ) return;
	m_impl->ptrs.erase( it );

	for ( auto oit = m_impl->owned.begin(); oit != m_impl->owned.end(); ++oit ) {
		if ( oit->get() == &instance ) {
			m_impl->owned.erase( oit );
			break;
		}
	}
}

void Scene::ReplaceAsset( ModelInstance& instance, std::shared_ptr<ModelAsset> newAsset )
{
	if ( !m_impl || !instance.m_impl ) return;
	ModelInstance::Impl& mi = *instance.m_impl;
	AnimationPlayer::Impl& oldp = *mi.player->m_impl;

	// 旧 AnimationPlayer の状態を取得
	const MotionSet oldSet = oldp.set;
	const std::string oldName = oldp.motionName;
	const bool oldLoop = oldp.loop;
	const float oldSpeed = oldp.speed;
	const bool oldSchedule = oldp.schedule;
	const bool oldPlaying = oldp.playing;
	const double oldInternal = oldSchedule ? oldp.scheduleTimeInternal
	                                       : (double)mi.state.m_timeInternal;

	// アセット差し替え（transform / visible は維持）
	mi.asset = std::move( newAsset );
	CModel* model = mi.Model();

	bool restored = false;
	if ( model && mi.asset && !oldName.empty() ) {
		if ( oldSchedule ) {
			if ( mi.asset->EnsureScheduleSet( oldSet ).ok ) {
				std::vector<ScheduleCue> cues;
				double duration = 0.0;
				if ( BuildSchedulePlayback( *model, oldSet, oldName, &cues, &duration ) ) {
					const double internal = NormalizeTime( oldInternal, duration, oldLoop );
					const int cue = FindCueAt( cues, internal );
					oldp.set = oldSet;
					oldp.motionName = oldName;
					oldp.loop = oldLoop;
					oldp.speed = oldSpeed;
					oldp.schedule = true;
					oldp.playing = oldPlaying;
					oldp.durationInternal = duration;
					oldp.cues = std::move( cues );
					oldp.scheduleTimeInternal = internal;
					oldp.activeCue = cue;
					if ( ApplyScheduleCue( mi.state, model, oldp.set, oldp.cues, cue, internal ) ) {
						model->EvaluatePose( mi.state );
						mi.RecomputeSkin( *model );
						restored = true;
					}
				}
			}
		} else if ( mi.asset->EnsureMotionSet( oldSet ).ok ) {
			for ( int i = 0; i < 128; i++ ) mi.state.m_motionArray[i].InitData();
			if ( model->ApplyMotionFromSet( oldSet, oldName.c_str(), mi.state.m_motionArray ) ) {
				const double duration = MaxFinalTime( mi.state.m_motionArray );
				const double internal = NormalizeTime( oldInternal, duration, oldLoop );

				oldp.set = oldSet;
				oldp.motionName = oldName;
				oldp.loop = oldLoop;
				oldp.speed = oldSpeed;
				oldp.schedule = false;
				oldp.playing = oldPlaying;
				oldp.durationInternal = duration;
				oldp.cues.clear();
				oldp.scheduleTimeInternal = 0.0;
				oldp.activeCue = -1;

				mi.state.m_timeInternal = (float)internal;
				model->EvaluatePose( mi.state );
				mi.RecomputeSkin( *model );
				restored = true;
			}
		}
	}

	if ( !restored ) {
		oldp.set = MotionSet::Default;
		oldp.loop = false;
		oldp.speed = 1.0f;
		oldp.schedule = false;
		oldp.playing = false;
		oldp.durationInternal = 0.0;
		oldp.motionName.clear();
		oldp.cues.clear();
		oldp.scheduleTimeInternal = 0.0;
		oldp.activeCue = -1;
		mi.state.m_timeInternal = 0.f;
		mi.ResetBindPose();
	}
}

void Scene::Update( double dt )
{
	for ( ModelInstance* inst : m_impl->ptrs ) {
		inst->animation().Advance( dt );
	}
}

const std::vector<ModelInstance*>& Scene::GetInstances() const
{
	return m_impl->ptrs;
}

} // namespace ewhm

//----------------------------------------------------------------------
// InternalAccess（Export ライブラリとアプリのレガシー経路が使う内部アクセサ）
//----------------------------------------------------------------------
CModel* InternalAccess::GetModel( const ewhm::ModelAsset& asset )
{
	return asset.m_impl ? asset.m_impl->model : nullptr;
}

const ewhm::EngineConfig& InternalAccess::GetConfig( const ewhm::ModelAsset& asset )
{
	return asset.m_impl->config;
}
