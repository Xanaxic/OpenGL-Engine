import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
VERTEX_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan.vert"
FRAGMENT_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan.frag"
ASSEMBLE_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan_assemble.comp"
SOURCE_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan_foam_source.comp"
FOAM_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan_foam.comp"
SIMULATION_CPP = REPO_ROOT / "src/engine/scene/ocean_fft_plan_simulation.cpp"
SIMULATION_HEADER = REPO_ROOT / "include/engine/scene/ocean_fft_plan_simulation.h"
SCENARIO_CPP = REPO_ROOT / "src/engine/runtime/ocean_fft_plan_scenario.cpp"


class OceanFoamPipelineTests(unittest.TestCase):
    # Numerical lifecycle/diffusion behavior runs against the actual GLSL in
    # OceanRenderCapture. These tests guard CPU/render ownership boundaries.
    def test_render_uses_exact_rest_coordinate(self) -> None:
        vertex = VERTEX_SHADER.read_text(encoding="utf-8")
        fragment = FRAGMENT_SHADER.read_text(encoding="utf-8")

        self.assertIn("out vec2 vRestXZ;", vertex)
        self.assertIn("vRestXZ = worldXZ;", vertex)
        self.assertIn("in vec2 vRestXZ;", fragment)
        self.assertIn("fftField(vRestXZ, disp, slope, rawFoam, rawFoamOld, foamAge);", fragment)
        self.assertNotIn("worldXZ - dispCxz[c]", fragment)

    def test_simulation_finishes_foam_before_render_mips(self) -> None:
        source = SIMULATION_CPP.read_text(encoding="utf-8")
        start = source.index("void OceanFftPlanSimulation::update")
        assemble = source.index("dispatchAssembleMaps();", start)
        derivatives = source.index("glGenerateTextureMipmap(foamDerivativesTex_);", assemble)
        update = source.index("void OceanFftPlanSimulation::updateFoam")
        foam = source.index("dispatchFoam(deltaTime * global_.timeScale);", update)
        mip = source.index("glGenerateTextureMipmap(foamTex_[foamIndex_]);", foam)
        self.assertLess(assemble, derivatives)
        self.assertLess(foam, mip)
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")
        render = scenario.index("void OceanFftPlanScenario::onRender")
        self.assertLess(scenario.index("oceanFft_.updateFoam(", render), scenario.index("oceanContent_.renderOcean();", render))
        start = source.index("void OceanFftPlanSimulation::dispatchFoam")
        read = source.index("glBindImageTexture(1, foamTex_[foamIndex_]", start)
        write = source.index("glBindImageTexture(2, foamTex_[1 - foamIndex_]", read)
        barrier = source.index("glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);", write)
        flip = source.index("foamIndex_ ^= 1;", barrier)
        self.assertLess(write, barrier)
        self.assertLess(barrier, flip)

    def test_wave_scale_matches_geometry_not_a_second_artistic_scale(self) -> None:
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")
        shader = SOURCE_SHADER.read_text(encoding="utf-8")
        self.assertIn("oceanFft_.foamParams().waveScale = change.floatValue;", scenario)
        self.assertIn("uWaveScale * uWeight[c]", shader)
        self.assertNotIn("sqrt(clamp(uWaveScale", shader)
        self.assertIn("length(cross(tx, tz))", shader)

    def test_no_global_directional_texture_stretch(self) -> None:
        fragment = FRAGMENT_SHADER.read_text(encoding="utf-8")
        self.assertNotIn("uFoamDirection", fragment)
        self.assertNotIn("dot(p, direction)", fragment)

    def test_removed_particle_resources_do_not_return(self) -> None:
        self.assertFalse((REPO_ROOT / "src/engine/scene/whitewater_simulation.cpp").exists())

    def test_foam_has_no_removed_particle_dependency(self) -> None:
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")
        simulation = SIMULATION_CPP.read_text(encoding="utf-8")
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")

        self.assertNotIn("uBreakEnergy", shader)
        self.assertNotIn("uBreakField", shader)
        self.assertNotIn("setBreakFieldSource", SIMULATION_HEADER.read_text(encoding="utf-8"))
        self.assertNotIn("breakEnergyTex_", simulation)
        self.assertNotIn("whitewater_", scenario)
        self.assertFalse(list((REPO_ROOT / "assets/shaders/scene").glob("whitewater_*")))


if __name__ == "__main__":
    unittest.main()
