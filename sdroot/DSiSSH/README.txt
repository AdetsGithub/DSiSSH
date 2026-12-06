DSiSSH (startup-14)
==================

Launch and connect
------------------
Configure Wi-Fi in DSi System Settings (advanced settings for WPA2).
Launch NDS/DSiSSH.nds from Unlaunch's file browser. This is the working method
on the tested console. TWiLight Menu++ launch remains problematic there; if
using it, press Y on the application and select DSi mode. DSi mode is required.

At the eight-second Wi-Fi menu:
  A: DSi/WPA2 radio (automatic default)
  X: DS-compatible radio, for existing open/WEP networks only
  R: touch-keyboard test
Do not change router security to test DS-compatible mode.

After Wi-Fi connects, choose a saved profile, imported alias or New connection.
Use the D-pad, then A or touch Enter. With no profiles or aliases,
the host/IP field opens immediately. For a manual connection enter host, port,
username and optional private-key path. Blank key path selects password login.
Passwords/passphrases show asterisks and are not saved.

Controls during SSH
-------------------
Touch keyboard: type, Enter, Bsp; sticky Sft/Ctl/Alt; 123/ABC layers
D-pad: arrows; A: Enter; B (or R): Escape
SELECT: send Ctrl+C (03), keeping SSH connected
Y: Tab; X: toggle scrolling with arrows
Ctrl and Alt remain available as sticky touch-keyboard modifiers.
Tap Scroll OFF above the keyboard to enable scrolling, 8 lines per step.
Use the D-pad without holding L.
Tap Scroll ON again to restore ordinary arrows. This also works if L is not
detected by the console, and is the confirmed method on the tested DSi.
L+Up/Down is also supported when the shoulder button is detected; physical L
detection has not been confirmed fixed on the tested console.
Hold the D-pad direction to repeat.
Mouse-aware apps receive wheel events to scroll their own
content. Otherwise, history shows earlier shell output. Alternate-screen app
contents are not recorded locally. L+Down returns toward live view.
Typing or pressing A/B/R returns to live view.
The keyboard has four tall rows, wide Space and Enter, and highlighted keys.
Tap 123 for numbers and shell punctuation, ABC for letters. Sft changes the
next character to uppercase or an alternate symbol. Ctl and Alt also apply to
one character. Hold Bsp to erase repeatedly. Use Y for Tab and B/R for Escape.
The compact status strip shows the history position or Remote application,
and the scrolling toggle. Physical chords remain buffered during busy frames.
Output above reserved footer rows is retained too. Test in the shell with
seq 1 100, enable Scroll ON and press Up; Down returns toward offset 0.
START: disconnect/cancel, or exit at host list
In connection/password fields: A accepts, B cancels
For touch Ctrl+C, tap Ctl, release, then tap c. Y plus touch c also works.
The remote application decides how to handle Ctrl+C.

The static dark theme keeps the full 32x24 terminal. Cyan marks headings and
status text; teal highlights menu selections and latched keyboard modifiers.
Pressed keys are amber; Scroll ON is green. Server-trust headings are amber
and error messages red. Text labels and selection markers accompany colours.
Remote prompts and application colours are controlled by the server.

Host identity
-------------
Compare the SHA-256 fingerprint with one independently obtained from the server.
A trusts and saves a new host; B rejects. Changed keys stop login.
On Linux, inspect the server's key with:
  ssh-keygen -lf /etc/ssh/ssh_host_ecdsa_key.pub -E sha256
Use the corresponding file if RSA or another ECDSA curve is negotiated.
Server host keys must be ECDSA or RSA with SHA-2 signatures. Ed25519 is supported
for client identities, not server host keys. SHA-2 key exchange/MACs and AES-CTR
are required. Each jump host is checked before authentication.
Resolve changed keys independently before editing DSiSSH/known_hosts.

Private keys and authentication
-------------------------------
Manual connections support RSA/ECDSA PEM keys (including encrypted RSA PEM) and
unencrypted OpenSSH Ed25519 keys. Keep each .pub companion beside its key.
Encrypted OpenSSH keys and security-token keys are unsupported.
For example, create a dedicated passphrase-protected key on your computer:
  ssh-keygen -t rsa -b 3072 -m PEM -f dsi_rsa
Install dsi_rsa.pub in the server account's authorized_keys through a trusted
connection. Copy dsi_rsa AND dsi_rsa.pub into DSiSSH on this SD, then enter
sd:/DSiSSH/dsi_rsa. Supply the passphrase when prompted.
The SD card does not provide filesystem permissions for private keys.

Imported SSH setup
------------------
Select a config alias from the host menu. Imported config, private/public keys
and original known_hosts are in DSiSSH/ssh/. The deployment importer currently
accepts only unencrypted OpenSSH Ed25519 key pairs.
Explicit IdentityFile and IdentitiesOnly rules are honored; without IdentityFile,
choose an imported key from the picker. ~/.ssh/KEY_NAME maps to this directory.

Supported rules: Host patterns/negation, HostName, User, Port, IdentityFile,
IdentitiesOnly, ProxyJump, Match all, and the bounded LAN TCP-probe form:
  Match host PATTERN exec "nc -z -w SECONDS IPv4 PORT"
SECONDS must be 1-5. Probes run on the DSi; no shell command is executed.
Up to 32 explicit aliases and 12 identities are supported. Routes allow four SSH
sessions total, including gateways and destination. Use named Host blocks for
jumps; comma-separated or inline user@host:port jumps are unsupported.
Each hop verifies its own server key. Destination DNS runs through the gateway.
Cycles and unsupported active rules fail visibly.

After key rejection, password fallback checks the server's allowed methods.
IdentitiesOnly restricts keys, not passwords. Keyboard-interactive password
challenges are supported. Check user@alias above each prompt: gateway and
destination authenticate separately. Passwords are masked and not saved.
START cancels; Enter submits; fallback allows up to three password attempts.
Time spent typing is excluded from the network timeout.

Files
-----
DSiSSH/profiles.tsv: up to eight tab-separated host/port/user/key-path profiles.
Selecting a profile opens its fields; saving a ninth replaces the last profile.
DSiSSH/known_hosts: accepted server public keys and merged imported trust.
DSiSSH/profiles.example.tsv: documentation only; not loaded automatically.
DSiSSH/ssh/default-user: imported default username.
DSiSSH/ssh/identities.list: imported identity paths for the picker.
DSiSSH/licenses/: application and dependency licence notices.
Profile/trust replacement uses recoverable .bak files.

Wi-Fi troubleshooting
---------------------
SD and radio initialization have 15-second watchdogs; association/IPv4 has a
45-second deadline. The moving counter and key echo show input is responsive.
If a driver stalls, power OFF before retrying: it may still hold locks.
The app uses the native console SD interface and skips loader-patched DLDI.
Association/IP queries run off the UI thread; packet-worker priority permits
input/progress to run. Unlaunch Wi-Fi boot uses a separate software stack.

DSiSSH/wifi-startup.log records startup stages, Wi-Fi profile/AP counts, input
counters and IPv4 status, when writable. Network passwords and typed commands
are not logged. Search traces checkpoint every five seconds and on failure.
At the retry screen wait for Log: saved before powering off; pending/saving
means the checkpoint has not finished. Forced power-off can lose recent events.
A log-open error shows errno and native SD status. Continuing without logging
disables later attempts; the error does not imply a physical lock switch.
After a search timeout: A retries, R tests the keyboard, START exits.
Without a DNS server, numeric SSH addresses can still work.

Terminal and verification
-------------------------
32 columns x 24 rows, VT100 subset, 16 colours, alternate screen, scrolling
regions, cursor queries and 256 lines of scrollback. UTF-8 box drawing becomes
ASCII; other Unicode becomes '?'. One active terminal session. No SFTP or onboard
VPN. DNS and individual cryptographic operations can briefly pause input.
The server must be reachable and allow the selected authentication method.

Direct Unlaunch launch, WPA2/IPv4, password login/command entry, password fallback
and ProxyJump have been confirmed on the tested console. On 6 December 2026,
the user confirmed that startup-13 scrolling via the on-screen Scroll ON/OFF
toggle works on the physical DSi. Physical L-button detection remains unverified.
Native tests and emulator replay cover terminal cursor restoration and Ctrl+C;
physical retesting of those issues remains pending. After changes, test Ctrl+C,
ordinary arrows, scrolling on/off in the shell and full-screen programs, return
to the shell and reconnection. Check the physical L shortcut separately.

Build, import, deployment and emulator instructions are in the repository README
and docs/DEVELOPMENT.md. Ordinary deployment preserves profiles/trust/keys;
explicit SSH import also removes matching local-computer manual profiles.
