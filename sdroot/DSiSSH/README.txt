DSiSSH
======
Launch NDS/DSiSSH.nds in TWiLight Menu++ using DSi mode.
Configure Wi-Fi in DSi System Settings first (advanced settings for WPA2).
Choose New connection, then enter host, port, username and optional private key path.
Blank key path selects password authentication. Passwords are not saved.

Controls:
Touch keyboard: type; D-pad: arrows; R: Escape
Hold Y while typing: Ctrl; hold X: Alt
L+Up/Down: scrollback; START: disconnect/cancel
Touch Ctrl/Alt also work as sticky modifiers.

Host identity:
Compare the displayed SHA256 fingerprint with your server's host-key fingerprint.
A trusts and saves a new host; B rejects. Changed keys are always rejected.
On Linux, inspect the server's key with:
  ssh-keygen -lf /etc/ssh/ssh_host_ecdsa_key.pub -E sha256
Use the corresponding host-key file if your server selects RSA or another ECDSA curve.
Resolve changed keys independently before editing DSiSSH/known_hosts.

Private keys:
Use a dedicated RSA or ECDSA key in PEM format. For example on your computer:
  ssh-keygen -t rsa -b 3072 -m PEM -f dsi_rsa
Install dsi_rsa.pub into your server account's authorized_keys through a trusted connection.
Copy dsi_rsa AND dsi_rsa.pub into DSiSSH on this SD, then enter sd:/DSiSSH/dsi_rsa.
The passphrase prompt supports encrypted RSA PEM keys. Unencrypted OpenSSH Ed25519
keys are also supported. Encrypted OpenSSH keys and security-token keys are unsupported.

Files:
profiles.tsv: up to eight saved host/port/user/key-path profiles; no passwords.
known_hosts: accepted server public keys in OpenSSH format.
profiles.example.tsv: examples only; it is not loaded automatically.

Terminal:
32 columns x 24 rows, VT100 subset, 16 colours, 256 lines of scrollback.
ASCII plus substitutions for UTF-8 box drawing; other Unicode is shown as '?'.
One active session. No SFTP or onboard VPN. DNS resolution and cryptographic operations
can briefly pause input. Servers must permit the selected authentication method.

Build/deployment checks do not replace a launch and login test on the physical DSi.

Wi-Fi startup-8:
A at Wi-Fi setup selects the DSi/WPA2 radio (default after 8 seconds).
X selects the DS-compatible radio for existing open/WEP networks only.
R opens a touch-keyboard test. Do not change router security for this test.
SD and radio initialization have 15-second watchdogs; connection has a 45-second limit.
A moving counter and key echo show that input remains responsive.
If hardware initialization times out, power OFF before trying another radio mode.
DSiSSH/wifi-startup.log records startup stages, saved-profile count and IPv4 status.
Unlaunch Wi-Fi boot and BlocksDS use different software stacks.

startup-3 fixes:
Uses the native console SD driver only and skips the loader-patched DLDI probe.
Progress uses direct console output, so a worker holding stdout cannot block it.
Deadlines use independent hardware timers rather than a VBlank callback.
The SD fault test holds stdout while stalled and checks input and the watchdog.

startup-8 fixes:
Stage-2 association and IP queries run off the UI thread.
The SDK packet worker shares CPU priority with input and lwIP, preventing starvation.
Continuing without a log disables all later log-file attempts.
Logging errors show the actual errno and SD status, without assuming a lock switch.
Live traces are checkpointed from a separate worker every five seconds during search.
The retry screen reports whether a checkpoint was saved.

Startup-8: DSi/WPA2 remains the default for WPA2-AES.
R at the eight-second startup menu tests the touch keyboard.
Button presses echo during search. The lower screen shows button state.
Search diagnostics save every five seconds. At failure, wait for Log: saved
before powering off. Log: saving means a write has not completed.
If launch through TWiLight still fails, try NDS/DSiSSH.nds directly in
Unlaunch's file browser. Physical WPA2 connectivity still needs testing.

Startup-8: launch NDS/DSiSSH.nds from Unlaunch's file browser.
The physical console connected successfully to WPA2 and acquired an IPv4 address.
With no saved SSH hosts, the host/IP text field opens immediately.
With saved hosts, touch Up/Down to select and Enter to open the fields.
Passwords display asterisks. SSH terminal echo is supplied by the remote host.

Startup-8: SELECT sends Ctrl+C to the remote program; SSH stays connected.
Tap touch Ctrl, release, then c; or hold Y and tap c as alternatives.
START disconnects SSH. Ctrl+C handling belongs to the remote application.

Imported SSH setup (startup-8):
Select a config alias from the host menu. All eight keys and public companions
from the laptop are in DSiSSH/ssh/, alongside its original config/known_hosts.
Explicit IdentityFile and IdentitiesOnly rules are honored. If a rule has no
IdentityFile, select the intended imported key from the picker.
Host/HostName/User/Port rules, the two LAN TCP probes and ProxyJump are supported.
LAN probes run on the DSi each time. Each jump host verifies its own server key.
The original config's active aliases were checked for both LAN/fallback outcomes.
The laptop profile has been removed; the laptop's sshd was not changed.
Imported files and the app were read-back verified. Remote aliases need a
physical connection test. Continue launching directly from Unlaunch.

Startup-9 authentication fix:
If a configured key is rejected, the client asks for the host's password.
Keyboard-interactive password challenges are supported. Check the user@host
shown above the password field. A jump gateway and its destination authenticate
separately; a gateway password is never automatically sent to a destination.
Passwords are masked and not saved. START cancels; Enter submits.
There are up to three password attempts. Keys/config are unchanged by this update.

Startup-10 display fix:
Keyboard-protocol controls no longer restore the cursor accidentally when a
terminal application exits. Cursor-forward movement now correctly moves right.
The shell should resume at its intended row, keeping cleared rows below it blank.
Native parser regressions and emulator replay are checked; retest your application
on the DSi. Imported keys/config and password/ProxyJump behavior are preserved.
