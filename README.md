# DSiSSH

A BlocksDS SSH client for the Nintendo DSi, launched from its console SD card through TWiLight Menu++.

## Use on the DSi

1. Configure a working Wi-Fi connection in DSi System Settings. WPA2 requires DSi mode.
2. Open `NDS/DSiSSH.nds` in TWiLight Menu++. If necessary, press **Y** on the application and select **DSi mode** in its settings.
3. Choose **New connection**, enter a host name or IPv4 address, port (normally 22), and SSH username.
4. Leave the private-key path blank for password authentication, or select an imported SSH alias. Manual connections accept a PEM private key or unencrypted OpenSSH Ed25519 identity on the SD card.
5. Compare the displayed SHA-256 server fingerprint with a fingerprint obtained independently from your server. **A** accepts and saves a new host; **B** rejects it. A changed key always stops login.
6. Enter commands with the touch keyboard. Profiles save host, port, username and key path; passwords are never saved.

The server must be reachable from the DSi's network, have SSH enabled, and permit the selected authentication method. For access away from home, provide the route through an external VPN-capable gateway or another existing network arrangement.

| Control | Action |
| --- | --- |
| Touch keyboard | Type, Enter, Backspace, Tab; sticky Ctrl/Alt |
| D-pad | Terminal arrow keys |
| Hold Y while typing | Ctrl |
| Hold X while typing | Alt |
| R | Escape |
| L + Up / Down | Scrollback |
| START | Disconnect or cancel; exit at host list |

The display is 32 columns by 24 rows, with a VT100 subset, 16 colours, alternate screen, scrolling regions, cursor queries and 256 lines of scrollback. UTF-8 box drawing is approximated with ASCII; other Unicode becomes `?`. There is one active session, no SFTP, and no onboard VPN. DNS resolution and individual cryptographic operations can pause input briefly.

## Wi-Fi startup troubleshooting

The `startup-5` build initializes only the native console SD interface. It suppresses the extra loader-patched DLDI probe, which the SDK otherwise attempts even after successfully mounting the console SD slot. If an older loader labels the console SD as `fat:` in argv, the application still uses the explicit native `sd:` mount. It also replaces the original blocking autoconnect call. Startup now labels SD-card access, radio initialization, and association separately. SD/radio initialization runs on a worker with a 15-second watchdog; association and IPv4 acquisition time out after 45 seconds. The progress display uses direct console output instead of locked stdio, and deadlines use ARM9 hardware timers 0+1 instead of a replaceable VBlank callback. Input and an elapsed-time counter stay active while waiting, including when a worker holds stdout’s lock. A driver that times out may still hold locks: power off before retrying it.

Since startup-4, radio association and IP queries run in a worker rather than the UI loop. The pinned SDK's priority-32 packet worker is capped at priority 0, matching the UI and lwIP threads, so an always-ready radio event stream cannot starve them. System FIFO priorities remain unchanged. The lower screen switches immediately to the connection phase, and reports which driver operation is pending if a call stalls.

A log-file open failure displays its actual errno, error text and raw native SD status bits. It is not assumed to mean a physical lock switch. Choosing to continue disables further file attempts. Startup-5 saves a private snapshot of the bounded trace buffer every five seconds during association and again on failure, using a separate storage worker. The retry screen reports `Log: pending`, `saving`, `saved`, or `unavailable`; wait for `saved` before powering off. A blocked SD write cannot block the UI, and only one writer can run. The last few seconds can be lost on forced power-off. The `startup_log` tests verify that a disabled logger never retries, even if the path later becomes writable.

At the initial Wi-Fi menu, **A** selects the DSi radio with WPA2 support (also selected automatically after eight seconds), **X** selects the DS-compatible radio, and **R** opens a keyboard test. The DS-compatible radio is only for existing open/WEP networks and does not support WPA2. Unlaunch Wi-Fi boot uses its own software; its successful connection does not establish BlocksDS driver compatibility. Do not change router security to test this option.

`DSiSSH/wifi-startup.log`, when writable, records the selected driver, initialization result, number of saved profiles, association transitions, AP counts (including compatible APs and saved-profile matches), input frame/button/touch counts, and assigned IPv4 address. No network passwords are logged. After a connection timeout, **A** retries saved profiles and **START** exits. A valid IPv4 address is sufficient to continue even if DHCP supplies no DNS server; enter numeric SSH addresses in that case.

The emulator fault-injection builds (`scripts/preview.sh sd` and `scripts/preview.sh wifi`) deliberately stall the SD worker while holding stdout’s lock, or stall the Wi-Fi worker. They verify that the counter and touchscreen remain active and that the timeout screen appears; they cannot verify a real DSi SD/radio connection. The watchdog path performs no synchronous log write while the ARM7 may be blocked. The additional `scripts/test-storage-preview.sh` builds a deliberately incompatible legacy DLDI driver that disables interrupts during startup: the control reproduces a frozen “Opening SD (0s)” display, while the native-only build skips that probe and returns a normal missing-SD error in DeSmuME. Compare `local/dldi-control.png` and `local/dldi-fixed.png`. This is a controlled reproduction, not a physical-card connectivity test.

The scheduling regression (`scripts/test-network-preview.sh`) compares a continuously ready packet worker at the old priority with the new policy. The old policy freezes the counter at zero and prevents touch echo; the fixed policy shares CPU time, echoes input and completes a ten-second deadline. Screenshots are in `local/net-control.png`, `local/net-fixed.png` and `local/net-deadline.png`.

## Keys and server identity

The client supports **RSA/ECDSA PEM identities** (including encrypted RSA PEM), and **unencrypted Ed25519 identities in OpenSSH format**. Keep the `.pub` companion alongside each identity. Ed25519 signing uses pinned Monocypher 4.0.3 through libssh2’s public signing callback; original keys are not converted. Encrypted OpenSSH identities, security-token keys and SSH-agent forwarding are not supported. All eight identities in this import are unencrypted Ed25519 keys and passed the production loader plus a public-companion comparison.

For example, on your computer:

```sh
ssh-keygen -t rsa -b 3072 -m PEM -f dsi_rsa
```

Install `dsi_rsa.pub` in the target account's `authorized_keys` through a trusted connection. Copy **both** `dsi_rsa` and `dsi_rsa.pub` into `DSiSSH/` on the console SD. Enter `sd:/DSiSSH/dsi_rsa` in the client and supply its passphrase when prompted. The SD holds the private key: keep a passphrase on it.

To inspect an ECDSA server fingerprint on Linux:

```sh
ssh-keygen -lf /etc/ssh/ssh_host_ecdsa_key.pub -E sha256
```

Use the corresponding server public-key file if RSA or another ECDSA curve is negotiated. The client requires SHA-2 key exchange, AES-CTR and SHA-2 MACs; it does not require enabling obsolete server algorithms.

Accepted keys are stored in `DSiSSH/known_hosts`. Resolve a changed-key warning independently before editing that file. Trust is saved before credentials are sent. Profile and trust-file replacement uses a recoverable `.bak` rotation because FatFs cannot rename over an existing destination.

Up to eight profiles are stored in `DSiSSH/profiles.tsv`, one per line: host, port, username and optional key path, separated by tabs. `profiles.example.tsv` is documentation only. Selecting a saved host opens its fields for editing. With eight profiles present, saving a new one replaces the last profile.

## Build

Requirements: Linux, Git and Docker accessible by your user. All application source, build scripts and generated artifacts live in this repository.

```sh
git submodule update --init --recursive
./scripts/container.sh scripts/build.sh
```

The build image pins the BlocksDS base digest and verifies the SHA-256 of the Mbed TLS 3.6.4-2 package. libssh2 1.11.1 is pinned as a submodule. Host build utilities come from Ubuntu packages; the target SDK and crypto package are pinned. Outputs:

- `dist/DSiSSH.nds`: deployable DSi-enhanced application.
- `dist/SHA256SUMS`: binary checksum.
- `dist/toolchain-packages.txt`: installed target package versions.

ARM7 uses the SDK's DSWiFi core. Wi-Fi initializes before Mbed TLS obtains entropy from `Wifi_Random`. The application requires DSi execution mode. The radio can independently use the DSi driver or the DS-compatible driver.

## Tests

```sh
./scripts/check.sh
```

The script uses an isolated, short-lived Docker container, disposable credentials and an OpenSSH server listening only on that container's loopback interface. It does not expose a network port or change this computer's SSH configuration.

Tests cover password login, ECDSA login, Ed25519 OpenSSH login, multiple identity attempts, ProxyJump, encrypted RSA login, incorrect passwords/passphrases, independently calculated fingerprints, unknown/changed host-key rejection, stdout/stderr, interactive PTY input and size, connection refusal, cancellation and timeouts. Native SSH tests build the same Mbed TLS release and target configuration, substituting Linux entropy for the DSi hardware source. They share the application's SSH code. FAT-style rename simulation covers profile/trust updates and interrupted-write recovery. Terminal tests include fragmented escapes and 100,000 deterministic random input bytes under AddressSanitizer and UndefinedBehaviorSanitizer.

The optional `scripts/preview.sh` build exercises the actual screen/keyboard code in DS-mode emulators without networking. It is **not** the deployed application and does not establish DSi Wi-Fi compatibility.

Physical acceptance remains a separate step: launch through TWiLight Menu++, acquire an IP, log in to a reachable host, type commands, test Ctrl-C/arrows, run `nano` and `tmux`, then reconnect. Build and native integration success alone cannot guarantee those hardware results.

## Deploy and roll back

```sh
./scripts/deploy.py
```

The deployment script targets only the previously backed-up console card: label `4GB`, UUID `3555-1017`, size 3,965,190,144 bytes. It verifies the expected launcher files, mounts the card writable if needed, copies the application and help files, checks read-back hashes, flushes writes and unmounts it. It preserves existing games, saves, launcher files, profiles, trusted keys and private keys. No NAND or whole-card flash is performed.

Deployment records and any previous application binary go in ignored `local/deployments/`. To roll back an application update, copy that previous binary to `NDS/DSiSSH.nds`. The complete original card backup remains at `../DSi/sd-backup-2026-12-05/`.

## Source and licences

Application code is MIT licensed; see `LICENSE`. libssh2 is BSD-3-Clause, BlocksDS/libnds includes its own licence notices, and Mbed TLS is distributed under its upstream licences. `scripts/build.sh` copies dependency licence notices alongside the distribution binary.

References: [BlocksDS Wi-Fi](https://blocksds.skylyrac.net/tutorial/advanced/wifi/), [BlocksDS Docker setup](https://blocksds.skylyrac.net/docs/setup/docker/), [libssh2](https://libssh2.org/).

Startup-5 keeps DSi/WPA2 mode as the default for WPA2-AES networks. Its eight-second launch menu offers **R** to test the touch keyboard before starting the radio. Physical ARM9 buttons are sampled directly and snapshotted before keyboard processing; button presses are echoed during search, and the lower screen shows their held mask. This adds observability and a separate physical-button path; it does not establish the cause of the reported hardware input failure.

The startup-4 physical run reached the 45-second search timeout, but its saved file contained only a header because the application was still at the retry screen when powered off. This did not establish whether APs were visible, whether saved profiles matched, or whether ARM7 touch input was arriving. The original log is preserved under `local/hardware-reports/startup-4/`. Physical WPA2 connectivity remains unverified. If TWiLight launch still fails, launch `NDS/DSiSSH.nds` directly from Unlaunch's file browser to isolate the old loader; no Unlaunch installation or configuration change is needed.

`scripts/test-connection-preview.sh` simulates a searching radio using the real connection worker/UI, with a five-second test deadline. Inspect its screenshots for physical A-button feedback, touch echo, timeout, A retry, and START cancellation. The production build retains its 45-second deadline and real driver calls. This emulator cannot validate DSi radio, SD writes, or WPA2 association.

Startup-6: launching directly from Unlaunch successfully connected through the DSi/WPA2 driver and acquired IPv4 192.168.1.76 on the physical console. The startup-5 trace is preserved in `local/hardware-reports/startup-5/`. TWiLight launch remains problematic on this console; use Unlaunch's file browser for now. Physical SSH login is still pending.

With no saved SSH hosts, startup-6 opens the host-name/IP field directly, so typing appears immediately. With saved hosts, the chooser supports touch Up/Down and Enter as well as physical Up/Down and A. The chooser selects a host; text fields echo typed characters (password fields show asterisks). The `form` preview exercises the actual chooser and prompt without a radio or SD card.

Startup-7 adds **SELECT → Ctrl+C** during an SSH session. Each press sends one ETX byte (`03`) without closing the channel or applying sticky Ctrl/Alt modifiers. **START** still disconnects. You can also tap touch **Ctrl**, release it, then tap **c**, or hold physical **Y** while tapping **c**. If an application remains running, press SELECT again when appropriate; the remote application decides how to handle Ctrl+C.

The laptop SSH journal confirms password authentication from the DSi at 192.168.1.76 and an opened session. Physical login and command entry therefore work. The reported inability to leave Codex has not been reproduced: emulator byte inspection verifies touch Ctrl+C and Y+C encode `03`, and the isolated SSH tests verify both foreground-process interruption and raw-mode delivery of `03`. They do not test the user's running Codex session. `scripts/preview.sh input` displays outgoing bytes without a network connection. Only input-byte counts/hex are displayed in that debug build; the production client does not log typed commands or credentials.

Startup-8 imports the requested laptop SSH setup into `DSiSSH/ssh/`: all eight private/public key pairs, the original `config`, and the original `known_hosts`. Public host-trust records are also merged into `DSiSSH/known_hosts`, preserving DSi-added trust. Source files remain unchanged. The laptop connection profile is removed from `profiles.tsv` and its recovery files. The import does not stop, start, enable or reconfigure the laptop's SSH server.

After connecting to Wi-Fi, choose an imported alias directly from the host menu. Explicit `IdentityFile` rules are honored, with `IdentitiesOnly yes` restricting the identities offered. When an alias does not specify an identity, the client offers all imported keys in a picker; select the intended key with touch arrows/Enter or physical Up/Down/A. For jump destinations, the gateway identity is suggested; an identity matching the destination alias is preferred in the picker. No agent is copied or forwarded.

Supported config directives are `Host`, `HostName`, `Port`, `User`, `IdentityFile`, `IdentitiesOnly`, `ProxyJump`, and the exact bounded TCP-probe form of `Match host ... exec "nc -z -w SECONDS IPv4 PORT"`. `Host` patterns/negation and OpenSSH first-value rules are applied. The DSi performs LAN probes at connection time, so the homeserver and OverlordPC rules adapt to its current network. It never executes a shell. The university aliases use authenticated `direct-tcpip` tunnels; destination DNS resolution happens through the gateway. Each hop performs its own host-key verification before authentication. Aliases may reference further jump aliases, up to four SSH sessions; cycles and unsupported active directives fail visibly. Comma-separated jumps or inline `user@host:port` jumps must be represented by named Host blocks. No unsupported rule in the currently imported config is active.

Run `python3 scripts/deploy.py --import-ssh ~/.ssh` to repeat the validated import. Preflight uses the same parser/key loader as the target against every active alias with LAN probes forced both true and false, checks public/private companions, and rejects unsupported keys/rules before card writes. Only card destination files are written; private keys are never staged in this repository. Deployment read-back checks include all imported files and the cleaned profiles. The SD card itself does not provide filesystem permissions for its copied private keys.

Validation: native ASan/UBSan tests cover Ed25519 signatures and key parsing (including zero-padding-length files), direct and jump-host login, wrong-identity fallback, LAN/fallback precedence, alias patterns, jump cycles, disabled arbitrary Match commands, Ctrl+C, and existing trust checks. Disposable card fixtures cover profile removal, recovery copies, preserved unrelated profiles/trust, unchanged sources and verified key/config copy. `scripts/test-config-preview.sh` checks the actual nine-host menu and key picker in DeSmuME. External machines were not contacted; physical use of the imported aliases remains to be tested.

Startup-9 fixes key-to-password fallback for imported hosts and jump routes. After configured identities are rejected, the client checks the server's authentication methods and asks for that host's password; `IdentitiesOnly yes` restricts keys, not password login. Servers offering keyboard-interactive password challenges are supported too. Each prompt identifies `user@alias`. A gateway password authenticates the gateway only; destination authentication is handled independently. Passwords are masked, are not saved to config/profile/log files, and the application's response buffers are cleared after use. START cancels authentication; wrong passwords permit up to three attempts. Time spent typing is excluded from the network timeout.

Native SSH regression tests cover rejected-key fallback on a direct connection, gateway-password plus destination-key login, two hops with different usernames/passwords, password retry/cancellation, keyboard-interactive-only PAM login/cancellation, and refusal to prompt before a changed host key is resolved. The PAM fixture runs only inside the disposable container. `scripts/test-auth-preview.sh` verifies distinct gateway/destination labels and masked input in the real DSi prompt UI. The university gateway itself was not contacted during development; physical verification is pending.

Startup-10 fixes terminal control parsing during return from full-screen/inline terminal applications. CSI prefixes (`?`, `>`, `<`, `=`) and intermediate bytes now identify separate commands; keyboard-protocol query/push/pop controls ending in `u` no longer execute the unprefixed `CSI u` cursor restore. Unsupported keyboard extensions are ignored without advertising support. Unprefixed cursor save/restore remains supported. Cursor-forward (`CSI C` and `CSI a`) now moves right, correcting an independent reversed-direction error.

The terminal regression demonstrates cleanup followed by a keyboard-protocol pop: the shell stays below retained application output and the cleared area below the prompt stays blank. It also covers fragmented controls, normal cursor restore, horizontal movement/bounds, alternate-screen restoration and 100,000 deterministic random bytes under ASan/UBSan. The previous parser fails the cursor-preservation assertion; the fixed parser passes. `scripts/test-restoration-preview.sh` renders the cleanup replay in DeSmuME (`local/restore-app.png`, `local/restore-shell.png`). The user's exact Codex byte stream was not captured, so this is a controlled regression for a matching failure mechanism; physical retesting is still needed.

The user confirmed that startup-9 password fallback, ProxyJump and remote SSH login work on hardware. Startup-10 preserves the imported config, identities and authentication behavior.
