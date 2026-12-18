# EwhM ライブラリ化（全面再設計）設計

## 目的

EwhM（ModelTest）の機能を再利用可能な C++ ライブラリ群に再構成し、別の C++ アプリケーションから利用できるようにする。想定する利用方法は次のとおり。

- ホストアプリが複数の FFXI モデル（PC / NPC）を同時に読み込み・表示する
- シナリオ（編集可能なデータ）に沿って各モデルを動作させる
- 描画には既存アプリの DX11 レンダラ（トゥーン・輪郭線・シャドウマップ等）を利用する
- 既存の ModelTest アプリはライブラリの上に載る薄い UI シェルへ書き換える

## 背景（現状のコードで確認した結合）

現状は単一の Win32 実行ファイル（`ModelTest.exe`）にすべてがフラットに同居しており、ライブラリ化には次の結合を解く必要がある。

| 結合 | 現状 |
|---|---|
| グローバル変数の共有 | `g_meshPath` / `g_texPath` / `pPC` / `pNPC` / `g_mPCFlag` / `g_mDispToon` / `g_mLight` / `g_mView` などが複数ファイルから `extern` 参照され、`WinMain.cpp` が実質の所有者になっている（Model.cpp:33-67、Render.cpp:37-65 など） |
| モデルと GPU の混在 | `CMesh` が `ID3D11Buffer`（VB1/VB2/IB）、`CMaterial` が `ID3D11ShaderResourceView`、`CData` が `ID3D11InputLayout` / `ID3D11VertexShader` を保持（Model.h:255, 287-289, 445-447）。`CMesh::LoadMesh` が `CreateVB/IB` を呼び（Model_Mesh.cpp:847-851）、`CData::LoadTextureFromFile` が DAT のマテリアル解析と同時に D3D11 テクスチャを生成する（Model_Common.cpp:493-581） |
| 単一モデル描画前提 | `GetActiveModel()` が常に 1 体を返し（Render.cpp:81-82）、シャドウライト視錐台もアクティブ 1 体の AABB にフィットしている（Render.cpp:139-173） |
| UI との混在 | `InitRender` がダイアログのコンボボックス文字列を取得（Render.cpp:258）。`Dx.cpp` / `Render.cpp` / `SaveFile.cpp` が `MessageBox` を直接呼ぶ。`InitD3D` が `GetWindow()` / `GetScreenWidth()` で HWND 付きスワップチェーンを作る（Dx.cpp:85-153） |
| 実行時ファイル依存 | シェーダーをカレントディレクトリから `D3DCompileFromFile`（Dx.cpp:256 など）、`toon_ramp.bmp`、`List/*.lst`、`.ini` も相対パス前提 |
| ヘッダの外部依存 | `Model.h` が `<fbxsdk.h>` を include しており（Model.h:7）、モデルデータ利用側にも FBX SDK ヘッダが必要 |
| 複数モデルで不安全な実装 | `CMotionElement::GetMotionMatrix` 等が関数内 `static D3DXMATRIX` を返す（Model_Anim.cpp:728-781 など） |
| 時刻単位の混在 | キー時刻は `1.f/Times*100*i` の内部単位（Model_Anim.cpp:340）で、アプリ側は `g_mMotionSpeed` を掛けて加算する（Render.cpp:148-159） |

## 方針

### モジュール構成

| モジュール | 種別 | 役割 | 依存 |
|---|---|---|---|
| `EwhM_Core` | 静的 lib | モデルデータ、DAT 読込、ボーン/アニメーション評価、数学、設定 | Windows SDK、DirectXMath のみ（GPU・UI・FBX 非依存） |
| `EwhM_Render` | 静的 lib | DX11 デバイス抽象、シェーダー、シーン描画、シャドウ、トゥーン/輪郭、床 | Core、d3d11 |
| `EwhM_Scenario` | 静的 lib | シナリオデータ、JSON 読み書き、タイムライン実行 | Core |
| `EwhM_Export` | 静的 lib | FBX / MQO / X 出力、4面図 PNG | Core、Render、FBX SDK、DirectXTex |
| `ModelTest` | exe | 既存 Win32 UI の薄いシェル | 上記すべて |

- 公開ヘッダは `include/ewhm/` に集約する。
- 公開 API は内部クラス（`CModel` など）を露出させない（Pimpl / 不透明ハンドル）。
- まず静的 lib とし、後から DLL 化しても公開ヘッダの境界を変えずに済む形にする。
- FBX SDK / DirectXTex は `EwhM_Export` に閉じ込め、エクスポート不要なホストはリンク不要とする。

### ディレクトリ構成

```
include/ewhm/   公開ヘッダ
src/core/       モデルデータ・ローダ・アニメーション評価・数学・設定
src/render/     DX11 レンダラ
src/scenario/   シナリオデータ・JSON・ランナー
src/export/     FBX/MQO/X エクスポート・4面図 PNG
src/app/        既存 UI（WinMain、resource.*）
shaders/        HLSL（ビルド時コンパイルして埋め込み）
samples/        検証用の最小ホストアプリ
```

ファイル移動はビルドを壊さないよう移行フェーズの中で段階的に行う。

### 公開 API

```cpp
namespace ewhm {

// ---- 共通 ----
enum class LogLevel { Info, Warning, Error };
using LogCallback = std::function<void(LogLevel, const char*)>;

struct EngineConfig {
    std::string meshPath;   // FFXI DAT のルート
    std::string texPath;    // テクスチャのルート
    std::string listPath;   // List/*.lst のルート
    LogCallback onLog;
};

struct Result {
    bool ok = true;
    std::string message;
};

// ---- Core ----
struct Transform {
    D3DXVECTOR3 pos{ 0.f, 0.f, 0.f };
    float rotY = 0.f;       // 度
    float scale = 1.f;
};

// スキニング用ボーン行列（最大 128 ボーン）
using BoneMatrices = std::array<D3DXMATRIX, 128>;

struct PcLoadout {
    int race = 0, type = 0, face = 0, head = 0, body = 0;
    int hands = 0, legs = 0, feet = 0;
    int weaponR = 0, weaponL = 0, weaponRanged = 0;
};

struct NpcDef {
    int body = 0;
};

class ModelAsset {
public:
    static std::shared_ptr<ModelAsset> LoadPC( const EngineConfig&, const PcLoadout&, Result* );
    static std::shared_ptr<ModelAsset> LoadNPC( const EngineConfig&, const NpcDef&, Result* );
    std::vector<std::string> GetMotionNames() const;
};

struct PlayOptions {
    bool  loop  = false;
    float speed = 1.0f;
};

class AnimationPlayer {
public:
    bool Play( std::string_view motionName, const PlayOptions& = {} );  // モーションが無い場合は false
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
    void SetVisible( bool visible );
    // スキニング用ボーン行列（GPU へ渡す最終行列）
    const BoneMatrices& GetBoneMatrices() const;
};

struct Camera {
    D3DXVECTOR3 eye, at, up;
    float fovY = 45.f, nearZ = 0.1f, farZ = 400.f;
};

struct Light {
    D3DXVECTOR3 direction;              // 正規化済み、光源へ向かう方向
    float diffuse[4], ambient[4], specular[4];
};

class Scene {
public:
    Camera camera;
    Light  light;
    ModelInstance& AddInstance( std::shared_ptr<ModelAsset>, const Transform& );
    void RemoveInstance( ModelInstance& );
    void Update( double dt );            // 再生を進めボーン行列を更新（シナリオ未使用時にホストが呼ぶ）
    const std::vector<ModelInstance*>& GetInstances() const;
};

// ---- Render ----
struct RenderOptions {
    bool toon           = true;   // トゥーンシェーディング
    bool outline        = true;   // toon2（輪郭線）
    bool doubleSided    = false;  // 両面表示
    bool shadows        = true;   // シャドウマップ
    bool floorShadow    = true;   // 床シャドウキャッチャー
    int  msaaSampleCount = 4;
};

class Renderer {
public:
    static std::unique_ptr<Renderer> CreateForWindow( HWND, int width, int height, Result* );
    static std::unique_ptr<Renderer> CreateWithDevice( ID3D11Device*, ID3D11DeviceContext*, Result* );
    bool Resize( int width, int height );
    bool RenderScene( Scene&, const RenderOptions& );
    bool RenderSceneTo( Scene&, ID3D11RenderTargetView*, ID3D11DepthStencilView*,
                        int width, int height, const RenderOptions& );
    void Present();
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
    double     time = 0.0;   // 秒
    std::string actor;
    std::string action;
    // action ごとに使用するフィールドが異なる（Scenario 設計の表を参照。JSON の moveTo.to は pos に対応）
    std::string motion, easing, target, eventName;
    bool        loop = false, visible = true;
    float       speed = 1.0f;
    double      duration = 0.0;
    float       rotY = 0.f;
    D3DXVECTOR3 pos{ 0.f, 0.f, 0.f };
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

} // namespace ewhm
```

- 座標系・数学型は既存アプリと同一（左手系・Y 上、`DxMath.h` の D3DX 互換型）。
- 失敗は `Result` と `EngineConfig::onLog` で通知し、ライブラリ内では `MessageBox` 等の UI を出さない。

### Core 設計

- 既存クラス（`CModel`, `CPC`, `CNPC`, `CMesh`, `CMaterial`, `CStream`, `CBone`, `CMotionFrame`, `CMotionElement`, `CData`, `CList`）を `EwhM_Core` 内部に移し、公開 API の裏で再利用する。
- GPU 関連の除去:
  - `CMesh` の `m_lpVB1` / `m_lpVB2` / `m_lpIB`、`CMaterial` の `m_pTexture`（SRV）、`CData` の `m_pInputLayout` / `m_pVertexShader` を Core から削除する。
  - `CMesh::LoadMesh` は CPU 頂点・インデックスデータの読み込みまでとする。
  - `CData::LoadTextureFromFile` は「DAT からマテリアル名・サイズ・画素データを取り出す解析」と、フォーマット判別・テクスチャ生成に分離する（GPU テクスチャ生成は Render へ）。
  - `CModel::Rendering` / `ShadowRendering` は Render へ移す。
  - `CModel::ConvertMesh` は CPU 頂点変換＋`SmoothNormals` のみとし、ボーン行列変更後に生成された頂点を Render が再アップロードできるよう、ダーティフラグ（バージョン番号）を持つ。
- アニメーション:
  - `CMotionElement` の関数内 `static` 行列返却を出力引数に変更する。
  - `CModel::DynamicTransform` はインスタンスメンバーのみを参照しておりそのまま利用する。
  - 外面は `AnimationPlayer` が秒単位で扱い、内部キー時刻の単位と再生速度の換算を内包する。`g_mMotionSpeed` の役割は `PlayOptions.speed` が担う。
  - v1 は単一モーションの再生・ループ・シークのみとする（ブレンドなし）。
  - `ModelAsset` はボーン・メッシュ・マテリアル・モーションライブラリを保持し、複数 `ModelInstance` で共有できる。
  - `ModelInstance` はトランスフォーム・`AnimationPlayer`・表示状態・ボーン行列を保持する。
- FBX 分離:
  - `Model.h` から `<fbxsdk.h>` を外す。
  - `saveFBX` 系・`outputFBX*` 系メソッドは `EwhM_Export` のエクスポーターへ移し、Core 側には読み取りアクセサを用意する。
- 設定・グローバル:
  - パス類は `EngineConfig` 経由にする。
  - モーション番号テーブル（Model_Common.cpp:59 付近）は Core 内の定数表として保持する。
  - `g_mPCFlag` はアセット/インスタンスの種別プロパティ（PC/NPC と DispLevel の扱い）へ移す。
  - `g_meshPath` 等の `extern` グローバルはすべて除去する。
  - `CData::GetScreenPosition` が参照するビュー/プロジェクション行列は引数（`Camera`）で受け取る。

### Render 設計

- `Renderer` が以下を所有する: D3D11 デバイス・コンテキスト、スワップチェーン（`CreateForWindow` 時）、RTV/DSV、シェーダー、トゥーンランプ、サンプラー、ラスタライザステート、シャドウマップ、定数バッファ、床シャドウキャッチャー。
- `CreateWithDevice` はホストのデバイスを借用し、スワップチェーンを作らない。`RenderSceneTo` はホスト指定の RTV/DSV/サイズへ描画する（ホストのビューポートへの埋め込み・オフスクリーン描画用）。
- シーン描画手順:
  1. 可視インスタンスのボーン最終行列にインスタンスのトランスフォームを合成してスキニング行列を確定する
  2. 可視インスタンスすべてを包含する AABB からライト視錐台を算出し、シャドウパスで全インスタンスを描画する
  3. メインパスで全インスタンスを描画する（トゥーン/Phong、輪郭線、両面）
  4. `floorShadow` 有効時は床シャドウキャッチャーを描画する
- GPU リソースキャッシュ: `ModelAsset` / メッシュ単位で VB1/VB2/IB とテクスチャ SRV を遅延生成する。Core 側のダーティフラグを検知して再アップロードする。
- シェーダーはビルド時に fxc でコンパイルし、バイトコード配列としてライブラリへ埋め込む（`skinning_vs.hlsl`、`basic_ps.hlsl`（通常/TOON）、`outline_ps.hlsl`、`shadow_vs.hlsl`、`floor_vs.hlsl`、`floor_ps.hlsl`）。`toon_ramp.bmp` も埋め込み、実行時カレントディレクトリ依存をなくす。
- 既存の `GetDevice()` 等のグローバル関数は廃止し、`Renderer` 内（または注入されたデバイス）を参照する。

### Scenario 設計

- シナリオは JSON で表現する。用語は actor（モデル定義＋初期配置）と cue（時刻付きアクション）。

```json
{
  "actors": [
    { "id": "pc1", "kind": "pc",
      "race": 0, "type": 0, "face": 0, "head": 0, "body": 0,
      "hands": 0, "legs": 0, "feet": 0,
      "weaponR": 0, "weaponL": 0, "weaponRanged": 0,
      "transform": { "pos": [0, 0, 0], "rotY": 0 } },
    { "id": "npc1", "kind": "npc", "body": 0,
      "transform": { "pos": [2, 0, 0], "rotY": 180 } }
  ],
  "cues": [
    { "time": 0.0, "actor": "pc1", "action": "play", "motion": "wai", "loop": true },
    { "time": 1.5, "actor": "pc1", "action": "moveTo", "to": [1, 0, 2], "duration": 1.0 },
    { "time": 2.0, "actor": "npc1", "action": "face", "target": "pc1" },
    { "time": 3.0, "actor": "pc1", "action": "event", "name": "wave" }
  ]
}
```

- actor の数値項目は既存 `CPC` / `CNPC` のセッターに対応する整数値（装備リスト上のインデックス等）。
- cue は `time`（秒、0 以上）の昇順で評価する。同時刻の cue はファイル順とする。

| action | 追加フィールド | 内容 |
|---|---|---|
| `play` | `motion`, `loop`（既定 false）, `speed`（既定 1.0） | モーション再生を開始する |
| `stop` | — | 現在のモーションを停止し、現在ポーズを保持する |
| `moveTo` | `to` [x,y,z], `duration`（秒）, `easing`（`linear` / `smooth`） | 現在位置から補間移動する |
| `rotateTo` | `rotY`（度）, `duration`（秒）, `easing` | 現在の rotY から補間回転する |
| `setTransform` | `pos`, `rotY`, `scale`（省略可） | 即時設定する |
| `face` | `target`（actor id） | target の現在位置の方向へ rotY を向ける |
| `visible` | `visible`（真偽値） | 表示/非表示を切り替える |
| `event` | `name` | ホストへイベント通知する（`actor` 省略可） |

- `ScenarioRunner`:
  - `LoadFile` / `SaveFile` / `Reload` / `Reset` / `Seek` / `Play` / `Pause` / `SetSpeed` / `Update` を提供する。
  - `LoadFile` は既存アクターのインスタンスを破棄し、`actors` に従って `Scene` にインスタンスを生成・初期配置する。
  - actor id → `ModelAsset` の解決は既定で `ModelLoader`（`EngineConfig` 使用）を使い、`AssetResolver` で差し替え可能とする。
  - `Update(dt)` はシナリオ時刻の前進・cue の適用・`Scene::Update(dt)` の呼び出し（再生の前進とボーン行列の更新）までを一括で行う。ホストは `runner.Update(dt)` → `renderer.RenderScene(scene, ...)` の順で呼ぶ。シナリオを使わない場合のみ、ホストが `scene.Update(dt)` を直接呼ぶ（併用しない）。
  - `Seek(t)` は先頭からキューを再適用して決定的に状態を復元し、ボーン行列の再評価まで行う。`moveTo` / `rotateTo` は時刻から補間値を解析的に算出し、`play` のモーション時刻は `t - cue.time`（loop 時はデュレーションで剰余、非 loop 時は末尾でクランプ）とする。
  - `event` は再生の前進時にのみ発火し、`Seek` では発火しない。
  - シナリオ編集は JSON を直接編集して `Reload` → `Seek` で反映する。プログラムから編集する場合は `GetScenario()` で cues/actors を変更後、`Reset` → `Seek` で再適用する。
- JSON 入出力はモジュール内の最小実装（オブジェクト・配列・文字列・数値・真偽値）を持ち、外部依存を追加しない。

### Export 設計

- `EwhM_Export` は以下を提供する（すべて `Result` を返し、`MessageBox` を使わない）。
  - `ExportFbx(asset, path, options)` — アニメーション有無・ASCII/バイナリは `options` で指定する（現行の確認ダイアログはアプリ側の責務）
  - `ExportMqo(asset, path)`
  - `ExportX(asset, path)`
  - `SaveOrthographicViews(Renderer&, Scene&, outDir, size)` — 正面・背面・左側面・右側面の 1024×1024 PNG。バインドポーズ・正射影・影なし（現行 `SaveOrthographicViews` の処理を流用）
- FBX SDK への依存はこのモジュールのみに置く。

### アプリ（ModelTest）

- 既存 UI（ダイアログ・メニュー・INI/レジストリによる FFXI パス探索・ファイルダイアログ）はアプリ側に残す。
- モデルの読込・描画・再生・保存は公開 API 経由へ書き換える。アプリが `EngineConfig`、`Scene`、`Renderer`、`RenderOptions`、選択中の `ModelInstance` を保持する。
- 既存機能（PC/NPC 切替、装備・モーション選択、再生・シーク、toon2/toon/両面切替、SAVE MQO/X/FBX・4面図保存、リサイズ・F11 全画面）を維持する。
- パス解決（`.ini` / レジストリ）はアプリ側で行い、`EngineConfig` に詰めて渡す。

### ファイル対応表

| 現状ファイル | 移行先 |
|---|---|
| `Model.h` | Core（データ型・内部クラス。FBX 宣言部は Export へ分離） |
| `Model.cpp` / `Model_Mesh.cpp` / `Model_Anim.cpp` / `Model_Common.cpp` | Core（GPU・UI・グローバル依存を除去） |
| `DxMath.h` | Core |
| `Dx.h` / `Dx.cpp` | Render（`Renderer` クラスへ再編） |
| `Render.h` / `Render.cpp` | Render（Scene/Camera/Light 描画へ再編）、4面図部分は Export へ |
| `SaveFile.cpp` | Export（FBX/MQO/X 出力、`MessageBox` 除去） |
| `WinMain.cpp` / `WinMain.h` / `resource.*` / `app.manifest` | App（公開 API へ書き換え） |
| `*.hlsl` / `toon_ramp.bmp` | `shaders/`（ビルド時に埋め込み） |
| （新規） | `include/ewhm/`、`src/scenario/`、`samples/` |

## 移行フェーズ

各フェーズ完了時点で該当ライブラリがビルドできること。既存 `ModelTest` アプリはフェーズ 5 で公開 API へ載せ替えた時点でビルドでき、全機能が動作していること。

1. **Core 切り出し** — `EwhM_Core.vcxproj` を新設し、`Model*` / `DxMath.h` を移動。グローバル・GPU・FBX 依存を除去し、公開 API（`EngineConfig` / `ModelAsset` / `ModelInstance` / `AnimationPlayer`）を用意する。
2. **Renderer 切り出し** — `EwhM_Render.vcxproj` を新設し、`Dx.cpp` / `Render.cpp` を `Renderer` / `Scene` に再編。複数インスタンス描画、全モデル AABB でのシャドウフィット、シェーダー埋め込み、`CreateWithDevice` / `RenderSceneTo` に対応する。
3. **Scenario** — `EwhM_Scenario.vcxproj` を新設し、JSON 入出力と `ScenarioRunner` を実装する。
4. **Export** — `EwhM_Export.vcxproj` を新設し、FBX/MQO/X 出力・4面図 PNG を移動して `MessageBox` 依存を除去する。
5. **ModelTest 載せ替え・検証サンプル** — 既存アプリを新 API へ書き換える。`samples/` に別 C++ アプリ相当の最小ホスト（複数モデルの同時表示＋シナリオ再生）を追加して検証する。

## スコープ外

- モーションブレンド／クロスフェード（v1 はハード切替）
- シナリオ編集用の専用 GUI エディタ（JSON の手編集＋`Reload` で代替）
- DLL 化・C API（静的 lib と公開ヘッダの境界を先に固める）
- 新規の描画機能（レンダラは既存の見た目・機能を維持）
- 第三者配布に向けたライセンス変更

## 前提・制約

- ツールセット: MSVC v143、C++17。対象は x64（Debug/Release）。Win32 構成は既存を維持するが、動作確認は x64 を対象とする。
- 依存: Windows SDK 10、DirectX 11、DirectXTex（NuGet、Render/Export 用）、FBX SDK 2020.2（Export のみ）、標準ライブラリ。
- 現行 `LICENSE` は商用利用・再配布を禁止している。自分の別プロジェクトからの利用は範囲内だが、第三者へ配布する場合は見直しが必要。

## 検証

- テストフレームワークは導入しない。
- 各フェーズで `msbuild` により該当ライブラリをビルドできること。フェーズ 5 完了時点でソリューション全体がビルドできること。
- 既存アプリ: 起動 → モデル表示 → モーション再生・シーク → toon/toon2/両面切替 → SAVE MQO/X/FBX・4面図保存 → リサイズ/F11 が従来どおり動作すること。
- 検証サンプル（`samples/`）: 複数モデルの同時表示、シナリオ JSON の編集 → `Reload` → `Seek` で挙動が変わること、`CreateForWindow` と `CreateWithDevice`＋`RenderSceneTo` の両方で描画できること。
- 目視確認により、既存の見た目（トゥーン・輪郭線・シャドウ）に退行がないことを確認する。
