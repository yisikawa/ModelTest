#pragma once
#include <windows.h>
#include <cstddef>
#include "ewhm/ewhm.h"

// Dno から DAT ファイルのフルパスを解決する（UI 非依存）
// 戻り値: 解決できた場合 true
bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ewhm::EngineConfig& cfg );

// 旧 WinMain.cpp の _GetFileNameFromIDsub を Core へ移植したもの。
// ffxiDir 配下の VTABLE.DAT / FTABLE.DAT から ID に対応する値を引く。
// ffxiDir は末尾 '\\' 付きを前提とする（WinMain の ffxidir と同じ）。
DWORD GetFileNameFromIDsub( const char* ffxiDir, DWORD dwV, DWORD dwID );

// DAT パス中の "ROM" 以前を newBase に置き換える（空なら置換しない）
bool convert_path( char* path, size_t pathSize, const char* newBase );
