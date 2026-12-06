import importlib.util
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('scenario_check', ROOT/'check.py')
check = importlib.util.module_from_spec(spec); spec.loader.exec_module(check)


def bitmap(width=3,height=2,bits=8,pixels=None):
    offset=54+1024;stride=(width+3)&~3
    data=bytearray(offset+stride*height)
    struct.pack_into('<2sIHHI',data,0,b'BM',len(data),0,0,offset)
    struct.pack_into('<IiiHHIIiiII',data,14,40,width,height,1,bits,0,stride*height,0,0,256,0)
    if pixels is not None:
        for y in range(height):data[offset+y*stride:offset+y*stride+width]=bytes(pixels[y*width:(y+1)*width])
    # Padding intentionally contains a value not in the actual pixels.
    for y in range(height):data[offset+y*stride+width:offset+(y+1)*stride]=b'\xff'*(stride-width)
    return data


class StructuralTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.scenario=Path(self.temp.name)/'Test.ocs';self.scenario.mkdir()
        (self.scenario/'Scenario.txt').write_text('[Head]\nTitle=Test\n[Landscape]\nMapWidth=80\n')
    def test_rgb_map_rejected(self):
        (self.scenario/'Map.bmp').write_bytes(bitmap(bits=24))
        self.assertFalse(check.check(self.scenario)['passed'])
    def test_truncated_map_rejected(self):
        (self.scenario/'Map.bmp').write_bytes(bitmap()[:-1])
        self.assertFalse(check.check(self.scenario)['passed'])
    def test_padding_not_indices(self):
        p=self.scenario/'Map.bmp';p.write_bytes(bitmap(pixels=[28]*6))
        self.assertEqual(check.read_bitmap(p)['indices'],[28])
    def test_pair_dimension_mismatch(self):
        (self.scenario/'MapFg.bmp').write_bytes(bitmap())
        (self.scenario/'MapBg.bmp').write_bytes(bitmap(width=4))
        self.assertIn('MapFg.bmp and MapBg.bmp dimensions differ',check.check(self.scenario)['errors'])
    def test_bitmap_and_script_are_allowed(self):
        (self.scenario/'MapFg.bmp').write_bytes(bitmap())
        (self.scenario/'Map.c').write_text('func InitializeMap() { return true; }')
        self.assertTrue(check.check(self.scenario)['passed'])
    def test_legacy_ift_mask_and_modern_full_indices(self):
        (self.scenario/'Map.bmp').write_bytes(bitmap(pixels=[156]*6))
        self.assertFalse(any('indices' in x for x in check.check(self.scenario)['warnings']))
        (self.scenario/'Map.bmp').rename(self.scenario/'MapFg.bmp')
        self.assertTrue(any('156' in x for x in check.check(self.scenario)['warnings']))
    def test_custom_texmap_selected_without_merging_default(self):
        mat=self.scenario/'Material.ocg';mat.mkdir();((mat/'TexMap.txt').resolve()).write_text('OverloadMaterials\nOverloadTextures\n200=Slime-slime\n')
        (self.scenario/'MapFg.bmp').write_bytes(bitmap(pixels=[200]*6))
        r=check.check(self.scenario)
        self.assertEqual(Path(r['texmap']),(mat/'TexMap.txt').resolve())
        self.assertFalse(any('indices' in x for x in r['warnings']))
    def test_definition_id_required(self):
        obj=self.scenario/'Slime.ocd';obj.mkdir();(obj/'DefCore.txt').write_text('[DefCore]\nWidth=10\n')
        self.assertTrue(any('missing [DefCore] id' in e for e in check.check(self.scenario)['errors']))
    def test_minimal_landscape_only_scenario_is_valid(self):
        (self.scenario/'Scenario.txt').write_text('[Landscape]\nMapWidth=80\n')
        result=check.check(self.scenario)
        self.assertTrue(result['passed'], result)
        self.assertTrue(any('[Head]' in warning for warning in result['warnings']))
    def test_missing_scenario_core(self):
        (self.scenario/'Scenario.txt').unlink()
        self.assertFalse(check.check(self.scenario)['passed'])


@unittest.skipUnless((check.REPO/'build/c4script').is_file(),'build/c4script unavailable')
class RealSyntaxTests(unittest.TestCase):
    def test_real_parser_errors_are_not_hidden_by_zero_exit(self):
        with tempfile.TemporaryDirectory() as temp:
            p=Path(temp)/'Bad.c';p.write_text('func Main() { var a = ; }')
            result=check.syntax_check(p,check.REPO/'build/c4script')
            self.assertFalse(result['passed']);self.assertIn('ERROR:',result['diagnostics'])
    def test_unknown_engine_names_are_not_linked(self):
        with tempfile.TemporaryDirectory() as temp:
            p=Path(temp)/'Good.c';p.write_text('#appendto Clonk\nfunc Test() { TotallyUnknownFunction(); return _inherited(...); }')
            self.assertTrue(check.syntax_check(p,check.REPO/'build/c4script')['passed'])
    def test_check_does_not_execute_main(self):
        with tempfile.TemporaryDirectory() as temp:
            p=Path(temp)/'NoRun.c';p.write_text('func Main() { while(true) {} }')
            self.assertTrue(check.syntax_check(p,check.REPO/'build/c4script',timeout=2)['passed'])

if __name__=='__main__': unittest.main()
