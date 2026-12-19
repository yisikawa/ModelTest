#pragma once
#include <string>
#include <string_view>
#include "ewhm/ewhm.h"
#include "Json.h"

// EwhM_Scenario 内部（ScenarioIO / ScenarioRunner）で共通に使う補助宣言。
namespace ewhm {
namespace scenario_internal {

// MotionSet ↔ JSON の "set" 文字列 ("default" / "battle" / "emote" / "ws")
const char* MotionSetToName( MotionSet set );   // 不明値は "default"
bool        MotionSetFromName( std::string_view name, MotionSet* out );

// JSON 文字列 "ROM-dir-file" ↔ Dno（"0-0-0" は 0）
bool JsonToDno( const json::Value& v, const std::string& ctx, Dno* out, std::string* error );
json::Value DnoToJson( Dno dno );

// JSON の [x, y, z] ↔ D3DXVECTOR3（数値は有限値のみ）
bool JsonToVec3( const json::Value& v, const std::string& ctx, D3DXVECTOR3* out, std::string* error );
json::Value Vec3ToJson( const D3DXVECTOR3& v );

} // namespace scenario_internal
} // namespace ewhm
