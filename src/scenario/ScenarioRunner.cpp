// ScenarioRunner の実装（公開 API のみを使用。Core 内部ヘッダには依存しない）。
#include "ewhm/ewhm.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ewhm {

namespace {

constexpr double kPi = 3.14159265358979323846;

// イージング適用後の比率。duration<=0 は 1（終端）。
double EaseRatio( const std::string& easing, double start, double duration, double time )
{
    double t;
    if ( !( duration > 0.0 ) ) {
        t = 1.0;
    } else {
        t = ( time - start ) / duration;
        if ( t < 0.0 ) t = 0.0;
        if ( t > 1.0 ) t = 1.0;
    }
    if ( easing == "smooth" ) return t * t * ( 3.0 - 2.0 * t );
    return t;
}

struct PosInterp {
    bool          active = false;
    double        start = 0.0;
    double        duration = 0.0;
    D3DXVECTOR3   from{};
    D3DXVECTOR3   to{};
    std::string   easing = "linear";
};

struct RotInterp {
    bool          active = false;
    double        start = 0.0;
    double        duration = 0.0;
    float         from = 0.0f;
    float         to = 0.0f;
    std::string   easing = "linear";
};

struct MotionRuntime {
    bool          active = false;
    bool          stopped = false;
    std::string   motion;
    MotionSet     set = MotionSet::Default;
    bool          loop = false;
    float         baseSpeed = 1.0f;
    double        startTime = 0.0;
    double        stopTime = 0.0;
};

struct ActorRuntime {
    ActorDef                   def;
    std::shared_ptr<ModelAsset> asset;
    ModelInstance*             instance = nullptr;
    Transform                  initial;
    Transform                  base;      // 進行中補間の基準（開始時点で確定済みの値）
    bool                       visible = true;
    PosInterp                  pos;
    RotInterp                  rot;
    MotionRuntime              motion;
};

D3DXVECTOR3 PosAt( const ActorRuntime& a, double time )
{
    if ( !a.pos.active ) return a.base.pos;
    const float k = static_cast<float>( EaseRatio( a.pos.easing, a.pos.start, a.pos.duration, time ) );
    const D3DXVECTOR3& f = a.pos.from;
    const D3DXVECTOR3& t = a.pos.to;
    return D3DXVECTOR3( f.x + ( t.x - f.x ) * k,
                        f.y + ( t.y - f.y ) * k,
                        f.z + ( t.z - f.z ) * k );
}

float RotAt( const ActorRuntime& a, double time )
{
    if ( !a.rot.active ) return a.base.rotY;
    const float k = static_cast<float>( EaseRatio( a.rot.easing, a.rot.start, a.rot.duration, time ) );
    return a.rot.from + ( a.rot.to - a.rot.from ) * k;
}

Transform TransformAt( const ActorRuntime& a, double time )
{
    Transform tr = a.base;
    if ( a.pos.active ) tr.pos = PosAt( a, time );
    if ( a.rot.active ) tr.rotY = RotAt( a, time );
    return tr;
}

// 進行中の位置補間を time 時点の値で base に確定して終了する。
void CommitPos( ActorRuntime& a, double time )
{
    if ( !a.pos.active ) return;
    a.base.pos = PosAt( a, time );
    a.pos.active = false;
}

// 進行中の回転補間を time 時点の値で base に確定して終了する。
void CommitRot( ActorRuntime& a, double time )
{
    if ( !a.rot.active ) return;
    a.base.rotY = RotAt( a, time );
    a.rot.active = false;
}

bool SameModel( const ActorDef& a, const ActorDef& b )
{
    if ( a.kind != b.kind ) return false;
    if ( a.kind == ActorKind::PC ) {
        const PcLoadout& x = a.pc;
        const PcLoadout& y = b.pc;
        return x.type == y.type &&
               x.race == y.race && x.face == y.face && x.head == y.head && x.body == y.body &&
               x.hands == y.hands && x.legs == y.legs && x.feet == y.feet &&
               x.weaponR == y.weaponR && x.weaponL == y.weaponL && x.weaponRanged == y.weaponRanged;
    }
    return a.npc.body == b.npc.body;
}

} // namespace

struct ScenarioRunner::Impl {
    Scene&                          m_scene;
    EngineConfig                    m_config;
    AssetResolver                   m_resolver;
    std::string                     m_path;
    Scenario                        m_scenario;
    std::vector<ActorRuntime>       m_actors;
    std::vector<ModelInstance*>     m_ownedInstances;
    double                          m_time = 0.0;
    double                          m_speed = 1.0;
    bool                            m_playing = false;
    std::function<void( const char*, const char* )> m_eventCb;
    std::vector<size_t>             m_cueOrder;   // ソート済み cue のインデックス
    size_t                          m_nextCue = 0; // m_cueOrder 内の次に適用する位置

    Impl( Scene& scene, const EngineConfig& config, AssetResolver resolver )
        : m_scene( scene ), m_config( config ), m_resolver( std::move( resolver ) )
    {
    }

    ~Impl()
    {
        DestroyOwnedInstances();
    }

    void LogWarning( const std::string& msg ) const
    {
        if ( !m_config.onLog ) return;
        try {
            m_config.onLog( LogLevel::Warning, msg.c_str() );
        } catch ( ... ) {
        }
    }

    std::shared_ptr<ModelAsset> ResolveAsset( const ActorDef& def, Result* res ) const
    {
        if ( m_resolver ) return m_resolver( def, m_config, res );
        if ( def.kind == ActorKind::PC ) return ModelAsset::LoadPC( m_config, def.pc, res );
        return ModelAsset::LoadNPC( m_config, def.npc, res );
    }

    ActorRuntime* FindActor( const std::string& id )
    {
        for ( ActorRuntime& a : m_actors ) {
            if ( a.def.id == id ) return &a;
        }
        return nullptr;
    }

    double CueKey( size_t i ) const
    {
        const double t = m_scenario.cues[i].time;
        return std::isfinite( t ) ? t : std::numeric_limits<double>::max();
    }

    void RebuildCueOrder()
    {
        const size_t n = m_scenario.cues.size();
        m_cueOrder.resize( n );
        for ( size_t i = 0; i < n; ++i ) m_cueOrder[i] = i;
        std::stable_sort( m_cueOrder.begin(), m_cueOrder.end(),
                          [this]( size_t a, size_t b ) { return CueKey( a ) < CueKey( b ); } );
    }

    // GetScenario() 経由で cues が編集された可能性を検出し、並びが不正なら再構築する。
    // refTime 以前の cue は適用済みとみなし、m_nextCue を最初の未適用位置へ合わせる。
    void RefreshCueOrder( double refTime )
    {
        const size_t n = m_scenario.cues.size();
        bool valid = ( m_cueOrder.size() == n );
        if ( valid ) {
            for ( size_t i = 0; i < n; ++i ) {
                if ( m_cueOrder[i] >= n ) { valid = false; break; }
            }
        }
        if ( valid ) {
            for ( size_t i = 1; i < n; ++i ) {
                if ( CueKey( m_cueOrder[i - 1] ) > CueKey( m_cueOrder[i] ) ) { valid = false; break; }
            }
        }
        if ( !valid ) {
            // 再構築前の m_nextCue==0 は「まだ 1 件も適用していない」ことを意味する
            // （時刻 0 で未再生のまま cues が編集された場合に t=0 の cue を落とさない）。
            const bool noneApplied = ( m_nextCue == 0 && !( refTime > 0.0 ) );
            RebuildCueOrder();
            m_nextCue = 0;
            if ( !noneApplied ) {
                while ( m_nextCue < m_cueOrder.size() &&
                        CueKey( m_cueOrder[m_nextCue] ) <= refTime ) {
                    ++m_nextCue;
                }
            }
        } else if ( m_nextCue > n ) {
            m_nextCue = n;
        }
    }

    void DestroyOwnedInstances()
    {
        for ( ModelInstance* inst : m_ownedInstances ) {
            if ( inst ) m_scene.RemoveInstance( *inst );
        }
        m_ownedInstances.clear();
        for ( ActorRuntime& a : m_actors ) a.instance = nullptr;
    }

    void ResetRuntimeStates()
    {
        for ( ActorRuntime& a : m_actors ) {
            a.base = a.initial;
            a.visible = true;
            a.pos = PosInterp{};
            a.rot = RotInterp{};
            a.motion = MotionRuntime{};
            a.instance = nullptr;
        }
    }

    void CreateInstances()
    {
        m_ownedInstances.clear();
        for ( ActorRuntime& a : m_actors ) {
            a.instance = nullptr;
            if ( !a.asset ) continue;
            ModelInstance& inst = m_scene.AddInstance( a.asset, a.initial );
            inst.transform = a.initial;
            inst.SetVisible( a.visible );
            a.instance = &inst;
            m_ownedInstances.push_back( &inst );
        }
    }

    void RebuildInstances()
    {
        DestroyOwnedInstances();
        ResetRuntimeStates();
        CreateInstances();
    }

    void SyncTransforms( double time )
    {
        for ( ActorRuntime& a : m_actors ) {
            if ( !a.instance ) continue;
            a.instance->transform = TransformAt( a, time );
            a.instance->SetVisible( a.visible );
        }
    }

    // cue を cue.time 時点の状態に適用する。
    // live=true: 再生中の Update 経路（AnimationPlayer 操作・イベント発火を行う）。
    // live=false: Seek の解析的再適用（イベントは発火せず、モーション状態は最終段でまとめて反映）。
    void ApplyCue( const Cue& cue, bool live )
    {
        if ( cue.action == "event" ) {
            if ( live && m_eventCb ) {
                const std::string actor = cue.actor;
                const std::string eventName = cue.eventName;
                try {
                    m_eventCb( actor.c_str(), eventName.c_str() );
                } catch ( ... ) {
                }
            }
            return;
        }

        ActorRuntime* ap = FindActor( cue.actor );
        if ( !ap ) return;
        ActorRuntime& a = *ap;

        if ( cue.action == "moveTo" ) {
            CommitPos( a, cue.time );
            if ( !cue.pos ) return;
            if ( !( cue.duration > 0.0 ) ) {
                a.base.pos = *cue.pos;
                a.pos.active = false;
                return;
            }
            a.pos.active = true;
            a.pos.start = cue.time;
            a.pos.duration = cue.duration;
            a.pos.from = a.base.pos;
            a.pos.to = *cue.pos;
            a.pos.easing = cue.easing;
        } else if ( cue.action == "rotateTo" ) {
            CommitRot( a, cue.time );
            if ( !cue.rotY ) return;
            if ( !( cue.duration > 0.0 ) ) {
                a.base.rotY = *cue.rotY;
                a.rot.active = false;
                return;
            }
            a.rot.active = true;
            a.rot.start = cue.time;
            a.rot.duration = cue.duration;
            a.rot.from = a.base.rotY;
            a.rot.to = *cue.rotY;
            a.rot.easing = cue.easing;
        } else if ( cue.action == "setTransform" ) {
            CommitPos( a, cue.time );
            CommitRot( a, cue.time );
            if ( cue.pos ) a.base.pos = *cue.pos;
            if ( cue.rotY ) a.base.rotY = *cue.rotY;
            if ( cue.scale ) a.base.scale = *cue.scale;
        } else if ( cue.action == "face" ) {
            CommitRot( a, cue.time );
            const D3DXVECTOR3 selfPos = PosAt( a, cue.time );
            D3DXVECTOR3 targetPos = selfPos;
            if ( cue.target != a.def.id ) {
                if ( const ActorRuntime* target = FindActor( cue.target ) ) {
                    targetPos = PosAt( *target, cue.time );
                }
            }
            const double dx = static_cast<double>( targetPos.x ) - static_cast<double>( selfPos.x );
            const double dz = static_cast<double>( targetPos.z ) - static_cast<double>( selfPos.z );
            float rot = 0.0f;
            if ( dx != 0.0 || dz != 0.0 ) {
                rot = static_cast<float>( std::atan2( dx, dz ) * 180.0 / kPi );
            }
            a.base.rotY = rot;
        } else if ( cue.action == "visible" ) {
            a.visible = cue.visible;
            if ( a.instance ) a.instance->SetVisible( cue.visible );
        } else if ( cue.action == "play" ) {
            // モーションの存在を live / Seek 共通で事前検証する（Core の Play と同じ 3 文字キー照合）。
            // 見つからない場合は既存のモーション状態を変更しない（live では再生中のアニメーションも維持）。
            bool motionExists = false;
            if ( a.instance ) {
                const std::shared_ptr<ModelAsset>& asset = a.instance->GetAsset();
                if ( asset ) {
                    const Result ensure = asset->EnsureMotionSet( cue.motionSet );
                    if ( !ensure.ok ) {
                        LogWarning( "ScenarioRunner: failed to load motion set for actor '" +
                                    a.def.id + "': " + ensure.message );
                    } else {
                        const std::string key = cue.motion.substr( 0, 3 );
                        for ( const std::string& n : asset->GetMotionNames( cue.motionSet ) ) {
                            if ( n == key ) { motionExists = true; break; }
                        }
                    }
                }
            }
            if ( !motionExists ) {
                LogWarning( "ScenarioRunner: failed to play motion '" + cue.motion +
                            "' for actor '" + a.def.id + "'" );
                return;
            }

            const MotionRuntime prev = a.motion;
            a.motion.active = true;
            a.motion.stopped = false;
            a.motion.motion = cue.motion;
            a.motion.set = cue.motionSet;
            a.motion.loop = cue.loop;
            a.motion.baseSpeed = cue.speed;
            a.motion.startTime = cue.time;
            a.motion.stopTime = 0.0;
            if ( live && a.instance ) {
                PlayOptions opt;
                opt.set = cue.motionSet;
                opt.loop = cue.loop;
                opt.speed = static_cast<float>( cue.speed );
                bool played = false;
                try {
                    played = a.instance->animation().Play( cue.motion, opt );
                } catch ( ... ) {
                    played = false;
                }
                if ( !played ) {
                    a.motion = prev;   // 再生に失敗した場合は実行時状態も元に戻す
                    LogWarning( "ScenarioRunner: failed to play motion '" + cue.motion +
                                "' for actor '" + a.def.id + "'" );
                }
            }
        } else if ( cue.action == "stop" ) {
            if ( a.motion.active && !a.motion.stopped ) {
                a.motion.stopped = true;
                a.motion.stopTime = cue.time;
                if ( live && a.instance ) a.instance->animation().Stop();
            }
        }
    }

    void ApplyMotionStates( double t )
    {
        for ( ActorRuntime& a : m_actors ) {
            if ( !a.instance || !a.motion.active ) continue;
            AnimationPlayer& anim = a.instance->animation();
            PlayOptions opt;
            opt.set = a.motion.set;
            opt.loop = a.motion.loop;
            opt.speed = a.motion.baseSpeed;
            const bool stopped = a.motion.stopped;
            const double refTime = stopped ? a.motion.stopTime : t;
            double evalTime = ( refTime - a.motion.startTime ) * static_cast<double>( a.motion.baseSpeed );
            if ( !std::isfinite( evalTime ) ) {
                LogWarning( "ScenarioRunner: non-finite animation time for actor '" + a.def.id +
                            "'; clamping to 0" );
                evalTime = 0.0;
            }
            if ( !anim.Play( a.motion.motion, opt ) ) {
                LogWarning( "ScenarioRunner: failed to play motion '" + a.motion.motion +
                            "' for actor '" + a.def.id + "'" );
                continue;
            }
            anim.Seek( evalTime );
            if ( stopped ) anim.Stop();
        }
    }

    Result LoadInternal( const std::string& path )
    {
        Result result;
        Scenario tmp;
        try {
            result = Scenario::LoadFile( path.c_str(), &tmp );
        } catch ( ... ) {
            result.ok = false;
            result.message = "failed to load scenario: " + path;
        }
        if ( !result.ok ) return result;

        struct Entry {
            ActorDef                    def;
            std::shared_ptr<ModelAsset> asset;
        };
        std::vector<Entry> entries;
        entries.reserve( tmp.actors.size() );

        // 新シナリオの全 actor の asset を解決・検証してから旧状態を破棄する
        for ( const ActorDef& def : tmp.actors ) {
            Result ar;
            ar.ok = true;
            std::shared_ptr<ModelAsset> asset;
            try {
                asset = ResolveAsset( def, &ar );
            } catch ( ... ) {
                asset.reset();
                ar.ok = false;
                ar.message = "Failed to load actor '" + def.id + "'";
            }
            if ( !asset ) {
                result.ok = false;
                result.message = !ar.message.empty() ? ar.message
                                                     : ( "Failed to load actor '" + def.id + "'" );
                return result;
            }
            Entry e;
            e.def = def;
            e.asset = std::move( asset );
            entries.push_back( std::move( e ) );
        }

        DestroyOwnedInstances();
        m_scenario = std::move( tmp );
        m_path = path;
        m_actors.clear();
        m_actors.reserve( entries.size() );
        for ( Entry& e : entries ) {
            ActorRuntime ar;
            ar.def = std::move( e.def );
            ar.asset = std::move( e.asset );
            ar.initial = ar.def.transform;
            m_actors.push_back( std::move( ar ) );
        }
        m_time = 0.0;
        m_playing = false;
        m_nextCue = 0;
        RebuildCueOrder();
        RebuildInstances();
        result.ok = true;
        result.message.clear();
        return result;
    }

    void ResetInternal()
    {
        // GetScenario() 経由の actors 編集を反映しつつ、同じ actor 定義なら asset を再利用する
        std::vector<ActorRuntime> next;
        next.reserve( m_scenario.actors.size() );
        for ( const ActorDef& def : m_scenario.actors ) {
            ActorRuntime ar;
            ar.def = def;
            ar.initial = def.transform;

            const ActorRuntime* prev = nullptr;
            for ( const ActorRuntime& old : m_actors ) {
                if ( old.def.id == def.id ) { prev = &old; break; }
            }
            if ( prev && SameModel( prev->def, def ) ) {
                ar.asset = prev->asset;
            } else {
                Result res;
                try {
                    ar.asset = ResolveAsset( def, &res );
                } catch ( ... ) {
                    ar.asset.reset();
                }
                if ( !ar.asset && prev ) {
                    LogWarning( "ScenarioRunner: failed to resolve actor '" + def.id +
                                "'; keeping previous asset" );
                    ar.asset = prev->asset;
                } else if ( !ar.asset ) {
                    LogWarning( "ScenarioRunner: failed to resolve actor '" + def.id + "'" );
                }
            }
            next.push_back( std::move( ar ) );
        }

        DestroyOwnedInstances();
        m_actors = std::move( next );
        m_time = 0.0;
        m_playing = false;
        m_nextCue = 0;
        RebuildCueOrder();
        RebuildInstances();
    }

    void SeekInternal( double t )
    {
        if ( std::isnan( t ) ) return;
        if ( t < 0.0 ) t = 0.0;
        if ( !std::isfinite( t ) ) return;

        RebuildCueOrder();
        RebuildInstances();

        size_t i = 0;
        for ( ; i < m_cueOrder.size(); ++i ) {
            const Cue& cue = m_scenario.cues[m_cueOrder[i]];
            if ( !( cue.time <= t ) ) break;
            ApplyCue( cue, false );
        }

        SyncTransforms( t );
        ApplyMotionStates( t );
        m_time = t;
        m_nextCue = i;
    }

    void UpdateInternal( double dt )
    {
        if ( !m_playing ) return;
        if ( !( dt > 0.0 ) ) dt = 0.0;   // 負値・NaN は 0 扱い
        const double newTime = m_time + dt * m_speed;
        if ( !std::isfinite( newTime ) ) return;

        // GetScenario() 経由の cues 編集で並びが stale になっていたら再構築する
        RefreshCueOrder( m_time );

        double cur = m_time;
        while ( m_nextCue < m_cueOrder.size() ) {
            // イベントコールバック等で cues が編集された場合に備えて毎回妥当性を確認する
            if ( m_cueOrder.size() != m_scenario.cues.size() ||
                 m_cueOrder[m_nextCue] >= m_scenario.cues.size() ) {
                RefreshCueOrder( cur );
                if ( m_nextCue >= m_cueOrder.size() ) break;
                continue;
            }
            const size_t cueIndex = m_cueOrder[m_nextCue];
            const Cue& cue = m_scenario.cues[cueIndex];
            if ( !( cue.time <= newTime ) ) break;
            if ( cue.time > cur ) {
                m_scene.Update( cue.time - cur );
                cur = cue.time;
            }
            ApplyCue( cue, true );
            ++m_nextCue;
        }
        if ( newTime > cur ) {
            m_scene.Update( newTime - cur );
        }
        SyncTransforms( newTime );
        m_time = newTime;
    }

    void SetSpeedInternal( double speed )
    {
        if ( !std::isfinite( speed ) || !( speed > 0.0 ) ) speed = 0.0;
        m_speed = speed;
        // 速度スケールは Update のシナリオ時刻進行 (dt * m_speed) 側で掛かるため、
        // ここで AnimationPlayer の速度を書き換える必要はない。
    }
};

ScenarioRunner::ScenarioRunner( Scene& scene, const EngineConfig& config, AssetResolver resolver )
    : m_impl( std::make_unique<Impl>( scene, config, std::move( resolver ) ) )
{
}

ScenarioRunner::~ScenarioRunner() = default;

Result ScenarioRunner::LoadFile( const char* path )
{
    Result result;
    if ( !path || !*path ) {
        result.ok = false;
        result.message = "invalid scenario path";
        return result;
    }
    if ( !m_impl ) {
        result.ok = false;
        result.message = "ScenarioRunner is empty";
        return result;
    }
    const std::string p( path );
    try {
        return m_impl->LoadInternal( p );
    } catch ( ... ) {
        result.ok = false;
        result.message = "failed to load scenario: " + p;
        return result;
    }
}

Result ScenarioRunner::Reload()
{
    Result result;
    if ( !m_impl || m_impl->m_path.empty() ) {
        result.ok = false;
        result.message = "no scenario file loaded";
        return result;
    }
    const std::string p = m_impl->m_path;
    try {
        return m_impl->LoadInternal( p );
    } catch ( ... ) {
        result.ok = false;
        result.message = "failed to reload scenario: " + p;
        return result;
    }
}

void ScenarioRunner::Reset()
{
    if ( !m_impl ) return;
    try {
        m_impl->ResetInternal();
    } catch ( ... ) {
    }
}

void ScenarioRunner::Seek( double seconds )
{
    if ( !m_impl ) return;
    try {
        m_impl->SeekInternal( seconds );
    } catch ( ... ) {
    }
}

void ScenarioRunner::Play()
{
    if ( m_impl ) m_impl->m_playing = true;
}

void ScenarioRunner::Pause()
{
    if ( m_impl ) m_impl->m_playing = false;
}

void ScenarioRunner::SetSpeed( double speed )
{
    if ( !m_impl ) return;
    m_impl->SetSpeedInternal( speed );
}

void ScenarioRunner::Update( double dt )
{
    if ( !m_impl ) return;
    try {
        m_impl->UpdateInternal( dt );
    } catch ( ... ) {
    }
}

void ScenarioRunner::SetEventCallback( std::function<void( const char* actor, const char* name )> cb )
{
    if ( m_impl ) m_impl->m_eventCb = std::move( cb );
}

Scenario& ScenarioRunner::GetScenario()
{
    return m_impl->m_scenario;
}

} // namespace ewhm
