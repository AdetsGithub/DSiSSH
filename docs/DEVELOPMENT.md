# Working on DSiSSH

These are my notes for building, testing and debugging DSiSSH. The [README](../README.md#build) has the initial setup. Run commands from the repository root, and keep generated files in the ignored `build/`, `dist/`, `.cache/` and `local/` directories.

## Where things live

| File or directory | What’s in it |
| --- | --- |
| `source/touch_keyboard.c` | Touch keyboard layout, rendering, modifiers and repeat |
| `source/main.c` | DSi UI, input, connection forms, startup workers and preview entry points |
| `source/button_input.c` | VBlank button sampling, modifier-preserving event queue and repeat timing |
| `source/ssh_client.c` | SSH transport, trust, authentication, tunnels and terminal session |
| `source/ssh_config.c` | Supported OpenSSH config subset, alias routing and identity paths |
| `source/ed25519_key.c` | OpenSSH Ed25519 loader, encrypted-key decryption and signing adapter |
| `source/openssh_bcrypt.c` | Cancellable OpenSSH bcrypt KDF using pinned libssh2 Blowfish and Monocypher SHA-512 |
| `source/terminal.c` | Terminal parser, screen state and scrollback |
| `source/profiles.c`, `source/storage.c` | Profiles and recoverable FAT-style file replacement |
| `source/startup_log.c` | Bounded startup trace and checkpoint storage |
| `source/sd_backend.c`, `source/net_scheduler.c` | Native SD selection and SDK packet-worker priority policy |
| `include/` | Application interfaces and vendored Monocypher headers |
| `ports/arm9.cmake`, `ports/libssh2-patches.cmake`, `Makefile` | libssh2 cross-compilation and BlocksDS application build |
| `scripts/build.sh`, `scripts/container.sh`, `Dockerfile` | Pinned build environment and distribution generation |
| `scripts/deploy.py`, `scripts/import_ssh.py` | Identified-card deployment and validated SSH import |
| `tests/` | Native unit/integration tests and fault-injection fixtures |
| `sdroot/DSiSSH/` | On-card help and example profiles |
| `third_party/` | Pinned libssh2 submodule and Monocypher licence |

## Native suite

```sh
./scripts/check.sh
```

`check.sh` rebuilds the image if the Dockerfile has changed, then runs `scripts/test.sh` as root inside a disposable container. **Don’t run `scripts/test.sh` on the host**: it creates accounts, changes PAM configuration and starts SSH servers. Those servers listen only on the container’s loopback interface. The wrapper gives generated test files back to the account that ran it.

Native tests use the pinned Mbed TLS 3.6.4 source and target configuration, with Linux entropy in place of the DSi source. libssh2 links against that build. Both native and ROM builds apply `ports/libssh2-patches.cmake`: a hash-guarded generated copy of the pinned `userauth.c` frees the old method-list buffer before a repeated query. This fixes a leak when discovering a server's remaining factors after key authentication; the pinned submodule and its licence remain unchanged. The suite also builds `build/native/ssh-import-audit`, which the deployment importer needs.

The tests cover the terminal, button repeat, touch keyboard, profiles, storage, startup logging, SSH config, Ed25519 and import fixtures. ASan and UBSan run where configured. Storage tests simulate FAT rename restrictions and interrupted writes; import fixtures check that source files survive, trust is merged and local profiles and recovery copies are cleaned up.

The OpenSSH integration tests exercise password, ECDSA, encrypted RSA and encrypted/unencrypted Ed25519 login, multiple identities, and password fallback on direct and jump connections. They also check password-only gateways without unnecessary key unlocking, servers advertising both password methods, key-plus-password gateway routes, server disconnect reasons, encrypted jump identities, wrong passphrases, cancelled unlocks, per-hop credentials, keyboard-interactive login, host-key fingerprints, changed-key rejection, stdout/stderr, PTY size and input, Ctrl+C, refusal, cancellation and timeouts.

## Preview builds

Build the production ROM once to fill `build/deps/`, then choose a preview mode:

```sh
./scripts/container.sh scripts/build.sh
./scripts/container.sh scripts/preview.sh input
```

The preview goes to `.cache/ui-preview/DSiSSH.nds`, leaving `dist/DSiSSH.nds` alone. Each run overwrites the previous preview. I use these builds in DS-mode emulators; they have no real networking and aren’t for deployment.

| Mode | Purpose |
| --- | --- |
| `terminal` (default) | Terminal rendering and touch keyboard |
| `input` | Outgoing bytes: A produces `0D`, B/R `1B`, SELECT/touch Ctrl+C/Y+C `03`; history above reserved footer rows exercises L + D-pad Up/Down, with visible history position |
| `scroll` | Short physical chords during 500 ms UI pauses, shell history, SGR wheel-driven simulated app, touch scroll toggle and application cleanup |
| `form` | Saved-host chooser and manual input fields |
| `config` | Synthetic nine-alias menu and identity picker |
| `auth` | Distinct gateway/destination labels and masked credential prompts |
| `restore` | Application cleanup and return-to-shell cursor regression |
| `sd` | Stalled SD worker holding stdout, with responsive progress/watchdog |
| `wifi` | Stalled Wi-Fi initialization worker and watchdog |
| `dldi` | SD-startup path used by the legacy DLDI comparison |
| `connect` | Searching connection worker/UI with a five-second test deadline |
| `net` | Continuously ready packet worker and a ten-second deadline |

The input debug preview shows outgoing bytes and their count. The normal ROM doesn’t log typed commands or credentials.

## Emulator screenshots

These scripts build a preview, run it in DeSmuME and save screenshots under `local/`. They build the `dsissh-emulator` image if needed; it contains DeSmuME, Xvfb and the input/screenshot tools. I inspect the resulting images as well as checking the exit status.

| Command | Inspect under `local/` |
| --- | --- |
| `./scripts/test-input-preview.sh` | `input-bytes.png`, `input-history.png`, `input-live.png`, `input-reverse-chord.png`, `input-return.png`, `input-repeat.png`, `input-released.png`, `input-repeat-live.png` |
| `./scripts/test-scroll-preview.sh` | `scroll-shell-{live,up,down}.png`, `scroll-l-{held,released}.png`, `scroll-app-{live,up,down}.png`, `scroll-shell-restored{,-up}.png`, `scroll-mode-*.png` |
| `./scripts/test-form-preview.sh` | `form-*.png` |
| `./scripts/test-config-preview.sh` | `config-host-menu.png`, `config-key-menu.png`, `config-key-selected.png` |
| `./scripts/test-auth-preview.sh` | `auth-*.png` |
| `./scripts/test-restoration-preview.sh` | `restore-app.png`, `restore-shell.png` |
| `./scripts/test-connection-preview.sh` | `connect-*.png` |
| `./scripts/test-storage-preview.sh` | `dldi-control.png`, `dldi-fixed.png` |
| `./scripts/test-network-preview.sh` | `net-control.png`, `net-fixed.png`, `net-deadline.png` |

The storage test loads a legacy DLDI driver that disables interrupts during startup. Its control image freezes at “Opening SD (0s)”. With the native SD path, it skips that driver and reaches the expected missing-SD error in DeSmuME. The network scheduling test keeps a packet worker ready all the time: the old priority blocks input and progress, while the current priority lets touch input and the deadline work. These reproduce the stalls without needing a card or radio.

The connection preview checks button feedback, touch input, timeout, retry and cancellation. It uses a five-second timeout; the normal ROM still uses the real drivers and a 45-second association deadline.

For the restoration preview, look at the shell after the application’s cleanup sequence and keyboard-protocol pop. The prompt should sit below the retained output, with blank space below it. Native tests check fragmented controls, unprefixed cursor save/restore, horizontal bounds and alternate-screen restoration too.

The scroll preview only updates the UI twice a second. That lets me check whether short L + D-pad presses survive a busy frame. The VBlank sampler keeps the modifier state with each event. The preview also checks L press/release and the touch scrolling toggle without L. Its simulated remote app reads SGR wheel reports using `1000`/`1002`/`1003` mouse capture and `1006` encoding. Native tests check missed interrupt transitions, complete legacy and SGR reports, direction, buffer limits, fragmented cleanup and shell-history routing.

## Input details

The normal ROM reads live ARM9 buttons on each UI tick as well as sampling them in VBlank. Queued modifier states apply to their own physical events; touch input uses the current modifier state.

The session status strip shows history and scrolling controls rather than button masks or startup diagnostics. The touch toggle occupies x=0..111, y=0..31 on the bottom screen. The keyboard uses y=32..191, split into four 40-pixel rows. The 123/ABC key switches between letters and numbers/punctuation; Shift selects capitals or alternate symbols.

Native keyboard tests check every printable ASCII character, modifier lifetime, Backspace repeat and cancelled touches. In `input-touch-symbols.png` and `input-touch-bytes.png`, look for `71 51 03 31 20 0D` after the earlier button bytes.

## Checks on my DSi

On 6 December 2026, I checked startup-13 scrolling with the on-screen Scroll ON/OFF toggle. That works on my DSi.

The [README](../README.md#tests-and-hardware-status) tracks what I’ve tried on hardware and what still needs testing. Emulators can’t check the native SD interface, ARM7 radio or WPA2 association, so I record those results separately. Older hardware reports, where available, are in ignored `local/hardware-reports/`; the build doesn’t need them.

After a scrolling change, I need to try the touch toggle and D-pad in both the shell and a mouse-aware full-screen app, then turn scrolling off and check ordinary arrows. Ctrl+C and the display after exiting an application still need physical retests.

When changing controls, authentication, startup or terminal support, keep the [README](../README.md) and the on-card [README.txt](../sdroot/DSiSSH/README.txt) in sync. Update this guide when preview modes or test scripts change.

## Remote deployment development edition

`scripts/build-dev.sh` builds `dist/development/DSiSSH-dev.nds` with the pinned
agent in `third_party/dsidev/`. Refresh it deliberately from a committed nds-shell
revision using `scripts/vendor-dsidev.py /path/to/nds-shell --revision COMMIT`.
This variant has its own object directory, build revision, GPL loader notices
and source archive. The ordinary build does not link the agent or loader.

The dedicated `development_main` path runs after native SD mounting and before
reading personal SSH configuration. It initializes the saved firmware Wi-Fi
connection and services the agent in `tick`. Named `smoke`, `input-check` and
`ssh` tests exercise terminal rendering, real input handling and the pinned
Docker SSH fixture respectively. Remote files stay under `sd:/DSiDev/work/`.
The SSH scenario has a 15-second timeout and trusts only the expected fixture
fingerprint; it never exports typed commands or authentication messages.

Use the sibling nds-shell `scripts/remote-deploy.sh DSiSSH` for the complete
check/build/launch/test/capture sequence. See its `docs/REMOTE_DEVELOPMENT.md`
for initial installation, host service, protocol, recovery and capture limits.
Native tests, emulator rendering and physical radio/chainloading results must
continue to be reported separately.

### Physical development-agent acceptance (2026-12-07)

The corrected launcher connected to the laptop and remotely launched development
ROM `4aa9a0345ff2b90abc88dec2d2b1facb73b409b5` from native SD. DSiSSH reconnected
under a new authenticated session identifying that exact revision. Its pinned
SSH fixture reported the expected marker; terminal tests produced history, and
injected input reported one button and one touch event. Both screen captures
were downloaded and visually inspected. The agent reconnected after restarting
the laptop host service. It then accepted and launched an nds-shell development
ROM, which also reported the expected revision. These steps needed no console
input after the user's initial launcher startup. Evidence is retained in the
sibling nds-shell `local/dsidev/acceptance/` directory.
