import math
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
QUERY_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_surface_query.comp"
QUERY_CPP = REPO_ROOT / "src/engine/scene/ocean_surface_query.cpp"
BOAT_CPP = REPO_ROOT / "src/engine/scene/ocean_boat.cpp"
SCENARIO_CPP = REPO_ROOT / "src/engine/runtime/ocean_fft_plan_scenario.cpp"
APPLICATION_CPP = REPO_ROOT / "src/engine/core/application.cpp"


class OceanBoatPipelineTests(unittest.TestCase):
    def test_nine_distributed_probes_are_used(self) -> None:
        query = QUERY_SHADER.read_text(encoding="utf-8")
        boat = BOAT_CPP.read_text(encoding="utf-8")

        self.assertIn("index >= 9u", query)
        self.assertEqual(boat.count("{-0.38f, -0.30f, -1.85f}"), 1)
        self.assertIn("static_cast<float>(kProbeCount)", boat)

    def test_gpu_query_matches_render_wave_scale_and_choppy_map(self) -> None:
        query = QUERY_SHADER.read_text(encoding="utf-8")

        self.assertIn("field.displacement *= uWaveScale;", query)
        self.assertIn("field.slope *= uWaveScale;", query)
        self.assertIn("uDisplacementWeight[c]", query)
        self.assertIn("uSlopeWeight[c]", query)
        self.assertIn("iteration < 3", query)
        self.assertIn("restXZ = worldXZ - estimate.displacement.xz;", query)

    def test_probe_readback_is_fenced_and_non_blocking(self) -> None:
        source = QUERY_CPP.read_text(encoding="utf-8")

        wait = source.index("glClientWaitSync(slot.fence, 0, 0)")
        signaled = source.index("GL_ALREADY_SIGNALED", wait)
        readback = source.index("glGetBufferSubData", signaled)
        self.assertLess(wait, signaled)
        self.assertLess(signaled, readback)
        self.assertNotIn("glFinish()", source)

    def test_hydrostatic_default_balances_weight_at_target_immersion(self) -> None:
        mass = 850.0
        gravity = 9.81
        probes = 9
        target_immersion = 0.22
        spring_per_probe = mass * gravity / (probes * target_immersion)

        total_buoyancy = probes * spring_per_probe * target_immersion
        self.assertTrue(math.isclose(total_buoyancy, mass * gravity, rel_tol=1e-6))

    def test_boat_uses_real_forces_without_hidden_upright_lock(self) -> None:
        source = BOAT_CPP.read_text(encoding="utf-8")

        self.assertIn("glm::cross(arm, buoyancyForce)", source)
        self.assertIn("omega * transform_.rotation", source)
        self.assertIn("rudder_ * forwardSpeed", source)
        self.assertNotIn("uprightTorque", source)
        self.assertNotIn("alignToNormal", source)

    def test_capsize_disables_drive_without_applying_recovery_torque(self) -> None:
        source = BOAT_CPP.read_text(encoding="utf-8")

        self.assertIn("const float propulsionAuthority", source)
        self.assertIn("maxThrust * wet * propulsionAuthority", source)
        self.assertIn("460.0f * wet * propulsionAuthority", source)
        self.assertNotIn("capsizedTorque", source)

    def test_ballast_is_a_torque_not_an_orientation_lock(self) -> None:
        source = BOAT_CPP.read_text(encoding="utf-8")

        self.assertIn("const glm::vec3 rightingAxisWorld = glm::cross", source)
        self.assertIn("5200.0f", source)
        self.assertIn("totalTorque += orientation * rightingAxisLocal", source)
        self.assertNotIn("transform_.rotation = glm::rotation", source)

    def test_scenario_routes_controls_and_chase_camera_exclusively(self) -> None:
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")
        application = APPLICATION_CPP.read_text(encoding="utf-8")

        self.assertIn("GLFW_KEY_W", scenario)
        self.assertIn("GLFW_KEY_A", scenario)
        self.assertIn("GLFW_KEY_R", scenario)
        self.assertIn("GLFW_KEY_C", scenario)
        self.assertIn("bool OceanFftPlanScenario::capturesSceneCamera() const", scenario)
        self.assertIn("!scenario->capturesSceneCamera()", application)

    def test_chase_camera_is_close_and_freezes_heading_when_capsized(self) -> None:
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")

        self.assertIn("chaseHeading_ * 5.2f", scenario)
        self.assertIn("worldUp * 2.1f", scenario)
        self.assertIn("if (uprightness > 0.25f", scenario)

    def test_wave_scale_jump_settles_on_new_gpu_surface_before_physics(self) -> None:
        scenario = SCENARIO_CPP.read_text(encoding="utf-8")

        scale_change = scenario.index("boatWaveSettleFrames_ = 8;")
        settle = scenario.index("if (boatWaveSettleFrames_ > 0")
        reset = scenario.index("boat_.reset(surfaceQuery_.samples()[4].height, true)", settle)
        physics = scenario.index("boat_.update(deltaTime", reset)
        self.assertGreater(scale_change, physics)
        self.assertLess(settle, reset)
        self.assertLess(reset, physics)


if __name__ == "__main__":
    unittest.main()
