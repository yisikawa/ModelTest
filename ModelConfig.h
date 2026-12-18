#pragma once
#include <windows.h>
#include <cstddef>
#include <string>

// フェーズ1: グローバル設定（フェーズ2で ewhm::EngineConfig に置き換える）
struct ModelConfig {
    std::string ffxiDir;          // FFXI インストール先（末尾に '\\' を含む）
    std::string listDir;          // List フォルダ（例: <execDir>\List）
    std::string meshRedirectPath; // DAT パスの "ROM" 以前を差し替える置換先（空なら置換しない）
    std::string texRedirectPath;  // テクスチャ用の同上（空なら置換しない）
};

extern ModelConfig g_modelConfig;

// Dno から DAT ファイルのフルパスを解決する（UI 非依存）
// 戻り値: 解決できた場合 true
bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ModelConfig& cfg );

// DAT パス中の "ROM" 以前を newBase に置き換える（空なら置換しない）
bool convert_path( char* path, size_t pathSize, const char* newBase );
