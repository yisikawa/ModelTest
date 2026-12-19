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
bool        ParseDno( std::string_view text, Dno* out );   // "ROM-dir-file" 形式
std::string FormatDno( Dno dno );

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

class ModelAsset {
public:
    ~ModelAsset();
    static std::shared_ptr<ModelAsset> LoadPC( const EngineConfig&, const PcLoadout&, Result* );
    static std::shared_ptr<ModelAsset> LoadNPC( const EngineConfig&, const NpcDef&, Result* );
    // 指定種類のモーションを読み込む（読込済みなら何もしない）。Play からも自動で呼ばれる
    Result EnsureMotionSet( MotionSet );
    // 指定種類のモーション名一覧（先頭 3 文字、重複なし）。未読込の種類は空を返す（自動では読み込まない）
    std::vector<std::string> GetMotionNames( MotionSet = MotionSet::Default ) const;
    int GetBoneCount() const;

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
};

class AnimationPlayer {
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

class ModelInstance {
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

private:
    struct Impl;
    explicit ModelInstance( std::unique_ptr<Impl> impl );
    std::unique_ptr<Impl> m_impl;
    friend class Scene;
    friend class AnimationPlayer;
};

class Scene {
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

// ---- Export ----
struct FbxExportOptions {
    bool withAnimation = true;
    bool ascii = false;
    MotionSet motionSet = MotionSet::Default;   // 出力するモーション種類（EnsureMotionSet 済みであること）
};
// path は出力先パス。拡張子 (.mqo / .x / .fbx) が無ければ補って出力する。上書き確認・ASCII 出力の確認はホストの責務。
// アニメーションを出力するには、対応する MotionSet の読込済みが必要。
Result ExportFbx( const ModelAsset&, const char* path, const FbxExportOptions& = {} );
Result ExportMqo( const ModelAsset&, const char* path );
Result ExportX( const ModelAsset&, const char* path, MotionSet motionSet = MotionSet::Default );

} // namespace ewhm
