# Repository Guidelines

## Project Structure & Module Organization
DSiSSH is a BlocksDS SSH terminal for Nintendo DSi. Application C code lives in `source/`, with interfaces in `include/`. Modules cover terminal rendering, touch/button input, SSH transport/configuration, storage, and startup diagnostics. Native tests and fixtures live in `tests/`; build, deployment, and emulator helpers live in `scripts/`. `ports/arm9.cmake` supports cross-compilation. `third_party/` holds pinned dependency sources and notices; `sdroot/DSiSSH/` contains deployed help and example profiles. See `docs/DEVELOPMENT.md` for the source map.

## Build, Test, and Development Commands
Run from the repository root with Linux, Git, and Docker available:

- `git submodule update --init --recursive`: initialize pinned libssh2 sources.
- `./scripts/container.sh scripts/build.sh`: build the production ROM and generate `dist/DSiSSH.nds`, checksums, and licence notices.
- `./scripts/check.sh`: run native unit/integration tests in a disposable Docker container.
- `./scripts/container.sh scripts/preview.sh input`: build an emulator preview after the production build populates dependencies.
- `./scripts/test-scroll-preview.sh`: capture scrolling regression screenshots for visual inspection.

Do not run `scripts/test.sh` directly on the host: it creates test users and SSH/PAM configuration inside the container.

## Coding Style & Naming Conventions
Use GNU C11 and follow `.clang-format`: LLVM style, four-space indentation, and a 100-column limit. Use `clang-format` for C formatting. Match existing `snake_case` functions/files and uppercase constants; keep public declarations in corresponding headers. Python helpers use four-space indentation. Keep vendored dependency edits deliberate and preserve version pins and licences.

## Testing Guidelines
Tests use native C assertions, Python import fixtures, and OpenSSH integration servers; ASan/UBSan run where configured. Add regressions under `tests/`, following names such as `button_input_test.c`. No numeric coverage threshold is documented. Inspect emulator screenshots for UI changes. Report native, emulator, and physical DSi results separately; emulators cannot validate SD/radio connectivity.

## Commit & Pull Request Guidelines
Follow the history's prefixes: `feat:`, `fix:`, `test:`, and `docs:`, optionally scoped, such as `feat(ui): ...`. Use concise, imperative summaries. PRs should describe behavior changes, link relevant issues, report validation, and include screenshots for UI changes. Update `README.md` and `sdroot/DSiSSH/README.txt` when controls, authentication, startup, or terminal behavior changes.

## Security & Generated Files
Never commit private keys or credentials, or log passwords and typed commands. Keep generated artifacts in ignored `build/`, `dist/`, `.cache/`, and `local/` directories. Preserve host-key verification and recoverable storage replacement.
