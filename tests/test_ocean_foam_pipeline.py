import math
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
VERTEX_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan.vert"
FRAGMENT_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan.frag"
ASSEMBLE_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan_assemble.comp"
SIMULATION_CPP = REPO_ROOT / "src/engine/scene/ocean_fft_plan_simulation.cpp"
SIMULATION_HEADER = REPO_ROOT / "include/engine/scene/ocean_fft_plan_simulation.h"
CONTENT_HEADER = REPO_ROOT / "include/engine/scene/ocean_fft_plan_content.h"
SCENARIO_CPP = REPO_ROOT / "src/engine/runtime/ocean_fft_plan_scenario.cpp"


def evolve_foam(
    previous_active: float,
    previous_residual: float,
    previous_jacobian: float,
    current_jacobian: float,
    breaker_signal: float,
    delta_time: float,
    active_decay: float = 4.0,
        residual_decay: float = 0.37,
    transfer_rate: float = 0.5,
) -> tuple[float, float]:
    """CPU reference for instant active birth plus stretched residual foam."""
    active = max(
        breaker_signal,
        previous_active * math.exp(-active_decay * delta_time),
    )
    safe_previous_j = previous_jacobian if previous_jacobian > 0.0 else current_jacobian
    area_correction = min(max(safe_previous_j / max(current_jacobian, 0.1), 0.5), 2.0)
    residual = (
        previous_residual
        * area_correction
        * math.exp(-residual_decay * delta_time)
        + breaker_signal * transfer_rate * delta_time
    )
    return min(max(active, 0.0), 1.0), min(max(residual, 0.0), 1.0)


def union_coverage(active: float, residual: float) -> float:
    return 1.0 - (1.0 - active) * (1.0 - residual)


class OceanFoamPipelineTests(unittest.TestCase):
    def test_active_foam_is_born_in_the_current_frame(self) -> None:
        active, _ = evolve_foam(0.0, 0.0, 1.0, 1.0, 0.7, 1.0 / 60.0)
        self.assertAlmostEqual(active, 0.7)

    def test_residual_foam_survives_after_breaker_has_passed(self) -> None:
        active, residual = evolve_foam(0.0, 0.6, 1.0, 1.0, 0.0, 0.25)
        self.assertEqual(active, 0.0)
        self.assertGreater(residual, 0.5)
        self.assertGreater(union_coverage(active, residual), 0.5)

    def test_surface_stretch_thins_residual_density(self) -> None:
        _, stretched = evolve_foam(0.0, 0.8, 1.0, 2.0, 0.0, 0.0)
        _, unchanged = evolve_foam(0.0, 0.8, 1.0, 1.0, 0.0, 0.0)
        self.assertAlmostEqual(stretched, 0.4)
        self.assertAlmostEqual(unchanged, 0.8)

    def test_render_uses_exact_rest_coordinate(self) -> None:
        vertex = VERTEX_SHADER.read_text(encoding="utf-8")
        fragment = FRAGMENT_SHADER.read_text(encoding="utf-8")

        self.assertIn("out vec2 vRestXZ;", vertex)
        self.assertIn("vRestXZ = worldXZ;", vertex)
        self.assertIn("in vec2 vRestXZ;", fragment)
        self.assertIn("fftField(vRestXZ, disp, slope, rawFoam, rawFoamOld);", fragment)
        self.assertNotIn("worldXZ - dispCxz[c]", fragment)

    def test_ping_pong_reads_current_and_writes_other_buffer(self) -> None:
        source = SIMULATION_CPP.read_text(encoding="utf-8")

        self.assertIn("foamTex_[foamIndex_]", source)
        self.assertIn("foamTex_[1 - foamIndex_]", source)
        dispatch_start = source.index("void OceanFftPlanSimulation::dispatchAssembleMaps")
        read_binding = source.index("glBindImageTexture(3, foamTex_[foamIndex_]", dispatch_start)
        write_binding = source.index("glBindImageTexture(4, foamTex_[1 - foamIndex_]", read_binding)
        update_start = source.index("void OceanFftPlanSimulation::update")
        update_end = source.index("// Phase 7 acceptance", update_start)
        update = source[update_start:update_end]
        dispatch = update.index("dispatchAssembleMaps(time * global_.timeScale, deltaTime);")
        flip = update.index("foamIndex_ ^= 1;", dispatch)
        mip = update.index("glGenerateTextureMipmap(foamTex_[foamIndex_]);", flip)
        self.assertLess(read_binding, write_binding)
        self.assertLess(dispatch, flip)
        self.assertLess(flip, mip)

    def test_active_and_residual_are_not_spatially_blurred_or_fake_advected(self) -> None:
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")

        self.assertNotIn("samplePrevFoam", shader)
        self.assertNotIn("curD - prevD", shader)
        self.assertIn("const float activeTarget", shader)
        self.assertIn("const float areaCorrection", shader)

    def test_residual_channel_contributes_to_visible_coverage(self) -> None:
        fragment = FRAGMENT_SHADER.read_text(encoding="utf-8")

        self.assertIn(
            "1.0 - (1.0 - activeCoverage) * (1.0 - residualCoverage)",
            fragment,
        )

    def test_no_artificial_prewarm_time_boost(self) -> None:
        source = SIMULATION_CPP.read_text(encoding="utf-8")
        self.assertNotIn("foamPrewarmRemaining_", source)
        self.assertIn("dispatchAssembleMaps(time * global_.timeScale, deltaTime);", source)

    def test_wave_scale_is_forwarded_to_breaker_simulation(self) -> None:
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")
        simulation = SIMULATION_CPP.read_text(encoding="utf-8")
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")

        self.assertIn(
            "oceanFft_.foamParams().waveScale = change.floatValue;",
            scenario,
        )
        self.assertIn('"uWaveScale"), foam_.waveScale', simulation)
        self.assertIn("uniform float uWaveScale;", shader)
        self.assertIn(
            "const float foamScale = sqrt(clamp(uWaveScale, 0.5, 3.0));",
            shader,
        )
        self.assertIn("const float foamLambdaX = uLambdaX * foamScale;", shader)
        self.assertIn("const float foamLambdaZ = uLambdaZ * foamScale;", shader)

    def test_residual_defaults_are_visible_without_brightening_active_foam(self) -> None:
        simulation_header = SIMULATION_HEADER.read_text(encoding="utf-8")
        content_header = CONTENT_HEADER.read_text(encoding="utf-8")

        self.assertIn("float foamAgingTransferRate = 0.85f;", simulation_header)
        self.assertIn("float foamOldDecayRate     = 0.37f;", simulation_header)
        self.assertIn("float foamOldColorScale   = 0.72f;", content_header)

    def test_active_breaker_band_defaults_are_wider(self) -> None:
        simulation_header = SIMULATION_HEADER.read_text(encoding="utf-8")

        self.assertIn("float minimumCompression = 0.03f;", simulation_header)
        self.assertIn("float foamCurvFull         = 0.075f;", simulation_header)
        self.assertIn("float foamCrestGate        = 0.18f;", simulation_header)

    def test_residual_uses_meter_scale_filaments_and_density_response(self) -> None:
        fragment = FRAGMENT_SHADER.read_text(encoding="utf-8")

        self.assertIn("0.16 * uFoamNormalScale", fragment)
        self.assertIn("0.70 * uFoamNormalScale", fragment)
        self.assertIn("smoothstep(0.34, 0.74", fragment)
        self.assertIn("1.0 - exp(-2.5 * residualFoam)", fragment)
        self.assertIn("mix(0.06, 1.28, filament)", fragment)

    def test_large_breakers_inject_more_residual_without_brightening_active_crest(self) -> None:
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")

        active_target = shader.index("const float activeTarget")
        residual_boost = shader.index("const float residualBirthBoost")
        residual_update = shader.index("residualBirthBoost", residual_boost)
        self.assertLess(active_target, residual_boost)
        self.assertLess(residual_boost, residual_update)
        self.assertIn("0.70 * waveSeverity + 0.30 * compressionSeverity", shader)
        self.assertIn("1.0, 1.45,", shader)
        # The residual birth term scales with the (break-field-driven)
        # activeTarget and the aging transfer rate.
        self.assertIn("* uFoamAgingTransferRate * dt", shader)
        self.assertIn("activeTarget", shader[:residual_boost])

    def test_foam_shares_the_break_event_field_source(self) -> None:
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")
        simulation = SIMULATION_CPP.read_text(encoding="utf-8")
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")

        # Foam and particles must be driven by the SAME Break Event Field:
        # the assemble pass consumes the whitewater breakEnergy (active
        # breaker birth) and breakField (onset / residual birth) textures.
        self.assertIn("uniform readonly image2DArray uBreakEnergy", shader)
        self.assertIn("uniform readonly image2DArray uBreakField", shader)
        self.assertIn("uBreakEnergyGain", shader)
        self.assertIn("uFoamEnergyStart", shader)
        # The ocean simulation receives the whitewater textures and the
        # scenario wires them up after whitewater initialization.
        self.assertIn("void setBreakFieldSource(", SIMULATION_HEADER.read_text(encoding="utf-8"))
        self.assertIn("breakEnergyTex_ != 0 ? 1 : 0", simulation)
        self.assertIn("whitewater_.breakEnergyTexture()", scenario)
        self.assertIn("whitewater_.breakFieldTexture()", scenario)


if __name__ == "__main__":
    unittest.main()
