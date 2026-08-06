#pragma once

#include <array>
#include <cstdint>

#include <glm/glm.hpp>

namespace engine::scene {

class OceanFftPlanSimulation;

// GPU whitewater particle system (first ticket: Break Event Field + surface
// velocity + GPU particles, see .omo/plans/whitewater_break_event_field.md).
//
// Stage A (this file): frequency-domain surface velocity.
//   animatedSpectrum (ocean) -> whitewater_velocity_spectrum.comp (i*omegaQ*H)
//   -> velocitySpectrum -> 2D IFFT (reuses ocean_fft_plan_fft.comp) ->
//   whitewater_velocity_assemble.comp (checkerboard removal) -> velocityTex_
//
// The velocity phase is derived from the EXACT same quantized angular
// frequency as ocean_fft_plan_update.comp, so it is the analytic time
// derivative of the displacement field — no finite differences, no periodic
// wrap-around artifacts.
//
// Stage B (this file): Break Event Field.
//   velocityTex_ + displacement/slope/foam (ocean) ->
//   whitewater_break_field.comp -> breakFieldTex_ ping-pong + breakEnergyTex_
//   -> whitewater_break_state.comp (hysteresis) -> breakStateTex_ ping-pong
class OceanWhitewaterSimulation {
public:
    static constexpr int kFftSize        = 1024;
    static constexpr int kLog2FftSize    = 10;
    static constexpr int kCascadeCount   = 4;
    static constexpr int kVelocitySlices = 8;   // 2 packed layers per cascade
    static constexpr int kStateSize      = 256; // low-res event state grid
    static constexpr int kBreakVisualCount = 6; // compression/crestness/onset/sustained/energy/state
    static constexpr int kMaxParticles   = 65536;
    // Spawn requests are staged in a bounded ring buffer between the emit
    // and update passes (per-frame cap; excess spawns are dropped).
    static constexpr int kSpawnRequestCap = 4096;
    // Per-frame impact events (ocean collision response) appended by the
    // update pass and drawn as instanced quads by the render pass.
    static constexpr int kMaxImpactEvents = 4096;

    // ------------------------------------------------------------------
    // GPU particle (std430 layout, 64 bytes — must match shader structs
    // exactly (4x vec4 std430)). Each row is one vec4: position+life /
    // velocity+maxLife / size,rotation,type,seed / auxiliary (x=inversion
    // residual, y=per-type state, zw reserved).
    // ------------------------------------------------------------------
    struct Particle {
        float px = 0.0f, py = 0.0f, pz = 0.0f, life = 0.0f;    // world position + remaining life (s)
        float vx = 0.0f, vy = 0.0f, vz = 0.0f, maxLife = 1.0f;  // world velocity (m/s) + initial life (s)
        float size = 0.1f, rotation = 0.0f;                     // billboard half-size (m) + rotation (rad)
        unsigned int type = 0, seed = 0;                        // 0=spray 1=spume 2=mist + hash seed
        float aux0 = 0.0f, aux1 = 0.0f, aux2 = 0.0f, aux3 = 0.0f;  // aux0=inversion residual, aux1=per-type state
    };

    // ------------------------------------------------------------------
    // Impact event (std430 layout, 32 bytes = 2x vec4, must match the
    // shader structs exactly): positionEnergy (xyz = impact point, w =
    // impact energy) + velocityType (xyz = impact velocity, w = type).
    // ------------------------------------------------------------------
    struct ImpactEvent {
        glm::vec4 positionEnergy;   // xyz = impact position, w = impact energy
        glm::vec4 velocityType;     // xyz = impact velocity, w = particle type
    };

    // Alive-list alive/dead indices; counters (uint[12]):
    //   0 = aliveCur (alive count on the update pass input side)
    //   1 = aliveNext (append counter for the alive list being built)
    //   2 = deadTop (stack pointer, init = kMaxParticles)
    //   3 = spawnCount (spawn requests appended to spawnRequestBuf)
    //   4 = sprayEmitted, 5 = spumeEmitted, 6 = mistEmitted,
    //   7 = activeEvents, 8 = impactCount, 9 = inversionMaxResidual,
    //   10 = drawInstanceMirror, 11 = reserved.
    static constexpr int kCounterAlive = 0;
    static constexpr int kCounterAliveNext = 1;
    static constexpr int kCounterDeadTop = 2;
    static constexpr int kCounterSpawn = 3;
    static constexpr int kCounterSpray = 4;
    static constexpr int kCounterSpume = 5;
    static constexpr int kCounterMist = 6;
    static constexpr int kCounterActiveEvents = 7;
    static constexpr int kCounterImpacts = 8;
    static constexpr int kCounterInversionResidual = 9;
    static constexpr int kCounterDraw = 10;
    static constexpr int kCounterReserved = 11;
    static constexpr int kCounterCount = 12;

    // ------------------------------------------------------------------
    // Break Event Field + event state parameters (whitewater plan ticket 1).
    // ------------------------------------------------------------------
    struct BreakFieldParams {
        // jacobianRelease 0.8 = the legacy foam threshold (0.8 with jitter),
        // keeping the compression band's coverage equivalent for foam.
        float jacobianRelease  = 0.8f;   // J above this: no compression
        float jacobianHard     = 0.5f;   // J below this: full compression (HARD < RELEASE)
        float curvatureMin     = 0.005f; // crestness smoothstep lower bound (1/m)
        float curvatureMax     = 0.075f; // crestness smoothstep upper bound (1/m)
        float speedMin         = 0.5f;   // speedFactor lower bound (m/s)
        float speedMax         = 3.0f;   // speedFactor upper bound (m/s)
        float compressionPower = 1.0f;   // sustained energy compression exponent
        float crestPower       = 1.0f;   // sustained energy crestness exponent
        float onsetGain        = 0.1f;   // burst energy onset gain
        float enterThreshold   = 0.10f;  // event enter hysteresis (energy)
        float exitThreshold    = 0.03f;  // event exit hysteresis (energy), < enter
        float filterAlpha      = 0.5f;   // state energy exponential smoothing
    };

    // ------------------------------------------------------------------
    // Particle emission parameters (whitewater plan ticket 1, section 4-6).
    // ------------------------------------------------------------------
    struct EmitParams {
        // breakEnergy saturates near ~0.001 mean / ~0.1 peak, so the spawn
        // rate must be large for a visible particle density (p =
        // 1-exp(-spawnRate*energy*dt)).
        float spawnRate           = 2000.0f;  // particles/s per unit breakEnergy
        int   candidatesPerCell   = 4;      // blue-noise candidates per state cell
        float coneAngle           = 0.6f;   // rad, spawn cone half-angle around normal
        float normalImpulseMin    = 0.5f;   // m/s, normal impulse at energy 0
        float normalImpulseMax    = 3.5f;   // m/s, normal impulse at energy 1
        float tangentImpulseMin   = 0.5f;   // m/s, tangential (flow) impulse at energy 0
        float tangentImpulseMax   = 2.5f;   // m/s, tangential (flow) impulse at energy 1
        float turbulenceImpulse   = 0.4f;   // m/s, random cone turbulence strength
        float sprayLifeMin        = 1.2f;
        float sprayLifeMax        = 3.5f;
        float spumeLifeMin        = 0.4f;
        float spumeLifeMax        = 1.4f;
        float mistLifeMin         = 3.0f;
        float mistLifeMax         = 8.0f;
        float spraySize           = 0.04f;  // billboard half-size (m)
        float spumeSize           = 0.18f;
        float mistSize            = 0.9f;
    };

    // ------------------------------------------------------------------
    // Particle physics parameters (whitewater plan ticket 2, section 5).
    // Per-type arrays: x=spray, y=spume, z=mist.
    // ------------------------------------------------------------------
    struct PhysicsParams {
        float linearDrag[3]         = {0.25f, 0.0f, 0.0f};   // linear drag (1/s)
        float quadraticDrag[3]      = {0.08f, 0.0f, 0.0f};   // quadratic drag (1/m)
        float dragResponse[3]       = {0.0f, 4.5f, 8.0f};    // wind force multiplier (spume/mist catch the wind)
        float gravityScale[3]       = {1.0f, 0.4f, 0.08f};   // gravity scale (mist ~ neutral buoyancy)
        float surfaceInheritance[3] = {0.0f, 0.6f, 0.0f};    // surface velocity inheritance (spume rides the flow)
        float turbulenceStrength[3] = {0.1f, 0.4f, 0.75f};   // curl-noise turbulence strength
        float mistUpdraft           = 0.4f;                  // upward drift for mist (m/s)
        float maxFallSpeed          = 25.0f;                 // terminal velocity (m/s)
    };

    // ------------------------------------------------------------------
    // Ocean collision parameters (ticket 2): particle-surface collision via
    // the choppy-map inversion (same fixed-point iteration as the boat
    // surface query), near/far iteration count blend, and the impact-event
    // response. maxSubstepDt / maxSubsteps bound the substep integrator.
    // ------------------------------------------------------------------
    struct CollisionParams {
        float collisionEpsilon   = 0.01f;   // surface collision envelope (m)
        int   inversionIterNear  = 3;       // choppy-map inversion iterations near camera
        int   inversionIterFar   = 2;       // inversion iterations far from camera
        float inversionNearDist  = 30.0f;   // near/far inversion blend distance (m)
        float impactMassScale    = 1.0f;    // impact event energy scale
        float maxSubstepDt       = 1.0f / 60.0f;
        int   maxSubsteps        = 3;
    };

    // Curl-noise advection of the turbulence force (ticket 2).
    struct NoiseParams {
        float noiseFrequency = 0.5f;   // world-space noise scale (1/m)
        float noiseSpeed     = 1.2f;   // noise advection speed
    };

    // Distance/emission LOD (ticket 2): near/mid/far bands set particle
    // quality and the per-frame spawn budget.
    struct LodParams {
        float nearDist      = 25.0f;    // near band distance (m)
        float midDist       = 70.0f;    // mid band distance (m)
        float spawnBudget   = 1500.0f;  // per-frame spawn cap near the camera
        float mistMidFactor = 0.3f;     // mist spawn scale in the mid band
    };

    // Physics subsystem toggles (ticket 2 debug).
    struct DebugToggles {
        int enableGravity    = 1;
        int enableDrag       = 1;
        int enableWind       = 1;
        int enableTurbulence = 1;
        int enableCollision  = 1;
        int enableSubsteps   = 1;
    };

    // ------------------------------------------------------------------
    // Render debug parameters (ticket 2): draw modes for the particle
    // render pass. colorMode: 0=type, 1=inversion residual (aux0),
    // 2=LOD class.
    // ------------------------------------------------------------------
    struct RenderDebugParams {
        bool  typeColor         = true;
        bool  velocityLines     = false;
        float lineScale         = 0.5f;
        bool  curlLines         = false;
        int   colorMode         = 0;    // 0=type 1=inversion residual 2=LOD class
        bool  showImpacts       = false;
        bool  impactEnergyColor = true;
        float time              = 0.0f;
    };

    void initialize();
    void shutdown();

    // Computes velocityTex_ from the ocean's current animated spectrum.
    // simTime is the scaled absolute simulation time (time * timeScale),
    // matching the wave phase evolution base.
    void updateVelocity(const OceanFftPlanSimulation& ocean, float simTime);
    // Computes the Break Event Field (breakFieldTex_/breakEnergyTex_) and
    // the temporal event state (breakStateTex_) from the current wave state.
    void updateBreakField(const OceanFftPlanSimulation& ocean, float deltaTime);
    // GPU particle stage: spawns new particles from the event state into a
    // staging buffer (emit pass), commits them and integrates the alive list
    // with ocean collision (update pass), then refreshes the indirect draw
    // arguments. simTime is the scaled absolute simulation time (same base
    // as updateVelocity). All simulation state stays in SSBOs (no CPU
    // readback). Flow: zero counters[1]/[3]/[8] -> emit -> update ->
    // drawargs -> aliveIndex_^=1.
    void updateParticles(const OceanFftPlanSimulation& ocean, float deltaTime,
                         float simTime, float windSpeed, float windDirection,
                         const glm::vec3& cameraPos);

    // Renders the alive particles as instanced quad billboards into the
    // current framebuffer (called after the ocean pass, before bloom).
    // params selects the draw mode: type/velocity-line/curl-line debug
    // lines, per-type/inversion-residual/LOD-class coloring and the impact
    // point quads.
    void renderParticles(const glm::mat4& viewProj, const glm::vec3& cameraRight,
                         const glm::vec3& cameraUp, const glm::vec3& cameraPos,
                         const RenderDebugParams& params);

    // Debug readback for the ImGui counters (async fence pattern); the
    // returned array is {alive, deadTop, spray, spume, mist, activeEvents,
    // spawnCount, impactCount, inversionMaxResidual}.
    bool readParticleCounters(std::array<unsigned int, 9>& out) const;

    unsigned int velocityTexture() const { return velocityTex_; }
    // Per-cascade RGBA8 debug visualization (hue = flow direction, alpha =
    // horizontal speed), ImGui-compatible 2D texture.
    unsigned int velocityVisualTexture(int cascade) const {
        return cascade >= 0 && cascade < kCascadeCount ? velocityVisualTex_[cascade] : 0;
    }
    // Current break field (R=compression, G=crestness, B=onset, A=sustained).
    unsigned int breakFieldTexture() const { return breakFieldTex_[breakFieldIndex_]; }
    unsigned int breakEnergyTexture() const { return breakEnergyTex_; }
    // Current event state (R=filtered energy, G=age, B=cooldown, A=active).
    unsigned int breakStateTexture() const { return breakStateTex_[breakStateIndex_]; }
    // 6 RGBA8 debug views: 0=compression 1=crestness 2=onset 3=sustained
    // 4=breakEnergy 5=event state (active).
    unsigned int breakFieldVisualTexture(int index) const {
        return index >= 0 && index < kBreakVisualCount ? breakFieldVisualTex_[index] : 0;
    }

    BreakFieldParams&   breakFieldParams()   { return breakField_; }
    const BreakFieldParams& breakFieldParams() const { return breakField_; }
    EmitParams&         emitParams()         { return emit_; }
    const EmitParams&   emitParams() const   { return emit_; }
    PhysicsParams&      physicsParams()      { return physics_; }
    const PhysicsParams& physicsParams() const { return physics_; }
    CollisionParams&    collisionParams()    { return collision_; }
    const CollisionParams& collisionParams() const { return collision_; }
    NoiseParams&        noiseParams()        { return noise_; }
    const NoiseParams&  noiseParams() const  { return noise_; }
    LodParams&          lodParams()          { return lod_; }
    const LodParams&    lodParams() const    { return lod_; }
    DebugToggles&       debugToggles()       { return debugToggles_; }
    const DebugToggles& debugToggles() const { return debugToggles_; }

    bool initialized() const { return initialized_; }

private:
    void createTextures();
    void destroyTextures();
    void buildPrograms();
    void runFFT2D(unsigned int src, unsigned int dst, int size, int log2, int layers);
    void dispatchVelocitySpectrum(const OceanFftPlanSimulation& ocean, int cascade);
    void dispatchVelocityAssemble(int cascade);
    void dispatchVelocityVisual(int cascade, float speedGain);
    void dispatchBreakField(const OceanFftPlanSimulation& ocean, int cascade,
                            float deltaTime);
    void dispatchBreakState(int cascade, float deltaTime);
    void dispatchFieldVisual(unsigned int source, int size, int cascade,
                             int channel, float scale, int visualIndex);
    void createParticleSSBOs();
    void destroyParticleSSBOs();
    void dispatchParticleUpdate(const OceanFftPlanSimulation& ocean, float deltaTime,
                                float simTime, float windSpeed, float windDirection,
                                const glm::vec3& cameraPos);
    void dispatchParticleEmit(const OceanFftPlanSimulation& ocean, float deltaTime,
                              float simTime, float windSpeed, float windDirection,
                              const glm::vec3& cameraPos);
    void dispatchDrawArgs();
    void createRenderResources();
    void destroyRenderResources();
    void buildRenderProgram();
    // One-shot readback statistics for OPENGL_ENGINE_WHITEWATER_DIAGNOSTICS=1
    // (no NaN/Inf, sane magnitudes, non-zero horizontal motion).
    void runVelocityDiagnostics();

    // GL resources
    unsigned int velocitySpectrumTex_ = 0;   // 1024x1024x8 RGBA32F (packed i*w*H)
    unsigned int velocityWorkA_       = 0;   // 1024x1024x8 RGBA32F (IFFT scratch)
    unsigned int velocityWorkB_       = 0;   // 1024x1024x8 RGBA32F (IFFT result)
    unsigned int velocityTex_         = 0;   // 1024x1024x4 RGBA16F (Vx,Vy,Vz)
    unsigned int velocityVisualTex_[kCascadeCount] = {0, 0, 0, 0};   // RGBA8 2D
    // Break Event Field: ping-pong (R=compression,G=crestness,B=onset,
    // A=sustained) + breakEnergy (RGBA16F, R channel used).
    unsigned int breakFieldTex_[2]    = {0, 0};   // 1024x1024x4 RGBA16F
    int breakFieldIndex_              = 0;
    unsigned int breakEnergyTex_      = 0;        // 1024x1024x4 RGBA16F
    // Event state: low-res ping-pong (R=filtered,G=age,B=cooldown,A=active).
    unsigned int breakStateTex_[2]    = {0, 0};   // 256x256x4 RGBA16F
    int breakStateIndex_              = 0;
    unsigned int breakFieldVisualTex_[kBreakVisualCount] = {};  // RGBA8 2D

    // Particle system SSBOs.
    unsigned int particlePool_      = 0;   // Particle[kMaxParticles] (64B each)
    unsigned int aliveList_[2]      = {0, 0};  // uint[kMaxParticles] ping-pong
    unsigned int deadList_          = 0;   // uint[kMaxParticles] stack
    unsigned int spawnRequestBuf_   = 0;   // Particle[kSpawnRequestCap] staging
    unsigned int impactEventBuf_    = 0;   // ImpactEvent[kMaxImpactEvents]
    unsigned int countersSSBO_      = 0;   // uint[kCounterCount]
    unsigned int drawArgsSSBO_      = 0;   // uint[15] indirect draw args
    int aliveIndex_                 = 0;

    unsigned int velocitySpectrumProgram_  = 0;
    unsigned int velocityAssembleProgram_  = 0;
    unsigned int velocityVisualProgram_    = 0;
    unsigned int breakFieldProgram_        = 0;
    unsigned int breakStateProgram_        = 0;
    unsigned int fieldVisualProgram_       = 0;
    unsigned int emitProgram_              = 0;
    unsigned int updateProgram_            = 0;
    unsigned int drawArgsProgram_          = 0;
    unsigned int renderProgram_            = 0;
    unsigned int fftProgram_               = 0;

    // Render resources (instanced quad VAO).
    unsigned int renderVao_   = 0;
    unsigned int renderVbo_   = 0;

    // Async counter readback (ImGui display only; never used for simulation).
    void* counterSync_   = nullptr;
    bool  counterPending_ = false;
    std::array<unsigned int, 9> counterResult_{};

    BreakFieldParams breakField_;
    EmitParams emit_;
    PhysicsParams physics_;
    CollisionParams collision_;
    NoiseParams noise_;
    LodParams lod_;
    DebugToggles debugToggles_;
    float windSpeed_ = 0.0f;       // cached for the update pass
    float windDirection_ = 0.0f;   // cached for the update pass
    bool initialized_ = false;
    bool  diagDone_   = false;
    int   diagFrameCounter_ = 0;
    bool  breakFieldWarmup_ = true;
};

}  // namespace engine::scene
