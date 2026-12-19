#define _CRT_SECURE_NO_WARNINGS
#include "ScenarioInternal.h"
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <utility>

namespace ewhm {

namespace {

bool Fail( std::string* error, const std::string& message )
{
    if ( error ) *error = message;
    return false;
}

std::string At( const std::string& base, const char* key )
{
    return base + "." + key;
}

bool ReadNumber( const json::Value& v, const std::string& ctx, double* out, std::string* error )
{
    if ( !v.IsNumber() ) return Fail( error, ctx + ": must be a number" );
    if ( !std::isfinite( v.number ) ) return Fail( error, ctx + ": must be a finite number" );
    *out = v.number;
    return true;
}

bool ReadFloat( const json::Value& v, const std::string& ctx, float* out, std::string* error )
{
    double d = 0.0;
    if ( !ReadNumber( v, ctx, &d, error ) ) return false;
    const float f = static_cast<float>( d );
    if ( !std::isfinite( f ) ) return Fail( error, ctx + ": number is out of range for float" );
    *out = f;
    return true;
}

bool RequireNumber( const json::Value& obj, const char* key, const std::string& ctx, double* out, std::string* error )
{
    const json::Value* v = obj.Find( key );
    if ( !v ) return Fail( error, At( ctx, key ) + ": missing required field" );
    return ReadNumber( *v, At( ctx, key ), out, error );
}

bool RequireString( const json::Value& obj, const char* key, const std::string& ctx, std::string* out, std::string* error )
{
    const json::Value* v = obj.Find( key );
    if ( !v ) return Fail( error, At( ctx, key ) + ": missing required field" );
    if ( !v->IsString() ) return Fail( error, At( ctx, key ) + ": must be a string" );
    *out = v->string;
    return true;
}

bool ParseOptionalDnoField( const json::Value& obj, const char* key, const std::string& ctx, Dno* out, std::string* error )
{
    const json::Value* v = obj.Find( key );
    if ( !v ) return true;
    return scenario_internal::JsonToDno( *v, At( ctx, key ), out, error );
}

bool ParseTypeField( const json::Value& obj, const std::string& ctx, int* out, std::string* error )
{
    const json::Value* v = obj.Find( "type" );
    if ( !v ) return true;
    const std::string c = At( ctx, "type" );
    if ( !v->IsNumber() ) return Fail( error, c + ": must be an integer between 0 and 7" );
    const double d = v->number;
    if ( !std::isfinite( d ) || d != std::floor( d ) || d < 0.0 || d > 7.0 ) {
        return Fail( error, c + ": must be an integer between 0 and 7" );
    }
    *out = static_cast<int>( d );
    return true;
}

bool ParseTransform( const json::Value& actorObj, const std::string& ctx, Transform* out, std::string* error )
{
    const json::Value* tv = actorObj.Find( "transform" );
    if ( !tv ) return true;
    const std::string tctx = At( ctx, "transform" );
    if ( !tv->IsObject() ) return Fail( error, tctx + ": must be an object" );
    const json::Value* posV = tv->Find( "pos" );
    if ( posV && !scenario_internal::JsonToVec3( *posV, At( tctx, "pos" ), &out->pos, error ) ) return false;
    const json::Value* rotV = tv->Find( "rotY" );
    if ( rotV && !ReadFloat( *rotV, At( tctx, "rotY" ), &out->rotY, error ) ) return false;
    const json::Value* scaleV = tv->Find( "scale" );
    if ( scaleV && !ReadFloat( *scaleV, At( tctx, "scale" ), &out->scale, error ) ) return false;
    return true;
}

bool ParseActor( const json::Value& v, int index, std::set<std::string>& ids, ActorDef* out, std::string* error )
{
    const std::string ctx = "actors[" + std::to_string( index ) + "]";
    if ( !v.IsObject() ) return Fail( error, ctx + ": must be an object" );

    ActorDef actor;
    if ( !RequireString( v, "id", ctx, &actor.id, error ) ) return false;
    if ( actor.id.empty() ) return Fail( error, At( ctx, "id" ) + ": must not be empty" );
    if ( !ids.insert( actor.id ).second ) {
        return Fail( error, At( ctx, "id" ) + ": duplicate actor id '" + actor.id + "'" );
    }

    std::string kind;
    if ( !RequireString( v, "kind", ctx, &kind, error ) ) return false;
    if ( kind == "pc" ) {
        actor.kind = ActorKind::PC;
        if ( !ParseTypeField( v, ctx, &actor.pc.type, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "race", ctx, &actor.pc.race, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "face", ctx, &actor.pc.face, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "head", ctx, &actor.pc.head, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "body", ctx, &actor.pc.body, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "hands", ctx, &actor.pc.hands, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "legs", ctx, &actor.pc.legs, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "feet", ctx, &actor.pc.feet, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "weaponR", ctx, &actor.pc.weaponR, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "weaponL", ctx, &actor.pc.weaponL, error ) ) return false;
        if ( !ParseOptionalDnoField( v, "weaponRanged", ctx, &actor.pc.weaponRanged, error ) ) return false;
    } else if ( kind == "npc" ) {
        actor.kind = ActorKind::NPC;
        const json::Value* bodyV = v.Find( "body" );
        if ( !bodyV ) return Fail( error, At( ctx, "body" ) + ": missing required field" );
        if ( !scenario_internal::JsonToDno( *bodyV, At( ctx, "body" ), &actor.npc.body, error ) ) return false;
    } else {
        return Fail( error, At( ctx, "kind" ) + ": must be \"pc\" or \"npc\"" );
    }

    if ( !ParseTransform( v, ctx, &actor.transform, error ) ) return false;
    *out = std::move( actor );
    return true;
}

bool ParseDuration( const json::Value& obj, const std::string& ctx, double* duration, std::string* error )
{
    const json::Value* v = obj.Find( "duration" );
    if ( !v ) return true;
    const std::string c = At( ctx, "duration" );
    double d = 0.0;
    if ( !ReadNumber( *v, c, &d, error ) ) return false;
    if ( d < 0.0 ) return Fail( error, c + ": must be 0 or greater" );
    *duration = d;
    return true;
}

bool IsValidEasing( std::string_view easing )
{
    return easing == "linear" || easing == "smooth";
}

bool ParseEasing( const json::Value& obj, const std::string& ctx, std::string* easing, std::string* error )
{
    const json::Value* v = obj.Find( "easing" );
    if ( !v ) return true;
    const std::string c = At( ctx, "easing" );
    if ( !v->IsString() || !IsValidEasing( v->string ) ) {
        return Fail( error, c + ": must be \"linear\" or \"smooth\"" );
    }
    *easing = v->string;
    return true;
}

bool ParseCue( const json::Value& v, int index, const std::set<std::string>& ids, Cue* out, std::string* error )
{
    const std::string ctx = "cues[" + std::to_string( index ) + "]";
    if ( !v.IsObject() ) return Fail( error, ctx + ": must be an object" );

    Cue cue;
    if ( !RequireNumber( v, "time", ctx, &cue.time, error ) ) return false;
    if ( cue.time < 0.0 ) return Fail( error, At( ctx, "time" ) + ": must be 0 or greater" );

    if ( !RequireString( v, "action", ctx, &cue.action, error ) ) return false;
    const bool isEvent = ( cue.action == "event" );
    if ( cue.action != "play" && cue.action != "stop" && cue.action != "moveTo" &&
         cue.action != "rotateTo" && cue.action != "setTransform" &&
         cue.action != "face" && cue.action != "visible" && cue.action != "event" ) {
        return Fail( error, At( ctx, "action" ) + ": unknown action '" + cue.action + "'" );
    }

    const json::Value* actorV = v.Find( "actor" );
    if ( isEvent ) {
        // event のみ actor 省略可（省略時は空文字列）。指定された場合は存在する actor id であること
        if ( actorV ) {
            const std::string c = At( ctx, "actor" );
            if ( !actorV->IsString() ) return Fail( error, c + ": must be a string" );
            if ( !ids.count( actorV->string ) ) {
                return Fail( error, c + ": unknown actor '" + actorV->string + "'" );
            }
            cue.actor = actorV->string;
        }
    } else {
        if ( !RequireString( v, "actor", ctx, &cue.actor, error ) ) return false;
        if ( !ids.count( cue.actor ) ) {
            return Fail( error, At( ctx, "actor" ) + ": unknown actor '" + cue.actor + "'" );
        }
    }

    if ( cue.action == "play" ) {
        if ( !RequireString( v, "motion", ctx, &cue.motion, error ) ) return false;
        const json::Value* setV = v.Find( "set" );
        if ( setV ) {
            const std::string c = At( ctx, "set" );
            if ( !setV->IsString() ) return Fail( error, c + ": must be a string" );
            if ( !scenario_internal::MotionSetFromName( setV->string, &cue.motionSet ) ) {
                return Fail( error, c + ": set must be one of \"default\", \"battle\", \"emote\", \"ws\"" );
            }
        }
        const json::Value* loopV = v.Find( "loop" );
        if ( loopV ) {
            if ( !loopV->IsBool() ) return Fail( error, At( ctx, "loop" ) + ": must be a boolean" );
            cue.loop = loopV->boolean;
        }
        const json::Value* speedV = v.Find( "speed" );
        if ( speedV && !ReadFloat( *speedV, At( ctx, "speed" ), &cue.speed, error ) ) return false;
    } else if ( cue.action == "stop" ) {
        // 追加フィールドなし
    } else if ( cue.action == "moveTo" ) {
        const json::Value* toV = v.Find( "to" );
        if ( !toV ) return Fail( error, At( ctx, "to" ) + ": missing required field" );
        D3DXVECTOR3 pos;
        if ( !scenario_internal::JsonToVec3( *toV, At( ctx, "to" ), &pos, error ) ) return false;
        cue.pos = pos;
        if ( !ParseDuration( v, ctx, &cue.duration, error ) ) return false;
        if ( !ParseEasing( v, ctx, &cue.easing, error ) ) return false;
    } else if ( cue.action == "rotateTo" ) {
        const json::Value* rotV = v.Find( "rotY" );
        if ( !rotV ) return Fail( error, At( ctx, "rotY" ) + ": missing required field" );
        float rot = 0.0f;
        if ( !ReadFloat( *rotV, At( ctx, "rotY" ), &rot, error ) ) return false;
        cue.rotY = rot;
        if ( !ParseDuration( v, ctx, &cue.duration, error ) ) return false;
        if ( !ParseEasing( v, ctx, &cue.easing, error ) ) return false;
    } else if ( cue.action == "setTransform" ) {
        const json::Value* posV = v.Find( "pos" );
        if ( posV ) {
            D3DXVECTOR3 pos;
            if ( !scenario_internal::JsonToVec3( *posV, At( ctx, "pos" ), &pos, error ) ) return false;
            cue.pos = pos;
        }
        const json::Value* rotV = v.Find( "rotY" );
        if ( rotV ) {
            float rot = 0.0f;
            if ( !ReadFloat( *rotV, At( ctx, "rotY" ), &rot, error ) ) return false;
            cue.rotY = rot;
        }
        const json::Value* scaleV = v.Find( "scale" );
        if ( scaleV ) {
            float scale = 0.0f;
            if ( !ReadFloat( *scaleV, At( ctx, "scale" ), &scale, error ) ) return false;
            cue.scale = scale;
        }
    } else if ( cue.action == "face" ) {
        if ( !RequireString( v, "target", ctx, &cue.target, error ) ) return false;
        if ( !ids.count( cue.target ) ) {
            return Fail( error, At( ctx, "target" ) + ": unknown actor '" + cue.target + "'" );
        }
    } else if ( cue.action == "visible" ) {
        const json::Value* visV = v.Find( "visible" );
        if ( !visV ) return Fail( error, At( ctx, "visible" ) + ": missing required field" );
        if ( !visV->IsBool() ) return Fail( error, At( ctx, "visible" ) + ": must be a boolean" );
        cue.visible = visV->boolean;
    } else if ( cue.action == "event" ) {
        if ( !RequireString( v, "name", ctx, &cue.eventName, error ) ) return false;
    }

    *out = std::move( cue );
    return true;
}

// ---- Save helpers ----

bool RequireFiniteForSave( double v, const std::string& ctx, std::string* error )
{
    if ( !std::isfinite( v ) ) return Fail( error, ctx + ": non-finite number cannot be saved" );
    return true;
}

bool AppendNumberMember( json::Value& obj, const char* key, double v, const std::string& ctx, std::string* error )
{
    if ( !RequireFiniteForSave( v, At( ctx, key ), error ) ) return false;
    obj.object.emplace_back( key, json::Value::MakeNumber( v ) );
    return true;
}

bool AppendVec3Member( json::Value& obj, const char* key, const D3DXVECTOR3& v, const std::string& ctx, std::string* error )
{
    const std::string c = At( ctx, key );
    if ( !RequireFiniteForSave( v.x, c, error ) ||
         !RequireFiniteForSave( v.y, c, error ) ||
         !RequireFiniteForSave( v.z, c, error ) ) {
        return false;
    }
    json::Value arr = json::Value::MakeArray();
    arr.array.push_back( json::Value::MakeNumber( static_cast<double>( v.x ) ) );
    arr.array.push_back( json::Value::MakeNumber( static_cast<double>( v.y ) ) );
    arr.array.push_back( json::Value::MakeNumber( static_cast<double>( v.z ) ) );
    obj.object.emplace_back( key, std::move( arr ) );
    return true;
}

bool SaveActor( const ActorDef& actor, int index, json::Value* out, std::string* error )
{
    const std::string ctx = "actors[" + std::to_string( index ) + "]";
    json::Value obj = json::Value::MakeObject();
    obj.object.emplace_back( "id", json::Value::MakeString( actor.id ) );
    if ( actor.kind == ActorKind::PC ) {
        obj.object.emplace_back( "kind", json::Value::MakeString( "pc" ) );
        obj.object.emplace_back( "type", json::Value::MakeNumber( static_cast<double>( actor.pc.type ) ) );
        obj.object.emplace_back( "race", json::Value::MakeString( FormatDno( actor.pc.race ) ) );
        obj.object.emplace_back( "face", json::Value::MakeString( FormatDno( actor.pc.face ) ) );
        obj.object.emplace_back( "head", json::Value::MakeString( FormatDno( actor.pc.head ) ) );
        obj.object.emplace_back( "body", json::Value::MakeString( FormatDno( actor.pc.body ) ) );
        obj.object.emplace_back( "hands", json::Value::MakeString( FormatDno( actor.pc.hands ) ) );
        obj.object.emplace_back( "legs", json::Value::MakeString( FormatDno( actor.pc.legs ) ) );
        obj.object.emplace_back( "feet", json::Value::MakeString( FormatDno( actor.pc.feet ) ) );
        obj.object.emplace_back( "weaponR", json::Value::MakeString( FormatDno( actor.pc.weaponR ) ) );
        obj.object.emplace_back( "weaponL", json::Value::MakeString( FormatDno( actor.pc.weaponL ) ) );
        obj.object.emplace_back( "weaponRanged", json::Value::MakeString( FormatDno( actor.pc.weaponRanged ) ) );
    } else if ( actor.kind == ActorKind::NPC ) {
        obj.object.emplace_back( "kind", json::Value::MakeString( "npc" ) );
        obj.object.emplace_back( "body", json::Value::MakeString( FormatDno( actor.npc.body ) ) );
    } else {
        return Fail( error, At( ctx, "kind" ) + ": invalid actor kind" );
    }

    const std::string tctx = At( ctx, "transform" );
    json::Value tv = json::Value::MakeObject();
    if ( !AppendVec3Member( tv, "pos", actor.transform.pos, tctx, error ) ) return false;
    if ( !AppendNumberMember( tv, "rotY", static_cast<double>( actor.transform.rotY ), tctx, error ) ) return false;
    if ( !AppendNumberMember( tv, "scale", static_cast<double>( actor.transform.scale ), tctx, error ) ) return false;
    obj.object.emplace_back( "transform", std::move( tv ) );

    *out = std::move( obj );
    return true;
}

bool SaveCue( const Cue& cue, int index, json::Value* out, std::string* error )
{
    const std::string ctx = "cues[" + std::to_string( index ) + "]";
    json::Value obj = json::Value::MakeObject();
    if ( !AppendNumberMember( obj, "time", cue.time, ctx, error ) ) return false;

    const bool isEvent = ( cue.action == "event" );
    if ( isEvent ) {
        if ( !cue.actor.empty() ) obj.object.emplace_back( "actor", json::Value::MakeString( cue.actor ) );
    } else {
        if ( cue.actor.empty() ) return Fail( error, At( ctx, "actor" ) + ": actor must not be empty" );
        obj.object.emplace_back( "actor", json::Value::MakeString( cue.actor ) );
    }
    obj.object.emplace_back( "action", json::Value::MakeString( cue.action ) );

    if ( cue.action == "play" ) {
        obj.object.emplace_back( "motion", json::Value::MakeString( cue.motion ) );
        obj.object.emplace_back( "set", json::Value::MakeString( scenario_internal::MotionSetToName( cue.motionSet ) ) );
        obj.object.emplace_back( "loop", json::Value::MakeBool( cue.loop ) );
        if ( !AppendNumberMember( obj, "speed", static_cast<double>( cue.speed ), ctx, error ) ) return false;
    } else if ( cue.action == "stop" ) {
        // time / actor / action のみ
    } else if ( cue.action == "moveTo" ) {
        if ( !cue.pos ) return Fail( error, At( ctx, "to" ) + ": missing required field" );
        if ( !AppendVec3Member( obj, "to", *cue.pos, ctx, error ) ) return false;
        if ( !AppendNumberMember( obj, "duration", cue.duration, ctx, error ) ) return false;
        if ( !IsValidEasing( cue.easing ) ) {
            return Fail( error, At( ctx, "easing" ) + ": must be \"linear\" or \"smooth\"" );
        }
        obj.object.emplace_back( "easing", json::Value::MakeString( cue.easing ) );
    } else if ( cue.action == "rotateTo" ) {
        if ( !cue.rotY ) return Fail( error, At( ctx, "rotY" ) + ": missing required field" );
        if ( !AppendNumberMember( obj, "rotY", static_cast<double>( *cue.rotY ), ctx, error ) ) return false;
        if ( !AppendNumberMember( obj, "duration", cue.duration, ctx, error ) ) return false;
        if ( !IsValidEasing( cue.easing ) ) {
            return Fail( error, At( ctx, "easing" ) + ": must be \"linear\" or \"smooth\"" );
        }
        obj.object.emplace_back( "easing", json::Value::MakeString( cue.easing ) );
    } else if ( cue.action == "setTransform" ) {
        if ( cue.pos && !AppendVec3Member( obj, "pos", *cue.pos, ctx, error ) ) return false;
        if ( cue.rotY && !AppendNumberMember( obj, "rotY", static_cast<double>( *cue.rotY ), ctx, error ) ) return false;
        if ( cue.scale && !AppendNumberMember( obj, "scale", static_cast<double>( *cue.scale ), ctx, error ) ) return false;
    } else if ( cue.action == "face" ) {
        obj.object.emplace_back( "target", json::Value::MakeString( cue.target ) );
    } else if ( cue.action == "visible" ) {
        obj.object.emplace_back( "visible", json::Value::MakeBool( cue.visible ) );
    } else if ( cue.action == "event" ) {
        obj.object.emplace_back( "name", json::Value::MakeString( cue.eventName ) );
    } else {
        return Fail( error, At( ctx, "action" ) + ": unknown action '" + cue.action + "'" );
    }

    *out = std::move( obj );
    return true;
}

bool ValidateVec3ForSave( const D3DXVECTOR3& v, const std::string& ctx, std::string* error )
{
    return RequireFiniteForSave( v.x, ctx, error ) &&
           RequireFiniteForSave( v.y, ctx, error ) &&
           RequireFiniteForSave( v.z, ctx, error );
}

// SaveFile が LoadFile で読み戻せるシナリオだけを書き出すための検証。
// LoadFile の ParseActor / ParseCue と同じ規則を programmatic な値にも適用する。
bool ValidateActorForSave( const ActorDef& actor, int index, std::set<std::string>& ids, std::string* error )
{
    const std::string ctx = "actors[" + std::to_string( index ) + "]";
    if ( actor.id.empty() ) return Fail( error, At( ctx, "id" ) + ": must not be empty" );
    if ( !ids.insert( actor.id ).second ) {
        return Fail( error, At( ctx, "id" ) + ": duplicate actor id '" + actor.id + "'" );
    }

    if ( actor.kind == ActorKind::PC ) {
        if ( actor.pc.type < 0 || actor.pc.type > 7 ) {
            return Fail( error, At( ctx, "type" ) + ": must be an integer between 0 and 7" );
        }
    } else if ( actor.kind == ActorKind::NPC ) {
        // NPC は body のみ
    } else {
        return Fail( error, At( ctx, "kind" ) + ": must be \"pc\" or \"npc\"" );
    }

    const std::string tctx = At( ctx, "transform" );
    if ( !ValidateVec3ForSave( actor.transform.pos, At( tctx, "pos" ), error ) ) return false;
    if ( !RequireFiniteForSave( static_cast<double>( actor.transform.rotY ), At( tctx, "rotY" ), error ) ) return false;
    if ( !RequireFiniteForSave( static_cast<double>( actor.transform.scale ), At( tctx, "scale" ), error ) ) return false;
    return true;
}

bool ValidateCueForSave( const Cue& cue, int index, const std::set<std::string>& ids, std::string* error )
{
    const std::string ctx = "cues[" + std::to_string( index ) + "]";
    if ( !RequireFiniteForSave( cue.time, At( ctx, "time" ), error ) ) return false;
    if ( cue.time < 0.0 ) return Fail( error, At( ctx, "time" ) + ": must be 0 or greater" );

    const bool isEvent = ( cue.action == "event" );
    if ( cue.action != "play" && cue.action != "stop" && cue.action != "moveTo" &&
         cue.action != "rotateTo" && cue.action != "setTransform" &&
         cue.action != "face" && cue.action != "visible" && cue.action != "event" ) {
        return Fail( error, At( ctx, "action" ) + ": unknown action '" + cue.action + "'" );
    }

    if ( isEvent ) {
        // event のみ actor 省略可（空文字列）。指定された場合は存在する actor id であること
        if ( !cue.actor.empty() && !ids.count( cue.actor ) ) {
            return Fail( error, At( ctx, "actor" ) + ": unknown actor '" + cue.actor + "'" );
        }
    } else {
        if ( cue.actor.empty() ) return Fail( error, At( ctx, "actor" ) + ": actor must not be empty" );
        if ( !ids.count( cue.actor ) ) {
            return Fail( error, At( ctx, "actor" ) + ": unknown actor '" + cue.actor + "'" );
        }
    }

    if ( cue.action == "play" ) {
        if ( cue.motion.empty() ) return Fail( error, At( ctx, "motion" ) + ": must not be empty" );
        if ( !RequireFiniteForSave( static_cast<double>( cue.speed ), At( ctx, "speed" ), error ) ) return false;
    } else if ( cue.action == "stop" ) {
        // 追加フィールドなし
    } else if ( cue.action == "moveTo" ) {
        if ( !cue.pos ) return Fail( error, At( ctx, "to" ) + ": missing required field" );
        if ( !ValidateVec3ForSave( *cue.pos, At( ctx, "to" ), error ) ) return false;
        if ( !RequireFiniteForSave( cue.duration, At( ctx, "duration" ), error ) ) return false;
        if ( cue.duration < 0.0 ) return Fail( error, At( ctx, "duration" ) + ": must be 0 or greater" );
        if ( !IsValidEasing( cue.easing ) ) {
            return Fail( error, At( ctx, "easing" ) + ": must be \"linear\" or \"smooth\"" );
        }
    } else if ( cue.action == "rotateTo" ) {
        if ( !cue.rotY ) return Fail( error, At( ctx, "rotY" ) + ": missing required field" );
        if ( !RequireFiniteForSave( static_cast<double>( *cue.rotY ), At( ctx, "rotY" ), error ) ) return false;
        if ( !RequireFiniteForSave( cue.duration, At( ctx, "duration" ), error ) ) return false;
        if ( cue.duration < 0.0 ) return Fail( error, At( ctx, "duration" ) + ": must be 0 or greater" );
        if ( !IsValidEasing( cue.easing ) ) {
            return Fail( error, At( ctx, "easing" ) + ": must be \"linear\" or \"smooth\"" );
        }
    } else if ( cue.action == "setTransform" ) {
        if ( cue.pos && !ValidateVec3ForSave( *cue.pos, At( ctx, "pos" ), error ) ) return false;
        if ( cue.rotY && !RequireFiniteForSave( static_cast<double>( *cue.rotY ), At( ctx, "rotY" ), error ) ) return false;
        if ( cue.scale && !RequireFiniteForSave( static_cast<double>( *cue.scale ), At( ctx, "scale" ), error ) ) return false;
    } else if ( cue.action == "face" ) {
        if ( cue.target.empty() ) return Fail( error, At( ctx, "target" ) + ": missing required field" );
        if ( !ids.count( cue.target ) ) {
            return Fail( error, At( ctx, "target" ) + ": unknown actor '" + cue.target + "'" );
        }
    } else if ( cue.action == "visible" ) {
        // bool は常に有効
    } else if ( cue.action == "event" ) {
        // eventName は文字列として常に書き出せる
    }
    return true;
}

} // namespace

// ---- scenario_internal 補助 ----

namespace scenario_internal {

const char* MotionSetToName( MotionSet set )
{
    switch ( set ) {
    case MotionSet::Default: return "default";
    case MotionSet::Battle: return "battle";
    case MotionSet::Emote: return "emote";
    case MotionSet::WeaponSkill: return "ws";
    }
    return "default";
}

bool MotionSetFromName( std::string_view name, MotionSet* out )
{
    if ( !out ) return false;
    if ( name == "default" ) { *out = MotionSet::Default; return true; }
    if ( name == "battle" ) { *out = MotionSet::Battle; return true; }
    if ( name == "emote" ) { *out = MotionSet::Emote; return true; }
    if ( name == "ws" ) { *out = MotionSet::WeaponSkill; return true; }
    return false;
}

bool JsonToDno( const json::Value& v, const std::string& ctx, Dno* out, std::string* error )
{
    if ( !v.IsString() ) return Fail( error, ctx + ": must be a string in \"ROM-dir-file\" form" );
    Dno dno = 0;
    if ( !ParseDno( v.string, &dno ) ) {
        return Fail( error, ctx + ": invalid dno '" + v.string + "' (expected \"ROM-dir-file\")" );
    }
    *out = dno;
    return true;
}

bool JsonToVec3( const json::Value& v, const std::string& ctx, D3DXVECTOR3* out, std::string* error )
{
    if ( !out ) return Fail( error, ctx + ": internal error (null output)" );
    if ( !v.IsArray() || v.array.size() != 3 ) {
        return Fail( error, ctx + ": must be an array of 3 finite numbers" );
    }
    float vals[3] = { 0.0f, 0.0f, 0.0f };
    for ( int i = 0; i < 3; ++i ) {
        const json::Value& elem = v.array[static_cast<size_t>( i )];
        if ( !elem.IsNumber() || !std::isfinite( elem.number ) ) {
            return Fail( error, ctx + ": must be an array of 3 finite numbers" );
        }
        const float f = static_cast<float>( elem.number );
        if ( !std::isfinite( f ) ) {
            return Fail( error, ctx + ": number is out of range for float" );
        }
        vals[i] = f;
    }
    out->x = vals[0];
    out->y = vals[1];
    out->z = vals[2];
    return true;
}

} // namespace scenario_internal

// ---- Scenario ----

Result Scenario::LoadFile( const char* path, Scenario* out )
{
    Result result;
    if ( !out ) {
        result.ok = false;
        result.message = "scenario output is null";
        return result;
    }
    if ( !path || !*path ) {
        result.ok = false;
        result.message = "invalid scenario path";
        return result;
    }

    std::string text;
    {
        FILE* fp = std::fopen( path, "rb" );
        if ( !fp ) {
            result.ok = false;
            result.message = std::string( "failed to open scenario file: " ) + path;
            return result;
        }
        char buf[4096];
        size_t n = 0;
        while ( ( n = std::fread( buf, 1, sizeof( buf ), fp ) ) > 0 ) {
            text.append( buf, n );
        }
        const bool readError = ( std::ferror( fp ) != 0 );
        std::fclose( fp );
        if ( readError ) {
            result.ok = false;
            result.message = std::string( "failed to read scenario file: " ) + path;
            return result;
        }
    }

    json::Value root;
    std::string error;
    if ( !json::Parse( text, &root, &error ) ) {
        result.ok = false;
        result.message = std::string( "failed to parse scenario '" ) + path + "': " + error;
        return result;
    }
    if ( !root.IsObject() ) {
        result.ok = false;
        result.message = "scenario root must be a JSON object";
        return result;
    }

    Scenario tmp;
    std::set<std::string> ids;

    const json::Value* actorsV = root.Find( "actors" );
    if ( actorsV ) {
        if ( !actorsV->IsArray() ) {
            result.ok = false;
            result.message = "actors: must be an array";
            return result;
        }
        tmp.actors.reserve( actorsV->array.size() );
        for ( size_t i = 0; i < actorsV->array.size(); ++i ) {
            ActorDef actor;
            if ( !ParseActor( actorsV->array[i], static_cast<int>( i ), ids, &actor, &error ) ) {
                result.ok = false;
                result.message = error;
                return result;
            }
            tmp.actors.push_back( std::move( actor ) );
        }
    }

    const json::Value* cuesV = root.Find( "cues" );
    if ( cuesV ) {
        if ( !cuesV->IsArray() ) {
            result.ok = false;
            result.message = "cues: must be an array";
            return result;
        }
        tmp.cues.reserve( cuesV->array.size() );
        for ( size_t i = 0; i < cuesV->array.size(); ++i ) {
            Cue cue;
            if ( !ParseCue( cuesV->array[i], static_cast<int>( i ), ids, &cue, &error ) ) {
                result.ok = false;
                result.message = error;
                return result;
            }
            tmp.cues.push_back( std::move( cue ) );
        }
    }

    *out = std::move( tmp );
    result.ok = true;
    result.message.clear();
    return result;
}

Result Scenario::SaveFile( const char* path ) const
{
    Result result;
    if ( !path || !*path ) {
        result.ok = false;
        result.message = "invalid scenario path";
        return result;
    }

    std::string error;
    {
        std::set<std::string> ids;
        for ( size_t i = 0; i < actors.size(); ++i ) {
            if ( !ValidateActorForSave( actors[i], static_cast<int>( i ), ids, &error ) ) {
                result.ok = false;
                result.message = error;
                return result;
            }
        }
        for ( size_t i = 0; i < cues.size(); ++i ) {
            if ( !ValidateCueForSave( cues[i], static_cast<int>( i ), ids, &error ) ) {
                result.ok = false;
                result.message = error;
                return result;
            }
        }
    }

    json::Value root = json::Value::MakeObject();

    json::Value actorsJson = json::Value::MakeArray();
    for ( size_t i = 0; i < actors.size(); ++i ) {
        json::Value a;
        if ( !SaveActor( actors[i], static_cast<int>( i ), &a, &error ) ) {
            result.ok = false;
            result.message = error;
            return result;
        }
        actorsJson.array.push_back( std::move( a ) );
    }
    root.object.emplace_back( "actors", std::move( actorsJson ) );

    json::Value cuesJson = json::Value::MakeArray();
    for ( size_t i = 0; i < cues.size(); ++i ) {
        json::Value c;
        if ( !SaveCue( cues[i], static_cast<int>( i ), &c, &error ) ) {
            result.ok = false;
            result.message = error;
            return result;
        }
        cuesJson.array.push_back( std::move( c ) );
    }
    root.object.emplace_back( "cues", std::move( cuesJson ) );

    const std::string text = json::Stringify( root, true );

    FILE* fp = std::fopen( path, "wb" );
    if ( !fp ) {
        result.ok = false;
        result.message = std::string( "failed to open scenario file for writing: " ) + path;
        return result;
    }
    const size_t written = std::fwrite( text.data(), 1, text.size(), fp );
    const bool writeOk = ( written == text.size() ) && ( std::fflush( fp ) == 0 );
    const bool closeOk = ( std::fclose( fp ) == 0 );
    if ( !writeOk || !closeOk ) {
        result.ok = false;
        result.message = std::string( "failed to write scenario file: " ) + path;
    }
    return result;
}

} // namespace ewhm
