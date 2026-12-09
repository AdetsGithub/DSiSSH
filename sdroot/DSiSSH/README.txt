DSiSSH (startup-19)
==================

Launch and connect
------------------
Configure Wi-Fi in DSi System Settings (advanced settings for WPA2).
Launch NDS/DSiSSH.nds from Unlaunch's file browser. This works on my DSi.
I still have trouble launching through TWiLight Menu++; if you use it, press Y
on the application and select DSi mode. DSi mode is required.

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
Tap Scroll OFF above the keyboard to enable scrolling.
Use the D-pad to scroll. Tap Scroll ON again to restore ordinary arrows.
L+Up/Down also scrolls; hold the D-pad direction to repeat.
In the shell, Up shows earlier output and Down moves toward the live screen,
8 lines per step. Typing or pressing A/B/R returns to the live screen.
Local history holds output from the main screen.
When a remote application enables mouse reporting, Scroll mode sends wheel
events. In tmux with set -g mouse on, turn Scroll ON and press Up to enter copy
mode and scroll through pane history. Down scrolls toward the live pane.
The keyboard has four tall rows, wide Space and Enter, and highlighted keys.
Tap 123 for numbers and shell punctuation, ABC for letters. Sft changes the
next character to uppercase or an alternate symbol. Ctl and Alt also apply to
one character. Hold Bsp to erase repeatedly. Use Y for Tab and B/R for Escape.
The strip above the keyboard shows the history position or Remote application
and the scrolling toggle. Short button combinations are kept during busy frames.
History also keeps output above reserved footer rows. To try scrolling, run
seq 1 100 in the shell, turn Scroll ON and press Up. Down returns to live output.
START: disconnect/cancel, or exit at host list
In connection/password fields: A accepts, B cancels
For touch Ctrl+C, tap Ctl, release, then tap c. Y plus touch c also works.
The remote application decides how to handle Ctrl+C.

The terminal is 32x24 with a dark background. Headings and status text are cyan,
selections and active modifiers teal, pressed keys amber and Scroll ON green.
Host-key prompts are amber and errors red. Labels and selection markers stay
visible alongside the colours. Remote programs choose their own colours.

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
OpenSSH Ed25519 keys, with or without a passphrase. Keep each .pub companion
beside its key. Encrypted Ed25519 keys support bcrypt with AES-256-CTR (the
ssh-keygen default) or AES-256-CBC. Other key-file ciphers and security-token
keys are unsupported. bcrypt supports 1-1024 salt bytes and 1-1024 rounds;
high round counts may unlock slowly. START can cancel between bcrypt rounds.
For example, create a dedicated passphrase-protected key on your computer:
  ssh-keygen -t rsa -b 3072 -m PEM -f dsi_rsa
Install dsi_rsa.pub in the server account's authorized_keys through a trusted
connection. Copy dsi_rsa AND dsi_rsa.pub into DSiSSH on this SD, then enter
sd:/DSiSSH/dsi_rsa. Supply the passphrase when prompted.
The SD card does not provide filesystem permissions for private keys.

Imported SSH setup
------------------
Select a config alias from the host menu. Imported config, private/public keys
and original known_hosts are in DSiSSH/ssh/. The deployment importer requires
passphrase-protected OpenSSH Ed25519 keys and copies them byte for byte.
To add a passphrase before importing, run this on your computer:
  ssh-keygen -p -f ~/.dsi-ssh/KEY_NAME
A readable OpenSSH header and Base64 body are normal for an encrypted key.
After each hop's host-key check, an encrypted identity asks for its passphrase.
The masked prompt names the host, user and key, with up to three retries.
Each hop unlocks independently. START cancels. Decryption happens only in RAM;
passphrases, derived keys and signing secrets are wiped after use and not saved.

After adding passphrases on your computer, re-import from ~/.dsi-ssh to replace
the SD copies. Remove separate old plaintext copies. Flash storage can retain
old data after a file is overwritten or deleted. Build and import commands are
in the repository README.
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
Forwarding errors show the gateway and the destination address and port.
A forwarding timeout means the gateway did not send a channel-open reply
before the deadline.
Cycles and unsupported active rules fail visibly.

The client checks allowed methods before unlocking a key. If the server disables
keys, it skips the key-passphrase prompt and asks for the account password.
The server may also require an account password after accepting a key.
Unlocking a key does not itself log you into the server.
IdentitiesOnly restricts keys, not passwords. When both methods are offered,
keyboard-interactive (PAM/MFA) is preferred, then plain password if rejected. Check user@alias above each prompt: gateway and
destination authenticate separately. Passwords are masked and not saved.
Connection errors name the host and include the server's disconnect reason
when available. Error -43 means a receive failure, not a bad key passphrase.
The server's login deadline can expire during passphrase entry or decryption.
If the connection drops while authenticating with a just-unlocked OpenSSH
Ed25519 key, DSiSSH reconnects to that hop once, checks the host key again and
retries with the unlocked key in memory.
On a direct connection with one Ed25519 identity, if the server offers
password login only after the key step, DSiSSH closes the first connection
before password entry. It reconnects,
verifies the host and repeats the key step before sending the password. For
password-only login it reconnects if TCP closed during the prompt. If the
reconnect closes before the SSH greeting, it waits 15 seconds and retries once.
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
45-second deadline. The counter and key echo should keep moving while you wait.
If a driver stalls, power OFF before retrying: it may still hold locks.
The app uses the native console SD interface and skips loader-patched DLDI.
Wi-Fi queries run in the background so the UI can keep accepting input.
Unlaunch Wi-Fi boot uses a separate software stack.

DSiSSH/wifi-startup.log records startup stages, Wi-Fi profile/AP counts, input
counters and IPv4 status, when writable. Network passwords and typed commands
are not logged. Search traces checkpoint every five seconds and on failure.
At the retry screen wait for Log: saved before powering off; pending/saving
means the checkpoint has not finished. Forced power-off can lose recent events.
A log-open error shows errno and native SD status. Continuing without logging
disables later attempts; the error does not imply a physical lock switch.
SSH attempts add the TCP endpoint, authentication methods, stage timings and
socket errors. Passphrases, passwords, challenge responses and terminal input
stay out of the trace.
After a search timeout: A retries, R tests the keyboard, START exits.
Without a DNS server, numeric SSH addresses can still work.

Terminal and verification
-------------------------
32 columns x 24 rows, VT100 subset, 16 colours, alternate screen, scrolling
regions, cursor queries and 256 lines of scrollback. UTF-8 box drawing becomes
ASCII; other Unicode becomes '?'. One active terminal session. No SFTP or onboard
VPN. DNS and individual cryptographic operations can briefly pause input.
The server must be reachable and allow the selected authentication method.

On my DSi I've checked direct Unlaunch launch, WPA2/IPv4, password login,
command entry, password fallback and ProxyJump. On 6 December 2026, I checked
scrolling with the on-screen Scroll ON/OFF toggle in startup-13.
This build is startup-19 and enables tmux mouse scrolling through the SSH
terminal type. Direct SSH reconnection before password
authentication was verified on the DSi with startup-17. The larger keyboard
still needs a hardware retest.

Native and emulator tests cover cursor restoration and Ctrl+C. I still need
to retest both on the DSi. After changes, my checklist is Ctrl+C, ordinary
arrows, scrolling on/off in the shell and full-screen programs, returning to
the shell and reconnecting.

Build, import, deployment and emulator instructions are in the repository README
and docs/DEVELOPMENT.md. Ordinary deployment preserves profiles/trust/keys;
explicit SSH import also removes matching local-computer manual profiles.
