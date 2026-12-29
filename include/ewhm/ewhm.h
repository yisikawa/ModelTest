#pragma once
#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "DxMath.h"
#include "Export.h"

struct InternalAccess;

namespace ewhm {

// ---- 共通 ----
enum class LogLevel { Info, Warning, Error };
using LogCallback = std::function<void( LogLevel, const char* )>;

struct EngineConfig {
    std::string ffxiDir;          // FFXI のインストール先（ROM\ 等の親。必須。末尾 '\\' 付きを前提）
    std::string listDir;          // List フォルダ（List/Original/... のオリジナルパーツ解決に使用）
    std::string meshRedirectPath; // DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
    std::string texRedirectPath;  // テクスチャ用の同上（空なら置換しない）
    LogCallback onLog;
};

struct Result {
    bool ok = true;
    std::string message;
};

// ---- 識別子・設定 ----
// DAT 番号: ROM 種別 * 0x10000 + ディレクトリ * 0x80 + ファイル番号
using Dno = uint32_t;
EWHM_CORE_API bool        ParseDno( std::string_view text, Dno* out );   // "ROM-dir-file" 形式
EWHM_CORE_API std::string FormatDno( Dno dno );

struct Transform {
    D3DXVECTOR3 pos{ 0.f, 0.f, 0.f };
    float rotY = 0.f;       // 度
    float scale = 1.f;
};

struct PcLoadout {
    int type = 0;           // 種族番号 0-7（ヒュム♂, ヒュム♀, エル♂, エル♀, タル♂, タル♀, ミスラ, ガルカ）
    Dno race = 0, face = 0, head = 0, body = 0;
    Dno hands = 0, legs = 0, feet = 0;
    Dno weaponR = 0, weaponL = 0, weaponRanged = 0;   // 0 は未装備
};

struct NpcDef {
    Dno body = 0;
};

// モーション種類（現行の g_mPCMotion に対応）。NPC は Default のみ
enum class MotionSet { Default, Battle, Emote, WeaponSkill };

// ---- 描画用データ（読み取り専用ビュー。ポインタは ModelAsset の寿命の間有効） ----
struct SkinVertex {                // 既存 CUSTOMVERTEX と同一レイアウト（40 バイト）
    D3DXVECTOR3 pos;               // バインドポーズ焼き込み済みのモデル空間座標
    float       weight;            // このボーンの重み
    uint32_t    boneIndex;         // メッシュ内ボーン番号（MeshView::boneTable で引く）
    D3DXVECTOR3 normal;
    float       u, v;
};

enum class Topology { TriangleList, TriangleStrip };

struct SubsetView {
    Topology topology;
    uint32_t indexStart, indexCount;
    int      texture;              // ModelAsset::GetTexture の番号。-1 はテクスチャなし
};

struct MeshView {
    const SkinVertex* vertices1;
    const SkinVertex* vertices2;
    uint32_t          vertexCount;
    const uint16_t*   indices;
    uint32_t          indexCount;
    const uint16_t*   boneTable;   // メッシュ内ボーン番号 → モデルボーン番号
    uint32_t          boneTableCount;
    bool              mirrored;    // ミラーメッシュ（カリング方向を反転して描く）
    std::vector<SubsetView> subsets;
};

enum class TextureFormat { BC1, BC2, BGRA8 };

struct TextureView {
    const char*    name;
    int            width, height;
    TextureFormat  format;
    const uint8_t* pixels;
    size_t         size;
};

class EWHM_CORE_API ModelAsset {
public:
    ~ModelAsset();
    static std::shared_ptr<ModelAsset> LoadPC( const EngineConfig&, const PcLoadout&, Result* );
    static std::shared_ptr<ModelAsset> LoadNPC( const EngineConfig&, const NpcDef&, Result* );
    // 指定種類のモーションを読み込む（読込済みなら何もしない）。Play からも自動で呼ばれる
    Result EnsureMotionSet( MotionSet );
    // 指定種類のモーション名一覧（先頭 3 文字、重複なし）。未読込の種類は空を返す（自動では読み込まない）
    std::vector<std::string> GetMotionNames( MotionSet = MotionSet::Default ) const;
    // 指定種類のスケジュール [07] を読み込む（モーションセットと同じファイル群から収集。読込済みなら何もしない）
    // スケジュール [07] は命令ストリーム（op / delay / param / 4 文字名）として保持する
    Result EnsureScheduleSet( MotionSet = MotionSet::Default );
    // 指定種類のスケジュール名一覧（4 文字名、重複なし、チャンク順）。自動で EnsureScheduleSet を呼び、失敗時は空
    std::vector<std::string> GetScheduleNames( MotionSet = MotionSet::Default ) const;
    int GetBoneCount() const;
    // ボーン番号の親ボーン番号を返す。範囲外は -1
    int GetBoneParent( int boneIndex ) const;
    // モデル本体（PC はレースベース、NPC は本体）DAT の ffxiDir 相対パス。取得できなければ空文字列
    std::string GetBaseDatPath() const;

    int         GetMeshCount() const;
    MeshView    GetMesh( int index ) const;
    int         GetTextureCount() const;
    TextureView GetTexture( int index ) const;

private:
    struct Impl;
    explicit ModelAsset( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class ModelInstance;
    friend class AnimationPlayer;
    friend class Scene;
    friend struct ::InternalAccess;
};

// ---- インスタンス・アニメーション ----
struct PlayOptions {
    MotionSet set   = MotionSet::Default;
    bool      loop  = false;
    float     speed = 1.0f;   // 1.0 = 現行アプリの再生速度
    bool      schedule = false;   // true ならモーションではなくスケジュール [07] から再生
};

class EWHM_CORE_API AnimationPlayer {
public:
    ~AnimationPlayer();
    bool Play( std::string_view motionName, const PlayOptions& = {} );
    void Stop();
    void Seek( double seconds );
    void Advance( double dt );
    void SetSpeed( float speed );
    double GetTime() const;
    double GetDuration() const;
    bool IsPlaying() const;

private:
    struct Impl;
    explicit AnimationPlayer( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class ModelInstance;
    friend class Scene;
};

class EWHM_CORE_API ModelInstance {
public:
    ~ModelInstance();
    Transform transform;
    AnimationPlayer& animation();
    const std::shared_ptr<ModelAsset>& GetAsset() const;
    void SetVisible( bool visible );
    bool IsVisible() const;
    const std::vector<D3DXMATRIX>& GetSkinMatrices() const;
    D3DXMATRIX GetWorldMatrix() const;   // transform から算出
    bool GetBoneBounds( D3DXVECTOR3* outMin, D3DXVECTOR3* outMax ) const;
    // ボーンのモデル空間行列 × GetWorldMatrix() を書き出す。boneIndex 範囲外・out が NULL なら false
    bool GetBoneWorldMatrix( int boneIndex, D3DXMATRIX* out ) const;
    // 現在ポーズの各ボーンのモデル空間行列（GetWorldMatrix を乗算する前、
    // アセット固有のルート変換込み）を書き出す。書き出した数を返す（最大 maxCount、最大 128）
    int GetBoneModelMatrices( D3DXMATRIX* out, int maxCount ) const;

private:
    struct Impl;
    explicit ModelInstance( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class Scene;
    friend class AnimationPlayer;
};

class EWHM_CORE_API Scene {
public:
    Scene();
    ~Scene();
    ModelInstance& AddInstance( std::shared_ptr<ModelAsset>, const Transform& );
    void RemoveInstance( ModelInstance& );
    void ReplaceAsset( ModelInstance&, std::shared_ptr<ModelAsset> );
    void Update( double dt );
    const std::vector<ModelInstance*>& GetInstances() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// ---- Scenario ----
enum class ActorKind { PC, NPC };

struct ActorDef {
    std::string id;
    ActorKind   kind = ActorKind::PC;
    PcLoadout   pc;
    NpcDef      npc;
    Transform   transform;
};

struct Cue {
    double      time = 0.0;   // 秒
    std::string actor;
    std::string action;
    // action ごとに使用するフィールドが異なる（Scenario 設計の表を参照）。
    // JSON との対応: moveTo.to → pos、event.name → eventName、play.set → motionSet
    std::string motion, target, eventName;
    MotionSet   motionSet = MotionSet::Default;
    std::string easing = "linear";
    bool        loop = false, visible = true;
    float       speed = 1.0f;
    double      duration = 0.0;
    std::optional<D3DXVECTOR3> pos;     // 省略されたフィールドは変更しない
    std::optional<float>       rotY;
    std::optional<float>       scale;
};

class EWHM_SCENARIO_API Scenario {
public:
    std::vector<ActorDef> actors;
    std::vector<Cue>      cues;
    // JSON ファイルを読み込んで actors / cues を構築する。失敗時は *out を変更しない。
    static Result LoadFile( const char* path, Scenario* out );
    // actors / cues を JSON として書き出す。cue の配列順はそのまま保持する（並べ替えは ScenarioRunner 側で行う）。
    Result SaveFile( const char* path ) const;
};

// 複数 actor のシナリオを Scene 上で再生する。
// - LoadFile / Reload / Reset は再生停止・時刻 0 に戻し、cue 未適用の初期状態にする。
// - Seek は先頭から cue を再適用して決定的に状態を復元する（イベントは発火しない）。
// - Update はシナリオ時刻の前進・cue の適用・Scene::Update までを行う。
// - Pause 中の Update では時刻・モーションとも進めない。SetSpeed はシナリオ時刻の進み方を変え、
//   シナリオ時刻に紐づくモーション再生も同じ倍率で進む（モーション自体の基準速度は各 play cue の speed）。
// - Event コールバックの actor は、cue に actor が無い場合（event action では省略可）空文字列になり得る。
// - AssetResolver が nullptr の場合は ModelAsset::LoadPC / LoadNPC を EngineConfig で呼ぶ。
// - cue は time の昇順（同時刻はファイル順）で評価する。
// - Scene は ScenarioRunner より長く生存すること（デストラクタが所有インスタンスを Scene から除去する）。
// - GetScenario() で actors / cues を編集した場合は、Update / Play / Seek の前に Reset()（または Reload）すること。
//   actors の変更は Reset() で反映され、cues の変更は Reset() / Seek() で並びが再構築される。
class EWHM_SCENARIO_API ScenarioRunner {
public:
    // 既定（nullptr）は ModelAsset::LoadPC / LoadNPC を EngineConfig で呼ぶ
    using AssetResolver = std::function<std::shared_ptr<ModelAsset>( const ActorDef&, const EngineConfig&, Result* )>;
    // scene は ScenarioRunner より長く生存すること
    ScenarioRunner( Scene&, const EngineConfig&, AssetResolver = nullptr );
    ~ScenarioRunner();
    ScenarioRunner( const ScenarioRunner& ) = delete;
    ScenarioRunner& operator=( const ScenarioRunner& ) = delete;
    Result LoadFile( const char* path );
    Result Reload();                 // 直前に Load したファイルを再読込
    void   Reset();
    void   Seek( double seconds );   // 先頭から再適用して決定的に状態を復元（イベントは発火しない）
    void   Play();
    void   Pause();
    void   SetSpeed( double speed );
    void   Update( double dt );      // シナリオ時刻を進め、cue 適用と Scene の更新まで行う
    void   SetEventCallback( std::function<void( const char* actor, const char* name )> );
    // 編集可能な Scenario への参照を返す。
    // actors / cues を編集した場合、Update / Play / Seek の前に Reset()（または Reload()）を呼ぶこと
    // （Reset() で変更が反映され、cue のみの編集でも Seek() が並びを再構築する）。
    Scenario& GetScenario();
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// ---- Export ----
struct FbxExportOptions {
    bool withAnimation = true;
    bool ascii = false;
    MotionSet motionSet = MotionSet::Default;   // 出力するモーション種類（EnsureMotionSet 済みであること）
};
// path は出力先パス。拡張子 (.mqo / .x / .fbx) が無ければ補って出力する。上書き確認・ASCII 出力の確認はホストの責務。
// アニメーションを出力するには、対応する MotionSet の読込済みが必要。
EWHM_EXPORT_API Result ExportFbx( const ModelAsset&, const char* path, const FbxExportOptions& = {} );
EWHM_EXPORT_API Result ExportMqo( const ModelAsset&, const char* path );
EWHM_EXPORT_API Result ExportX( const ModelAsset&, const char* path, MotionSet motionSet = MotionSet::Default );

} // namespace ewhm
