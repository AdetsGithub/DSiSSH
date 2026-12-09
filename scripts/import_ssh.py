"""Validate and import the explicitly requested user SSH files to the console SD.

Private keys are read only from the supplied directory and written only to the
identified card by deploy.py. They are never staged or committed in the repo.
"""
import hashlib
import os
from pathlib import Path
import pwd
import socket
import subprocess

ROOT = Path(__file__).resolve().parents[1]

def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def preflight(source):
    source = Path(source).expanduser().resolve(strict=True)
    keys = []
    for path in sorted(source.iterdir()):
        if not path.is_file() or path.is_symlink():
            continue
        with path.open('rb') as stream:
            first = stream.readline(100)
        if first.startswith(b'-----BEGIN ') and b'PRIVATE KEY-----' in first:
            keys.append(path)
    if not keys or len(keys) > 12:
        raise ValueError('Expected 1 to 12 supported identities')
    for path in keys:
        if any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.' for c in path.name):
            raise ValueError('Unsupported identity filename')
    files = [source/'config', *keys, *(p.with_name(p.name+'.pub') for p in keys)]
    if (source/'known_hosts').is_file():
        files.append(source/'known_hosts')
    hashes = {p.name: digest(p) for p in files}
    user = pwd.getpwuid(os.getuid()).pw_name
    # This executable uses exactly the portable parser and Ed25519 loader that
    # the target uses; no network calls or Match shell commands are performed.
    # Encrypted envelopes are checked against their embedded public key, without
    # requesting a passphrase or writing a decrypted private key. Full private
    # key consistency is verified by the DSi when unlocking at connection time.
    # Require this flag so an older audit executable fails closed.
    audit = subprocess.run([str(ROOT/'build/native/ssh-import-audit'),
                            '--encrypted-only', str(source/'config'), str(source), user,
                            *map(str, keys)], capture_output=True, text=True)
    if audit.returncode:
        raise ValueError('Production parser/key audit failed (rebuild with scripts/check.sh '
                         'if outdated): ' + audit.stderr.strip())
    local_hosts = {'localhost', '127.0.0.1', socket.gethostname(), socket.getfqdn()}
    local_hosts.update(subprocess.check_output(['hostname', '-I'], text=True).split())
    return {'source': source, 'keys': keys, 'files': files, 'user': user,
            'hashes': hashes,
            'local_hosts': local_hosts, 'audit': audit.stdout.strip()}

def write_verified(destination, data):
    temporary = destination.with_name(destination.name + '.tmp')
    with temporary.open('wb') as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temporary, destination)
    if destination.read_bytes() != data:
        raise RuntimeError(f'SD read-back mismatch: {destination.name}')

def apply(plan, app_data):
    contents = {}
    for src in plan['files']:
        data = src.read_bytes()
        if hashlib.sha256(data).hexdigest() != plan['hashes'][src.name]:
            raise RuntimeError(f'Source SSH file changed during import: {src.name}')
        contents[src.name] = data
    dest = app_data/'ssh'
    dest.mkdir(exist_ok=True)
    for name, data in contents.items():
        write_verified(dest/name, data)
    write_verified(dest/'default-user', (plan['user']+'\n').encode())
    write_verified(dest/'identities.list', ''.join(f'~/.ssh/{p.name}\n' for p in plan['keys']).encode())
    # Import the user's existing server trust while retaining DSi-added trust.
    imported = dest/'known_hosts'
    if imported.exists():
        trust = app_data/'known_hosts'
        lines = (trust.read_bytes().splitlines() if trust.exists() else [])
        for line in imported.read_bytes().splitlines():
            if line not in lines:
                lines.append(line)
        write_verified(trust, b'\n'.join(lines)+b'\n')
    removed = 0
    profile_names = ['profiles.tsv', 'profiles.tsv.bak', 'profiles.tsv.tmp']
    snapshots = {name: (app_data/name).read_text() for name in profile_names
                 if (app_data/name).exists()}
    for name, previous in snapshots.items():
        path = app_data/name
        kept = []
        for line in previous.splitlines(keepends=True):
            fields = line.rstrip('\r\n').split('\t')
            if len(fields) >= 3 and fields[0] in plan['local_hosts'] and fields[2] == plan['user']:
                removed += 1
            else:
                kept.append(line)
        # Write backups as well so storage recovery cannot resurrect the profile.
        if name.endswith('.tmp'):
            path.unlink(missing_ok=True)
        else:
            write_verified(path, ''.join(kept).encode())
    return {'identity_count': len(plan['keys']), 'laptop_profiles_removed': removed,
            'source_files_unchanged': all(digest(p)==plan['hashes'][p.name] for p in plan['files']),
            'all_imported_files_read_back_verified': True, 'audit': plan['audit']}
