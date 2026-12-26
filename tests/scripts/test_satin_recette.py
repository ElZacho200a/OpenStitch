"""Contrats de la recette des satins (SATIN-RECETTE-01 L0), sans OpenStitch installe."""
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'scripts/satin_recette.py'
CORPUS = ROOT / 'tests/fixtures/satin-recette'
spec = importlib.util.spec_from_file_location('satin_recette', SCRIPT)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


def row(shape, strategy, status='ok', coverage=1.0, overflow=0.1, p95=2.0, stitches=100):
    return {'shape': shape, 'strategy': strategy, 'status': status, 'coverage': coverage,
            'overflow': overflow, 'stitches': stitches,
            'orientation': {'p95_deg_per_mm': p95}}


def doc(rows):
    return {'schema': mod.SCHEMA, 'sha': 'x', 'rows': rows}


class CorpusTest(unittest.TestCase):
    def test_versioned_corpus_matches_generator(self):
        with tempfile.TemporaryDirectory() as tmp:
            mod.write_corpus(Path(tmp))
            for path in sorted(Path(tmp).iterdir()):
                committed = CORPUS / path.name
                self.assertTrue(committed.is_file(), path.name)
                self.assertEqual(committed.read_text(encoding='utf-8'),
                                 path.read_text(encoding='utf-8'), path.name)

    def test_shapes_with_holes_and_guides(self):
        manifest = json.loads((CORPUS / 'manifest.json').read_text(encoding='utf-8'))
        names = [s['name'] for s in manifest['shapes']]
        self.assertEqual(len(names), 22)  # 16 formes L0 + 6 cas directionnels (SATIN-DIR-01 L5)
        self.assertEqual(len(set(names)), 22)
        holes = {s['name']: s['holes'] for s in manifest['shapes']}
        self.assertEqual(holes['trou'], 1)
        self.assertEqual(holes['anneau'], 1)
        no_guide = {s['name'] for s in manifest['shapes'] if not s['guide_mm']}
        self.assertEqual(no_guide, {'anneau', 'micro', 'branches'})

    def test_existing_different_file_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'rectangle.svg').write_text('autre', encoding='utf-8')
            with self.assertRaises(RuntimeError):
                mod.write_corpus(Path(tmp))
            self.assertEqual((Path(tmp) / 'rectangle.svg').read_text(encoding='utf-8'), 'autre')


class RunTest(unittest.TestCase):
    def setUp(self):
        self.shape = {'name': 'u', 'file': 'u.svg', 'guide_mm': [[10, 35], [20, 20]]}

    def test_guided_without_guide_is_not_applicable(self):
        with patch.object(mod, 'call') as call:
            r = mod.run_one('/cli', CORPUS, {'name': 'micro', 'file': 'micro.svg',
                                             'guide_mm': None}, 'guided_satin', 0.4, Path('.'))
        self.assertEqual(r['status'], 'not_applicable')
        call.assert_not_called()

    def test_guide_is_converted_like_import_svg_and_metrics_read(self):
        batches = []

        def fake(cli, *args, **kwargs):
            if args[1] == 'apply':
                batches.append(json.loads(Path(args[3]).read_text(encoding='utf-8')))
                return {'ok': True, 'outcomes': [{'ok': True, 'result': {'id': 2}},
                                                 {'ok': True, 'result': {
                                                     'id': 2, 'columns': 1,
                                                     'coverage_ratio': 0.99}}]}
            if args[1] == 'inspect':
                return {'object': {'stitches': {'total': 50, 'top': 40, 'jumps': 1,
                                                'orientation': {'p95_deg_per_mm': 5.8,
                                                                'threads': 30}}}}
            if args[1] == 'check':
                return {'objects': [{'id': 2, 'covered_ratio': 1.0, 'overflow_ratio': 0.1}]}
            return {'ok': True}

        with tempfile.TemporaryDirectory() as tmp, patch.object(mod, 'call', side_effect=fake):
            r = mod.run_one('/cli', CORPUS, self.shape, 'guided_satin', 0.4, Path(tmp))
        self.assertEqual(r['status'], 'ok')
        self.assertEqual(r['orientation']['p95_deg_per_mm'], 5.8)
        self.assertEqual(r['coverage'], 1.0)
        op = batches[0]['operations'][1]
        self.assertEqual(op['strategy'], 'guided_satin')
        # Origine au centre de la viewBox (20, 20), Y vers le haut.
        self.assertEqual(op['guides'][0]['path_mm'], [[-10, -15], [0, 0]])

    def test_directional_without_bars_is_not_applicable(self):
        with patch.object(mod, 'call') as call:
            r = mod.run_one('/cli', CORPUS, {'name': 'x', 'file': 'x.svg', 'guide_mm': None,
                                             'bars_mm': None}, 'directional_satin', 0.4, Path('.'))
        self.assertEqual(r['status'], 'not_applicable')
        call.assert_not_called()

    def test_bars_are_converted_like_import_svg(self):
        batches = []

        def fake(cli, *args, **kwargs):
            if args[1] == 'apply':
                batches.append(json.loads(Path(args[3]).read_text(encoding='utf-8')))
                return {'ok': False, 'outcomes': [{'ok': True}, {'ok': False, 'error': {
                    'code': 'E_REFUSED'}}]}
            return {'ok': True}

        shape = {'name': 'r', 'file': 'rectangle.svg', 'guide_mm': None,
                 'bars_mm': [{'a': [10, 22], 'b': [10, 18]},
                             {'a': [30, 22], 'b': [30, 18], 'terminal': True}]}
        with tempfile.TemporaryDirectory() as tmp, patch.object(mod, 'call', side_effect=fake):
            mod.run_one('/cli', CORPUS, shape, 'directional_satin', 0.4, Path(tmp))
        guides = batches[0]['operations'][1]['guides']
        self.assertEqual(guides[0], {'anchor_mm': [-10, -2], 'bar_end_mm': [-10, 2]})
        self.assertEqual(guides[1], {'anchor_mm': [10, -2], 'bar_end_mm': [10, 2],
                                     'terminal': True})

    def test_corpus_bars_touch_their_shape(self):
        manifest = json.loads((CORPUS / 'manifest.json').read_text(encoding='utf-8'))
        with_bars = {s['name'] for s in manifest['shapes'] if s['bars_mm']}
        self.assertTrue({'rectangle', 'biseau', 'u', 's', 'coude'} <= with_bars)

    def test_refusal_keeps_engine_reason(self):
        def fake(cli, *args, **kwargs):
            if args[1] == 'apply':
                return {'ok': False, 'outcomes': [
                    {'ok': True}, {'ok': False, 'error': {
                        'code': 'E_REFUSED', 'details': {'reason_code': 'branched_shape'}}}]}
            return {'ok': True}

        with tempfile.TemporaryDirectory() as tmp, patch.object(mod, 'call', side_effect=fake):
            r = mod.run_one('/cli', CORPUS, self.shape, 'skeleton', 0.4, Path(tmp))
        self.assertEqual(r['status'], 'rejected')
        self.assertEqual(r['reason'], 'branched_shape')


class CompareTest(unittest.TestCase):
    def test_identical_results_have_no_regression(self):
        rows = [row('rectangle', 'skeleton'), row('u', 'medial_axis', p95=5.8)]
        report = mod.compare(doc(rows), doc(json.loads(json.dumps(rows))))
        self.assertEqual(report['regressions'], [])
        self.assertEqual(report['improvements'], [])

    def test_regressions_are_named(self):
        base = doc([row('a', 'skeleton'), row('b', 'skeleton'), row('c', 'skeleton'),
                    row('d', 'skeleton')])
        cand = doc([row('a', 'skeleton', coverage=0.95),
                    row('b', 'skeleton', p95=9.0),
                    row('c', 'skeleton', status='rejected'),
                    row('d', 'skeleton', stitches=130)])
        metrics = {(r['shape'], r['metric']) for r in mod.compare(base, cand)['regressions']}
        self.assertEqual(metrics, {('a', 'coverage'), ('b', 'p95_deg_per_mm'), ('c', 'status'),
                                   ('d', 'stitches')})

    def test_small_noise_and_improvements(self):
        base = doc([row('a', 'skeleton', p95=20.0), row('b', 'skeleton', coverage=0.9)])
        cand = doc([row('a', 'skeleton', p95=10.0), row('b', 'skeleton', coverage=0.902)])
        report = mod.compare(base, cand)
        self.assertEqual(report['regressions'], [])
        self.assertEqual([(i['shape'], i['metric']) for i in report['improvements']],
                         [('a', 'p95_deg_per_mm')])

    def test_versioned_baseline_is_valid(self):
        baseline = json.loads((CORPUS / 'baseline/results.json').read_text(encoding='utf-8'))
        self.assertEqual(baseline['schema'], mod.SCHEMA)
        # La baseline epingle ses propres strategies (une strategie ajoutee ensuite apparait
        # comme une presence nouvelle dans `compare`, jamais comme une regression).
        self.assertEqual(len({(r['shape'], r['strategy']) for r in baseline['rows']}),
                         baseline['shapes'] * len(baseline['strategies']))
        self.assertTrue(set(baseline['strategies']) <= set(mod.STRATEGIES))
        self.assertTrue(all('timing' not in r for r in baseline['rows']))
        self.assertEqual(mod.compare(baseline, baseline)['regressions'], [])

    def test_visual_regression_is_named_and_old_baseline_is_accepted(self):
        def with_visual(gap):
            return {**row('a', 'skeleton'), 'visual': {'gap_mm': gap, 'break_ratio': 0.0}}
        report = mod.compare(doc([with_visual(0.1)]), doc([with_visual(0.5)]))
        self.assertEqual([r['metric'] for r in report['regressions']], ['gap_mm'])
        report = mod.compare(doc([row('a', 'skeleton')]), doc([with_visual(0.5)]))
        self.assertEqual(report['regressions'], [])

    def test_visual_baseline_is_complete(self):
        baseline = json.loads((CORPUS / 'baseline-visuelle/results.json')
                              .read_text(encoding='utf-8'))
        self.assertEqual(baseline['schema'], mod.SCHEMA)
        done = [r for r in baseline['rows'] if r['status'] == 'ok']
        self.assertTrue(done and all(r['visual'] for r in done))
        self.assertTrue(all('timing' not in r for r in baseline['rows']))
        self.assertEqual(mod.compare(baseline, baseline)['regressions'], [])


class MeasureTest(unittest.TestCase):
    def test_empty_satin_is_reported_and_project_is_left_alone(self):
        def fake(cli, *args, **kwargs):
            if '--object' in args:
                return {'object': {'stitches': None}, 'geometry': {'paths': []}}
            return {'embroidery_objects': [
                {'id': 1, 'type': 'tatami'},
                {'id': 2, 'type': 'auto_satin', 'region_area_mm2': 0.4,
                 'params': {'strategy': 'skeleton'}}]}

        with tempfile.TemporaryDirectory() as tmp, patch.object(mod, 'call', side_effect=fake):
            result = mod.measure_projects('/cli', [Path('p.osp')], Path(tmp), 'x', False, 1)
        self.assertEqual([(r['object'], r['error']) for r in result['rows']],
                         [(2, 'aucun point produit')])
        self.assertEqual(result['summary']['miette']['empty'], 1)


if __name__ == '__main__':
    unittest.main()
