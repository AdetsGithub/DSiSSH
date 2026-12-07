# DSiSSH

DSiSSH is my SSH terminal for the Nintendo DSi. It uses [BlocksDS](https://blocksds.skylyrac.net/), the console’s SD card and saved DSi Wi-Fi settings.

![DSiSSH running a remote terminal on a Nintendo DSi, with shell output on the top screen and the touch keyboard on the bottom screen.](demo-img.jpeg)

## Use on the DSi

1. Configure a working Wi-Fi connection in DSi System Settings (advanced settings for WPA2). The application requires **DSi mode**.
2. Launch `NDS/DSiSSH.nds` from **Unlaunch's file browser**, which works on my DSi. I still have trouble launching it through TWiLight Menu++; if using it, press **Y** on the application and select **DSi mode**.
3. At the eight-second Wi-Fi menu, **A** selects the DSi/WPA2 radio (also the automatic default), **X** selects the DS-compatible radio, and **R** opens a touch-keyboard test. DS-compatible mode supports existing open/WEP networks only. Do not change router security to test it.
4. After Wi-Fi connects, choose a saved profile, an imported SSH alias, or **New connection**. With no saved profiles or imported aliases, the host/IP field opens immediately. In menus, use the D-pad, then **A** or touch Enter.
5. For a manual connection, enter the host name or IPv4 address, port (normally 22), username and optional private-key path. Leave the key path blank for password authentication. Passwords and key passphrases are masked and never saved.
6. Compare the displayed SHA-256 server fingerprint with one obtained independently from your server. **A** accepts and saves a new host; **B** rejects it. A changed key stops login. Each jump host is verified separately before authentication.
7. Enter commands with the touch keyboard. **SELECT** sends Ctrl+C to the remote program; **START** disconnects.
8. Press **X** to toggle scrolling, then use the D-pad. Press **X** again to restore ordinary arrow-key input. The **Scroll ON/OFF** touch control above the keyboard also toggles this mode. This is the scrolling method I’ve checked on my DSi.

The server must be reachable from the DSi's network, have SSH enabled, and permit the selected authentication method. For access away from home, you’ll need a network route to the server, such as a reachable jump host or a VPN gateway; the DSi has no VPN client. You can import named SSH jump hosts from your config.

| Control | Action during an SSH session |
| --- | --- |
| Touch keyboard | Type, Enter, Backspace; sticky Shift/Ctrl/Alt; 123/ABC layer |
| D-pad | Terminal arrow keys |
| SELECT | Send Ctrl+C (`03`); keep SSH connected |
| Y | Tab |
| X | Toggle scrolling with arrows |
| A | Enter |
| B (or R) | Escape |
| Tap Scroll ON/OFF above the keyboard | Toggle scrolling with arrows |
| Hold left shoulder L + D-pad Up / Down | Scroll; hold D-pad to repeat |
| START | Disconnect or cancel; exit at host list |

In connection and password fields, **A** accepts and **B** cancels. With scrolling enabled, Up browses local shell history and Down returns toward the live screen, eight lines per step. Typing or pressing A/B/R returns to the live screen. When an application requests mouse capture, scrolling sends wheel events so the application scrolls its own content. Other alternate-screen apps can browse earlier shell history; their alternate-screen contents are not recorded locally.

The keyboard uses four tall rows with a wide Space key and Enter key. Tap **123** for numbers and shell punctuation, and **ABC** to return to letters. **Sft** changes the next character to uppercase or an alternate symbol; **Ctl** and **Alt** also apply to the next character. Active modifiers and touched keys are highlighted. Hold **Bsp** to erase repeatedly. Use the D-pad for navigation, **Y** for Tab and **B/R** for Escape.

The strip above the keyboard shows the history position (or `Remote application`) and the scrolling toggle. Scrollback also keeps output above reserved footer rows. To try it, run `seq 1 100`, enable scrolling and press Up; Down brings you back to the live screen.

For touch Ctrl+C, tap **Ctrl**, release it, then tap **c**. Holding physical **Y** while tapping **c** also works. SELECT sends one ETX byte per press regardless of sticky modifiers. The remote application decides how to handle Ctrl+C.

Headings and status text are cyan, menu selections and active modifiers are teal, and pressed keys are amber. Host-key prompts are amber too; errors are red and Scroll ON is green. Labels and selection markers are visible as well as colours. Remote programs choose their own terminal colours.

The terminal is 32 columns by 24 rows, with a VT100 subset, 16 colours, alternate screen, scrolling regions, cursor queries and 256 lines of scrollback. UTF-8 box drawing is approximated with ASCII; other Unicode becomes `?`. There is one active terminal session, no SFTP and no onboard VPN. DNS resolution and individual cryptographic operations can pause input briefly.

## Keys and server identity

Manual connections support **RSA/ECDSA PEM identities** (including encrypted RSA PEM) and **OpenSSH Ed25519 identities, with or without a passphrase**. Keep the `.pub` companion alongside each identity. Encrypted Ed25519 keys use OpenSSH's bcrypt KDF with AES-256-CTR (the `ssh-keygen` default) or AES-256-CBC; other key-file ciphers and security-token keys are unsupported. bcrypt salts are bounded to 1–1024 bytes and rounds to 1–1024; a high round count can make unlocking slow on the DSi. Ed25519 signing uses pinned Monocypher 4.0.3 through libssh2's public signing callback; original keys are not converted.

Imported aliases prompt for each encrypted identity's passphrase after checking that hop's server host key. The prompt identifies the host, user and key filename; entry is masked, with up to three retries and START to cancel. Each hop unlocks independently. Decryption runs only in memory, yields between bcrypt rounds for input/cancellation, and wipes passphrases, derived keys and signing secrets after use. No decrypted key or passphrase is saved to the card.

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

`~/.ssh/KEY_NAME` identity paths map to the imported directory. Comma-separated jumps and inline `user@host:port` jumps must be expressed as named `Host` blocks. The client reports an error for cycles or unsupported active directives. It doesn’t implement the whole OpenSSH config format.

The client checks the server's allowed authentication methods before unlocking an identity. If keys are disabled, it skips the key-passphrase prompt and requests that host's account password. A server may also require a password after accepting a key; unlocking the local key alone does not log you in. `IdentitiesOnly yes` restricts keys, not password login. When both password methods are offered, the client prefers keyboard-interactive challenges (used for PAM/MFA), with plain password as a fallback if the challenge is rejected. Check the `user@alias` above each prompt: gateway and destination authenticate independently, and a gateway password is never automatically sent to a destination. Password fallback allows up to three attempts, **START** cancels, and time spent typing is excluded from the network timeout. Passwords are masked, never saved to config/profile/log files, and response buffers are cleared after use. Connection errors name the failing host and preserve the server's disconnect reason when available. Error `-43` is a connection receive failure, rather than an incorrect key passphrase.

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

The startup screen shows which step it has reached: opening the SD card, initializing the radio, joining Wi-Fi or getting an IPv4 address. SD/radio initialization has a 15-second watchdog; association and IPv4 acquisition have a 45-second deadline. Input and an elapsed-time counter remain active while waiting. If a driver stalls, **power off before retrying**: it may still hold locks.

The client mounts the native console `sd:` interface and skips the loader-patched DLDI probe, even if an older loader labels the card `fat:`. Radio association and IP queries run on a worker; the packet worker shares CPU priority with input and lwIP. Progress uses direct console output and independent hardware timers so a worker holding stdout or replacing a VBlank callback cannot stop the progress counter.

`DSiSSH/wifi-startup.log` records the selected driver, initialization results, saved Wi-Fi profile count, association transitions, visible/compatible/matching AP counts, input counters and assigned IPv4 address. It does not log network passwords or typed SSH commands. During association a separate storage worker checkpoints the trace every five seconds and on failure. At the retry screen, wait for **Log: saved** before powering off; `pending` or `saving` means the checkpoint has not finished, and forced power-off can lose the last few seconds.

A log-open failure displays its errno, error text and native SD status; it does not imply a physical lock switch. Continuing without logging disables subsequent log attempts. After a connection timeout, **A** retries saved settings, **R** tests the keyboard, and **START** exits. A valid IPv4 address is sufficient to continue without a DNS server; use numeric SSH addresses in that case.

Unlaunch's Wi-Fi boot uses a different software stack, so success there alone does not prove BlocksDS connectivity. I can connect with the DSi/WPA2 driver when launching directly from Unlaunch. I still need to investigate the TWiLight launch problem.

## Build

I build on Linux with Git and Docker. Your account needs permission to run Docker. Run these commands from the repository root; the first build downloads the image, packages and submodule.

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

The tests run in a disposable Docker container. Test accounts and SSH/PAM configuration stay inside it, and the OpenSSH test servers listen only on the container’s loopback interface. The first run also downloads the pinned Mbed TLS source.

The suite checks terminal parsing and cursor restoration, storage recovery, startup logs, config routing, key loading and signing, and SSH import. Integration tests exercise host trust, authentication, password fallback, ProxyJump, PTY input and size, Ctrl+C, cancellation and timeouts. Native tests use the same SSH code and Mbed TLS release/configuration as the target, with Linux entropy replacing the DSi hardware source. Terminal tests include 100,000 deterministic random bytes under ASan/UBSan.

See [development and emulator checks](docs/DEVELOPMENT.md) for the preview modes, screenshot scripts and source map. Emulator checks exercise actual UI code but cannot verify DSi SD/radio connectivity.

On my DSi, I’ve checked direct Unlaunch launch, WPA2/IPv4, password login, command entry, password fallback and ProxyJump. On **6 December 2026**, I also checked scrolling with the on-screen **Scroll ON/OFF** toggle in startup-13. That’s the method I use for scrolling.

The current build is **startup-14**, with a larger keyboard that I still need to retest on the DSi. Native and emulator tests cover scrolling, button transitions, ordinary arrows, Ctrl+C and the display after exiting an application. I still need to retest Ctrl+C and application-exit restoration on hardware.

My hardware checklist after changes is to connect to Wi-Fi, log in, type a few commands and try SELECT/Ctrl+C and ordinary arrows. Then I toggle scrolling in the shell and a full-screen app, try `nano` and `tmux`, return to the shell and reconnect. A passing build or native suite doesn’t tell me whether these work on the DSi.

## Deploy and roll back

Copy `dist/DSiSSH.nds` to `NDS/DSiSSH.nds`, the files from `sdroot/DSiSSH/` to `DSiSSH/`, and `dist/licenses/` to `DSiSSH/licenses/`. Preserve existing profiles, trust records and private keys.

The deployment helper is configured for my SD card. Change the UUID, device size and volume label in `scripts/deploy.py` before using it with yours; see [my card notes](CARD_NOTES.md). It requires Python 3.11 or newer, `lsblk`, `findmnt` and `udisksctl`, plus access to the card through the local mount service.

```sh
./scripts/deploy.py
```

The helper checks the build checksum, card identity and launcher files before copying the ROM, help and licences. It mounts the card writable if needed, reads the copied files back to check their hashes, flushes writes and unmounts. It leaves profiles, host trust and private keys in place and doesn’t write to NAND or flash the whole card.

To import SSH config and identities as part of deployment, first run `./scripts/check.sh` to build the production parser/key-audit executable, then:

```sh
python3 scripts/deploy.py --import-ssh ~/.dsi-ssh
```

Import additionally requires the host's `hostname` command. The importer accepts **1–12 OpenSSH Ed25519 identities**, encrypted or unencrypted, with matching `.pub` companions and a `config` containing explicit aliases. It uses the production loader to check each key's supported format and compare its embedded public key with the `.pub` companion, without requesting a passphrase. Encrypted private-key contents and their consistency with the public key are verified on the DSi when unlocking. Although manual login supports PEM keys, this importer rejects other identity formats. Use a directory containing only the supported files if your usual `.ssh` directory includes other identities.

Before writing to the card, the importer checks each alias with both possible LAN-probe results; it does not contact remote hosts or execute config commands. Import copies config, all discovered supported key pairs and optional original `known_hosts` into `DSiSSH/ssh/`, writes the default user/identity list, and merges public trust into `DSiSSH/known_hosts`. It removes manual profiles matching the importing computer's local hostnames/addresses and username, including recovery copies. Source files remain unchanged, private keys are never staged in this repository, and the computer's SSH server is not reconfigured. Encrypted source keys stay encrypted on the card, byte for byte. Unencrypted source keys remain unencrypted.

To upgrade an existing setup after adding key passphrases, build the updated ROM, run `./scripts/check.sh`, then deploy with `python3 scripts/deploy.py --import-ssh ~/.dsi-ssh`. This replaces the imported copies with your encrypted originals. Boot the updated ROM and select an alias as usual; enter the key passphrase on the console. Updating the ROM alone does not encrypt existing SD copies. Remove any separate old plaintext copies you previously placed on the card; overwriting/deleting a flash file does not guarantee forensic erasure.

Deployment records and any previous binary are stored in ignored `local/deployments/`. To roll back the application, copy the recorded `previous-DSiSSH.nds` to `NDS/DSiSSH.nds`; this rolls back the executable only.

## Source and licences

Application code is MIT licensed; see [LICENSE](LICENSE). libssh2 is BSD-3-Clause; Monocypher, BlocksDS/libnds and Mbed TLS have their own notices. `scripts/build.sh` collects dependency notices in `dist/licenses/` for deployment.

References: [BlocksDS Wi-Fi](https://blocksds.skylyrac.net/tutorial/advanced/wifi/), [BlocksDS Docker setup](https://blocksds.skylyrac.net/docs/setup/docker/), [libssh2](https://libssh2.org/).

## Unattended development

Build a separate development edition with
`./scripts/container.sh scripts/build-dev.sh`. It includes authenticated file
transfer, native-SD ROM launching and controlled terminal/input/SSH test hooks.
Normal builds retain their current startup and authentication behavior.

Install and start the launcher using the sibling
[nds-shell development guide](../nds-shell/docs/REMOTE_DEVELOPMENT.md). Then run
`../nds-shell/scripts/remote-deploy.sh DSiSSH` to check, build, transfer, launch
and collect results without console input. A first manual installation/launch
is required; a complete console freeze may still require power cycling.

The development edition uses only a disposable SSH fixture with its pinned host
fingerprint; it does not open personal profiles, keys or known-host files.
L+R+SELECT stops its agent. `scripts/dev-ssh-fixture.sh` starts the isolated
Docker fixture; `docker stop dsissh-dev-fixture` stops it. Never run
`scripts/ssh-fixture-container.sh` on the host.

Development editions include the GPLv2-or-later ROM loader and ship source and
notices under `dist/development/`. Normal application source remains MIT. The
vendored agent's source revision is recorded in `third_party/dsidev/ORIGIN.txt`.
