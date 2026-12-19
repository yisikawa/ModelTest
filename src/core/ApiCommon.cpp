#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include "ewhm/ewhm.h"
#include <cstdio>
#include <string>

namespace ewhm {

bool ParseDno( std::string_view text, Dno* out )
{
    if ( !out ) return false;
    int type = 1, dir = -1, file = -1;
    const std::string s( text );
    // "ROM-dir-file" または "dir-file" 形式（List/*.lst の先頭列と同じ）
    if ( sscanf( s.c_str(), "%d-%d-%d", &type, &dir, &file ) == 3 ) {
    } else {
        type = 1;
        if ( sscanf( s.c_str(), "%d-%d", &dir, &file ) != 2 ) return false;
    }
    if ( dir < 0 || file < 0 || type < 0 ) return false;
    *out = (Dno)( (DWORD)type * 0x10000 + (DWORD)dir * 0x80 + (DWORD)( file % 0x80 ) );
    return true;
}

std::string FormatDno( Dno dno )
{
    char buf[32];
    snprintf( buf, sizeof(buf), "%u-%u-%u",
              (unsigned)HIWORD( dno ), (unsigned)( LOWORD( dno ) / 0x80 ), (unsigned)( LOWORD( dno ) % 0x80 ) );
    return buf;
}

} // namespace ewhm
