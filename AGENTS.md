# Working on DSiSSH

## Layout

DSiSSH is my BlocksDS SSH terminal for the Nintendo DSi. The application is in `source/`, with headers in `include/`. That includes terminal rendering, touch and button input, SSH, storage and startup diagnostics. Native tests and fixtures are in `tests/`; build, deployment and emulator scripts are in `scripts/`. `ports/arm9.cmake` handles cross-compilation. Pinned dependencies and notices live in `third_party/`, and `sdroot/DSiSSH/` holds the on-card help and example profiles. See `docs/DEVELOPMENT.md` for a file-by-file guide.

## Build and test

Run these from the repository root on Linux with Git and Docker available:

- `git submodule update --init --recursive` fetches the pinned libssh2 sources.
- `./scripts/container.sh scripts/build.sh` builds the ROM, checksums and licence notices under `dist/`. The ROM is `dist/DSiSSH.nds`.
- `./scripts/check.sh` runs native unit and integration tests in a disposable Docker container.
- `./scripts/container.sh scripts/preview.sh input` builds an emulator preview. Build the production ROM first to populate its dependencies.
- `./scripts/test-scroll-preview.sh` captures screenshots for checking scrolling.

Do not run `scripts/test.sh` directly on the host. It creates test accounts and SSH/PAM configuration, which must stay inside the container.

## Style

Use GNU C11 and run `clang-format` on C changes. `.clang-format` specifies LLVM style, four-space indentation and a 100-column limit. Follow the existing `snake_case` names and uppercase constants, and put public declarations in the corresponding headers. Python uses four-space indentation. Keep dependency changes deliberate, with version pins and licences intact.

## Checking changes

The suite uses C assertions, Python import fixtures and OpenSSH integration servers, with ASan/UBSan where configured. Add regression tests under `tests/`, using names like `button_input_test.c`. There is no documented numeric coverage target.

For UI changes, inspect emulator screenshots. Report native, emulator and physical DSi results separately: an emulator cannot check the SD card or radio on the console.

## Commits and pull requests

Use the prefixes already in the history: `feat:`, `fix:`, `test:` and `docs:`, with a scope where useful, such as `feat(ui): ...`. Keep summaries short and imperative. In a PR, explain the behavior change, link any relevant issues and say what you tested. Include screenshots for UI changes.

Keep `README.md` and `sdroot/DSiSSH/README.txt` in sync when changing controls, authentication, startup or terminal behavior.

## Credentials and generated files

Never commit private keys or credentials, or log passwords or typed commands. Keep generated files in the ignored `build/`, `dist/`, `.cache/` and `local/` directories. Preserve host-key checks and recoverable storage replacement.
