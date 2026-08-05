import math
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
ASSEMBLE_SHADER = REPO_ROOT / "assets/shaders/scene/ocean_fft_plan_assemble.comp"


def crest_curvature(
    slope_x_minus: float,
    slope_x_plus: float,
    slope_z_minus: float,
    slope_z_plus: float,
    texel_world_size: float,
) -> float:
    """CPU reference for the signed height-Laplacian crest gate."""
    d_slope_x_dx = (slope_x_plus - slope_x_minus) / (2.0 * texel_world_size)
    d_slope_z_dz = (slope_z_plus - slope_z_minus) / (2.0 * texel_world_size)
    return max(-(d_slope_x_dx + d_slope_z_dz), 0.0)


class OceanFoamCurvatureTests(unittest.TestCase):
    def test_symmetric_crest_has_positive_curvature(self) -> None:
        value = crest_curvature(0.5, -0.5, 0.25, -0.25, 0.5)
        self.assertAlmostEqual(value, 1.5)

    def test_symmetric_trough_is_rejected(self) -> None:
        value = crest_curvature(-0.5, 0.5, -0.25, 0.25, 0.5)
        self.assertEqual(value, 0.0)

    def test_physical_curvature_is_resolution_independent(self) -> None:
        coarse = crest_curvature(0.5, -0.5, 0.0, 0.0, 0.5)
        fine = crest_curvature(0.125, -0.125, 0.0, 0.0, 0.125)
        self.assertTrue(math.isclose(coarse, fine, rel_tol=0.0, abs_tol=1e-12))

    def test_shader_uses_signed_first_derivative_of_slope(self) -> None:
        shader = ASSEMBLE_SHADER.read_text(encoding="utf-8")

        self.assertNotIn("tXp.y - 2.0 * tC.y + tXm.y", shader)
        self.assertNotIn("tZp.z - 2.0 * tC.z + tZm.z", shader)
        self.assertIn(
            "const float invTwoTexel = 0.5 / max(uPhysicalLength / float(uSpectrumSize), 1e-6);",
            shader,
        )
        self.assertIn(
            "const float dSxDx = (tXp.y - tXm.y) * invTwoTexel;",
            shader,
        )
        self.assertIn(
            "const float dSzDz = (tZp.z - tZm.z) * invTwoTexel;",
            shader,
        )
        self.assertIn(
            "const float crestCurvature = max(-(dSxDx + dSzDz), 0.0);",
            shader,
        )
        self.assertIn(
            "smoothstep(uFoamCurvStart, uFoamCurvFull, crestCurvature)",
            shader,
        )


if __name__ == "__main__":
    unittest.main()
