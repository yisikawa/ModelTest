#include "Json.h"
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ewhm {
namespace json {

// ---- Value ----

const Value* Value::Find( std::string_view key ) const
{
    if ( kind != Kind::Object ) return nullptr;
    for ( const auto& kv : object ) {
        if ( std::string_view( kv.first ) == key ) return &kv.second;
    }
    return nullptr;
}

Value* Value::Find( std::string_view key )
{
    if ( kind != Kind::Object ) return nullptr;
    for ( auto& kv : object ) {
        if ( std::string_view( kv.first ) == key ) return &kv.second;
    }
    return nullptr;
}

Value Value::MakeNull()
{
    return Value();
}

Value Value::MakeBool( bool value )
{
    Value v;
    v.kind = Kind::Bool;
    v.boolean = value;
    return v;
}

Value Value::MakeNumber( double value )
{
    Value v;
    v.kind = Kind::Number;
    v.number = value;
    return v;
}

Value Value::MakeString( std::string value )
{
    Value v;
    v.kind = Kind::String;
    v.string = std::move( value );
    return v;
}

Value Value::MakeArray()
{
    Value v;
    v.kind = Kind::Array;
    return v;
}

Value Value::MakeObject()
{
    Value v;
    v.kind = Kind::Object;
    return v;
}

namespace {

constexpr int kMaxDepth = 128;

std::string DescribeChar( char c )
{
    const unsigned char u = static_cast<unsigned char>( c );
    if ( u >= 0x20 && u < 0x7F ) return std::string( 1, c );
    char buf[8];
    std::snprintf( buf, sizeof( buf ), "\\x%02X", static_cast<unsigned>( u ) );
    return buf;
}

int HexValue( char c )
{
    if ( c >= '0' && c <= '9' ) return c - '0';
    if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
    if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
    return -1;
}

void AppendUtf8( unsigned cp, std::string* out )
{
    if ( cp <= 0x7F ) {
        out->push_back( static_cast<char>( cp ) );
    } else if ( cp <= 0x7FF ) {
        out->push_back( static_cast<char>( 0xC0 | ( cp >> 6 ) ) );
        out->push_back( static_cast<char>( 0x80 | ( cp & 0x3F ) ) );
    } else if ( cp <= 0xFFFF ) {
        out->push_back( static_cast<char>( 0xE0 | ( cp >> 12 ) ) );
        out->push_back( static_cast<char>( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
        out->push_back( static_cast<char>( 0x80 | ( cp & 0x3F ) ) );
    } else {
        out->push_back( static_cast<char>( 0xF0 | ( cp >> 18 ) ) );
        out->push_back( static_cast<char>( 0x80 | ( ( cp >> 12 ) & 0x3F ) ) );
        out->push_back( static_cast<char>( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
        out->push_back( static_cast<char>( 0x80 | ( cp & 0x3F ) ) );
    }
}

class Parser {
public:
    Parser( std::string_view text, std::string* error ) : m_text( text ), m_error( error ) {}

    bool ParseRoot( Value* out )
    {
        if ( m_error ) m_error->clear();
        // 先頭の UTF-8 BOM は読み飛ばす
        if ( m_text.size() >= 3 &&
             static_cast<unsigned char>( m_text[0] ) == 0xEF &&
             static_cast<unsigned char>( m_text[1] ) == 0xBB &&
             static_cast<unsigned char>( m_text[2] ) == 0xBF ) {
            m_pos = 3;
        }
        SkipWhitespace();
        if ( AtEnd() ) return Fail( "入力が空です (JSON 値が必要です)" );
        Value v;
        if ( !ParseValue( &v ) ) return false;
        SkipWhitespace();
        if ( !AtEnd() ) return Fail( "末尾に余分なデータがあります" );
        *out = std::move( v );
        return true;
    }

private:
    bool AtEnd() const { return m_pos >= m_text.size(); }
    char Peek() const { return m_text[m_pos]; }

    void Advance()
    {
        const char c = m_text[m_pos++];
        if ( c == '\n' ) {
            ++m_line;
            m_col = 1;
        } else if ( ( static_cast<unsigned char>( c ) & 0xC0 ) != 0x80 ) {
            // UTF-8 の継続バイトは列を進めない
            ++m_col;
        }
    }

    bool Fail( const std::string& message )
    {
        if ( m_error && m_error->empty() ) {
            *m_error = std::to_string( m_line ) + " 行 " + std::to_string( m_col ) + " 列: " + message;
        }
        return false;
    }

    void SkipWhitespace()
    {
        while ( !AtEnd() ) {
            const char c = Peek();
            if ( c == ' ' || c == '\t' || c == '\n' || c == '\r' ) {
                Advance();
            } else {
                break;
            }
        }
    }

    bool ParseValue( Value* out )
    {
        SkipWhitespace();
        if ( AtEnd() ) return Fail( "値が必要です" );
        const char c = Peek();
        switch ( c ) {
        case '{':
            return ParseObject( out );
        case '[':
            return ParseArray( out );
        case '"': {
            std::string s;
            if ( !ParseString( &s ) ) return false;
            *out = Value::MakeString( std::move( s ) );
            return true;
        }
        case 't':
            if ( !ExpectKeyword( "true" ) ) return false;
            *out = Value::MakeBool( true );
            return true;
        case 'f':
            if ( !ExpectKeyword( "false" ) ) return false;
            *out = Value::MakeBool( false );
            return true;
        case 'n':
            if ( !ExpectKeyword( "null" ) ) return false;
            *out = Value::MakeNull();
            return true;
        default:
            if ( c == '-' || ( c >= '0' && c <= '9' ) ) return ParseNumber( out );
            return Fail( std::string( "不正な文字です: '" ) + DescribeChar( c ) + "'" );
        }
    }

    bool ExpectKeyword( std::string_view word )
    {
        if ( m_text.size() - m_pos < word.size() || m_text.substr( m_pos, word.size() ) != word ) {
            return Fail( "リテラル '" + std::string( word ) + "' が必要です" );
        }
        for ( size_t i = 0; i < word.size(); ++i ) Advance();
        return true;
    }

    bool ParseObject( Value* out )
    {
        if ( m_depth >= kMaxDepth ) {
            return Fail( "入れ子が深すぎます (上限 " + std::to_string( kMaxDepth ) + ")" );
        }
        ++m_depth;
        Advance(); // '{'
        Value obj = Value::MakeObject();
        SkipWhitespace();
        if ( !AtEnd() && Peek() == '}' ) {
            Advance();
            --m_depth;
            *out = std::move( obj );
            return true;
        }
        for ( ;; ) {
            SkipWhitespace();
            if ( AtEnd() ) {
                --m_depth;
                return Fail( "オブジェクトが閉じられていません" );
            }
            if ( Peek() != '"' ) {
                --m_depth;
                return Fail( "オブジェクトのキーは文字列である必要があります" );
            }
            std::string key;
            if ( !ParseString( &key ) ) {
                --m_depth;
                return false;
            }
            SkipWhitespace();
            if ( AtEnd() || Peek() != ':' ) {
                --m_depth;
                return Fail( "':' が必要です" );
            }
            Advance();
            Value val;
            if ( !ParseValue( &val ) ) {
                --m_depth;
                return false;
            }
            obj.object.emplace_back( std::move( key ), std::move( val ) );
            SkipWhitespace();
            if ( AtEnd() ) {
                --m_depth;
                return Fail( "オブジェクトが閉じられていません" );
            }
            if ( Peek() == ',' ) {
                Advance();
                continue;
            }
            if ( Peek() == '}' ) {
                Advance();
                break;
            }
            --m_depth;
            return Fail( "',' または '}' が必要です" );
        }
        --m_depth;
        *out = std::move( obj );
        return true;
    }

    bool ParseArray( Value* out )
    {
        if ( m_depth >= kMaxDepth ) {
            return Fail( "入れ子が深すぎます (上限 " + std::to_string( kMaxDepth ) + ")" );
        }
        ++m_depth;
        Advance(); // '['
        Value arr = Value::MakeArray();
        SkipWhitespace();
        if ( !AtEnd() && Peek() == ']' ) {
            Advance();
            --m_depth;
            *out = std::move( arr );
            return true;
        }
        for ( ;; ) {
            Value val;
            if ( !ParseValue( &val ) ) {
                --m_depth;
                return false;
            }
            arr.array.push_back( std::move( val ) );
            SkipWhitespace();
            if ( AtEnd() ) {
                --m_depth;
                return Fail( "配列が閉じられていません" );
            }
            if ( Peek() == ',' ) {
                Advance();
                continue;
            }
            if ( Peek() == ']' ) {
                Advance();
                break;
            }
            --m_depth;
            return Fail( "',' または ']' が必要です" );
        }
        --m_depth;
        *out = std::move( arr );
        return true;
    }

    bool ParseHex4( unsigned* out )
    {
        unsigned v = 0;
        for ( int i = 0; i < 4; ++i ) {
            if ( AtEnd() ) return Fail( "\\u の後には 4 桁の 16 進数が必要です" );
            const int h = HexValue( Peek() );
            if ( h < 0 ) return Fail( "\\u の後には 4 桁の 16 進数が必要です" );
            v = ( v << 4 ) | static_cast<unsigned>( h );
            Advance();
        }
        *out = v;
        return true;
    }

    bool ParseString( std::string* out )
    {
        Advance(); // '"'
        std::string s;
        for ( ;; ) {
            if ( AtEnd() ) return Fail( "文字列が閉じられていません" );
            const unsigned char c = static_cast<unsigned char>( Peek() );
            if ( c == '"' ) {
                Advance();
                *out = std::move( s );
                return true;
            }
            if ( c == '\\' ) {
                Advance();
                if ( AtEnd() ) return Fail( "文字列が閉じられていません" );
                const char e = Peek();
                switch ( e ) {
                case '"': s += '"'; Advance(); break;
                case '\\': s += '\\'; Advance(); break;
                case '/': s += '/'; Advance(); break;
                case 'b': s += '\b'; Advance(); break;
                case 'f': s += '\f'; Advance(); break;
                case 'n': s += '\n'; Advance(); break;
                case 'r': s += '\r'; Advance(); break;
                case 't': s += '\t'; Advance(); break;
                case 'u': {
                    Advance();
                    unsigned cp = 0;
                    if ( !ParseHex4( &cp ) ) return false;
                    if ( cp >= 0xD800 && cp <= 0xDBFF ) {
                        // 高位サロゲート: 直後の低位サロゲートと結合する
                        if ( AtEnd() || Peek() != '\\' ) {
                            return Fail( "高位サロゲートの後に低位サロゲート (\\uDC00-\\uDFFF) が必要です" );
                        }
                        Advance();
                        if ( AtEnd() || Peek() != 'u' ) {
                            return Fail( "高位サロゲートの後に低位サロゲート (\\uDC00-\\uDFFF) が必要です" );
                        }
                        Advance();
                        unsigned lo = 0;
                        if ( !ParseHex4( &lo ) ) return false;
                        if ( lo < 0xDC00 || lo > 0xDFFF ) {
                            return Fail( "高位サロゲートの後に低位サロゲート (\\uDC00-\\uDFFF) が必要です" );
                        }
                        AppendUtf8( 0x10000u + ( ( cp - 0xD800u ) << 10 ) + ( lo - 0xDC00u ), &s );
                    } else if ( cp >= 0xDC00 && cp <= 0xDFFF ) {
                        return Fail( "孤立した低位サロゲートは使用できません" );
                    } else {
                        AppendUtf8( cp, &s );
                    }
                    break;
                }
                default:
                    return Fail( std::string( "不正なエスケープです: \\" ) + DescribeChar( e ) );
                }
                continue;
            }
            if ( c < 0x20 ) return Fail( "文字列内に制御文字は使用できません" );
            s += static_cast<char>( c );
            Advance();
        }
    }

    bool ParseNumber( Value* out )
    {
        const size_t start = m_pos;
        if ( Peek() == '-' ) Advance();
        if ( AtEnd() || !( Peek() >= '0' && Peek() <= '9' ) ) {
            return Fail( "数値の形式が不正です" );
        }
        if ( Peek() == '0' ) {
            Advance();
            if ( !AtEnd() && Peek() >= '0' && Peek() <= '9' ) {
                return Fail( "数値の形式が不正です (先頭に 0 は付けられません)" );
            }
        } else {
            while ( !AtEnd() && Peek() >= '0' && Peek() <= '9' ) Advance();
        }
        if ( !AtEnd() && Peek() == '.' ) {
            Advance();
            if ( AtEnd() || !( Peek() >= '0' && Peek() <= '9' ) ) {
                return Fail( "数値の形式が不正です (小数点の後に数字が必要です)" );
            }
            while ( !AtEnd() && Peek() >= '0' && Peek() <= '9' ) Advance();
        }
        if ( !AtEnd() && ( Peek() == 'e' || Peek() == 'E' ) ) {
            Advance();
            if ( !AtEnd() && ( Peek() == '+' || Peek() == '-' ) ) Advance();
            if ( AtEnd() || !( Peek() >= '0' && Peek() <= '9' ) ) {
                return Fail( "数値の形式が不正です (指数の後に数字が必要です)" );
            }
            while ( !AtEnd() && Peek() >= '0' && Peek() <= '9' ) Advance();
        }
        const std::string token( m_text.data() + start, m_pos - start );
        errno = 0;
        char* end = nullptr;
        const double d = std::strtod( token.c_str(), &end );
        if ( end != token.c_str() + token.size() ) return Fail( "数値の形式が不正です" );
        if ( !std::isfinite( d ) ) return Fail( "数値が有限ではありません" );
        *out = Value::MakeNumber( d );
        return true;
    }

    std::string_view m_text;
    std::string* m_error = nullptr;
    size_t m_pos = 0;
    int m_line = 1;
    int m_col = 1;
    int m_depth = 0;
};

// ---- Stringify ----

void AppendEscaped( std::string& out, const std::string& s )
{
    out += '"';
    for ( const unsigned char c : s ) {
        switch ( c ) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if ( c < 0x20 ) {
                char buf[8];
                std::snprintf( buf, sizeof( buf ), "\\u%04x", static_cast<unsigned>( c ) );
                out += buf;
            } else {
                out += static_cast<char>( c );
            }
            break;
        }
    }
    out += '"';
}

void AppendIndent( std::string& out, int indent )
{
    out.append( static_cast<size_t>( indent ) * 2, ' ' );
}

void AppendNumber( std::string& out, double d )
{
    if ( !std::isfinite( d ) ) {
        out += "null";
        return;
    }
    char buf[40];
    std::snprintf( buf, sizeof( buf ), "%.17g", d );
    out += buf;
}

void WriteValue( std::string& out, const Value& v, bool pretty, int indent )
{
    switch ( v.kind ) {
    case Kind::Null:
        out += "null";
        break;
    case Kind::Bool:
        out += v.boolean ? "true" : "false";
        break;
    case Kind::Number:
        AppendNumber( out, v.number );
        break;
    case Kind::String:
        AppendEscaped( out, v.string );
        break;
    case Kind::Array:
        if ( v.array.empty() ) {
            out += "[]";
            break;
        }
        out += '[';
        if ( pretty ) out += '\n';
        for ( size_t i = 0; i < v.array.size(); ++i ) {
            if ( pretty ) AppendIndent( out, indent + 1 );
            WriteValue( out, v.array[i], pretty, indent + 1 );
            if ( i + 1 < v.array.size() ) out += ',';
            if ( pretty ) out += '\n';
        }
        if ( pretty ) AppendIndent( out, indent );
        out += ']';
        break;
    case Kind::Object:
        if ( v.object.empty() ) {
            out += "{}";
            break;
        }
        out += '{';
        if ( pretty ) out += '\n';
        for ( size_t i = 0; i < v.object.size(); ++i ) {
            if ( pretty ) AppendIndent( out, indent + 1 );
            AppendEscaped( out, v.object[i].first );
            out += ':';
            if ( pretty ) out += ' ';
            WriteValue( out, v.object[i].second, pretty, indent + 1 );
            if ( i + 1 < v.object.size() ) out += ',';
            if ( pretty ) out += '\n';
        }
        if ( pretty ) AppendIndent( out, indent );
        out += '}';
        break;
    }
}

} // namespace

bool Parse( std::string_view text, Value* out, std::string* error )
{
    if ( !out ) {
        if ( error ) *error = "出力先が null です";
        return false;
    }
    Parser parser( text, error );
    return parser.ParseRoot( out );
}

std::string Stringify( const Value& v, bool pretty )
{
    std::string out;
    WriteValue( out, v, pretty, 0 );
    out += '\n';
    return out;
}

} // namespace json
} // namespace ewhm
