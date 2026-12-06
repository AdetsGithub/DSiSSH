# Development and emulator checks

Start with the [build and test commands](../README.md#build) in the README. Run the commands below from the repository root. Generated binaries, screenshots, test credentials and logs belong in ignored `build/`, `dist/`, `.cache/` and `local/` directories.

## Source map

| Location | Responsibility |
| --- | --- |
| `source/touch_keyboard.c` | Touch keyboard layout, rendering, modifiers and repeat |
| `source/main.c` | DSi UI, input, connection forms, startup workers and preview entry points |
| `source/button_input.c` | VBlank button sampling, modifier-preserving event queue and repeat timing |
| `source/ssh_client.c` | SSH transport, trust, authentication, tunnels and terminal session |
| `source/ssh_config.c` | Supported OpenSSH config subset, alias routing and identity paths |
| `source/ed25519_key.c` | Unencrypted OpenSSH Ed25519 identity loader and signing adapter |
| `source/terminal.c` | Terminal parser, screen state and scrollback |
| `source/profiles.c`, `source/storage.c` | Profiles and recoverable FAT-style file replacement |
| `source/startup_log.c` | Bounded startup trace and checkpoint storage |
| `source/sd_backend.c`, `source/net_scheduler.c` | Native SD selection and SDK packet-worker priority policy |
| `include/` | Application interfaces and vendored Monocypher headers |
| `ports/arm9.cmake`, `Makefile` | libssh2 cross-compilation and BlocksDS application build |
| `scripts/build.sh`, `scripts/container.sh`, `Dockerfile` | Pinned build environment and distribution generation |
| `scripts/deploy.py`, `scripts/import_ssh.py` | Identified-card deployment and validated SSH import |
| `tests/` | Native unit/integration tests and fault-injection fixtures |
| `sdroot/DSiSSH/` | On-card help and example profiles |
| `third_party/` | Pinned libssh2 submodule and Monocypher licence |

## Native suite

```sh
./scripts/check.sh
```

`check.sh` ensures the build image matches the Dockerfile, then runs `scripts/test.sh` as root **inside the disposable container** so it can create test users, PAM configuration and loopback-only SSH servers. Do not run `scripts/test.sh` directly on the host. The wrapper restores ownership of generated test directories to the invoking user.

The suite builds the pinned Mbed TLS 3.6.4 source with the target configuration, substituting Linux entropy, and links libssh2 against it. It runs terminal, physical-button repeat, profile/storage, logging, import-fixture, config, Ed25519 and SSH integration tests under AddressSanitizer/UndefinedBehaviorSanitizer where configured. It also produces `build/native/ssh-import-audit`, required by deployment with `--import-ssh`.

Integration tests cover password, ECDSA, encrypted RSA and Ed25519 login; multiple identities; direct and jump-route key rejection/password fallback; per-hop credentials; keyboard-interactive login; host-key fingerprints and changed-key rejection; stdout/stderr; PTY size/input; Ctrl+C; refusal, cancellation and timeout paths. Storage tests simulate FAT rename semantics and interrupted updates. Import fixtures check source preservation, copied files, trust merging and local-profile cleanup, including recovery files.

## Preview builds

Build the production application first to populate `build/deps/`, then select a preview mode through the container wrapper:

```sh
./scripts/container.sh scripts/build.sh
./scripts/container.sh scripts/preview.sh input
```

The preview ROM is `.cache/ui-preview/DSiSSH.nds`. Each invocation replaces that preview ROM; it does not replace `dist/DSiSSH.nds`. Previews run in DS-mode emulators without real networking and are not deployment builds.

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

Only the input debug preview displays outgoing byte counts/hex. The production application does not log typed commands or credentials.

## Scripted emulator captures

These scripts build the selected preview and use the `dsissh-emulator` Docker image (DeSmuME, Xvfb and screenshot/input tools). They build that image when absent. Inspect their screenshots; a successful script exit alone does not verify visual correctness.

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

The storage comparison injects a legacy DLDI driver that disables interrupts during startup. The control freezes at “Opening SD (0s)”; the native-only policy skips that probe and reaches a normal missing-SD error in DeSmuME. The scheduling comparison runs an always-ready worker: the old priority starves input/progress, while the current policy permits touch echo and the deadline. Both are controlled reproductions, not physical connectivity tests.

The connection preview checks button feedback, touch echo, timeout, retry and cancellation. Production retains its real driver calls and 45-second association deadline. The restoration preview replays terminal cleanup and a keyboard-protocol pop; the shell should remain below retained application output, with the cleared area below it blank. Native tests also check fragmented controls, unprefixed cursor save/restore, horizontal bounds and alternate-screen restoration.

The scroll preview deliberately services the UI only twice a second. Short L + D-pad chords must survive those gaps, with the modifier state recorded by the VBlank sampler. Its simulated remote app consumes SGR wheel reports (`1000`/`1002`/`1003` mouse capture plus `1006` SGR encoding). It also checks L press/release and scrolling with the on-screen toggle, without any L press. Native tests cover missed interrupt transitions, complete legacy/SGR reports, direction, bounded buffers, fragmented cleanup and shell-history routing. The preview uses a simulated remote application to exercise the terminal protocol.

Production reads live ARM9 buttons on every UI tick as well as sampling in VBlank. Historical modifiers qualify only their physical event; touch input uses the live modifier. The compact status strip omits button masks and startup diagnostics during sessions. The touch toggle at bottom-screen x=0..111, y=0..31 enables scrolling independently. The keyboard occupies y=32..191 with four 40-pixel rows. Numbers and punctuation use the 123/ABC layer; Shift selects uppercase or alternate symbols. Native keyboard tests cover all printable ASCII characters, modifier lifetime, Backspace repeat and cancelled touches. Input preview captures `input-touch-symbols.png` and `input-touch-bytes.png` should show `71 51 03 31 20 0D` after the earlier button bytes.

## Hardware verification

On 6 December 2026, the user confirmed startup-13 scrolling through the on-screen Scroll ON/OFF toggle on the physical DSi. This is the confirmed scrolling method for that console. Physical L-button detection remains unverified: the earlier hardware report showed `L:--` while L was held. Emulator L press/release checks do not resolve that hardware observation.

Use the [current hardware status and acceptance steps](../README.md#tests-and-hardware-status). Emulator UI checks cannot validate the native SD interface, ARM7 radio, WPA2 association or remote applications on a physical DSi. Keep hardware observations separate from native and emulator results. Historical reports, when available locally, are in ignored `local/hardware-reports/`; they are not required build inputs.

For scrolling regressions, check the on-screen toggle with the D-pad in the shell and a mouse-aware full-screen app, then disable it and verify ordinary arrows. Physical L detection needs a separate diagnostic build; the typing UI no longer displays hardware masks. Ctrl+C and application-exit restoration still require their own physical retests.

When changing controls, authentication, startup behavior or terminal support, update both [README.md](../README.md) and the deployed [README.txt](../sdroot/DSiSSH/README.txt). Changes to preview modes or test scripts should also update this guide.
