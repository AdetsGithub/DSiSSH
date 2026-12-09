"""Exercise card import with disposable fixture data, never the user's keys."""
import base64
import importlib.util
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('import_ssh', ROOT/'scripts/import_ssh.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class ImportTest(unittest.TestCase):
    def test_preflight_rejects_plaintext_in_mixed_identity_set(self):
        with tempfile.TemporaryDirectory(dir=ROOT/'local') as tmp:
            source = Path(tmp)
            (source/'config').write_text('Host test\n HostName 192.0.2.1\n User test\n')
            for name, passphrase in [('encrypted', 'fixture-passphrase'), ('plaintext', '')]:
                subprocess.run(['ssh-keygen', '-q', '-t', 'ed25519', '-a', '4', '-N', passphrase,
                                '-f', str(source/name)], check=True)
            with self.assertRaisesRegex(ValueError, 'Identity plaintext is unencrypted'):
                module.preflight(source)

    def test_encrypted_preflight_and_mismatched_public_key(self):
        with tempfile.TemporaryDirectory(dir=ROOT/'local') as tmp:
            source = Path(tmp)
            (source/'config').write_text('Host test\n HostName 192.0.2.1\n User test\n IdentityFile ~/.ssh/identity\n')
            subprocess.run(['ssh-keygen', '-q', '-t', 'ed25519', '-a', '4',
                            '-N', 'fixture-passphrase', '-f', str(source/'identity')], check=True)
            before = (source/'identity').read_bytes()
            raw = bytearray(base64.b64decode(b''.join(before.splitlines()[1:-1])))
            # Reject unsupported ciphers and excessive work before prompting.
            invalid_cipher = raw.replace(b'aes256-ctr', b'aes128-ctr', 1)
            pos = 15
            for _ in range(2):
                n = struct.unpack_from('>I', raw, pos)[0]
                pos += 4 + n
            options = pos + 4
            salt_len = struct.unpack_from('>I', raw, options)[0]
            for rounds in (0, 1025):
                invalid_rounds = bytearray(raw)
                struct.pack_into('>I', invalid_rounds, options + 4 + salt_len, rounds)
                encoded = base64.encodebytes(invalid_rounds)
                (source/'identity').write_bytes(before.splitlines()[0] + b'\n' + encoded +
                                               before.splitlines()[-1] + b'\n')
                with self.assertRaisesRegex(ValueError, 'bcrypt'):
                    module.preflight(source)
            (source/'identity').write_bytes(before.splitlines()[0] + b'\n' +
                                           base64.encodebytes(invalid_cipher) +
                                           before.splitlines()[-1] + b'\n')
            with self.assertRaisesRegex(ValueError, 'cipher'):
                module.preflight(source)
            (source/'identity').write_bytes(before)
            plan = module.preflight(source)
            self.assertEqual(len(plan['keys']), 1)
            self.assertEqual((source/'identity').read_bytes(), before)
            card = source/'card'
            (card/'ssh').mkdir(parents=True)
            old_key = card/'ssh/identity'
            subprocess.run(['ssh-keygen', '-q', '-t', 'ed25519', '-N', '', '-f', str(old_key)],
                           check=True)
            plaintext = old_key.read_bytes()
            mismatched_public = old_key.with_suffix('.pub').read_bytes()

            (source/'identity').write_bytes(plaintext)
            with self.assertRaisesRegex(RuntimeError, 'Source SSH file changed.*identity'):
                module.apply(plan, card)
            self.assertFalse((card/'ssh/config').exists())
            self.assertEqual(old_key.read_bytes(), plaintext)
            (source/'identity').write_bytes(before)

            module.apply(plan, card)
            self.assertEqual(old_key.read_bytes(), before)
            self.assertFalse((card/'ssh/identity.tmp').exists())
            (source/'identity.pub').write_bytes(mismatched_public)
            with self.assertRaisesRegex(ValueError, 'companion'):
                module.preflight(source)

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
