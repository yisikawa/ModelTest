# EwhM ライブラリ化（全面再設計）設計

## 目的

EwhM（ModelTest）のモデルデータ・アニメーション機能を再利用可能な C++ ライブラリ群に再構成し、別の C++ アプリケーションから利用できるようにする。想定する利用方法は次のとおり。

- ホストアプリが複数の FFXI モデル（PC / NPC）を同時に読み込み・表示する
- シナリオ（編集可能なデータ）に沿って各モデルを動作させる
- ライブラリは描画 API に依存せず、描画に必要なデータ（頂点・インデックス・スキン行列・テクスチャ画素・サブセット情報）を提供する。描画はホストの責務とする
- 既存の DX11 レンダラ（トゥーン・輪郭線・シャドウマップ等）と UI は ModelTest アプリ内に残し、ライブラリの公開 API から描画する形へ書き換える（ホスト向けの参照実装を兼ねる）

汎用のモデル/アニメーションライブラリ（Assimp、ozz-animation、Spine ランタイム、Live2D Cubism SDK 等）と同じく、データ・評価と描画を分離する構成を採る。

## 背景（現状のコードで確認した結合）

現状は単一の Win32 実行ファイル（`ModelTest.exe`）にすべてがフラットに同居しており、ライブラリ化には次の結合を解く必要がある。

| 結合 | 現状 |
|---|---|
| グローバル変数の共有 | 所有者が複数ファイルに分散し、相互に `extern` 参照している。`WinMain.cpp` が `g_meshPath` / `g_texPath` / `g_mDispToon` 等の表示フラグ / `ffxidir` / `execDir`（WinMain.cpp:38-42, 82）、`Render.cpp` が `pPC` / `pNPC` / `g_mPCFlag` / `g_mMotionSpeed` / `g_mLight` / `g_mView` / `g_mProjection` 等（Render.cpp:37-62）、`Model_Common.cpp` が `g_mPCMotion` とモーション番号テーブル（Model_Common.cpp:30, 59 付近）を定義する。`Model.cpp` / `Model_Common.cpp` / `Model_Mesh.cpp` はこれらを `extern` で参照する（Model.cpp:33-67 など） |
| DAT パス解決が UI に依存 | DAT のファイル名解決 `GetFileNameFromDno` は `WinMain.cpp` にあり（WinMain.cpp:121-190）、`Model.cpp` から呼ばれる（Model.cpp:1220-1282 など）。レジストリ `HKLM\SOFTWARE\PlayOnline\InstallFolder` から取得した `ffxidir`（WinMain.cpp:316-334）を前提とし、オリジナルパーツ（Dno の上位ワード 254 以上）ではダイアログのコンボボックス文字列を `CB_FINDSTRING` / `GetWindowText` で読んで `List\Original\...` のファイル名を組み立てる |
| パス置換が複数インスタンスで不安全 | `g_meshPath` / `g_texPath` は INI 由来の「DAT パスの `ROM` 以前を差し替える置換先」で、DAT のルートではない（Model.cpp:273、Model_Common.cpp:505）。`convert_path` は置換先を関数内 `static` に初回だけ保持し、`snprintf` のサイズに `strlen(src)` を渡している（Model_Common.cpp:474-489） |
| モデルと GPU の混在 | `CMesh` が `ID3D11Buffer`（VB1/VB2/IB）、`CMaterial` が `ID3D11ShaderResourceView`、`CData` が `ID3D11InputLayout` / `ID3D11VertexShader`、`CStream` が `D3D11_PRIMITIVE_TOPOLOGY` を保持（Model.h:221, 255, 287-289, 445-447）。`CMesh::LoadMesh` が `CreateVB/IB` を呼び（Model_Mesh.cpp:847-851）、`CData::LoadTextureFromFile` が DAT のマテリアル解析と同時に D3D11 テクスチャを生成する（Model_Common.cpp:493-594。DXT1 / DXT3 はそのまま、パレット形式は BGRA に展開）。描画処理 `CModel::Rendering` / `ShadowRendering` もモデルクラスのメンバー（Model.cpp:713, 845） |
| テクスチャ出力が GPU 読み戻し | MQO/X/FBX 出力時のテクスチャ PNG は `CMaterial::m_pTexture` を `DirectX::CaptureTexture` で GPU から読み戻して保存している（SaveFile.cpp:21-35, 1237 など） |
| 頂点のバインドポーズ焼き込み | `CModel::ConvertMesh` は読み込み時・装備変更時に 1 回だけ呼ばれ（Render.cpp:277, 284、WinMain.cpp:918 など）、ボーンローカル頂点をバインドポーズへ変換して CPU 頂点を上書きし、VB を再アップロードする（Model.cpp:926-984）。毎フレームのスキニングは GPU で行い、メッシュごとに `m_pBoneTbl` で振り直したボーン番号で `m_mInvTrans × m_mWorld` を定数バッファへ送る（Model.cpp:758-763）。`CBPerObject.matWorld` は現状常に単位行列 |
| 表示判定が描画ループ内 | PC では `DispLevel != 0 && DispLevel < DispCheck` のストリームを描画時に読み飛ばしている（Model.cpp:787-790、輪郭線パスも同様） |
| 単一モデル描画前提 | `GetActiveModel()` が常に 1 体を返し（Render.cpp:81-82）、シャドウライト視錐台もアクティブ 1 体のボーン AABB にフィットしている（Render.cpp:95-137、呼び出しは Render.cpp:163） |
| モーション種類がグローバル | `CPC::LoadPCMotion` は基本モーションを読み込んだうえで、グローバル `g_mPCMotion`（0:通常 1:戦闘 2:エモート 3:WS）に応じて追加の DAT 群を読み込む（Model.cpp:1376 以降）。基本・戦闘モーションのファイルは装備（左手武器・胴・右手武器の種別）でも変わる（Model.cpp:1216-1233 など）。種類を切り替えると `InitMotionData` で読み直す |
| UI との混在 | `InitRender` がダイアログのコンボボックス文字列を取得（Render.cpp:258）。`Dx.cpp` / `Render.cpp` / `SaveFile.cpp` が `MessageBox` を直接呼ぶ。`InitD3D` が `GetWindow()` / `GetScreenWidth()` で HWND 付きスワップチェーンを作る（Dx.cpp:85-153） |
| 実行時ファイル依存 | シェーダーをカレントディレクトリから `D3DCompileFromFile`（Dx.cpp:256 など）、`toon_ramp.bmp`（Dx.cpp:374）、`List/*.lst`、`.ini` も相対パス前提 |
| ヘッダの外部依存 | `Model.h` が `<fbxsdk.h>` を include しており（Model.h:7）、モデルデータ利用側にも FBX SDK ヘッダが必要。`SaveFile.cpp` は使っていない `<d3dx11.h>` を include し（SaveFile.cpp:5）、プロジェクトは `d3dx11.lib` と DirectX SDK (June 2010) のパスを参照している |
| 複数モデルで不安全な実装 | `CMotionElement` の `GetMotionScaling` / `GetMotionTranslate` / `GetMotionRotation` / `GetAnimationMatrix` / `GetMotionMatrix` / `GetMotionMatrix2` が関数内 `static D3DXMATRIX` を返す（Model_Anim.cpp:592, 627, 662, 708, 730, 787） |
| 時刻単位の混在 | キー時刻は `1.f/Times*100*i` の内部単位（Model_Anim.cpp:340）で、アプリ側は固定値 `g_mMotionSpeed = 3000`（内部単位/秒）を掛けて加算する（Render.cpp:41, 148-159）。シークの刻みは `g_mAnimStep = 100` 内部単位（Render.cpp:43） |
| 言語標準 | `ModelTest.vcxproj` に `LanguageStandard` の指定がなく、v143 の既定（C++14）でビルドされている |

## 方針

### モジュール構成

| モジュール | 種別 | 役割 | 依存 |
|---|---|---|---|
| `EwhM_Core` | 静的 lib | モデルデータ、DAT 読込・パス解決、`.lst` 解析、ボーン/アニメーション評価、描画用データの提供、数学、設定 | Windows SDK、DirectXMath のみ（GPU・UI・FBX 非依存） |
| `EwhM_Scenario` | 静的 lib | シナリオデータ、JSON 読み書き、タイムライン実行 | Core |
| `EwhM_Export` | 静的 lib | FBX / MQO / X 出力、テクスチャ PNG | Core、FBX SDK、DirectXTex |
| `ModelTest` | exe | 既存 Win32 UI、DX11 レンダラ（参照実装）、4面図 PNG | 上記すべて、d3d11、DirectXTex |

- 公開ヘッダは `include/ewhm/` に集約する。
- 公開 API は内部クラス（`CModel` など）を露出させない（Pimpl / 不透明ハンドル）。描画用データは読み取り専用のビュー構造体で公開する。
- まず静的 lib とし、後から DLL 化しても公開ヘッダの境界を変えずに済む形にする。
- FBX SDK / DirectXTex は `EwhM_Export` に閉じ込め、エクスポート不要なホストはリンク不要とする。
- DX11 レンダラはライブラリにしない。ModelTest のアプリ内コード（`src/app/render/`）とし、検証サンプルはそのソースを取り込んで使う。
- DirectX SDK (June 2010) と `d3dx11.lib` への参照は廃止する。

### ディレクトリ構成

```
include/ewhm/       公開ヘッダ
src/core/           モデルデータ・ローダ・パス解決・アニメーション評価・描画用データ・数学・設定
src/scenario/       シナリオデータ・JSON・ランナー
src/export/         FBX/MQO/X エクスポート・テクスチャ PNG
src/app/            既存 UI（WinMain、resource.*）
src/app/render/     DX11 レンダラ（参照実装）・4面図
src/app/shaders/    HLSL・toon_ramp.bmp
samples/            検証用の最小ホストアプリ（src/app/render/ を取り込む）
```

ファイル移動は各移行フェーズの中で行い、各フェーズ終了時点で既存アプリがビルド・起動できる状態を保つ。

### 公開 API

```cpp
namespace ewhm {

// ---- 共通 ----
enum class LogLevel { Info, Warning, Error };
using LogCallback = std::function<void(LogLevel, const char*)>;

struct EngineConfig {
    std::string ffxiDir;          // FFXI のインストール先（ROM\ 等の親。必須）
    std::string listPath;         // List フォルダ（List/Original/... のオリジナルパーツ解決に使用）
    std::string meshRedirectPath; // DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
    std::string texRedirectPath;  // テクスチャ用の同上（空なら置換しない）
    LogCallback onLog;
};

struct Result {
    bool ok = true;
    std::string message;
};

// ---- Core: 識別子・設定 ----
// DAT 番号: ROM 種別 * 0x10000 + ディレクトリ * 0x80 + ファイル番号
using Dno = uint32_t;
bool        ParseDno( std::string_view text, Dno* out );   // "1-27-82" 形式（List/*.lst の先頭列と同じ表記）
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

// ---- Core: 描画用データ（読み取り専用ビュー。ポインタは ModelAsset の寿命の間有効） ----
struct SkinVertex {                // 既存 CUSTOMVERTEX と同一レイアウト（40 バイト）
    D3DXVECTOR3 pos;               // バインドポーズ（ConvertMesh で焼き込み済み）のモデル空間座標
    float       weight;            // このボーンの重み
    uint32_t    boneIndex;         // メッシュ内ボーン番号（MeshView::boneTable で引く）
    D3DXVECTOR3 normal;
    float       u, v;
};

enum class Topology { TriangleList, TriangleStrip };

struct SubsetView {
    Topology topology;
    uint32_t indexStart, indexCount;   // DrawIndexed にそのまま渡せる値
    int      texture;                  // ModelAsset::GetTexture の番号。-1 はテクスチャなし
};

struct MeshView {
    // 2 ボーンブレンド: 頂点 i は vertices1[i]（ボーン 1）と vertices2[i]（ボーン 2）の組
    const SkinVertex* vertices1;
    const SkinVertex* vertices2;
    uint32_t          vertexCount;
    const uint16_t*   indices;
    uint32_t          indexCount;
    const uint16_t*   boneTable;       // メッシュ内ボーン番号 → モデルボーン番号
    uint32_t          boneTableCount;
    bool              mirrored;        // ミラーメッシュ（カリング方向を反転して描く）
    std::vector<SubsetView> subsets;   // 表示判定（DispLevel）を読込時の装備組み合わせで評価済み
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
};

// ---- Core: インスタンス・アニメーション ----
struct PlayOptions {
    MotionSet set   = MotionSet::Default;
    bool      loop  = false;
    float     speed = 1.0f;   // 1.0 = 現行アプリの再生速度
};

class AnimationPlayer {
public:
    bool Play( std::string_view motionName, const PlayOptions& = {} );  // モーションが無い・読込失敗時は false
    void Stop();
    void Seek( double seconds );
    void Advance( double dt );
    void SetSpeed( float speed );
    double GetTime() const;
    double GetDuration() const;
    bool IsPlaying() const;
};

class ModelInstance {
public:
    Transform transform;
    AnimationPlayer& animation();
    const std::shared_ptr<ModelAsset>& GetAsset() const;
    void SetVisible( bool visible );
    bool IsVisible() const;
    // モデルのボーン番号順のスキン行列（m_mInvTrans × m_mWorld、要素数は GetBoneCount()、最大 128）。
    // アセット固有のルート変換（MirrorY・接地オフセット）は含む。
    // インスタンスの transform は含まない（描画側がワールド行列として別に掛ける）
    const std::vector<D3DXMATRIX>& GetSkinMatrices() const;
    D3DXMATRIX GetWorldMatrix() const;   // transform から算出
    // 現在ポーズのボーン位置を包含するワールド空間 AABB（シャドウ視錐台のフィット等に使う）
    bool GetBoneBounds( D3DXVECTOR3* outMin, D3DXVECTOR3* outMax ) const;
};

class Scene {
public:
    ModelInstance& AddInstance( std::shared_ptr<ModelAsset>, const Transform& );
    void RemoveInstance( ModelInstance& );
    // 装備変更等でアセットを差し替える。再生中モーション名・時刻・ループ・速度・transform・表示状態を引き継ぐ
    // （新アセットに同名モーションが無い場合は停止）
    void ReplaceAsset( ModelInstance&, std::shared_ptr<ModelAsset> );
    void Update( double dt );            // 再生を進めボーン行列を更新（シナリオ未使用時にホストが呼ぶ）
    const std::vector<ModelInstance*>& GetInstances() const;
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

class Scenario {
public:
    std::vector<ActorDef> actors;
    std::vector<Cue>      cues;
    static Result LoadFile( const char* path, Scenario* out );
    Result SaveFile( const char* path ) const;
};

class ScenarioRunner {
public:
    // 既定（nullptr）は ModelAsset::LoadPC / LoadNPC を EngineConfig で呼ぶ
    using AssetResolver = std::function<std::shared_ptr<ModelAsset>( const ActorDef&, const EngineConfig&, Result* )>;
    ScenarioRunner( Scene&, const EngineConfig&, AssetResolver = nullptr );
    Result LoadFile( const char* path );
    Result Reload();                 // 直前に Load したファイルを再読込
    void   Reset();
    void   Seek( double seconds );   // 先頭から再適用して決定的に状態を復元
    void   Play();
    void   Pause();
    void   SetSpeed( double speed );
    void   Update( double dt );      // シナリオ時刻を進め、cue 適用と Scene の更新まで行う
    void   SetEventCallback( std::function<void( const char* actor, const char* name )> );
    Scenario& GetScenario();
};

// ---- Export ----
struct FbxExportOptions {
    bool withAnimation = true;
    bool ascii = false;
    MotionSet motionSet = MotionSet::Default;   // 出力するモーション種類（EnsureMotionSet 済みであること）
};
Result ExportFbx( const ModelAsset&, const char* path, const FbxExportOptions& = {} );
Result ExportMqo( const ModelAsset&, const char* path );
Result ExportX( const ModelAsset&, const char* path, MotionSet motionSet = MotionSet::Default );

} // namespace ewhm
```

- 座標系・数学型は既存アプリと同一（左手系・Y 上、`DxMath.h` の D3DX 互換型）。
- モデルの座標変換（`MirrorY`）と接地のための原点補正はアセット固有のルート変換として Core 内部で保持し、`GetSkinMatrices` / `GetBoneBounds` に反映済み。`ModelInstance::transform` はその上に掛かるワールド配置（`GetWorldMatrix()`）として扱う。
- 失敗は `Result` と `EngineConfig::onLog` で通知し、ライブラリ内では `MessageBox` 等の UI を出さない。
- `ModelAsset` の読込・`EnsureMotionSet` を含め、ライブラリは単一スレッドからの呼び出しを前提とする。
- ホストの描画手順（参照実装と同じ）: インスタンスごとに `GetWorldMatrix()` をワールド行列とし、メッシュごとに `boneTable` でスキン行列を引いてボーンパレットを組み、`vertices1` / `vertices2` を 2 ボーンブレンドでスキニングして `subsets` を描く。`mirrored` のメッシュはカリング方向を反転する。

### Core 設計

- 既存クラス（`CModel`, `CPC`, `CNPC`, `CMesh`, `CMaterial`, `CStream`, `CBone`, `CMotionFrame`, `CMotionElement`, `CData`, `CList`）を `EwhM_Core` 内部に移し、公開 API の裏で再利用する。
- DAT パス解決:
  - `GetFileNameFromDno` を Core へ移し、`EngineConfig` を引数に取る形にする。ROM1-9 は `ffxiDir` から、オリジナルパーツ（上位ワード 254 以上）は `listPath` 配下の該当 `.lst` を Core 内で解析して `"ROM-dir-file,..."` の行からファイル名を引き、コンボボックスに依存しない。
  - `convert_path` は置換先を引数で毎回受け取り（関数内 `static` を廃止）、出力バッファサイズを正しく渡す形に直す。`meshRedirectPath` / `texRedirectPath` が空なら置換しない。
- GPU 関連の除去:
  - `CMesh` の `m_lpVB1` / `m_lpVB2` / `m_lpIB`、`CMaterial` の `m_pTexture`（SRV）、`CData` の `m_pInputLayout` / `m_pVertexShader` を Core から削除する。`CStream` の `D3D11_PRIMITIVE_TOPOLOGY` は `Topology` に置き換える。
  - `CMesh::LoadMesh` は CPU 頂点・インデックスデータの読み込みまでとする。
  - `CData::LoadTextureFromFile` は DAT からマテリアル名・サイズ・画素データを取り出す解析までとし、`CMaterial` が CPU 側のテクスチャデータ（幅・高さ・形式（BC1 / BC2 / BGRA8）・画素バイト列）を保持する。`TextureView` はこれを公開する。
  - `CModel::Rendering` / `ShadowRendering` は Core から除去し、アプリのレンダラへ移す。
  - `CModel::ConvertMesh` は CPU 頂点のバインドポーズ焼き込み＋`SmoothNormals` のみとし（VB アップロードは除去）、`ModelAsset` 構築時に 1 回だけ呼ぶ。焼き込み後の頂点はアセット内で不変とし、複数インスタンスで共有する。装備変更は新しい `ModelAsset` を作り `Scene::ReplaceAsset` で差し替える。
  - 座標変換・原点補正: 現行の `MirrorY()` と接地オフセット `Translation(0, Post.y - Pos.y, 0)`（Render.cpp:268-279）は `m_mRootTransform` としてモデルに掛かり（Model.cpp:647-649）、スキン行列と `GetBoneWorldAABB` の両方に影響する。新構成ではこれをアセット固有のルート変換として Core が保持し、`GetSkinMatrices` と `GetBoneBounds` に含める（`ModelInstance::transform` には含めない）。`ConvertMesh` の焼き込みには含めない（現行どおり `InitialTransform` 後にバインドポーズで焼き込み、描画時にスキン行列側で適用する）。
  - PC の表示判定（`DispLevel` / `DispCheck`）はアセット構築時に評価し、`MeshView::subsets` には表示するサブセットだけを入れる。`indexCount` もトポロジーに応じて Core が算出する（ストリップは面数 + 2、リストは面数 × 3）。
  - `CData::GetScreenPosition` は呼び出し元が無いため削除する。
- アニメーション:
  - `CMotionElement` の関数内 `static` 行列返却（6 関数）を出力引数に変更する。
  - `CModel::DynamicTransform` はインスタンスメンバーのみを参照しておりそのまま利用する（Model.cpp:635-651）。ボーン状態（`m_Bones` の `m_mWorld` 等）と時刻はインスタンス側に移し、アセット側はボーン階層・バインド行列・モーションを保持する。
  - 外面は `AnimationPlayer` が秒単位で扱い、内部単位 = 秒 × 3000 × speed で換算する（speed 1.0 で現行 `g_mMotionSpeed = 3000` と同じ再生速度。現行のシーク刻み 100 内部単位は 1/30 秒に相当）。
  - v1 は単一モーションの再生・ループ・シークのみとする（ブレンドなし）。
  - モーション名は現行 UI と同じく `CMotionFrame::m_Name` の先頭 3 文字で、同名の複数フレーム（部位別）をまとめて 1 モーションとして扱う。
  - `GetBoneBounds` は現行 `GetBoneWorldAABB` をインスタンスのボーン状態とワールド行列で評価する（余白は付けない。余白は描画側の判断）。
- モーション種類:
  - `g_mPCMotion` は廃止し、`MotionSet` として扱う。`ModelAsset` は種類ごとにモーションライブラリを持ち、`Default`（基本モーション）は読込時に、他の種類は `EnsureMotionSet`（`Play` から自動）で初回のみ読み込む。種類ごとの内容は現行 `LoadPCMotion` と同じ（基本＋種類別の追加分、装備による選択も同じ）。
  - モーションは（種類, 名前）で識別し、種類間で名前が重なっても衝突しない。
  - `ModelAsset` はボーン・メッシュ・マテリアル・テクスチャ・モーションライブラリを保持し、複数 `ModelInstance` で共有できる。`EnsureMotionSet` はモーションを追加するだけで、既存のデータは変更しない。
  - `ModelInstance` はトランスフォーム・`AnimationPlayer`・表示状態・ボーン状態・スキン行列を保持する。
  - インスタンス生成直後（`Update` 前）はバインドポーズで、`GetSkinMatrices` / `GetBoneBounds` はその状態を返す（4面図・静的表示の前提）。
- FBX 分離:
  - `Model.h` から `<fbxsdk.h>` を外す。
  - `saveFBX` 系・`outputFBX*` 系メソッドは `EwhM_Export` のエクスポーターへ移し、Core 側には読み取りアクセサを用意する。
- 設定・グローバル:
  - パス類は `EngineConfig` 経由にする。
  - モーション番号テーブル（Model_Common.cpp:59 付近）は Core 内の定数表として保持する。
  - `g_mPCFlag` はアセット/インスタンスの種別プロパティ（PC/NPC と DispLevel の扱い）へ移す。
  - `g_meshPath` 等の `extern` グローバルはすべて除去する。

### アプリ内レンダラ（ModelTest、参照実装）

ライブラリにはしないが、ModelTest と検証サンプルの両方から使えるよう、アプリ内でも UI から独立したクラスにまとめる。

- `Dx.cpp` / `Render.cpp` を `src/app/render/` の `AppRenderer` クラスへ再編する。デバイス・スワップチェーン・RTV/DSV・シェーダー・トゥーンランプ・サンプラー・ラスタライザステート・シャドウマップ・定数バッファ・床シャドウキャッチャーを所有し、`HWND` とサイズを受け取って初期化する（`GetWindow()` 等のグローバル関数は使わない）。
- カメラ・ライト・描画オプション（トゥーン / 輪郭線 / 両面 / シャドウ / 床シャドウ）は `AppRenderer` 側の型として持つ。ライト方向は現行どおり光の進行方向で、`CBPerFrame.lightDir` にそのまま入れる（シェーダーは `L = -lightDir`。basic_ps.hlsl:131）。
- 描画は `ewhm::Scene` を入力とし、Core の公開 API（`MeshView` / `TextureView` / `GetSkinMatrices` / `GetWorldMatrix` / `GetBoneBounds`）だけを使う。
  1. 可視インスタンスごとに `GetWorldMatrix()` を `CBPerObject.matWorld` に設定し、メッシュごとに `boneTable` でボーンパレットを組む（現行と同じ並び）
  2. 可視インスタンスの `GetBoneBounds` を合成した AABB からライト視錐台を算出し（余白・床までの far 確保は現行 `UpdateShadowLightMatrices` と同じ）、シャドウパスで全インスタンスを描画する
  3. メインパスで全インスタンスを描画する（トゥーン/Phong、輪郭線、両面）
  4. 床シャドウ有効時は床シャドウキャッチャーを描画する
- GPU リソースは `ModelAsset` 単位で VB1/VB2/IB とテクスチャ SRV を初回描画時に生成し、アセットの寿命に合わせて解放する。アセットはホストも `shared_ptr` で保持しうるため、レンダラは `weak_ptr` で保持して描画時に失効を検知して解放する（`shared_ptr` を持って延命しない）。焼き込み済み頂点は不変なので再アップロードは行わない（IMMUTABLE で作成できる）。
- シェーダー（`skinning_vs.hlsl` の通常 / OUTLINE、`basic_ps.hlsl` の通常 / TOON、`outline_ps.hlsl`、`shadow_vs.hlsl`、`floor_vs.hlsl`、`floor_ps.hlsl`）と `toon_ramp.bmp` の読み込み方式は現状維持とする。
- 4面図（`SaveOrthographicViews`）はアプリ側に残し、`AppRenderer` を使う形にする（バインドポーズ・正射影・影なし・1024×1024 PNG は現行どおり）。

### Scenario 設計

- シナリオは JSON で表現する。用語は actor（モデル定義＋初期配置）と cue（時刻付きアクション）。

```json
{
  "actors": [
    { "id": "pc1", "kind": "pc", "type": 0,
      "race": "1-12-34", "face": "1-12-35", "head": "1-12-36", "body": "1-12-37",
      "hands": "1-12-38", "legs": "1-12-39", "feet": "1-12-40",
      "weaponR": "1-12-41", "weaponL": "0-0-0", "weaponRanged": "0-0-0",
      "transform": { "pos": [0, 0, 0], "rotY": 0 } },
    { "id": "npc1", "kind": "npc", "body": "1-20-5",
      "transform": { "pos": [2, 0, 0], "rotY": 180 } }
  ],
  "cues": [
    { "time": 0.0, "actor": "pc1", "action": "play", "motion": "idl", "loop": true },
    { "time": 0.5, "actor": "pc1", "action": "play", "set": "battle", "motion": "atk" },
    { "time": 1.5, "actor": "pc1", "action": "moveTo", "to": [1, 0, 2], "duration": 1.0 },
    { "time": 2.0, "actor": "npc1", "action": "face", "target": "pc1" },
    { "time": 3.0, "actor": "pc1", "action": "event", "name": "wave" }
  ]
}
```

- 上の Dno 値・モーション名は表記の例であり、実在するデータではない。
- actor の装備値（`race` 〜 `weaponRanged`、NPC の `body`）は `List/*.lst` の先頭列と同じ `"ROM-dir-file"` 表記の文字列（`ParseDno` で `Dno` に変換）。`"0-0-0"` は未装備。`type` は種族番号 0-7 の整数。
- `set` は `default` / `battle` / `emote` / `ws`（省略時 `default`）。
- cue は `time`（秒、0 以上）の昇順で評価する。同時刻の cue はファイル順とする。

| action | 追加フィールド | 内容 |
|---|---|---|
| `play` | `motion`, `set`（既定 default）, `loop`（既定 false）, `speed`（既定 1.0） | モーション再生を開始する |
| `stop` | — | 現在のモーションを停止し、現在ポーズを保持する |
| `moveTo` | `to` [x,y,z], `duration`（秒）, `easing`（`linear` / `smooth`、既定 linear） | 現在位置から補間移動する |
| `rotateTo` | `rotY`（度）, `duration`（秒）, `easing`（既定 linear） | 現在の rotY から補間回転する |
| `setTransform` | `pos`, `rotY`, `scale`（いずれも省略可。省略した項目は変更しない） | 即時設定する |
| `face` | `target`（actor id） | target の現在位置の方向へ rotY を向ける |
| `visible` | `visible`（真偽値） | 表示/非表示を切り替える |
| `event` | `name` | ホストへイベント通知する（`actor` 省略可） |

- 同一 actor で `moveTo` / `rotateTo` が時間的に重なった場合は、後から始まる cue がその開始時刻で前の補間を打ち切り、その時点の補間値を始点として引き継ぐ。`setTransform` も同様に進行中の補間を打ち切る。
- `ScenarioRunner`:
  - `LoadFile` / `SaveFile` / `Reload` / `Reset` / `Seek` / `Play` / `Pause` / `SetSpeed` / `Update` を提供する。
  - `LoadFile` は自身が以前に生成したインスタンスを破棄し、`actors` に従って `Scene` にインスタンスを生成・初期配置する（ホストが独自に追加したインスタンスには触れない）。
  - actor → `ModelAsset` の解決は既定で `ModelAsset::LoadPC` / `LoadNPC`（`EngineConfig` 使用）を使い、`AssetResolver` で差し替え可能とする。
  - `Update(dt)` はシナリオ時刻の前進・cue の適用・`Scene::Update(dt)` の呼び出し（再生の前進とボーン行列の更新）までを一括で行う。ホストは `runner.Update(dt)` の後に自分の描画処理で `Scene` を描く。シナリオを使わない場合のみ、ホストが `scene.Update(dt)` を直接呼ぶ（併用しない）。`SetSpeed` はシナリオ時刻の進み方を変え、モーションの再生にも同じ倍率がかかる。`Pause` 中は `Update(dt)` を呼んでもシナリオ時刻・モーション時刻とも進めない（`Play` で再開）。
  - `Seek(t)` は先頭からキューを再適用して決定的に状態を復元し、ボーン行列の再評価まで行う。`moveTo` / `rotateTo` は時刻から補間値を解析的に算出し、`play` のモーション時刻は `(t - cue.time) × cue.speed`（loop 時はデュレーションで剰余、非 loop 時は末尾でクランプ）とする。`stop` 後は停止時点のモーション時刻を保持する。
  - `event` は再生の前進時にのみ発火し、`Seek` では発火しない。
  - シナリオ編集は JSON を直接編集して `Reload` → `Seek` で反映する。プログラムから編集する場合は `GetScenario()` で cues/actors を変更後、`Reset` → `Seek` で再適用する。
- JSON 入出力はモジュール内の最小実装（オブジェクト・配列・文字列・数値・真偽値）を持ち、外部依存を追加しない。

### Export 設計

- `EwhM_Export` は `ExportFbx` / `ExportMqo` / `ExportX` を提供する（すべて `Result` を返し、`MessageBox` を使わない）。FBX のアニメーション有無・ASCII/バイナリは `FbxExportOptions` で指定する（現行の確認ダイアログはアプリ側の責務）。
- アニメーション出力（FBX の `withAnimation`、X のアニメーションセット）は、指定された `MotionSet` のモーションライブラリ（基本モーション＋その種類の追加分）に含まれる全モーションを、現行と同じく先頭 3 文字の名前ごとにまとめて出力する（SaveFile.cpp:1312-1354, 1454-1493）。`MotionSet` は事前に `ModelAsset::EnsureMotionSet` で読み込んでおく必要があり、未読込の場合は失敗を返す。MQO 出力は現行どおりアニメーションを含まない。
- テクスチャ PNG は GPU からの読み戻しをやめ、Core の CPU テクスチャデータから作る（BC1 / BC2 は DirectXTex の `Decompress` で RGBA8 に展開してから `SaveToWICFile`）。描画環境を必要としない。
- FBX SDK への依存はこのモジュールのみに置く。
- 4面図 PNG は描画を使うため Export には含めず、アプリ側に残す。

### アプリ（ModelTest）

- 既存 UI（ダイアログ・メニュー・INI/レジストリによる FFXI パス探索・ファイルダイアログ・`.lst` によるコンボボックス構築）と DX11 レンダラ・4面図はアプリ側に残す。
- モデルの読込・再生・FBX/MQO/X 保存は公開 API 経由へ書き換え、描画は `AppRenderer` が `ewhm::Scene` から行う。アプリが `EngineConfig`、`Scene`、`AppRenderer`、描画オプション、選択中の `ModelInstance` を保持する。SAVE FBX / X では選択中のモーション種類（ラジオボタン）を `FbxExportOptions::motionSet` / `ExportX` の引数に渡す。
- 装備のコンボボックスは選択行の先頭列を `ParseDno` して `PcLoadout` を組み立てる。装備変更時は `ModelAsset::LoadPC` → `Scene::ReplaceAsset`、モーション種類のラジオボタンは `PlayOptions.set` に対応させ、モーション一覧は `GetMotionNames(set)` から作る。
- 既存機能（PC/NPC 切替、装備・モーション種類・モーション選択、再生・シーク、toon2/toon/両面切替、SAVE MQO/X/FBX・4面図保存、リサイズ・F11 全画面）を維持する。
- パス解決（`.ini` / レジストリ）はアプリ側で行い、`EngineConfig`（`ffxiDir` / `listPath` / 置換先）に詰めて渡す。

### ファイル対応表

| 現状ファイル | 移行先 |
|---|---|
| `Model.h` | Core（データ型・内部クラス。FBX 宣言部は Export へ分離） |
| `Model.cpp` / `Model_Mesh.cpp` / `Model_Anim.cpp` / `Model_Common.cpp` | Core（GPU・UI・グローバル依存と描画処理を除去） |
| `WinMain.cpp` の `GetFileNameFromDno` / `ConvertStr2Dno*` | Core（`EngineConfig` 引数化・`.lst` 解析で UI 非依存に。`ParseDno` / `FormatDno` に統合） |
| `DxMath.h` | Core |
| `Dx.h` / `Dx.cpp` / `Render.h` / `Render.cpp` | App `src/app/render/`（`AppRenderer` へ再編、`Model.cpp` の描画処理もここへ。4面図を含む） |
| `SaveFile.cpp` | Export（FBX/MQO/X 出力、`MessageBox` 除去、テクスチャ PNG を CPU データから生成） |
| `WinMain.cpp`（上記以外）/ `WinMain.h` / `resource.*` / `app.manifest` | App（公開 API へ書き換え） |
| `*.hlsl` / `toon_ramp.bmp` | App `src/app/shaders/` |
| （新規） | `include/ewhm/`、`src/scenario/`、`samples/` |

## 移行フェーズ

各フェーズ完了時点でソリューション全体がビルドでき、既存 `ModelTest` アプリを起動して全機能が動作すること（検証節のチェックリスト）。フェーズ 1 は単一プロジェクトのまま行い、以降で段階的にライブラリへ切り出す。

1. **下準備（単一プロジェクトのまま）** — `LanguageStandard` を C++17 に設定し、`d3dx11.h` / `d3dx11.lib` / DirectX SDK (June 2010) の参照を除去する。`CMotionElement` の `static` 行列を出力引数化、`GetScreenPosition` を削除する。`GetFileNameFromDno` を `EngineConfig` 相当の設定構造体を受け取る UI 非依存の実装（`.lst` 解析によるオリジナルパーツ解決、`convert_path` の修正を含む）にし、`g_mPCMotion` を引数化する。`CMaterial` に CPU テクスチャデータを持たせ、SaveFile のテクスチャ PNG をそこから生成する。FBX 出力を `CModel` のメンバーから SaveFile 側のエクスポータークラスへ移し、`Model.h` から `<fbxsdk.h>` を外す。
2. **Core 切り出し・アプリ描画の載せ替え** — `EwhM_Core.vcxproj` を新設し、`Model*` / `DxMath.h` を移す。Core から GPU メンバー・描画処理・グローバルを除去し、`EngineConfig` / `ModelAsset`（描画用データのビューを含む）/ `ModelInstance` / `AnimationPlayer` / `Scene` を用意する。`Dx.cpp` / `Render.cpp` と `CModel::Rendering` / `ShadowRendering` を `src/app/render/` の `AppRenderer` に再編し、Core の公開 API から描画する形にする（複数インスタンス描画・合成 AABB でのシャドウフィットを含む）。アプリのモデル読込・描画・再生を新 API へ載せ替える（UI 部分は旧構造のままでよい）。
3. **Export** — `EwhM_Export.vcxproj` を新設し、FBX/MQO/X 出力・テクスチャ PNG を移動して `MessageBox` 依存を除去する。アプリの SAVE MQO/X/FBX を Export API へ載せ替える（4面図はアプリに残す）。
4. **Scenario・検証サンプル** — `EwhM_Scenario.vcxproj` を新設し、JSON 入出力と `ScenarioRunner` を実装する。`samples/` に別 C++ アプリ相当の最小ホスト（`src/app/render/` を取り込み、複数モデルの同時表示＋シナリオ再生）を追加して検証する。
5. **ModelTest の仕上げ** — アプリに残るグローバルと旧 API 呼び出しを除去し、ディレクトリ構成（`src/app/` 等）を最終形にそろえる。

## スコープ外

- 描画のライブラリ化（DX11 レンダラは ModelTest 内の参照実装とし、公開 API にしない）
- モーションブレンド／クロスフェード（v1 はハード切替）
- シナリオ編集用の専用 GUI エディタ（JSON の手編集＋`Reload` で代替）
- DLL 化・C API（静的 lib と公開ヘッダの境界を先に固める）
- 新規の描画機能（レンダラは既存の見た目・機能を維持）
- シェーダー・`toon_ramp.bmp` の埋め込み（読み込み方式は現状維持）
- 複数スレッドからの同時利用
- 第三者配布に向けたライセンス変更

## 前提・制約

- ツールセット: MSVC v143、C++17（現状は `LanguageStandard` 未指定で C++14 のため、フェーズ 1 で全構成に `stdcpp17` を設定する）。対象は x64（Debug/Release）。Win32 構成は既存を維持するが、動作確認は x64 を対象とする。
- 依存: Windows SDK 10、DirectX 11（Windows SDK 同梱分のみ。ModelTest のみ）、DirectXTex（NuGet、Export と ModelTest の4面図）、FBX SDK 2020.2.1（Export のみ。現状 Release|Win32 だけ 2020.2 のパスを参照しているので統一する）、標準ライブラリ。DirectX SDK (June 2010) には依存しない。
- 現行 `LICENSE` は商用利用・再配布を禁止している。自分の別プロジェクトからの利用は範囲内だが、第三者へ配布する場合は見直しが必要。

## 検証

- テストフレームワークは導入しない。
- 各フェーズ完了時に `msbuild` でソリューション全体（x64 Debug/Release）をビルドでき、既存アプリを実際に起動して次のチェックリストを確認する。diff レビューだけで完了扱いにしない。
- 既存アプリのチェックリスト: 起動 → PC/NPC モデル表示 → 装備変更 → モーション種類切替・モーション選択 → 再生・シーク → toon/toon2/両面切替 → SAVE MQO/X/FBX（テクスチャ PNG 含む）・4面図保存 → リサイズ/F11 が従来どおり動作すること。
- 検証サンプル（`samples/`、フェーズ 4 以降）: 複数モデルの同時表示と影、シナリオ JSON の編集 → `Reload` → `Seek` で挙動が変わること。
- 目視確認により、既存の見た目（トゥーン・輪郭線・シャドウ・ライト方向・再生速度）に退行がないことを確認する。
