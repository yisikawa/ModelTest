#pragma once
#include <windows.h>
#include <cstddef>
#include "ewhm/ewhm.h"

// Dno から DAT ファイルのフルパスを解決する（UI 非依存）
// 戻り値: 解決できた場合 true
bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ewhm::EngineConfig& cfg );

// DAT パス中の "ROM" 以前を newBase に置き換える（空なら置換しない）
bool convert_path( char* path, size_t pathSize, const char* newBase );
