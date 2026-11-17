#!/usr/bin/env python3
"""Deploy only DSiSSH files to the identified, previously backed-up console card."""
import argparse
import datetime
import import_ssh
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
UUID = '3555-1017'
SIZE = 3965190144

def run(*args):
    return subprocess.check_output(args, text=True).strip()

def sha(path):
    return hashlib.file_digest(path.open('rb'), 'sha256').hexdigest()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--import-ssh', type=Path, help='Import validated user identities/config and remove this laptop profile')
    args = parser.parse_args()
    ssh_plan = import_ssh.preflight(args.import_ssh) if args.import_ssh else None
    binary = ROOT / 'dist/DSiSSH.nds'
    expected = (ROOT / 'dist/SHA256SUMS').read_text().split()[0]
    if sha(binary) != expected:
        raise SystemExit('Build checksum mismatch')
    part = Path('/dev/disk/by-uuid', UUID).resolve(strict=True)
    disk = Path('/dev', run('lsblk', '-nro', 'PKNAME', str(part)))
    info = json.loads(run('lsblk', '-bJ', '--tree', '-o', 'PATH,SIZE,RM,LABEL,UUID', str(disk)))['blockdevices'][0]
    if info['size'] != SIZE or not info['rm']:
        raise SystemExit('Unexpected device size or non-removable target')
    children = info.get('children', [])
    if not any(c['uuid'] == UUID and c['label'] == '4GB' for c in children):
        raise SystemExit('Console SD identity does not match')
    mounted = subprocess.run(['findmnt', '-rn', '-S', str(part), '-o', 'TARGET'],
                             text=True, capture_output=True)
    if mounted.returncode:
        subprocess.run(['udisksctl', 'mount', '-b', str(part), '-o', 'ro',
                        '--no-user-interaction'], check=True)
    mount = Path(run('findmnt', '-rn', '-S', str(part), '-o', 'TARGET'))
    if not (mount / 'BOOT.NDS').is_file() or not (mount / '_nds/TWiLightMenu').is_dir():
        raise SystemExit('Expected TWiLight Menu++ files are absent')
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    record = ROOT / 'local/deployments' / stamp
    record.mkdir(parents=True)
    target = mount / 'NDS/DSiSSH.nds'
    if target.exists():
        shutil.copy2(target, record / 'previous-DSiSSH.nds')
    options = run('findmnt', '-rn', '-S', str(part), '-o', 'OPTIONS').split(',')
    if 'ro' in options:
        subprocess.run(['udisksctl', 'unmount', '-b', str(part), '--no-user-interaction'], check=True)
        subprocess.run(['udisksctl', 'mount', '-b', str(part), '-o', 'rw', '--no-user-interaction'], check=True)
        mount = Path(run('findmnt', '-rn', '-S', str(part), '-o', 'TARGET'))
        target = mount / 'NDS/DSiSSH.nds'
    app_data = mount / 'DSiSSH'
    app_data.mkdir(exist_ok=True)
    target.parent.mkdir(exist_ok=True)
    temporary = target.with_suffix('.nds.tmp')
    with binary.open('rb') as src, temporary.open('wb') as dst:
        shutil.copyfileobj(src, dst)
        dst.flush()
        os.fsync(dst.fileno())
    temporary.replace(target)
    # Preserve all user profiles, trust records and private keys on repeat deployment.
    for name in ['README.txt', 'profiles.example.tsv']:
        source = ROOT / 'sdroot/DSiSSH' / name
        destination = app_data / name
        shutil.copyfile(source, destination)
        if sha(source) != sha(destination):
            raise SystemExit(f'Read-back checksum mismatch: {name}')
    for source in (ROOT / 'dist/licenses').rglob('*'):
        if source.is_file():
            destination = app_data / 'licenses' / source.relative_to(ROOT / 'dist/licenses')
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
            if sha(source) != sha(destination):
                raise SystemExit(f'Licence read-back checksum mismatch: {source.name}')
    ssh_report = import_ssh.apply(ssh_plan, app_data) if ssh_plan else None
    os.sync()
    actual = sha(target)
    if actual != expected:
        raise SystemExit('Deployed binary read-back checksum mismatch')
    report = {'uuid': UUID, 'device': str(disk), 'bytes': binary.stat().st_size,
              'sha256': actual, 'git_commit': run('git', '-C', str(ROOT), 'rev-parse', 'HEAD'),
              'deployed_at': stamp, 'read_back_verified': True, 'hardware_tested': False}
    if ssh_report:
        report['ssh_import'] = ssh_report
    (record / 'deployment.json').write_text(json.dumps(report, indent=2) + '\n')
    subprocess.run(['udisksctl', 'unmount', '-b', str(part), '--no-user-interaction'], check=True)
    print(f'Verified and unmounted {part}. SD card is ready to remove.')
    print(f'Deployment record: {record / "deployment.json"}')

if __name__ == '__main__':
    main()
