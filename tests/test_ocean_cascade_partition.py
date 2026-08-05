import math
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
SIMULATION_CPP = REPO_ROOT / "src/engine/scene/ocean_fft_plan_simulation.cpp"

WAVELENGTH_BANDS = (
    (256.0, 2048.0),
    (64.0, 256.0),
    (16.0, 64.0),
    (0.5, 16.0),
)


def cascade_band_weight(k_length: float, minimum_wavelength: float, maximum_wavelength: float) -> float:
    k_min = 2.0 * math.pi / maximum_wavelength
    k_max = 2.0 * math.pi / minimum_wavelength
    h_low = 0.1 * k_min
    h_high = 0.1 * k_max
    if k_length < k_min - h_low or k_length > k_max:
        return 0.0
    if k_min - h_low <= k_length < k_min:
        t = (k_length - (k_min - h_low)) / max(h_low, 1e-6)
        return 0.5 - 0.5 * math.cos(math.pi * t)
    if k_length <= k_max - h_high:
        return 1.0
    if k_length <= k_max:
        t = (k_length - (k_max - h_high)) / max(h_high, 1e-6)
        return 0.5 - 0.5 * math.cos(math.pi * (1.0 - t))
    return 0.0


class OceanCascadePartitionTests(unittest.TestCase):
    def test_partition_of_unity_through_every_internal_boundary(self) -> None:
        global_k_min = 2.0 * math.pi / WAVELENGTH_BANDS[0][1]
        # Exclude C3's outer short-wave taper; only internal overlap windows
        # are expected to form a partition of unity.
        global_k_max = 0.9 * 2.0 * math.pi / WAVELENGTH_BANDS[-1][0]
        for sample in range(20001):
            t = sample / 20000.0
            k = math.exp(math.log(global_k_min) + t * (math.log(global_k_max) - math.log(global_k_min)))
            total = sum(cascade_band_weight(k, *band) for band in WAVELENGTH_BANDS)
            self.assertAlmostEqual(total, 1.0, delta=2e-6)

    def test_overlap_is_bounded_to_two_adjacent_cascades(self) -> None:
        global_k_min = 2.0 * math.pi / WAVELENGTH_BANDS[0][1]
        global_k_max = 0.9 * 2.0 * math.pi / WAVELENGTH_BANDS[-1][0]
        for sample in range(20001):
            t = sample / 20000.0
            k = math.exp(math.log(global_k_min) + t * (math.log(global_k_max) - math.log(global_k_min)))
            active = [i for i, band in enumerate(WAVELENGTH_BANDS) if cascade_band_weight(k, *band) > 1e-7]
            self.assertLessEqual(len(active), 2)
            if len(active) == 2:
                self.assertEqual(active[1] - active[0], 1)

    def test_runtime_validator_checks_weights_not_centroid_ratio(self) -> None:
        source = SIMULATION_CPP.read_text(encoding="utf-8")

        self.assertIn("cascadeBandWeightCpu", source)
        self.assertIn("partition-of-unity", source)
        self.assertIn("overlap-window-bounded", source)
        self.assertIn("centroids-in-band", source)
        self.assertNotIn("no-overlap(ratio>1.5)", source)
        self.assertNotIn("lambdaBar[c - 1] < 1.5 * lambdaBar[c]", source)


if __name__ == "__main__":
    unittest.main()
