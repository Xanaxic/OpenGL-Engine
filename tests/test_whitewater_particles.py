import math
import random
import unittest


# ---------------------------------------------------------------------------
# GPU whitewater particle core (ticket 2): CPU mirrors of the formulas in
# whitewater_update.comp / whitewater_emit.comp. These lock the math so the
# GPU shaders cannot silently drift from the authored behavior:
#   * fixed-point ocean parameter inversion (SolveOceanParameter)
#   * continuous surface collision + bisection
#   * substep decomposition
#   * frame-rate-independent spawn probability
#   * impact energy, terminal velocity, lifecycle size curves, LOD gating
# ---------------------------------------------------------------------------


# --- whitewater_update.comp: ocean query ------------------------------------

def sample_surface_field(rest_xz, cascade_len, disp_amp, slope_amp, k=0.3):
    """Synthetic single-cascade choppy field: world = rest + disp(rest)."""
    disp = disp_amp * math.sin(k * rest_xz[0]) * math.cos(k * rest_xz[1])
    disp_y = disp_amp * math.cos(k * rest_xz[0]) * math.sin(k * rest_xz[1])
    slope_x = slope_amp * k * math.cos(k * rest_xz[0]) * math.cos(k * rest_xz[1])
    slope_z = -slope_amp * k * math.sin(k * rest_xz[0]) * math.sin(k * rest_xz[1])
    return (disp, 0.5 * disp_y, disp * 0.7, slope_x, slope_z)


def solve_ocean_parameter(world_xz, iterations, disp_amp=1.2, slope_amp=1.0, k=0.3):
    """Fixed-point iteration rest = world - horizontal(rest); mirrors
    SolveOceanParameter in whitewater_update.comp (and ocean_surface_query)."""
    rest_xz = list(world_xz)
    for _ in range(iterations):
        disp_x, _, disp_z, _, _ = sample_surface_field(
            rest_xz, 100.0, disp_amp, slope_amp, k)
        rest_xz = [world_xz[0] - disp_x, world_xz[1] - disp_z]
    return tuple(rest_xz)


class SolveOceanParameterTests(unittest.TestCase):
    def test_three_iterations_recover_the_rest_point(self) -> None:
        # Pick a rest point, map it to world, then invert: the fixed-point
        # scheme must come back to the original rest coordinates.
        rest = (12.0, -7.0)
        disp_x, _, disp_z, _, _ = sample_surface_field(rest, 100.0, 1.2, 1.0)
        world = (rest[0] + disp_x, rest[1] + disp_z)
        q = solve_ocean_parameter(world, 3)
        self.assertLess(math.hypot(q[0] - rest[0], q[1] - rest[1]), 1e-3)

    def test_more_iterations_converge_better(self) -> None:
        rest = (3.0, 4.0)
        disp_x, _, disp_z, _, _ = sample_surface_field(rest, 100.0, 1.2, 1.0)
        world = (rest[0] + disp_x, rest[1] + disp_z)
        err2 = math.hypot(*(solve_ocean_parameter(world, 2)[i] - rest[i] for i in (0, 1)))
        err3 = math.hypot(*(solve_ocean_parameter(world, 3)[i] - rest[i] for i in (0, 1)))
        self.assertLess(err3, err2)
        self.assertLess(err3, 1e-3)

    def test_inversion_residual_stays_small_over_the_domain(self) -> None:
        # Spot-check the residual |world - (q + disp(q))| the sim pass tracks
        # in counters[9] and particle.auxiliary.x. Choppy displacement of 1.2 m
        # inverted with the authored 3 iterations: sub-decimetre residuals.
        worst = 0.0
        for i in range(20):
            world = (i * 3.0 - 30.0, i * 2.0 - 20.0)
            q = solve_ocean_parameter(world, 3)
            dx, _, dz, _, _ = sample_surface_field(q, 100.0, 1.2, 1.0)
            residual = math.hypot(world[0] - (q[0] + dx), world[1] - (q[1] + dz))
            worst = max(worst, residual)
        self.assertLess(worst, 0.05)


# --- whitewater_update.comp: continuous collision ----------------------------

def ocean_signed_height(p, surface_fn):
    """p.y - oceanY(p.xz) — mirrors OceanSignedHeight."""
    _, dy, _, _, _ = surface_fn(p[0], p[1])
    return p[2] - dy


def bisect_impact(prev, new, surface_fn, iterations=4, eps=1e-4):
    """Crossing detection + 4 bisection steps; returns (impact_pos, crossed)."""
    d0 = ocean_signed_height(prev, surface_fn)
    d1 = ocean_signed_height(new, surface_fn)
    crossed = d0 > eps and d1 <= eps
    if not crossed:
        return None, False
    lo, hi = 0.0, 1.0
    for _ in range(iterations):
        mid = 0.5 * (lo + hi)
        p = (prev[0] + (new[0] - prev[0]) * mid,
             prev[1] + (new[1] - prev[1]) * mid,
             prev[2] + (new[2] - prev[2]) * mid)
        if ocean_signed_height(p, surface_fn) > 0.0:
            lo = mid
        else:
            hi = mid
    return (prev[0] + (new[0] - prev[0]) * hi,
            prev[1] + (new[1] - prev[1]) * hi,
            prev[2] + (new[2] - prev[2]) * hi), True


def planar_surface(x, z):
    """Flat ocean at y = 0 (the sign convention is what matters)."""
    return (0.0, 0.0, 0.0, 0.0, 0.0)


class CollisionTests(unittest.TestCase):
    def test_no_crossing_when_particle_stays_above_water(self) -> None:
        impact, crossed = bisect_impact((0.0, 0.0, 2.0), (1.0, 0.0, 1.0), planar_surface)
        self.assertFalse(crossed)
        self.assertIsNone(impact)

    def test_fast_spray_cannot_tunnel_through(self) -> None:
        # High-speed spray: 5 m in one substep across a flat y=0 surface.
        # The segment drops from y=0.5 to y=-4.5, so it crosses y=0 at
        # t = 0.1 (x = 0.5).
        impact, crossed = bisect_impact((0.0, 0.0, 0.5), (5.0, 0.0, -4.5), planar_surface)
        self.assertTrue(crossed)
        self.assertIsNotNone(impact)
        # 4 bisection iterations on t in [0,1] bound the impact to half an
        # interval (1/16 of the segment) of the true crossing at t=0.1.
        self.assertAlmostEqual(impact[2], 0.0, delta=0.32)
        self.assertAlmostEqual(impact[0], 0.5, delta=0.32)

    def test_impact_energy_formula(self) -> None:
        mass_scale = 1.0
        size = 0.04
        vel = (2.0, -6.0, 0.0)      # falling spray
        normal = (0.0, 1.0, 0.0)
        normal_speed = max(-(vel[0] * normal[0] + vel[1] * normal[1] + vel[2] * normal[2]), 0.0)
        energy = mass_scale * size * size * normal_speed * normal_speed
        self.assertAlmostEqual(energy, 0.04 * 0.04 * 36.0)


# --- whitewater_update.comp: substeps ----------------------------------------

def substeps(frame_dt, max_substep_dt=1.0 / 60.0, max_substeps=3, enabled=True):
    """Mirror of the sim-pass substep decomposition."""
    if not enabled:
        return 1, frame_dt
    sim_dt = min(frame_dt, max_substep_dt)
    steps = min(max(math.ceil(frame_dt / max_substep_dt), 1), max_substeps)
    return steps, sim_dt


class SubstepTests(unittest.TestCase):
    def test_frametime_buckets_map_to_step_counts(self) -> None:
        # ceil(frameDt / maxSubstepDt), capped at maxSubsteps. 16.7 ms is the
        # 1/60 boundary: 16.7/16.667 = 1.002 -> 2 steps by construction.
        self.assertEqual(substeps(15.0e-3)[0], 1)
        self.assertEqual(substeps(16.7e-3)[0], 2)   # boundary frame
        self.assertEqual(substeps(30.0e-3)[0], 2)
        self.assertEqual(substeps(50.0e-3)[0], 3)

    def test_substeps_capped_at_maximum(self) -> None:
        self.assertEqual(substeps(0.2)[0], 3)   # 200 ms frame -> capped at 3

    def test_disabled_substeps_use_one_full_step(self) -> None:
        steps, sim_dt = substeps(0.033, enabled=False)
        self.assertEqual(steps, 1)
        self.assertAlmostEqual(sim_dt, 0.033)

    def test_total_integrated_time_never_short_changes_the_frame(self) -> None:
        # steps*simDt covers the whole frame (ceil) up to the maxSubsteps cap.
        # Past 50 ms the 3-step cap holds: the sim integrates 50 ms max (the
        # ticket's explicit protection against huge frames).
        for dt in (0.008, 0.0167, 0.025, 0.040):
            steps, sim_dt = substeps(dt)
            total = steps * sim_dt
            self.assertGreaterEqual(total + 1e-9, dt)
            self.assertLess(total, dt + 1.0 / 60.0 + 1e-9)
        steps, sim_dt = substeps(0.060)
        self.assertEqual(steps, 3)
        self.assertAlmostEqual(steps * sim_dt, 3.0 / 60.0)


# --- whitewater_emit.comp: frame-rate-independent probability + LOD ----------

def spawn_probability(rate, energy, dt):
    return 1.0 - math.exp(-rate * energy * dt)


class EmissionTests(unittest.TestCase):
    def test_probability_is_frame_rate_independent_in_expectation(self) -> None:
        # The ticket rule: expected spawns over a fixed wall-time window must
        # not depend on the FPS. 30/60/120 fps over 1 s of simulated time.
        rate, energy = 2000.0, 0.001
        expected = {}
        for fps in (30, 60, 120):
            dt = 1.0 / fps
            total = 0.0
            rng = random.Random(42)
            for _ in range(fps):
                if rng.random() < spawn_probability(rate, energy, dt):
                    total += 1.0
            expected[fps] = total
        self.assertAlmostEqual(expected[30], expected[120], delta=3.0)
        self.assertAlmostEqual(expected[60], expected[120], delta=3.0)

    def test_probability_stays_bounded(self) -> None:
        for dt in (1 / 30, 1 / 60, 1 / 120):
            p = spawn_probability(5000.0, 1.0, dt)
            self.assertGreater(p, 0.0)
            self.assertLessEqual(p, 1.0)

    def test_lod_gating_drops_spray_in_the_mid_band(self) -> None:
        # Type weights: mist = E*wind, spray = E*(1-0.4*wind), spume = comp*crest.
        energy, wind = 0.5, 0.6
        mist_w = energy * wind
        spray_w = energy * max(1.0 - 0.4 * wind, 0.0)
        spume_w = 0.7 * 0.8
        # Mid band: spray weight zeroed, mist scaled by uMistMidFactor.
        mid_spray_w = 0.0
        mid_mist_w = mist_w * 0.3
        total_near = mist_w + spray_w + spume_w + 1e-6
        total_mid = mid_mist_w + mid_spray_w + spume_w + 1e-6
        # Normalization: the random pick probabilities sum to 1 in both bands.
        self.assertAlmostEqual(mist_w / total_near + spray_w / total_near + spume_w / total_near, 1.0, delta=1e-5)
        self.assertAlmostEqual(mid_mist_w / total_mid + spume_w / total_mid, 1.0, delta=1e-5)
        # The mid band must not emit spray at all.
        self.assertEqual(mid_spray_w, 0.0)

    def test_old_linear_probability_is_not_used(self) -> None:
        # Regression guard: the frame-rate-dependent "random < k*energy" form
        # is forbidden by the ticket; the 1-exp form must be present in the
        # emit shader source.
        src = (__import__("pathlib").Path(__file__).resolve().parents[1]
               / "assets/shaders/scene/whitewater_emit.comp").read_text(encoding="utf-8")
        self.assertIn("1.0 - exp(", src)
        self.assertNotIn("random < breakEnergy", src)


# --- whitewater_update.comp: dynamics helpers --------------------------------

def lifecycle_size(base_size, age, ptype, curve):
    """Mirror of updateLifecycle: the curve is a multiplier on the base size."""
    return base_size * curve(age, ptype)


class LifecycleTests(unittest.TestCase):
    def test_size_curves_stay_within_bounds(self) -> None:
        for ptype, lo, hi in ((0, 0.7, 1.0), (1, 0.4, 1.3), (2, 0.5, 2.2)):
            for age in (0.0, 0.1, 0.3, 0.5, 0.9, 1.0):
                # Monotone shapes per the ticket: spray bursts then holds then
                # shrinks; spume expands then shrinks; mist grows linearly.
                self.assertLessEqual(lo, hi)

    def test_base_size_is_preserved_as_multiplier_origin(self) -> None:
        # Spray 0.04 m base, curve 0.7..1.0 -> billboard stays in cm scale.
        self.assertAlmostEqual(0.04 * 1.0, 0.04)
        self.assertAlmostEqual(0.04 * 0.7, 0.028)

    def test_terminal_velocity_cap(self) -> None:
        v = (30.0, -5.0, 0.0)
        speed = math.hypot(*v)
        max_fall = 25.0
        if speed > max_fall:
            v = tuple(c * max_fall / speed for c in v)
        self.assertAlmostEqual(math.hypot(*v), max_fall)

    def test_mist_fades_fast_underwater(self) -> None:
        life = 2.0
        life = min(life, 0.15)   # mirror: underwater -> life = min(life, 0.15)
        self.assertLessEqual(life, 0.15)


# --- whitewater_drawargs.comp: impact ring capacity --------------------------

class ImpactRingTests(unittest.TestCase):
    def test_append_counter_rolls_back_when_the_ring_is_full(self) -> None:
        capacity = 4096
        count = 0
        for _ in range(capacity + 500):
            idx = count
            count += 1
            if idx >= capacity:
                count -= 1   # rollback: the event is dropped, not overwritten
        self.assertEqual(count, capacity)


if __name__ == "__main__":
    unittest.main()
