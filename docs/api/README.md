# EwhM API リファレンス

EwhM ライブラリ(DLL)の公開 API リファレンスです。

| モジュール | DLL | 公開ヘッダ | リファレンス |
|---|---|---|---|
| Core | `EwhM_Core.dll` | `include/ewhm/ewhm.h`、`Export.h`、`DxMath.h` | [EwhM_Core.md](EwhM_Core.md) |
| Scenario | `EwhM_Scenario.dll` | `include/ewhm/ewhm.h`(`Scenario.h`) | [EwhM_Scenario.md](EwhM_Scenario.md) |
| Export | `EwhM_Export.dll` | `include/ewhm/ewhm.h` | [EwhM_Export.md](EwhM_Export.md) |
| Effect | `EwhM_Effect.dll` | `include/ewhm/Effect.h` | [EwhM_Effect.md](EwhM_Effect.md) |

## 共通の利用条件

- 出力先: DLL と import lib は `bin\<Platform>\<Configuration>\` に生成される(`EwhM_*.dll` / `EwhM_*.lib`)。
- リンク: 使用するモジュールの import lib をリンクし、DLL を exe と同じフォルダに配置する。
  - `EwhM_Scenario.dll` は `EwhM_Core.dll` に依存する(両方を配置する)。
  - `EwhM_Export.dll` は `EwhM_Core.dll` と `libfbxsdk.dll` に依存する(すべて配置する)。
  - `EwhM_Effect.dll` は他の EwhM DLL に依存しない(単体で配置する)。`include/ewhm/Effect.h` を取り込むホストは D3D11 デバイス・コンテキストを渡す。`ewhm.h` は `Effect.h` を取り込まない。
- ホストは同一の MSVC v143・C++17・`/MD`(Debug は `/MDd`)・同じ構成(Debug/Release、Win32/x64)でビルドする。DLL 境界を `std::string` / `std::vector` / `std::function` などの STL 型が越えるため、コンパイラ・CRT・構成が一致しないと正しく動作しない。
- `src/core/` 配下の内部ヘッダ(`Model.h` / `InternalAccess.h`)は公開 API ではなく、ホストからは include しない。
- ライブラリは単一スレッドからの呼び出しを前提とし、UI(`MessageBox` 等)を表示しない。失敗は `ewhm::Result` と `EngineConfig::onLog` で通知される。
- エクスポートマクロ(`include/ewhm/Export.h`): `EWHM_CORE_API` / `EWHM_CORE_INTERNAL_API` / `EWHM_EXPORT_API` / `EWHM_SCENARIO_API` / `EWHM_EFFECT_API`。利用側では何も定義せずにヘッダを include する(`dllimport` になる)。`EWHM_EFFECT_API` は `include/ewhm/Effect.h` の `EffectSystem` にのみ使用する。

## その他のドキュメント

- 使い方の流れ・描画手順: [docs/ewhm-library-usage.md](../ewhm-library-usage.md)
- 設計書: [2026-12-18-ewhm-library-redesign-design.md](../superpowers/specs/2026-12-18-ewhm-library-redesign-design.md)、[2026-12-21-ewhm-dll-migration-design.md](../superpowers/specs/2026-12-21-ewhm-dll-migration-design.md)、[2026-12-28-palladium-effect-integration-design.md](../superpowers/specs/2026-12-28-palladium-effect-integration-design.md)
