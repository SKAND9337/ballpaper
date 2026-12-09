import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[3]
spec=importlib.util.spec_from_file_location('downloads',ROOT/'scripts/ci/prepare-downloads.py')
downloads=importlib.util.module_from_spec(spec);spec.loader.exec_module(downloads)
TARGETS=json.loads((ROOT/'packaging/targets.json').read_text())
SHA='a'*40

class DownloadsTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        source=b'exact source archive';self.identity=dict(commit=SHA,version='0.1.0',epoch=1,timestamp='20261209000000',sha256=hashlib.sha256(source).hexdigest())
        for t in TARGETS:
            root=self.artifact(t['id']);(root/'packages').mkdir(parents=True);(root/'input').mkdir();(root/'smoke').mkdir()
            package=root/'packages'/t['asset'];package.write_bytes(t['id'].encode())
            (root/'input/source.tar.gz').write_bytes(source)
            (root/'input/source.json').write_text(json.dumps(self.identity))
            (root/'verified.json').write_text(json.dumps(dict(target=t['id'],image=t['image'],source=self.identity,package=package.name,sha256=downloads.digest(package),clean_install=True)))
            (root/'smoke/result.json').write_text('{"result":"passed"}')
    def tearDown(self):self.temp.cleanup()
    def artifact(self,target):return self.root/'artifacts'/f'native-{target}-{SHA}'
    def prepare(self):downloads.prepare(self.root/'artifacts',self.root/'out',SHA,'weegulus/ballpaper','123')
    def test_complete_set(self):
        self.prepare();output=self.root/'out'
        self.assertEqual(len(list(output.iterdir())),9)
        for row in (output/'SHA256SUMS').read_text().splitlines():
            digest,name=row.split('  ');self.assertEqual(digest,downloads.digest(output/name))
        for t in TARGETS:self.assertTrue((output/t['asset']).is_file())
    def test_missing_target(self):
        (self.artifact('cachyos')/'verified.json').unlink()
        with self.assertRaises(FileNotFoundError):self.prepare()
    def test_other_commit(self):
        path=self.artifact('arch')/'input/source.json';value=json.loads(path.read_text());value['commit']='b'*40;path.write_text(json.dumps(value))
        with self.assertRaises(ValueError):self.prepare()
    def test_modified_package(self):
        (self.artifact('fedora45')/'packages'/TARGETS[1]['asset']).write_bytes(b'changed')
        with self.assertRaises(ValueError):self.prepare()
    def test_no_install_evidence(self):
        (self.artifact('debian13')/'smoke/result.json').write_text('{"result":"failed"}')
        with self.assertRaises(ValueError):self.prepare()
    def test_modified_source(self):
        (self.artifact('ubuntu2604')/'input/source.tar.gz').write_bytes(b'changed')
        with self.assertRaises(ValueError):self.prepare()
    def test_traversal(self):
        path=self.artifact('arch')/'verified.json';value=json.loads(path.read_text());value['package']='../../secret.deb';path.write_text(json.dumps(value))
        with self.assertRaises(ValueError):self.prepare()
    def test_target_catalogue(self):
        self.assertEqual({t['id'] for t in TARGETS},{'arch','cachyos','fedora45','ubuntu2604','debian13'})
        workflow=(ROOT/'.github/workflows/ci.yml').read_text()
        for t in TARGETS:
            self.assertRegex(t['image'],r'@sha256:[0-9a-f]{64}$')
            self.assertIn(t['asset'],t['install'])
            self.assertIn(t['id'],workflow)

if __name__=='__main__':unittest.main()
