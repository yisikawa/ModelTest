#define _CRT_SECURE_NO_WARNINGS
#include "PathUtil.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

namespace {

static const char* kOriginRace[] = {
    "ヒューム♂","ヒューム♀",
    "エルヴァーン♂","エルヴァーン♀",
    "タルタル♂","タルタル♀",
    "ミスラ","ガルカ" };
static const char* kOriginParts[] = {
    "種族","顔","頭","胴","両手","両脚","両足",
    "右手武器","左手武器","遠隔武器" };

// .lst の 1 ファイルから "<prefix>ファイル名" の行を探し、カンマ以降を返す
bool FindPartsNameInList( const std::string& lstPath, const char* keyPrefix, std::string* outName )
{
    FILE* fd = fopen( lstPath.c_str(), "r" );
    if ( !fd ) return false;
    char line[512];
    bool found = false;
    const size_t prefixLen = strlen( keyPrefix );
    while ( fgets( line, sizeof(line), fd ) != nullptr ) {
        size_t len = strlen( line );
        while ( len > 0 && ( line[len-1] == '\n' || line[len-1] == '\r' ) ) line[--len] = '\0';
        if ( strncmp( line, keyPrefix, prefixLen ) != 0 ) continue;
        const char* comma = strchr( line, ',' );
        if ( !comma ) continue;
        ++comma;
        while ( *comma == ' ' ) ++comma;
        if ( *comma == '\0' ) continue;
        *outName = comma;
        found = true;
        break;
    }
    fclose( fd );
    return found;
}

// listDir 直下の *.lst をファイル名順に走査する
bool ScanDirForPartsName( const std::string& dir, const char* keyPrefix, std::string* outName )
{
    WIN32_FIND_DATAA wfd = {};
    HANDLE h = FindFirstFileA( (dir + "\\*.lst").c_str(), &wfd );
    if ( h == INVALID_HANDLE_VALUE ) return false;
    std::vector<std::string> files;
    do {
        if ( !(wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ) files.push_back( wfd.cFileName );
    } while ( FindNextFileA( h, &wfd ) );
    FindClose( h );
    std::sort( files.begin(), files.end() );
    for ( const std::string& name : files ) {
        if ( FindPartsNameInList( dir + "\\" + name, keyPrefix, outName ) ) return true;
    }
    return false;
}

} // namespace

bool GetFileNameFromDno( char* filename, size_t filenameSize, DWORD dno, const ewhm::EngineConfig& cfg )
{
    if ( !filename || filenameSize == 0 ) return false;
    filename[0] = '\0';
    const DWORD no = LOWORD( dno );
    const WORD  hi = HIWORD( dno );

    // ROM1〜ROM9
    if ( hi >= 1 && hi <= 9 ) {
        char rom[16];
        if ( hi == 1 ) strcpy( rom, "ROM" );
        else snprintf( rom, sizeof(rom), "ROM%u", (unsigned)hi );
        const int n = snprintf( filename, filenameSize, "%s%s\\%u\\%u.dat",
                                cfg.ffxiDir.c_str(), rom, (unsigned)(no / 0x80), (unsigned)(no % 0x80) );
        return n >= 0 && (size_t)n < filenameSize;
    }

    // オリジナルパーツ（上位ワード 254 以上）: listDir 配下の .lst から行を引く
    char key[64];
    std::string partsName;
    if ( hi == 254 ) {
        const int kn = snprintf( key, sizeof(key), "254-%u-%u,", (unsigned)(no / 0x80), (unsigned)(no % 0x80) );
        if ( kn < 0 || (size_t)kn >= sizeof(key) ) return false;
        if ( !ScanDirForPartsName( cfg.listDir, key, &partsName ) ) return false;
        const int n = snprintf( filename, filenameSize, "%s\\Original\\NPC\\%s", cfg.listDir.c_str(), partsName.c_str() );
        return n >= 0 && (size_t)n < filenameSize;
    }
    if ( hi >= 255 ) {
        const int raceIdx  = (int)hi - 255;
        const int partsIdx = (int)(no / 0x80);
        if ( raceIdx < 0 || raceIdx > 7 || partsIdx < 1 || partsIdx > 9 ) return false;
        const int kn = snprintf( key, sizeof(key), "%u-%u-%u,", (unsigned)hi, (unsigned)partsIdx, (unsigned)(no % 0x80) );
        if ( kn < 0 || (size_t)kn >= sizeof(key) ) return false;
        const std::string lst = cfg.listDir + "\\" + kOriginRace[raceIdx] + kOriginParts[partsIdx] + ".lst";
        if ( !FindPartsNameInList( lst, key, &partsName ) ) return false;
        const int n = snprintf( filename, filenameSize, "%s\\Original\\%s\\%s\\%s",
                                cfg.listDir.c_str(), kOriginRace[raceIdx], kOriginParts[partsIdx], partsName.c_str() );
        return n >= 0 && (size_t)n < filenameSize;
    }
    return false;
}

// 旧 WinMain.cpp の _GetFileNameFromIDsub をそのまま移植（ファイル名・レガシー分岐を含む）
DWORD GetFileNameFromIDsub( const char* ffxiDir, DWORD dwV, DWORD dwID )
{
    const std::string dir = ffxiDir ? ffxiDir : "";
    std::string fname;
    HANDLE hFile;
    DWORD dwRead;
    BYTE v;
    WORD f;

    if ( dwV != 1 && dwV != 2 ) return 0;
    // ROM2を調べる
    if ( dwV == 1 ) fname = dir + "VTABLE.DAT";
    else if ( dwV == 2 ) fname = dir + "ROM2\\VTABLE2.DAT";
    else if ( dwV == 3 ) fname = dir + "ROM3\\VTABLE2.DAT";
    else if ( dwV == 4 ) fname = dir + "ROM4\\VTABLE2.DAT";
    else if ( dwV == 5 ) fname = dir + "ROM5\\VTABLE2.DAT";
    else if ( dwV == 6 ) fname = dir + "ROM6\\VTABLE2.DAT";
    else if ( dwV == 7 ) fname = dir + "ROM7\\VTABLE2.DAT";
    else if ( dwV == 8 ) fname = dir + "ROM8\\VTABLE2.DAT";
    else fname = dir + "ROM9\\VTABLE2.DAT";
    hFile = CreateFileA( fname.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL );
    if ( hFile == INVALID_HANDLE_VALUE ) return 0;
    SetFilePointer( hFile, dwID, NULL, FILE_BEGIN );
    v = 0;
    dwRead = 0;
    ReadFile( hFile, &v, 1, &dwRead, NULL );
    CloseHandle( hFile );
    if ( dwRead != 1 ) return 0;
    if ( v == 0 ) return 0;
    if ( dwV == 1 ) fname = dir + "FTABLE.DAT";
    else if ( dwV == 2 ) fname = dir + "ROM2\\FTABLE2.DAT";
    else if ( dwV == 3 ) fname = dir + "ROM3\\FTABLE2.DAT";
    else if ( dwV == 4 ) fname = dir + "ROM4\\FTABLE2.DAT";
    else if ( dwV == 5 ) fname = dir + "ROM5\\VTABLE2.DAT";
    else if ( dwV == 6 ) fname = dir + "ROM6\\VTABLE2.DAT";
    else if ( dwV == 7 ) fname = dir + "ROM7\\VTABLE2.DAT";
    else if ( dwV == 8 ) fname = dir + "ROM8\\VTABLE2.DAT";
    else fname = dir + "ROM9\\VTABLE2.DAT";
    hFile = CreateFileA( fname.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_ARCHIVE, NULL );
    if ( hFile == INVALID_HANDLE_VALUE ) return 0;
    SetFilePointer( hFile, dwID * 2, NULL, FILE_BEGIN );
    f = 0;
    dwRead = 0;
    ReadFile( hFile, &f, 2, &dwRead, NULL );
    CloseHandle( hFile );
    if ( dwRead != 2 ) return 0;
    return (DWORD)MAKELONG( f, v );
}

bool convert_path( char* path, size_t pathSize, const char* newBase )
{
    if ( !path || !newBase || newBase[0] == '\0' ) return false;
    const char* rel = strstr( path, "ROM" );
    if ( !rel ) return false;
    char tmp[1024];
    const int n = snprintf( tmp, sizeof(tmp), "%s%s", newBase, rel );
    if ( n < 0 || (size_t)n >= sizeof(tmp) || (size_t)n >= pathSize ) return false;
    memcpy( path, tmp, (size_t)n + 1 );
    return true;
}
