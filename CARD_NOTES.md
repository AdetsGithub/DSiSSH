# Local card notes

## Card identity and backup

My deployment script checks for this card before writing: label `4GB`, UUID `3555-1017`, size 3,965,190,144 bytes. It requires Python 3.11 or newer, `lsblk`, `findmnt` and `udisksctl`, plus access to the card through the local mount service.

The original card backup for this setup is at `../DSi/sd-backup-2026-12-05/`.

## Deployment

I run this from the repository root. The checks in
`scripts/deploy.py` use the identity above. The script also looks for `BOOT.NDS`
and `_nds/TWiLightMenu` before writing.

```sh
./scripts/deploy.py
```

The script checks the build checksum and card before copying the ROM, help and
licences. It mounts writable if needed, reads the copies back to check their
hashes, flushes writes and unmounts. It leaves my profiles, host trust and keys
in place. It doesn’t touch NAND or flash the whole card.

To import SSH config and identities, first run `./scripts/check.sh`, then:

```sh
python3 scripts/deploy.py --import-ssh ~/.ssh
```

The [README](README.md#imported-ssh-config-and-jump-hosts) lists the supported
config rules; [the deployment section](README.md#deploy-and-roll-back) covers
key formats and import checks.

I keep deployment records and the previous ROM in ignored `local/deployments/`.
To roll back, copy `previous-DSiSSH.nds` from the relevant deployment to
`NDS/DSiSSH.nds`. This restores the executable only.
