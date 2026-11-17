"""Exercise card import with disposable fixture data, never the user's keys."""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('import_ssh', ROOT/'scripts/import_ssh.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class ImportTest(unittest.TestCase):
    def test_profiles_trust_and_verified_copy(self):
        with tempfile.TemporaryDirectory(dir=ROOT/'local') as tmp:
            source, card = Path(tmp)/'source', Path(tmp)/'card'
            source.mkdir(); card.mkdir()
            for name, data in [('config', b'Host test\n User test\n'),
                               ('identity', b'fixture-private-key-placeholder'),
                               ('identity.pub', b'fixture-public-key-placeholder'),
                               ('known_hosts', b'server ssh-ed25519 public\n')]:
                (source/name).write_bytes(data)
            files = list(source.iterdir())
            laptop = '192.0.2.10\t22\tlocal-user\t\n'
            other = 'remote.example\t22\tremote-user\t\n'
            (card/'profiles.tsv').write_text(laptop+other)
            (card/'profiles.tsv.bak').write_text(laptop)
            (card/'profiles.tsv.tmp').write_text(laptop)
            (card/'known_hosts').write_text('old ssh-rsa public\n')
            plan = dict(files=files, keys=[source/'identity'], user='local-user',
                        hashes={p.name: module.digest(p) for p in files},
                        local_hosts={'192.0.2.10'}, audit='fixture')
            report = module.apply(plan,card)
            self.assertEqual(report['laptop_profiles_removed'],3)
            self.assertEqual((card/'profiles.tsv').read_text(),other)
            self.assertEqual((card/'profiles.tsv.bak').read_text(),'')
            self.assertFalse((card/'profiles.tsv.tmp').exists())
            self.assertIn(b'old ssh-rsa public', (card/'known_hosts').read_bytes())
            self.assertIn(b'server ssh-ed25519 public', (card/'known_hosts').read_bytes())
            self.assertEqual((card/'ssh/config').read_bytes(),(source/'config').read_bytes())
            self.assertEqual((card/'ssh/identity').read_bytes(),(source/'identity').read_bytes())
            self.assertTrue(report['source_files_unchanged'])

if __name__ == '__main__':
    unittest.main()
