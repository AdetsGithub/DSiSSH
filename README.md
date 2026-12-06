# DSiSSH

A [BlocksDS](https://blocksds.skylyrac.net/) SSH terminal for the Nintendo DSi, using the console SD card and saved DSi Wi-Fi settings.

![DSiSSH running a remote terminal on a Nintendo DSi, with shell output on the top screen and the touch keyboard on the bottom screen.](demo-img.jpeg)

## Use on the DSi

1. Configure a working Wi-Fi connection in DSi System Settings (advanced settings for WPA2). The application requires **DSi mode**.
2. Launch `NDS/DSiSSH.nds` from **Unlaunch's file browser**, the working launch method on the tested console. TWiLight Menu++ launch remains problematic there; if using it, press **Y** on the application and select **DSi mode**.
3. At the eight-second Wi-Fi menu, **A** selects the DSi/WPA2 radio (also the automatic default), **X** selects the DS-compatible radio, and **R** opens a touch-keyboard test. DS-compatible mode supports existing open/WEP networks only. Do not change router security to test it.
4. After Wi-Fi connects, choose a saved profile, an imported SSH alias, or **New connection**. With no saved profiles or imported aliases, the host/IP field opens immediately. In menus, use physical or touch Up/Down, then **A** or touch Enter.
5. For a manual connection, enter the host name or IPv4 address, port (normally 22), username and optional private-key path. Leave the key path blank for password authentication. Passwords and key passphrases are masked and never saved.
6. Compare the displayed SHA-256 server fingerprint with one obtained independently from your server. **A** accepts and saves a new host; **B** rejects it. A changed key stops login. Each jump host is verified separately before authentication.
7. Enter commands with the touch keyboard. **SELECT** sends Ctrl+C to the remote program; **START** disconnects.
8. To scroll, tap **Scroll OFF** above the keyboard to switch it **ON**, then use the D-pad or touch Up/Down arrows. Tap **Scroll ON** to restore ordinary arrow-key input. This is the hardware-confirmed scrolling method on the tested console.

The server must be reachable from the DSi's network, have SSH enabled, and permit the selected authentication method. For access away from home, provide the route through an external VPN-capable gateway or another existing network arrangement. Named SSH jump hosts are supported through imported config.

| Control | Action during an SSH session |
| --- | --- |
| Touch keyboard | Type, Enter, Backspace, Tab; sticky Ctrl/Alt |
| D-pad | Terminal arrow keys |
| SELECT | Send Ctrl+C (`03`); keep SSH connected |
| Hold Y while typing | Ctrl |
| Hold X while typing | Alt |
| A | Enter |
| B (or R) | Escape |
| Tap Scroll ON/OFF above the keyboard | Toggle scrolling with arrows, without holding L |
| Hold left shoulder L + physical or touch Up / Down | Scroll when L is detected; hold D-pad to repeat |
| START | Disconnect or cancel; exit at host list |

In connection and password fields, **A** accepts and **B** cancels. With scrolling enabled, Up browses local shell history and Down returns toward the live screen, eight lines per step. Typing or pressing A/B/R returns to the live screen. When an application requests mouse capture (including Codex CLI's full-screen transcript), scrolling sends wheel events so the application scrolls its own content. Other alternate-screen apps can browse earlier shell history; their alternate-screen contents are not recorded locally.

The lower screen shows `History: offset/available lines`, `No scrollback yet`, or `Scroll: remote application`. The on-screen toggle works independently of the L shoulder button. The last status row shows the live L/Up/Down states; physical L detection remains unverified on the tested console. Output above reserved footer rows is retained too. To check, run `seq 1 100` in the shell, enable scrolling, then press Up; Down returns toward offset 0.

For touch Ctrl+C, tap **Ctrl**, release it, then tap **c**. Holding physical **Y** while tapping **c** also works. SELECT sends one ETX byte per press regardless of sticky modifiers. The remote application decides how to handle Ctrl+C.

The terminal is 32 columns by 24 rows, with a VT100 subset, 16 colours, alternate screen, scrolling regions, cursor queries and 256 lines of scrollback. UTF-8 box drawing is approximated with ASCII; other Unicode becomes `?`. There is one active terminal session, no SFTP, no SSH-agent forwarding and no onboard VPN. DNS resolution and individual cryptographic operations can pause input briefly.

## Keys and server identity

Manual connections support **RSA/ECDSA PEM identities** (including encrypted RSA PEM) and **unencrypted Ed25519 identities in OpenSSH format**. Keep the `.pub` companion alongside each identity. Ed25519 signing uses pinned Monocypher 4.0.3 through libssh2's public signing callback; original keys are not converted. Encrypted OpenSSH identities and security-token keys are unsupported.

For example, on your computer:

```sh
ssh-keygen -t rsa -b 3072 -m PEM -f dsi_rsa
```

Install `dsi_rsa.pub` in the target account's `authorized_keys` through a trusted connection. Copy **both** `dsi_rsa` and `dsi_rsa.pub` into `DSiSSH/` on the console SD. Enter `sd:/DSiSSH/dsi_rsa` in the client and supply its passphrase when prompted. Keep a passphrase on this private key: the SD card does not provide filesystem permissions for it.

To inspect an ECDSA server fingerprint on Linux:

```sh
ssh-keygen -lf /etc/ssh/ssh_host_ecdsa_key.pub -E sha256
```

Use the corresponding server public-key file if RSA or another ECDSA curve is negotiated. Server host keys must be ECDSA or RSA with SHA-2 signatures; Ed25519 support is for **client identities**, not server host keys. The client requires SHA-2 key exchange, AES-CTR and SHA-2 MACs; it does not require enabling obsolete server algorithms.

Accepted keys are stored in `DSiSSH/known_hosts`. Resolve a changed-key warning independently before editing that file. Trust is saved before credentials are sent. Profile and trust-file replacement uses a recoverable `.bak` rotation because FatFs cannot rename over an existing destination.

## Imported SSH config and jump hosts

After importing with the deployment command below, choose an alias directly from the host menu. The client reads `DSiSSH/ssh/config`, with up to 32 explicit aliases and 12 identities. Explicit `IdentityFile` rules are honored. If an alias does not specify an identity, choose an imported key from the picker. For a jump destination, the gateway identity is suggested; a key filename matching the destination alias takes precedence in the picker.

Supported config rules are:

- `Host` patterns and negation, `HostName`, `Port`, `User`, `IdentityFile`, `IdentitiesOnly`, and `ProxyJump`, with OpenSSH first-value rules.
- `Match all` and the bounded TCP-probe form `Match host PATTERN exec "nc -z -w SECONDS IPv4 PORT"`, with a timeout of 1–5 seconds. The DSi performs the probe at connection time; it never executes a shell.
- Named jump aliases, including nested aliases, up to **four SSH sessions total** (gateways plus destination). Each hop uses an authenticated `direct-tcpip` tunnel and performs its own host-key check; destination DNS resolution happens through the gateway.

`~/.ssh/KEY_NAME` identity paths map to the imported directory. Comma-separated jumps and inline `user@host:port` jumps must be expressed as named `Host` blocks. Cycles and unsupported active directives fail visibly. This is a supported subset of OpenSSH config.

If configured keys are rejected, the client checks the server's methods and requests that host's password. `IdentitiesOnly yes` restricts keys, not password login. Keyboard-interactive password challenges are also supported. Check the `user@alias` above each prompt: gateway and destination authenticate independently, and a gateway password is never automatically sent to a destination. Password fallback allows up to three attempts, **START** cancels, and time spent typing is excluded from the network timeout. Passwords are masked, never saved to config/profile/log files, and response buffers are cleared after use.

## Files on the SD card

| Path | Purpose |
| --- | --- |
| `NDS/DSiSSH.nds` | Application |
| `DSiSSH/README.txt` | On-card usage and troubleshooting guide |
| `DSiSSH/profiles.tsv` | Up to eight manual profiles: tab-separated host, port, username and optional key path |
| `DSiSSH/profiles.example.tsv` | Examples only; not loaded automatically |
| `DSiSSH/known_hosts` | Accepted server public keys, including merged imported trust |
| `DSiSSH/wifi-startup.log` | Wi-Fi startup diagnostics, when writable |
| `DSiSSH/ssh/` | Imported config, identities, public companions and original `known_hosts` |
| `DSiSSH/ssh/default-user` | Importing computer's username, used as the default SSH user |
| `DSiSSH/ssh/identities.list` | Imported identity paths used by the key picker |
| `DSiSSH/licenses/` | Application and dependency licence notices |

Selecting a saved manual profile opens its fields for editing. Saving a new profile when eight already exist replaces the last one. Profiles never contain passwords.

## Wi-Fi startup troubleshooting

Startup labels SD access, radio initialization, association and IPv4 acquisition separately. SD/radio initialization has a 15-second watchdog; association and IPv4 acquisition have a 45-second deadline. Input and an elapsed-time counter remain active while waiting. If a driver stalls, **power off before retrying**: it may still hold locks.

The client mounts the native console `sd:` interface and skips the loader-patched DLDI probe, even if an older loader labels the card `fat:`. Radio association and IP queries run on a worker; the packet worker shares CPU priority with input and lwIP. Progress uses direct console output and independent hardware timers so a worker holding stdout or replacing a VBlank callback cannot stop the progress counter.

`DSiSSH/wifi-startup.log` records the selected driver, initialization results, saved Wi-Fi profile count, association transitions, visible/compatible/matching AP counts, input counters and assigned IPv4 address. It does not log network passwords or typed SSH commands. During association a separate storage worker checkpoints the trace every five seconds and on failure. At the retry screen, wait for **Log: saved** before powering off; `pending` or `saving` means the checkpoint has not finished, and forced power-off can lose the last few seconds.

A log-open failure displays its errno, error text and native SD status; it does not imply a physical lock switch. Continuing without logging disables subsequent log attempts. After a connection timeout, **A** retries saved settings, **R** tests the keyboard, and **START** exits. A valid IPv4 address is sufficient to continue without a DNS server; use numeric SSH addresses in that case.

Unlaunch's Wi-Fi boot uses a different software stack, so success there alone does not prove BlocksDS connectivity. Direct launch of this application from Unlaunch has connected with the DSi/WPA2 driver on the tested console; TWiLight launch still needs investigation.

## Build

Requirements: Linux, Git and Docker accessible by your user. Run commands from the repository root. Initial builds need network access to fetch the image, packages and submodule.

```sh
git submodule update --init --recursive
./scripts/container.sh scripts/build.sh
```

The wrapper builds or refreshes the `dsissh-build` image when the Dockerfile changes. The image pins the BlocksDS base digest and verifies the SHA-256 of Mbed TLS 3.6.4-2. libssh2 1.11.1 is pinned as a submodule; Monocypher 4.0.3 is vendored. Host build utilities come from Ubuntu packages.

Outputs are `dist/DSiSSH.nds`, `dist/SHA256SUMS`, `dist/toolchain-packages.txt` and `dist/licenses/`. ARM7 uses the SDK's DSWiFi core. Wi-Fi initializes before Mbed TLS obtains entropy from `Wifi_Random`. DSi execution mode is required regardless of the selected radio driver.

## Tests and hardware status

```sh
./scripts/check.sh
```

This runs native tests in an isolated, short-lived Docker container with disposable credentials and OpenSSH servers listening only on its loopback interface. It does not expose a network port or change this computer's SSH/PAM configuration. The first run also downloads the pinned Mbed TLS source.

Coverage includes terminal parsing and cursor restoration, storage recovery, startup logging, config routing, key parsing/signing, import fixtures, host trust, password/key/keyboard-interactive authentication, password fallback, ProxyJump, PTY input/size, Ctrl+C, cancellation and timeouts. Native tests use the same SSH code and Mbed TLS release/configuration as the target, with Linux entropy replacing the DSi hardware source. Terminal tests include 100,000 deterministic random bytes under ASan/UBSan.

See [development and emulator checks](docs/DEVELOPMENT.md) for the preview modes, screenshot scripts and source map. Emulator checks exercise actual UI code but cannot verify DSi SD/radio connectivity.

On the tested physical console, direct Unlaunch launch, WPA2/IPv4, password login, command entry, password fallback and ProxyJump have been confirmed. The current application identifies itself as **startup-13**. On **6 December 2026**, the user confirmed that scrolling with the on-screen **Scroll ON/OFF** toggle works on the physical DSi. Use this method on the tested console; physical L-button detection has not been confirmed fixed after startup-12 reported `L:--` while the button was held. Native and emulator regressions also cover scroll routing, button transitions and returning to ordinary arrows. Application-exit display restoration and Ctrl+C retain native/emulator coverage; physical retesting of those issues remains pending.

For hardware acceptance after changes, launch on the DSi, acquire an IP, log in, type commands, test SELECT/Ctrl+C and ordinary arrows, then toggle scrolling on and off in the shell and a full-screen app. Run `nano` and `tmux`, exit back to the shell and reconnect. Check the physical L shortcut separately. Build and native integration success alone do not establish these hardware results.

## Deploy and roll back

For another card, copy `dist/DSiSSH.nds` to `NDS/DSiSSH.nds`, the files from `sdroot/DSiSSH/` to `DSiSSH/`, and `dist/licenses/` to `DSiSSH/licenses/`. Preserve existing profiles, trust records and private keys.

The automated deployment helper is specific to the previously backed-up console card: label `4GB`, UUID `3555-1017`, size 3,965,190,144 bytes. It requires Python 3.11 or newer, `lsblk`, `findmnt` and `udisksctl`, plus access to the card through the local mount service.

```sh
./scripts/deploy.py
```

It verifies the build checksum, card identity and launcher files, mounts writable if needed, copies the application/help/licences, checks read-back hashes, flushes writes and unmounts the card. Ordinary deployment preserves profiles, trust and private keys. No NAND or whole-card flash is performed.

To import SSH config and identities as part of deployment, first run `./scripts/check.sh` to build the production parser/key-audit executable, then:

```sh
python3 scripts/deploy.py --import-ssh ~/.ssh
```

Import additionally requires the host's `ssh-keygen` and `hostname` commands. Its current preflight accepts **1–12 unencrypted OpenSSH Ed25519 identities** with matching `.pub` companions and a `config` containing explicit aliases. Although manual login supports PEM keys, this importer audits every discovered private key with the Ed25519 loader and rejects other formats or encrypted keys. Use a directory containing only the supported files if your usual `.ssh` directory includes other identities.

Preflight checks every alias with LAN probes forced both true and false before card writes; it does not contact remote hosts or execute config commands. Import copies config, all discovered supported key pairs and optional original `known_hosts` into `DSiSSH/ssh/`, writes the default user/identity list, and merges public trust into `DSiSSH/known_hosts`. It removes manual profiles matching the importing computer's local hostnames/addresses and username, including recovery copies. Source files remain unchanged, private keys are never staged in this repository, and the computer's SSH server is not reconfigured. Imported private keys are unencrypted on the card.

Deployment records and any previous binary are stored in ignored `local/deployments/`. To roll back the application, copy the recorded `previous-DSiSSH.nds` to `NDS/DSiSSH.nds`; this rolls back the executable only. The original card backup for this setup is at `../DSi/sd-backup-2026-12-05/`.

## Source and licences

Application code is MIT licensed; see [LICENSE](LICENSE). libssh2 is BSD-3-Clause; Monocypher, BlocksDS/libnds and Mbed TLS have their own notices. `scripts/build.sh` collects dependency notices in `dist/licenses/` for deployment.

References: [BlocksDS Wi-Fi](https://blocksds.skylyrac.net/tutorial/advanced/wifi/), [BlocksDS Docker setup](https://blocksds.skylyrac.net/docs/setup/docker/), [libssh2](https://libssh2.org/).


DSiWiFi integration: when `sd:/DSiWiFi/selected-network.conf` contains a valid version-1 selection, DSi/WPA2 mode first reconnects using that profile. Missing/invalid selections retain firmware autoconnection; a failed selection falls back to firmware profiles before the existing retry screen. DS-compatible mode ignores the selection. Wi-Fi management remains in the separate DSiWiFi application. Its shared parser/SDK adapter are mirrored in `include/`, with identical-copy and native security-selection tests in the adjacent DSiWiFi repository. No running connection is transferred between applications. Clear/forget the selection in DSiWiFi to return to firmware defaults. Wi-Fi passwords in the selection file are readable from the SD card and never logged.
