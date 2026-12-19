#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// EwhM_Scenario 内部で使う最小 JSON パーサ／ライタ。
// 外部ライブラリに依存しない。オブジェクトはキーの挿入順を保持する
// （Scenario::SaveFile の出力順を決定的にするため）。
namespace ewhm {
namespace json {

enum class Kind { Null, Bool, Number, String, Array, Object };

struct Value {
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    bool IsNull() const { return kind == Kind::Null; }
    bool IsBool() const { return kind == Kind::Bool; }
    bool IsNumber() const { return kind == Kind::Number; }
    bool IsString() const { return kind == Kind::String; }
    bool IsArray() const { return kind == Kind::Array; }
    bool IsObject() const { return kind == Kind::Object; }

    // object のとき key を先頭から探す（見つからなければ nullptr）
    const Value* Find( std::string_view key ) const;
    Value* Find( std::string_view key );

    static Value MakeNull();
    static Value MakeBool( bool value );
    static Value MakeNumber( double value );
    static Value MakeString( std::string value );
    static Value MakeArray();
    static Value MakeObject();
};

// 最小 JSON パーサ。
// - 文字列は UTF-8 を素通しする。
// - エスケープは \" \\ \/ \b \f \n \r \t と \uXXXX に対応。\uXXXX は BMP を UTF-8 に
//   エンコードし、サロゲートペア（\uD800-\uDBFF の直後に \uDC00-\uDFFF）は補助平面の
//   1 コードポイントに結合する。孤立したサロゲートはエラーとする。
// - 数値は JSON の文法を確認したうえで strtod し、有限値のみ受理する（NaN/Inf は拒否）。
// - 入れ子の深さ上限は 128。末尾に余分なトークンがあればエラー。
// - 失敗時は *error に行・列つきの日本語メッセージを設定し、*out は変更しない。
bool Parse( std::string_view text, Value* out, std::string* error );

// Value を JSON 文字列にする。pretty=true は 2 スペースインデント、末尾に改行を付ける。
// 文字列は制御文字・"・\ をエスケープする。数値は %.17g（往復精度）。
// NaN/Inf は JSON に書けないため null を出力する。
std::string Stringify( const Value& v, bool pretty );

} // namespace json
} // namespace ewhm
