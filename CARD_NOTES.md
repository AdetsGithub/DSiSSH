# Local card notes

## Card identity and backup

The automated deployment helper is specific to my console card: label `4GB`, UUID `3555-1017`, size 3,965,190,144 bytes. It requires Python 3.11 or newer, `lsblk`, `findmnt` and `udisksctl`, plus access to the card through the local mount service.

The original card backup for this setup is at `../DSi/sd-backup-2026-12-05/`.

## Deployment

Run commands from the repository root. The helper's identity checks in
`scripts/deploy.py` are configured for this card. It also checks for `BOOT.NDS`
and `_nds/TWiLightMenu` before writing.

```sh
./scripts/deploy.py
```

The helper verifies the build checksum, card identity and launcher files, mounts
writable if needed, copies the application/help/licences, checks read-back
hashes, flushes writes and unmounts the card. Ordinary deployment preserves
profiles, trust and private keys. No NAND or whole-card flash is performed.

To import SSH config and identities, first run `./scripts/check.sh`, then:

```sh
python3 scripts/deploy.py --import-ssh ~/.ssh
```

See README.md for supported import formats and preflight behavior.

Deployment records and any previous binary are stored in ignored
`local/deployments/`. To roll back the application, copy the recorded
`previous-DSiSSH.nds` to `NDS/DSiSSH.nds`; this rolls back the executable only.
