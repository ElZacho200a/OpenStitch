"""Mesures visuelles des satins : chaque defaut est fabrique, puis doit etre le seul releve."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
import satin_visual_metrics as vm  # noqa: E402


def zigzag(tops, bottoms):
    """Points de couture d'un zigzag passant par bas[i] puis haut[i]."""
    pts = [p for pair in zip(bottoms, tops) for p in pair]
    return [(*a, *b) for a, b in zip(pts, pts[1:])]


def band(length=20.0, width=4.0, step=0.4, start=0.0, end=None):
    end = length if end is None else end
    xs = [start + step * k for k in range(int(round((end - start) / step)) + 1)]
    return zigzag([(x, width) for x in xs], [(x, 0.0) for x in xs])


RECT = [[(0.0, 0.0), (20.0, 0.0), (20.0, 4.0), (0.0, 4.0)]]


class VisualMetricsTest(unittest.TestCase):
    def test_clean_band_has_no_defect(self):
        m = vm.measure(band(), RECT)
        self.assertEqual(m['defects'], [])
        self.assertLess(m['gap_mm'], 0.05)
        self.assertEqual(m['spill_mm'], 0.0)
        self.assertEqual(m['break_ratio'], 0.0)
        self.assertLess(m['density_peak'], 1.15)

    def test_missing_end_is_a_gap_of_known_depth(self):
        m = vm.measure(band(end=19.2), RECT)   # 0,8 mm sans fil, moins le rayon du fil
        self.assertAlmostEqual(m['gap_mm'], 0.6, places=2)
        self.assertEqual(m['defects'], ['gap_mm'])

    def test_tip_thinner_than_the_thread_is_not_a_gap(self):
        # Pointe de 10 mm, 2 mm a la base : les 2 derniers mm font moins de 0,4 mm de large.
        def tip(end):
            xs = [0.4 * k for k in range(int(round(end / 0.4)) + 1)]
            return zigzag([(x, 1 - x / 10) for x in xs], [(x, x / 10 - 1) for x in xs])
        rings = [[(0.0, -1.0), (10.0, 0.0), (0.0, 1.0)]]
        self.assertNotIn('gap_mm', vm.measure(tip(8.0), rings)['defects'])
        self.assertIn('gap_mm', vm.measure(tip(6.8), rings)['defects'])

    def test_thread_outside_the_outline_is_a_spill(self):
        m = vm.measure(band(width=4.5), RECT)
        self.assertAlmostEqual(m['spill_mm'], 0.5, places=2)
        self.assertEqual(m['defects'], ['spill_mm'])

    def test_two_perpendicular_blocks_break_the_sheen(self):
        ys = [0.4 * k for k in range(11)]
        side = zigzag([(20.0, y) for y in ys], [(10.0, y) for y in ys])
        m = vm.measure(band(end=10.0) + side, RECT)
        self.assertGreater(m['break_ratio'], 0.02)
        self.assertIn('break_ratio', m['defects'])

    def test_narrow_zigzag_is_not_a_break(self):
        # 1 mm de large : aller et retour a 22 degres l'un de l'autre, reflet pourtant uniforme.
        m = vm.measure(band(length=10, width=1.0),
                       [[(0.0, 0.0), (10.0, 0.0), (10.0, 1.0), (0.0, 1.0)]])
        self.assertEqual(m['break_ratio'], 0.0)

    def test_packed_threads_raise_the_density_peak(self):
        packed = band(end=8.0) + band(start=8.1, end=12.0, step=0.1) + band(start=12.4)
        m = vm.measure(packed, RECT)
        self.assertGreater(m['density_peak'], 2.0)
        self.assertEqual(m['defects'], ['density_peak'])

    def test_slanted_threads_are_oblique(self):
        xs = [0.8 * k for k in range(21)]
        m = vm.measure(zigzag([(x + 8.0, 4.0) for x in xs if x <= 12], [(x, 0.0) for x in xs]),
                       RECT)
        self.assertGreater(m['oblique_ratio'], 0.8)

    def test_split_thread_counts_once_and_locks_and_underlay_are_ignored(self):
        lock = [(0.0, 2.0, 0.8, 2.0), (0.8, 2.0, 0.0, 2.0)] * 2
        underlay = [(0.0, 2.0, 10.0, 2.0), (10.0, 2.0, 20.0, 2.1)]
        split = [(0.0, 0.0, 0.0, 2.5), (0.0, 2.5, 0.0, 4.0), (0.0, 4.0, 0.4, 0.0),
                 (0.4, 0.0, 0.4, 4.0)]
        self.assertEqual(vm.crossings(lock + underlay + split),
                         [(0.0, 0.0, 0.0, 4.0), (0.0, 4.0, 0.4, 0.0), (0.4, 0.0, 0.4, 4.0)])

    def test_hole_is_not_a_gap(self):
        hole = [(9.0, 1.0), (9.0, 3.0), (11.0, 3.0), (11.0, 1.0)]
        around = band(end=9.0) + band(start=11.0)
        for y0, y1 in ((0.0, 1.0), (3.0, 4.0)):
            xs = [9.0 + 0.4 * k for k in range(6)]
            around += zigzag([(x, y1) for x in xs], [(x, y0) for x in xs])
        m = vm.measure(around, RECT + [hole])
        self.assertLess(m['gap_mm'], 0.05)
        self.assertAlmostEqual(vm.area_mm2(RECT + [hole]), 76.0)

    def test_measures_do_not_depend_on_the_orientation(self):
        a = math.radians(33.0)

        def turn(x, y):
            return (x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a))
        segments = [(*turn(*s[:2]), *turn(*s[2:])) for s in band(end=19.2)]
        m = vm.measure(segments, [[turn(*p) for p in RECT[0]]])
        self.assertAlmostEqual(m['gap_mm'], 0.6, places=2)
        self.assertEqual(m['defects'], ['gap_mm'])

    def test_svg_is_read_in_model_axes(self):
        svg = '<path d="M0.000 9.350L0.000 -8.550M0.000 -8.550L0.400 9.350"/>'
        self.assertEqual(vm.segments_from_svg(svg),
                         [(0.0, -9.35, 0.0, 8.55), (0.0, 8.55, 0.4, -9.35)])

    def test_nothing_to_measure(self):
        self.assertIsNone(vm.measure([], RECT))


if __name__ == '__main__':
    unittest.main()
