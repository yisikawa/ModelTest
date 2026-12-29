#pragma once

// EwhM ライブラリの DLL エクスポートマクロ。
// 各 DLL プロジェクトのビルド時のみ EWHM_<MODULE>_EXPORTS を定義する。
// 利用側（ホストアプリ）は何も定義せずに include する（dllimport になる）。
#if defined(EWHM_CORE_EXPORTS)
#define EWHM_CORE_API __declspec(dllexport)
#define EWHM_CORE_INTERNAL_API __declspec(dllexport)
#else
#define EWHM_CORE_API __declspec(dllimport)
#define EWHM_CORE_INTERNAL_API __declspec(dllimport)
#endif

#if defined(EWHM_EXPORT_EXPORTS)
#define EWHM_EXPORT_API __declspec(dllexport)
#else
#define EWHM_EXPORT_API __declspec(dllimport)
#endif

#if defined(EWHM_SCENARIO_EXPORTS)
#define EWHM_SCENARIO_API __declspec(dllexport)
#else
#define EWHM_SCENARIO_API __declspec(dllimport)
#endif

#if defined(EWHM_EFFECT_EXPORTS)
#define EWHM_EFFECT_API __declspec(dllexport)
#else
#define EWHM_EFFECT_API __declspec(dllimport)
#endif
