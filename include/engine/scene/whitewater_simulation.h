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

    // ------------------------------------------------------------------
    // GPU particle (std430 layout, 64 bytes — must match whitewater_emit /
    // whitewater_update shader structs exactly). GLSL std430 pads the
    // struct to a multiple of its largest member alignment (vec4 -> 16B),
    // so 56 bytes of fields become 64 bytes on the GPU.
    // ------------------------------------------------------------------
    struct Particle {
        float px = 0.0f, py = 0.0f, pz = 0.0f, _pw = 0.0f;  // world position
        float vx = 0.0f, vy = 0.0f, vz = 0.0f, _vw = 0.0f;  // world velocity (m/s)
        float life = 0.0f;                      // remaining lifetime (s)
        float maxLife = 1.0f;                   // initial lifetime (s)
        unsigned int type = 0;                  // 0=spray 1=spume 2=mist
        unsigned int seed = 0;                  // hash seed
        float size = 0.1f;                      // billboard half-size (m)
        float _pad = 0.0f;                      // GLSL struct tail padding (8B)
        float _pad2 = 0.0f;
        float _pad3 = 0.0f;
    };
    // Alive-list alive/dead indices; counters (uint[8]):
    //   0 = aliveCur (alive count on the update pass input side)
    //   1 = aliveNext (append counter for the alive list being built)
    //   2 = deadTop (stack pointer, init = kMaxParticles),
    //   3 = emittedSpray, 4 = emittedSpume, 5 = emittedMist,
    //   6 = activeEvents, 7 = drawInstanceCount (mirror).
    static constexpr int kCounterAlive = 0;
    static constexpr int kCounterAliveNext = 1;
    static constexpr int kCounterDeadTop = 2;
    static constexpr int kCounterSpray = 3;
    static constexpr int kCounterSpume = 4;
    static constexpr int kCounterMist = 5;
    static constexpr int kCounterActiveEvents = 6;
    static constexpr int kCounterDraw = 7;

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
    // Particle physics parameters (whitewater plan ticket 1, section 5).
    // Per-type arrays: x=spray, y=spume, z=mist.
    // ------------------------------------------------------------------
    struct PhysicsParams {
        float drag[3]        = {0.5f, 1.5f, 6.0f};   // linear drag (1/s)
        float windInfluence[3] = {0.3f, 0.8f, 1.2f};  // wind force multiplier
        float buoyancy[3]    = {1.0f, 0.8f, 0.5f};    // gravity scale
        float maxFallSpeed   = 20.0f;                  // terminal velocity (m/s)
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
    // GPU particle stage: rebuilds the alive list (update pass), spawns new
    // particles from the event state (emit pass) and refreshes the indirect
    // draw arguments. All simulation state stays in SSBOs (no CPU readback).
    void updateParticles(const OceanFftPlanSimulation& ocean, float deltaTime,
                         float windSpeed, float windDirection);

    // Renders the alive particles as instanced quad billboards into the
    // current framebuffer (called after the ocean pass, before bloom).
    // drawLines enables the velocity-direction debug lines (GL_LINES).
    void renderParticles(const glm::mat4& viewProj, const glm::vec3& cameraRight,
                         const glm::vec3& cameraUp, bool drawLines,
                         bool debugTypeColor, float lineScale);

    // Debug readback for the ImGui counters (async fence pattern); the
    // returned array is {alive, deadTop, spray, spume, mist, activeEvents}.
    bool readParticleCounters(std::array<unsigned int, 6>& out) const;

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
    void dispatchParticleUpdate(float deltaTime);
    void dispatchParticleEmit(const OceanFftPlanSimulation& ocean, float deltaTime,
                              float windSpeed, float windDirection);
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
    unsigned int particlePool_   = 0;   // Particle[kMaxParticles] (48B each)
    unsigned int aliveList_[2]   = {0, 0};  // uint[kMaxParticles] ping-pong
    unsigned int deadList_       = 0;   // uint[kMaxParticles] stack
    unsigned int countersSSBO_   = 0;   // uint[8]
    unsigned int drawArgsSSBO_   = 0;   // indirect draw args
    int aliveIndex_              = 0;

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
    std::array<unsigned int, 6> counterResult_{};

    BreakFieldParams breakField_;
    EmitParams emit_;
    PhysicsParams physics_;
    float windSpeed_ = 0.0f;       // cached for the update pass
    float windDirection_ = 0.0f;   // cached for the update pass
    bool initialized_ = false;
    bool  diagDone_   = false;
    int   diagFrameCounter_ = 0;
    bool  breakFieldWarmup_ = true;
};

}  // namespace engine::scene
