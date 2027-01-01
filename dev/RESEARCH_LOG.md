# vdesktop research log

What goes here: how the guest systems boot, experiments and their results, decisions, bugs that changed the design, and things to circle back to.
NOT here: routine fixes and progress chatter. One entry per item, in plain chronological order:
NEW entries: ALWAYS APPEND AT THE END, under the day's '## YYYY-MM-DD' heading (start one if the day has none).
CORRECTIONS: when newer findings change an old entry, EDIT that entry in place and mark it '(CORRECTED YYYY-MM-DD: what changed, see <newer entry>)'.

## 2026-12-29

### How Raspberry Pi OS gets from power-on to the desktop, 2026-12-29

- Read from the trixie packages (piwiz 1.14, userconf-pi 0.19, rpd-wayland-core 1.42, lightdm 1.32.0 source).
- **OOBE chain**: lightdm.service -> `autologin-user=rpi-first-boot-wizard` in /etc/lightdm/lightdm.conf -> session /usr/bin/labwc-pi -> `labwc -m` -> /etc/xdg/labwc/autostart
  -> lxsession-xdg-autostart -> /etc/xdg/autostart/piwiz.desktop -> piwiz.
- **OOBE to desktop**: piwiz runs `userconf NEWNAME HASH` (renames uid 1000), which runs `cancel-rename`: rewrites lightdm.conf with `raspi-config nonint do_boot_behaviour`, deletes
  piwiz.desktop, and installs del-wizard.service. Then piwiz runs `sync; sudo pkill lightdm` (or reboots). systemd restarts lightdm, which logs in the new user.
- **Consequence**: vdesktop does not need to start a desktop, know a password or type anything. It has to give the guest's own lightdm a place to draw.
- **DECISION**: labwc is based on wlroots, which opens a nested window by itself when WAYLAND_DISPLAY is set. lightdm's `session-wrapper` sets it to the host's socket. X11 desktops
  (buster, bullseye) go through lightdm's `xserver-command`, pointing at a Xephyr window on the host.
- **DECISION**: nothing is written to the guest's disk. Unit drop-ins go to /run/systemd/system, lightdm settings to a folder in XDG_CONFIG_DIRS (lightdm reads it before
  /etc/lightdm, so the guest's own settings win).
- **DECISION (Botspot)**: use the system's systemd-nspawn. The bundled 246 / 247 binaries are gone.

### First boots: trixie and bookworm arm64, 2026-12-29

- **RESULT**: trixie arm64 (2026-12-24) and bookworm arm64 (2026-12-29) go through the whole first-run wizard to the desktop of the new user. Poweroff takes 1 s, a boot to the
  finished desktop 6 s. dev/oobe repeats this without hands. Bookworm's wizard does a real reboot at the end; systemd-nspawn handles that.
- **No VT**: lightdm asks logind for a session on VT 7. A container has none: 'Seat has no VTs but VT number not 0', so no session, no XDG_RUNTIME_DIR, and labwc exits. Fix:
  a copy of pam_env.conf with `XDG_VTNR DEFAULT=0`. (Removing the variable failed: the autologin PAM file runs pam_env twice and the second removal is an error.)
- **logind-check-graphical=false** is needed: logind never calls the seat of a container graphical, so lightdm would wait forever.
- **systemd issue 17686 explained**: acpid.path starts acpid.service, which has ConditionVirtualization=!container, so it never runs and the .path starts it again. PID 1 of
  systemd 247 stays at 100 % CPU and ignores systemctl and SIGTERM. Fix: mask every .path whose service has such a condition (found by reading the units, not by name).
- **Why autologin never worked on the console** (Botspot's question): raspi-config writes its autologin to getty@tty1.service. A container runs console-getty.service instead.
  Fix: a drop-in for console-getty in /run. No password and no expect needed.
  (CORRECTED 2026-12-29: it now logs in only who getty@tty1 would, see 'Follow the guest')
- **The console must not log in the first user before the wizard is done**: usermod cannot rename a user that is logged in, and bookworm then loops back to the wizard. A user
  without a password is not set up yet, so the console logs in root instead.
- **'Synchronising clock' never ends**: nspawn's syscall filter blocks adjtimex, so timedatectl always says unsynchronized. Fix: allow it (changing the clock still needs CAP_SYS_TIME).
- **systemd-nspawn --bind of a device file** outside of /dev fails ('DeviceAllow= requires device node or pattern'). Bind the folder instead.
- **GPU**: OpenGL in the guest is V3D 7.1.7.0 through /dev/dri/renderD128. Chromium 156 without any flags: canvas, compositing, rasterization, WebGL and video decode hardware accelerated.
- **BUG, found by Botspot's ears**: with PULSE_SERVER pointing at the host, the wizard unmuted the host and set it to 100 %. Now the guest has its own sound server with a tunnel to
  the host, and dev/start-test switches sound off.
- **DECISION (Botspot)**: the original is never modified. An overlay collects the changes in <image>.changes/<name>: keep, fork, burn or discard.
- **DECISION (Botspot)**: no list of services to switch off, and no port conflicts -> a private network (veth pair + one nftables table). port-forward shows guest ports on 127.0.0.1.
- **DECISION (Botspot)**: look for capabilities, never for names or versions of operating systems.

### Buster, bullseye, trixie 32-bit, and all the ways to close a guest, 2026-12-29

- **RESULT**: all 5 Raspberry Pi OS images (buster armhf, bullseye armhf, bookworm arm64, trixie armhf + arm64) go through the wizard to the desktop with dev/oobe.
- **Empty panel for 25-50 seconds (buster)**: D-Bus waits 25 s for a service that fails to start, and pulseaudio and lxpanel ask for bluetooth and rtkit. Only a *masked* unit makes
  D-Bus say no at once; ExecStart=/bin/false does not. A mask in /run does not cover an alias in /etc (dbus-org.bluez.service), so an empty file is also mounted over the unit in /lib.
- **Reboot in Xephyr**: the window outlives the reboot but the new boot has an empty /tmp, so its X socket must be handed over again. The guest asks with a file, the host deletes it as answer.
- **Closing the window**: labwc 0.20 exits when its nested window is closed, so session-wrapper reports a session that ended by itself. labwc 0.8.4 (bookworm) keeps running on a fake
  output NOOP-1, so output-watch waits until the last real output is gone. Both power off the guest. Side effect: logging out of a Wayland desktop powers off too (looks identical).
- **BUG, found by Botspot**: the host's sound output switched to HDMI. Bookworm's wizard installs /usr/bin/hdmi-audio-select, which runs `pactl set-default-sink` (HDMI) and
  `set-sink-volume 100%`. With PULSE_SERVER at the host (before the tunnel) that changed the host. **RESULT** with the tunnel: the script finds no HDMI in the guest, host unchanged.
  dev/stop-test now compares output device, volume and mute of the host with before the test, and warns.
- **Known limit**: trixie has no ALSA plugin for pipewire, so programs that only speak ALSA (aplay) find no sound card in there.
- **burn**: the image grew by 611 MB for a 1.1 GB change list, e2fsck clean, all 7 deleted files gone, and it boots to the desktop without a change list.
- Clipboard (both directions, also after a reboot) and port-forward (a web server in the guest, opened at 127.0.0.1) work.

### Lite, login managers other than lightdm, locks, and testing three guests at once, 2026-12-29

- **RESULT**: Raspberry Pi OS Lite (trixie arm64) goes from the text setup (keyboard, user, password) to an automatic login as the new user. Its userconfig.service wants /dev/tty8. Every
  one-shot service with TTYPath=/dev/ttyN now gets the console instead, plus a `chvt` that does nothing (the script runs with `sh -e` and would stop there).
- **Masks without mounts**: files mounted over units in /lib would have made `apt upgrade` fail in the guest, because dpkg cannot replace a mounted file. Masks now go to
  /run/systemd/system.control, which is stronger than /etc. Aliases in /etc are masked along with the unit.
- **'No session for pid' on buster, about 1 of 15 boots**: regenerate_ssh_host_keys reloads systemd on the first boot. If that falls between 'New session' and 'Started Session',
  systemd 241 forgets which processes belong to the session. Seen in the journal of a bad boot. The desktop now waits for that service: 0 bad of 15 boots.
- **Change lists are locked with flock**: two guests writing to one list would destroy it. Images may be shared, because they are only read.
- **guest/session-start** replaces login managers other than lightdm (they insist on a real screen). It picks a session from wayland-sessions / xsessions and starts it with
  systemd-run and PAMName=login on seat0. Tested on trixie and buster by ignoring their lightdm (TEST_IGNORE_LIGHTDM=none).
- Also working: X11 hosts (WLR_BACKENDS=x11 for Wayland guests), plain folders, block devices (a loop device was used), resizing the window, SCREEN_SIZE for both kinds of desktops.
- **Testing**: fixed delays fail when 3 guests run at once. dev/oobe now waits until the picture has changed and stopped moving. dev/test-image does the whole test for one image.

### Kali, Ubuntu with GNOME, Pop!_OS with COSMIC, 2026-12-29

- **RESULT**: all three reach their desktop, and vdesktop contains no code that asks for their names.
- **Kali 2026.4 arm64**: XFCE through lightdm and Xephyr, worked on the first try. The first boot runs /etc/runonce.d for 22 s.
- **Ubuntu 26.04 arm64+raspi**: boots, including snaps (Firefox runs). GNOME 50 has no nested mode anymore. `gnome-shell --devkit` replaces it, and needs /usr/libexec/mutter-devkit
  (package mutter-dev-bin, not in the image). session-start adds --devkit to org.gnome.Shell@.service, or shows how to install the package.
  gnome-session keeps running after its shell is gone, so an ExecStopPost of the shell reports the closed window.
- **Pop!_OS 24.04 arm64 ISO (COSMIC)**: booted as a folder from its squashfs. cosmic-comp nests by itself. Its login manager conflicts with getty@tty1, and systemd then silently starts
  neither, so getty@tty1 is masked if a login manager is replaced. It takes about 100 s from the compressed ISO. Mouse and closing the window work, typing was not checked.
- **OPEN**: sway 1.7 (the test screen, not the guest) crashed once while showing COSMIC. It did not happen again in 3 more boots with a debugger attached, so the cause is unknown.
- **'Offline' although the internet works**: NetworkManager reports CONNECTED_LOCAL if somebody else configured eth0, and PackageKit then refuses to update. NetworkManager now gets a
  connection profile in /run and CAP_NET_ADMIN (in its own network only), and reports 'full'. Guests that list eth0 in /etc/network/interfaces (Kali) still get their address from vdesktop.
- **systemd-resolved** fails if /etc/resolv.conf is mounted, because that is a link into its own folder. It gets its name server from /run/systemd/resolved.conf.d instead.
- gui mode follows the guest: if it is set to boot to the command line, it does, and the window opens when a desktop starts. (CORRECTED 2026-12-30: it used to always start the desktop. Decision of Botspot)
- A Wayland desktop that fails within 8 seconds gives a warning and leaves the console open. Before, that looked like a closed window and the guest just disappeared.

### The regression test passed a stuck wizard, 2026-12-29

- **WRONG RESULT**: buster was reported as PASS while its wizard was stuck on 'The two passwords entered do not match'. It showed in the picture, not in the result.
- **Cause 1**: Next was clicked before the second password had arrived. `oobe` now waits until typed text stops changing the picture.
- **Cause 2**: a stuck page only printed a line, and buster has a desktop behind the wizard, so the last check was happy. A stuck page now fails the test and saves NAME-stuck.png.
- **Cause 3, not seen here but possible**: the question if a browser is installed took a failed command for 'no'. It now needs an answer in words.
- A lost click is repeated after 7 seconds without a change.
- **RESULT**: buster (twice), bullseye, bookworm, trixie armhf and trixie arm64 pass, 2 at a time. All 6 pictures were looked at and show a desktop without a wizard. Host sound unchanged.
- Kali: closing the window powers it off. Pop!_OS without a user: the console explains how to create one.

### Vulkan in guests, and why Pop!_OS was slow, 2026-12-29

- **RESULT**: Pop!_OS shows its dock after 8 to 14 s (was over a minute), programs open, typing works, and it powers off 5 s after its window was closed.
- **Vulkan windows crashed in every guest on a Pi**, also `vkcube` in trixie. strace: `ioctl(-1, DRM_IOCTL_MODE_CREATE_DUMB) = EBADF`. The V3D vulkan driver allocates window buffers on the
  monitor device /dev/dri/card1 (vc4). Guests only get the render node. Giving them card1 is not an option: a guest could then take over the real monitor.
- **Fix** in session-wrapper, only if the GPU driver is v3d: VK_DRIVER_FILES points to llvmpipe, so vkcube works, on the CPU.
- **FAILED**: VK_LOADER_DRIVERS_DISABLE is ignored in COSMIC programs. Probably they set it themselves (not verified).
- **FAILED**: llvmpipe for all of COSMIC: the terminal did not open within 25 s and the shutdown took over 15 s. WGPU_BACKEND=gl keeps these programs on the GPU.
- **COSMIC in a window does not tell the user's services about WAYLAND_DISPLAY**, so xdg-desktop-portal crashed in a loop. session-wrapper passes it on if no desktop did so within 3 s.
- **WRONG EARLIER**: 'Pop!_OS works' was based on a picture of the desktop. No program could be opened. Open a program and type into it before calling a desktop working.
- Test tools: guest-run copied WAYLAND_SOCKET from the panel, which breaks programs. `test-screen type` did not press shift, so COSMIC got . instead of >.

### Logout, volume icon, serial number, 2026-12-29

- **Logout or closed window?** labwc exits in both cases. If the window was closed, it first tells its clients that the output is gone, and at a logout it does not. output-watch looks at that.
- **lightdm crashed after a password was typed**: it stores passwords in locked memory, which containers do not get. `lock-memory=false`. This also broke AUTO_LOGIN=no.
- **Black login screen on trixie**: the greeter went through Xsession and ssh-agent, which closes the pipes between greeter and lightdm. Greeters are now started directly.
- **A second login screen next to the desktop**: lightdm asks for the active virtual terminal, gets no answer, and starts a greeter. session-wrapper lets that one wait until the desktop is gone.
- **X11**: old windows stayed behind the login screen, because Xephyr kept running. Xephyr is now closed at logout and opened again.
- **Volume icon said 'No audio devices found'**: pplug-volumepulse only counts sound cards that have an output port and alsa.card_name. guest/sound-card adds such a card to PipeWire with
  ctypes: PipeWire has no ready-made device without hardware.
- **FAILED**: pulse-tunnel or loopback as the speaker. Their volume does not change while nothing is playing, so the icon jumps back to 100%. A null-audio-sink works, with a loopback to the tunnel.
- **FAILED**: node.passive on both ends of that loopback: no sound arrives. The guest's PipeWire now runs all the time, for about 1% CPU.
- **Raspberry Pi Connect** reads /proc/device-tree/serial-number. With the real serial, the guest took over the registration of the host, and the host was signed out. Every change list now has
  its own serial, made from the real one and the path of the list. systemd-nspawn cannot mount over /proc/cpuinfo, so that one is unchanged. Signing in with the new serial was not tested.
- Test clicks were too fast for menus that had just opened. vnc-input now waits 0.2 s before it presses the button.
- **WRONG EARLIER**: Pop!_OS starts in 8 to 14 s. That was with all files in the disk cache. The first start from the ISO took 71 s, and 196 s while other guests were running.
- After a wizard, closing the window did not power off armhf once in 5 tries. Probably output-watch had not found the new desktop yet. It now looks every 0.5 s instead of 2 s, and
  writes /run/vdesktop-NAME/log/output-watch.log.

### amd64 Raspberry Pi OS with qemu-user, 2026-12-29

Experiment with 2026-10-13-raspios-trixie-amd64.iso, files in scratchpad/x86. vdesktop itself was not changed.

- **Works**: X11 desktop in 47 s, terminal, typing, network. Text mode in 16 s. Python runs about 13x slower than on the host, sha256 7x, zlib 5x.
- **Firefox**: window after about 50 s, pages still empty a minute later. Closing the window did not power off within 15 s.
- **No change to the host**: its binfmt entry for box64 has no F flag, so the kernel looks for /usr/local/bin/box64 inside the guest. In the change list, that is a small static arm64 program that starts qemu.
- systemd starts every service through /proc/self/fd/N, which is closed when qemu wants to read it. The wrapper replaces it with the path of systemd-executor. The O flag of binfmt would solve this too.
- qemu-user lacks new mount functions: a drop-in in service.d turns off credentials and sandboxes of all services.
- qemu-user bug: getsockopt SO_PEERGROUPS fails forever if a user is in more than one group, and `systemd --user` loops at 100% CPU. The test user is only in its own group.
- NetworkManager crashes (assertion in nm-linux-platform.c), replaced by a service that runs `ip`.
- **sudo does not work**: needs the C flag of binfmt, which can only be set for the whole computer.
- **FAILED**: labwc without the GPU, also on arm64. Raspberry Pi's wlroots patch 0002 removed DRM_FORMAT_MOD_INVALID from the pixman renderer, and windows on Wayland or X11 only offer that one. So
  VDESKTOP_ENABLE_GPU=no does not work with trixie's labwc. The X11 desktop (rpd-x) does not have this problem.

### amd64: sudo and Chromium, 2026-12-29

- **sudo works** without changing the host: since Linux 6.7, every user namespace can have its own binfmt_misc. The guest is started with `VDESKTOP_NSPAWN_FLAGS=--private-users=identity` and
  scratchpad/x86/qemu-binfmt.service registers qemu in there with the flags OCF. C: setuid works. O: qemu gets the open file. F: qemu is opened once, at the time of registering.
- After mounting an empty binfmt_misc no program can start until qemu is registered, so that service only uses shell builtins.
- **Side effects of the user namespace**: the guest cannot change its network, so vdesktop does it from outside. `machinectl bind` fails, mount-into-guest replaces it for the X11 socket.
- **Chromium 'lacks sse3'**: its start script greps /proc/cpuinfo, where qemu shows the one of the ARM host. A bind mount with x86 flags fixes that. It also needs --no-sandbox --no-zygote --in-process-gpu --disable-gpu.
- `machinectl poweroff` and closing the window do not work, `systemctl poweroff` inside takes 9 s. Probably qemu does not pass on the realtime signal (not verified).
- qemu master still has no SO_PEERGROUPS (checked today).

### Emulation built in, 2026-12-29

- vdesktop reads the processor type from the header of the guest's systemd, and uses qemu if this computer cannot run it. All workarounds are in /run now, none in the change list.
- **First program in the guest** is the bash of the host, started with the ld.so and libraries of the host (guest/start-emulated). It registers qemu before systemd starts. Nothing has to be compiled.
- **More than one group**: syscall-helper sets a seccomp filter that answers getsockopt(SO_PEERGROUPS) with ENOPROTOOPT. systemd accepts that. No patched qemu needed.
- **WRONG EARLIER**: binfmt_misc was mounted in /run/vdesktop/binfmt. systemd can unmount it during the shutdown, which deletes the qemu rules: "Failed to execute shutdown binary". It is in /dev/vdesktop-binfmt now, because systemd ignores mounts in /dev.
- **Closing the window**: `systemctl poweroff` inside of the guest takes 5 to 7 s, longer if the guest is busy.
- **FAILED**: qemu 7.2 from bookworm. No service of trixie starts. vdesktop wants 10 or newer and downloads the package of trixie, without installing it.
- **Without a GPU**, display-prepare gives lightdm X11 sessions with the names of the wayland ones. This fixes VDESKTOP_ENABLE_GPU=no on trixie.
- **WRONG EARLIER**: 'pages stay blank in Chromium'. They load, it takes 20 to 40 s. Disabling extensions, the JIT or site isolation makes no real difference.
- EMULATE=yes on the same processor: qemu matches its own binfmt rule and the kernel gives up (Exec format error). A changed padding byte in the header of qemu's copy fixes that.
- Results: amd64 Pi OS desktop 62 s, arm64 trixie emulated 93 s, armhf buster emulated 17 s to the text login.
- **Installation discs have no user**, so lightdm showed an empty login screen. On a real computer the disc creates one at every start. vdesktop lets the disc do it:
  - Debian: live-config.service, skipped because the kernel command line has no boot=live. A drop-in clears that condition and sets LIVE_CONFIG_CMDLINE. All components except the slow ones and those for real hardware.
  - **FAILED**: only the components user-setup and sudo. Without policykit, the installer (calamares) asks for a password, which it does not on a real computer.
  - Ubuntu: scripts/casper-bottom/25adduser runs in the initramfs, which containers skip. guest/casper-user runs it from /usr/share/initramfs-tools, with debconf on file descriptors 3 and 4 like casper does.
  - The first boot of the amd64 disc takes 102 s, of which about 45 s are for the user (one adduser for each group). The second boot takes 62 s.

### Installing from a disc, 2026-12-29

- `vdesktop disc.iso install my.img`: qemu-nbd makes a drive out of a sparse file. Unlike loop devices, nbd has fixed numbers for its partitions, so all device files can be made before the guest starts.
- **Installers skip nbd drives**: parted finds the type of a drive in /proc/devices. guest/drive-prepare shows a copy where nbd is named virtblk. This must happen before the installer starts.
- **Pop!_OS (distinst)** also needs /dev/mapper/control to exist. It gets a link to /dev/null, because the real one gives access to the drives of the host.
- **FAILED**: "archive extraction failed, exit status 2". unsquashfs may not create /dev/console. The guest may create every device file now, but still not open them.
- **FAILED**: "root partition not found". distinst looks in /dev/disk/by-partuuid. drive_links in vdesktop copies what udev on the host knows about the virtual drive.
- **FAILED**: Calamares wrote /dev/nbd1p1 into fstab and grub.cfg, so the image could only boot in vdesktop. The guest now gets the udev data too, and /dev/disk is a real folder, because a link into /run is broken inside of the new system.
- **Emulated guests** are in a user namespace, where the kernel refuses to mount ext4 or squashfs and to reload partitions. syscall-helper gets these system calls (seccomp user notification) and does them for the guest, only for its own drive and only for its root user.
  - mount of debian 13 uses fsopen instead of mount(). The filter answers ENOSYS, then it uses mount().
  - /dev and /sys can only be bound together with everything mounted in there, and that part can not be unmounted one by one. So the helper unmounts the copy at once.
  - The first process is systemd-nspawn itself, which also mounts things. The helper must not touch those.
- **FAILED**: "error setting keyboard layout". distinst runs `openvt -- console-setup.sh reload`, and a container has no text console. syscall-helper now answers the questions of openvt, and only of openvt. The script itself is skipped.
- **Result Raspberry Pi OS for PCs (amd64)**: installed completely through the window of Calamares in 35 minutes. Boots in 50 s. The slowest part is the initramfs, which it builds twice (5 and 8 minutes).
- A restart at the end of the installation would only start the disc again, so systemd-reboot.service powers off instead.
- **Mouse wheel does nothing in Pop!_OS**: a bug in cosmic-comp fa88002 (December 2025), only when it runs in a window. It asks for the amount in pixels, but a wheel sends steps, so apps get axis_source without a value. Fixed by the update in Pop's own repository (2b5c481), nothing to do in vdesktop.
- **window-relay**: cosmic-comp does not remove its output when its window is closed, so output-watch reports a logout in both cases. Only the xdg_toplevel close event from the host is clear, so all
  windows of wayland guests go through window-relay now. It also sets title and app_id. Costs 2% of a core while a terminal scrolls. X11 windows (Xephyr) do not need it, X11 hosts still need output-watch.
- **Login screen of greetd (Pop!_OS)**: session-start runs greetd itself with vt = "none", the first login as its initial_session, and session-wrapper around everything. Needs CAP_IPC_LOCK, because greetd uses mlockall.
- **Login screen of sddm (KDE)**: DisplayServer=wayland with kwin_wayland as CompositorCommand, and session-wrapper around everything. sddm waits until logind calls the seat graphical, which needs udev,
  so guest/seat-prepare writes the udev data of the graphics card before logind starts. Only sddm 0.20 or newer, and only if kwin is installed. Otherwise a logout still shuts down.
- **KDE Plasma (KDE 7 by leepspvideo)**: kwin opens a window by itself if WAYLAND_DISPLAY is set. The image has 3 wayland desktops, and sddm remembers the last one in /var/lib/sddm/state.conf.
- **FAILED**: KDE had 1 frame every 10 seconds on the real screen, and stayed black on the test screen with sway 1.7. kwin draws nothing until wp_presentation tells it that its last frame was shown,
  and wlroots only does that if it had to repaint a visible part of the window. Measured with glxgears: 61 fps, but 0 fps once another window of the host covered it.
  Now window-relay hides wp_presentation from all guests, so kwin uses frame callbacks: 60 fps in both cases. Screenshots cannot show this kind of problem, count frames.
  Its first boot restarts, because rc.local tries to enlarge the SD card. (it cannot see any drive, harmless) That can hang for 90 seconds: cups-browsed ignores a stop request while it starts. Not our problem.
- ping did not work for normal users of guests without emulation: /proc/sys/net is read-only there, so vdesktop sets ping_group_range.
- **Result Pop!_OS 24.04 arm64**: installed with the command line of distinst in 5 minutes, after its window got as far as the keyboard. pop.img boots in less than 25 s, desktop within 44 s. Password, sudo, network, terminal and closing the window work. com.system76.PowerDaemon fails, it wants real hardware.
- **cosmic does not tell user services about DISPLAY**, so the installer of Pop!_OS quit at once. guest/session-wrapper does it, and finds the number in /tmp/.X11-unix.
- qemu-user against box64 on the same amd64 programs: gzip 13.8 s and 7.3 s, python 9.8 s and 2.3 s, sha256sum 0.8 s and 0.36 s. Decision: only qemu, because box64 and FEX cannot run arm64 on a PC. (CORRECTED 2026-12-30: FEX is used too, see 'FEX for PC systems')
- **Test screens must not use display :0**. sway takes the first free number, and one of Botspot's programs that expected its desktop there opened on the invisible screen. dev/test-screen now reserves :0 to :19 while sway starts.

### Follow the guest, 2026-12-29

- **DECISION (Botspot), above all others**: vdesktop is an accurate-ish picture of the image on real hardware. It follows the settings of the guest and does not override them, in either direction.
  If the user wants something else, they change it inside the guest. New overrides need a reason that comes from the window or the container.
- **Automatic login**: the setting AUTO_LOGIN is gone. lightdm, sddm and greetd use their own settings, casper's autologin script runs too, and the console does what getty@tty1 would do.
  Exceptions: root on the console while no user has a password, and login managers that cannot run in a window (gdm, sddm with X11): there the desktop of the autologin user or the first user starts.
- **Drives of the host were visible in /sys/block** (Botspot saw them in Raspberry Pi Imager). They could not be opened: no device files, and the device rules refuse mknod even to root.
  Now /sys/block and /sys/class/block only contain the virtual drive of an installation. /proc/partitions still has the names.
- **dev/guest-run stays in the cgroup of the host**, so the device rules of the guest do not apply to it: there, root can open every drive! Test permissions with `dev/guest-run systemd-run --pipe --wait ...`.
- **Tested**: KDE and Pop!_OS stop at their login screen, and log in by themselves once that is turned on inside the guest. The disc of Pop!_OS shows its login screen, which logs in pop_os without a password. The amd64 disc uses autologin-user of live-config.
- (CORRECTED 2026-12-30: not a race inside the image. vdesktop caused it, see 'Services that were enabled by accident'. Now 2 s)
- **Trixie can take 30 to 40 s to shut down right after its first-run wizard**: on the first boot RealVNC and wayvnc both want port 5900. If RealVNC wins, wayvnc-run.sh hangs until systemd kills it. A race inside the image: seen in 4 of 6 first boots, and dev/close-test then says FAIL.

### One window that stays open, 2026-12-29

- **DECISION (Botspot)**: the window stays open during logout and reboot, like a monitor. window-relay now has one connection to the host that owns the window, and one per program of the guest. It translates all
  object numbers, with a table made from the protocol files. (dev/make-protocols) The next desktop gets the surface, xdg_surface, toplevel and decoration of the last one, the size, and the mouse and keyboard focus.
- A new surface waits until get_toplevel, because only then it is clear that it is the window. Everything that the guest did to it before is kept and sent later.
- Between two desktops the window is black. A guest that disconnects, hides or destroys its window leaves it like that.
- wlroots ignores the first size, so it is told again after the first picture. SCREEN_SIZE is the size that a new window gets. wlr-randr is only used on X11 hosts now. kwin opens with the right size too.
- Events for objects that the host made still arrive after they were deleted, so the relay has to remember them.
- Guests only see the protocols in the table. Before, they could see screencopy, foreign-toplevel and virtual-keyboard of the host.
- **RESULT**: the host sees the same window (con_id of sway) from boot through login, resize, logout and reboot with KDE, Pop!_OS and Trixie. 55 to 60 fps, 4 % of a core while a terminal scrolls.
- X11 guests used a new Xephyr after a logout at first, which closed the window. See below.
- **MISTAKE**: a nested labwc without `-C` ran Botspot's autostart a second time. It replaced ~/.Xauthority (create_xauth), so no new X11 program could start, and DISPLAY of the D-Bus session.
  Repair: `xauth add :1 . $(openssl rand -hex 16)`, Xwayland reads the file again when it changes. And dbus-update-activation-environment with the right values.

### Login screen of Ubuntu, and Twister OS, 2026-12-29

- **gdm works in a window**: its login screen is gnome-shell too, started by the same org.gnome.Shell@.service, so --devkit is enough. It needs the graphical seat of guest/seat-prepare, like sddm.
  gdm uses its own settings for automatic login. Without mutter-dev-bin nothing changed: session-start shows how to install it.
- gdm ends the login screen when the virtual terminal changes, which never happens here. Without that, the old one stays behind the desktop, and logging out leads to a black window.
  start_gdm ends it as soon as mutter-devkit of the user runs. Earlier is wrong: gdm then ends the new session too.
- output-watch only runs on X11 hosts now. It thought that the window was closed when gnome-shell removed its monitor. window-relay knows it better.
- The black window between two desktops covers only the window, not its shadow.
- **Twister OS 3.1.0** (bookworm arm64, Xfce on X11, lightdm): works, with its login screen after a logout. OpenGL is llvmpipe, like in all Xephyr windows.
- **lightdm forgets to stop** if it gets the signal while it starts the X server ("Failed to start display server - trying to restart"). PiShrink images reboot in that moment of the first boot, which then took 90 s.
  Now TimeoutStopSec=10. In the test, the desktop appeared 14 s after the start, with the reboot.
- **MISTAKE**: tests ran at normal priority and used all cores of Botspot's computer. dev/start-test uses nice now. Do the same with xz and similar.

### The window of X11 guests stays open too, 2026-12-29

- On logout, vdesktop sends HUP to Xephyr instead of ending it. X servers then disconnect all programs and start over, and Xephyr keeps its window, with the size. It works with -noreset too.
- **RESULT**: Twister OS keeps the same window through login, resize, two logouts and a reboot. On labwc it does not move. sway centers a floating window once at the first reset.

### Lock screen of X11 guests, 2026-12-29

- light-locker (Twister OS) shows "This session is locked" and lets lightdm open the login screen on a second X server. guest/xserver only knew the first one, so the user was locked out.
- Now the host starts another Xephyr with -parent: it covers the first one, in the same window, and gets the keyboard and mouse. When it ends, the desktop is visible again.
- After an unlock lightdm immediately starts the next login screen, because it cannot ask which virtual terminal is visible. guest/xserver hides it until logind sends the Lock signal, or until the user logs out.
- Whoever comes first gets the main Xephyr, not a fixed display number: after a logout lightdm continues on the second number.
- **RESULT**: lock, unlock, lock, unlock, logout, login, lock, and closing the window while locked.
- The first boot of Twister OS took 90 s in one of three tests, because cups-browsed did not stop when PiShrink rebooted. That is up to the image.

### Xephyr crashed when maximized, 2026-12-29

- Maximizing Twister OS closed the window: Xephyr segfaults with -glamor, while it changes the picture of all windows after a resize (gdb: TraverseTree, then the damage code). 3 of 3 times with the Xfce desktop, never with plain xterms or xcompmgr. Probable cause, not proven: it reads the old picture of the screen, which is already freed.
- Removed -glamor. OpenGL is llvmpipe with and without it. x11perf without it: scrolling 2.6x and rectangles 1.5x faster, copying the same, ShmPutImage 0.6x, text 0.07x (still 196000 characters per second).
- lockscreen-follow: resizes the lock screen with the window, and gives it the keyboard. Before, keys went to the locked desktop if the mouse was outside of the window.
- "You are now connected to vdesktop" is nm-applet of the guest. It shows this whenever it starts while a connection is active, so on real hardware too, but with another name. The connection keeps the name "vdesktop": Botspot prefers it over "Wired connection 1".
- **RESULT**: maximize and restore 3 times on the desktop, while locked, and after a logout; unlock with the mouse outside; typing in the desktop afterwards; close in 2 s. Not tested: Buster and Bullseye without -glamor.

## 2026-12-30

### Fedora 45 KDE, Fedora 45 COSMIC, openSUSE Tumbleweed GNOME, Manjaro ARM KDE, 2026-12-30

- **Btrfs images** (both of Fedora): vdesktop mounts the subvolume that has the system, and reads its fstab for the others. `burn` on Btrfs is written but NOT tested.
- **plasma-login** (Fedora KDE) is a new login manager: only the kwin of its login screen may get the window. With WAYLAND_DISPLAY for all of its programs, the login screen crashes.
- openSUSE calls its service display-manager.service, and /etc/alternatives says which login manager is behind it. Its defaults are in /usr/etc.
- **Lost keys in KDE were caused by clipboardsync**: wl-paste 2.1 does not know ext_data_control, and then opens a window to get the clipboard, twice a second. The window took the keyboard.
  Now clipboardsync speaks Wayland itself, knows both versions, does not poll, and passes on everything that is copied. On X11 it still asks every half second, and only for text.
- gnome has no data_control, but mutter-devkit shares the clipboard with the host by itself (4 of 4 in both directions). A second way through Xwayland made the two wait for each other. Do not add it again.
- kwin 6.8 needs wp_presentation, which window-relay answers itself.
- **No keyboard after a logout** (COSMIC, GNOME): the host sends 'enter' only when the window gets the keyboard, not to a wl_keyboard that is made later. window-relay now remembers it and tells every new keyboard of the guest.
- **gdm opened a new login screen every 2 seconds** behind the desktop: it does that while its initial virtual terminal is active, and reads that from /sys/class/tty/tty0/active, which is about the host.
  The host was on tty7, and openSUSE builds gdm with initial-vt=7. session-start covers the file with tty63.
- The window of gnome gets its picture through pipewire, which refuses to run for root. openSUSE has only root at first, so session-start allows it.
- **sddm 0.21.0** (Arch, Manjaro) claims tty1 in PAM, so logind refuses the session of the login screen and of the automatic login. Newer versions ask if the seat has terminals.
  The login screen gets an XDG_RUNTIME_DIR from vdesktop. The automatic login is done by session-start, and sddm starts after the logout. This is the same for all versions, because they cannot be told apart from outside.
- Arch reads pam_env.conf only after pam_systemd, so XDG_VTNR=0 came too late. vdesktop adds a line before it. (lightdm on Arch needs this too, NOT tested)
- Fedora COSMIC has no user, a locked root and no first-run setup. That is the same on real hardware.
- **RESULT**: all four: first start, login, network, Firefox (not on COSMIC), logout, second login, closing the window in 3 s. Fedora KDE, openSUSE and Manjaro also with a reboot.
  Again after the changes: KDE 7 (21 frames per second while typing), Ubuntu with gdm, the wizard of Trixie, and Twister OS. NOT repeated: Pop!_OS, Buster, Bullseye, Kali.

### Memory, 2026-12-30

- **MISTAKE**: a test guest used up the memory and froze Botspot's computer for 30 minutes. cosmic-osk of the login screen repeats "Broken pipe" without end after its compositor has exited, and grows by 125 MB per second. Every login left one behind.
- That is a bug of COSMIC, and could happen on real hardware too (NOT checked). session-wrapper now ends what is left of a login screen.
- **memory-guard** protects against the next one. MemoryMax of systemd does nothing here, because the Raspberry Pi kernel starts with cgroup_disable=memory. So a small program adds up the memory of the guest every second.
  It ends the biggest program of the guest if less than 1/12 of memory and swap is left (at least 600 MB), if programs spend 40 % of the time waiting for memory, or if the guest uses more than MAX_MEMORY.
- **RESULT**: it ended only the leaking program, with both limits. The 40 % rule is NOT tested.
- One stop of a Manjaro test stays unexplained: 1.5 GB were left during its wizard, which used 1 GB in the next two runs.
- **MISTAKE**: memory-guard ended programs of the host: Chromium 5 times and Claude once, over 8 hours. It looked up the group of the guest while the guest was still starting, and still in the group of the terminal.
  So it added up Botspot's whole login session, and ended the biggest program whenever that was more than the 3 GB for the test. Fixed: it waits for the guest's own group, and only ends descendants of the guest's first program.
  **RESULT**: tested with programs that only use memory, in the wrong group and in the right one, and a dry run while Tails was booting showed only programs of the guest.

### LXC instead of systemd-nspawn, 2026-12-30

- **DECISION (Botspot)**: stay with systemd-nspawn. An experimental launcher for lxc 5 worked, and was deleted.
- It was not faster in a way that matters, needed more workarounds, and solved none of the problems so far: they come from sharing the kernel, or from the desktops.
- Emulated guests could change their own network with nspawn too, if it makes the network itself (--private-network) and the host then moves a network card into it. Tested with a small command, NOT built in.

### armhf on computers that cannot run it, 2026-12-30

- vdesktop used to stop if /bin/true of the guest did not run. Now it tries true, bash and systemd of the guest. If one fails, it shows the error and the reason, and continues with qemu. If qemu cannot run true either, the image is damaged.
- The kernel of the Pi 5 with 16K pages does have 32-bit support, but programs need to be aligned for it. Files that are not: Buster armhf 11 of 11000 (Chromium and libLLVM), Trixie armhf 40 %, Trixie arm64 none (only firmware).
  So Buster should run without qemu there, with a warning about Chromium. In Trixie, bash and systemd need such libraries, so the test should notice it.
- `setarch linux32` fails if the processor has no 32-bit mode. That is how the warning knows the reason.
- dev/no-32bit simulates it: a seccomp filter ends every 32-bit program at its first system call.
- **RESULT** with that: Buster and Trixie armhf show their wizard, with qemu. Without it, Buster still starts without qemu and without a warning. NOT tested: a real kernel with 16K pages, and a processor without 32-bit mode. qemu may behave differently with 16K pages.

### FEX for PC systems, 2026-12-30

- **DECISION (Botspot)**: use a faster emulator where there is one, and qemu for the rest (armhf, PC hosts). This replaces 'only one emulator everywhere'.
- Seconds with qemu / FEX / box64: 150 program starts 4.7 / 7.2 / 2.2, python loop 16.6 / 1.85 / 2.2, sha256 of 200 MB 2.06 / 0.65 / 1.02, gzip 11.7 / 3.9 / 3.9.
- **FAILED**: box64. It replaces the libc of the guest, so systemd ("Symbol pidfd_spawn not found") and su do not run. It is made for single programs, not whole systems.
- **RESULT**: desktop of amd64 Pi OS after 28 s (qemu 62 s). First boot 62 s (qemu 102 s). Firefox needs more than 30 s for its first window. (CORRECTED 2026-12-30: its sandbox was incomplete, because FEX refuses seccomp filters unless NeedsSeccomp is set. It is now) Chromium opened its window, NOT tested with a web page.
- The rules of the host are no use for this: box64 registers without the flags C (sudo) and O (systemd). The guest keeps its own list, and the host stays as it is.
- FEX ignores CLONE_PIDFD, so qemu runs systemd itself. guest/register-systemd repeats that after an update of systemd.
- FEX has to write code, so MemoryDenyWriteExecute is off for all services.
- **Firefox: "Couldn't load XPCOM."** With the O flag, FEX does not follow relative links, so /proc/self/exe is /usr/bin/firefox-esr. fex-fix.c gives FEX the real path. It is a bug of FEX (RecoverGuestProgramFilename).
- FEX is not used while installing, because its files do not exist in the chroot of an installer.
- NOT tested again since this change: the fallback to qemu for armhf.

### Tails 7.19.1, 2026-12-30

- GNOME 48 has no --devkit. Its older --nested opens a window in an X server, so session-start puts that option in front of gnome-shell, if there are no X11 sessions.
- Mesa cannot share its memory with an X server outside of the container ("Failed to attach to x11 shm"), and the window stays black. Xephyr runs without MIT-SHM for this.
- **Only 480 of 720 lines were drawn**: llvmpipe only draws what mutter says has changed, and mutter keeps the height of its first window. The zink driver on the CPU (lavapipe) draws everything.
- Xwayland crashes in FEX when a program uses opengl, so it runs with qemu, like systemd.
- **Emulated guests own their network now**: vdesktop makes the user, network and mount namespace before systemd-nspawn starts (namespaces_start). Firewall, `ip netns`, nosymfollow and sysctl work in there. Installers still get the other kind.
- **Kernel modules (idea of Botspot)**: syscall-helper --modules answers modprobe of the guest. It only takes the name, and only loads modules for firewalls and virtual network cards, from the host. Programs in FEX get "Operation not permitted" for some of them, so network_start also loads the ones for iptables.
- **udev runs in these guests**, but only for their network cards. The rest of /sys stays read-only: guest root has the number of the real root, and could change the hardware. guest/udevadm limits `udevadm trigger` to the network.
  /sys of a network is writable only if its first mount was, so vdesktop mounts it once before systemd-nspawn does.
- NetworkManager is not enabled at boot in Tails, the Welcome Screen starts it. If nothing else is enabled, vdesktop leaves the network to it (has_networkmanager).
- NetworkManager ignores udev if /sys is read-only, so it managed the virtual cables of Tails too, and Tails restarted Tor for each of them. networkmanager.conf has the rule that udev would have.
- **FEX, three problems**: seccomp filters are refused without NeedsSeccomp (Tor started again and again). A script that starts sudo gets no rights, unless FEX finds its rules as /proc/sys/fs/binfmt_misc/FEX-x86_64: fex-fix.c tells it that they are there. Its connection to FEXServer takes file number 3, which Tails needs: fex-fix.c moves it to 1000.
  **FAILED**: mounting the list in that place. systemd-binfmt of the guest emptied it, and nothing could start.
- **flatpak in emulated guests, four problems**: it needs to write to /proc/sys/user. Its sandbox has no /run/vdesktop, so FEX cannot start (guest/bwrap adds it). With its seccomp filter, FEX starts programs by itself, and cannot do that with scripts (fex-fix.c gives them to the kernel).
  FEX_EXECVEFD has to be removed then, or the next FEX looks for its program in the wrong place.
- **Tor Browser starts, but its window was never seen**: flatpak, its sandbox and firefox run. Then the guest reached MAX_MEMORY=4G, and memory-guard ended the biggest program, which was gnome-shell, so the whole desktop was gone.
  Firefox also reported "fork() failed: Cannot allocate memory" before that. Cause unknown. Next: test on a computer with more memory.
- **Login screen never handed over to the desktop**: grep waited forever for the pipes in /run/systemd/sessions. Affected every guest with gdm and an older systemd.
- **memory-guard ended the desktop at 3 GB too early**: it counted shared memory once per program (526 MB instead of 38). It measures exactly now before it ends something because of MAX_MEMORY.

### Installation discs start fresh, 2026-12-30

- **DECISION (Botspot)**: discs that are not meant to be modified forget all changes at shutdown. The first entry of the boot menu decides: `persistence` (debian) or `persistent` (ubuntu) keeps them. DISCARD_ON_EXIT=no or yes still wins.
- Pi OS for PCs has persistence, so it keeps its changes. Tails has nopersistence, Cutefish has neither.
- Reason: Tails refused to show its Welcome Screen a second time with an old change list (/var/lib/gdm3/tails.greeter-seen), and its Tor assistant was confused by old settings.

### Cutefish 1.0 nightly, 2026-12-30

- **Its compositor has no window mode.** It only knows real graphics cards (atomic modesetting, libseat, libinput). `--no-drm` draws nothing at all. The kernel of Raspberry Pi OS has no virtual graphics card (vkms), and evdi would have to be installed.
- **SUCCESS**: `fake-screen.c`. LD_PRELOAD replaces the functions of libseat, libinput, libudev and libdrm that a compositor uses, and shows its pictures in a window with zwp_linux_dmabuf. No copying, 60 Hz, resizable. From start to desktop: 9 seconds.
  - LD_PRELOAD has to come after Xsession: ssh-agent is setgid, so it is removed there.
  - **FAILED FIRST**: libinput was replaced in every program of the session. Something in the desktop of Raspberry Pi OS uses libinput too, got a second monitor, and that took the window away from labwc: black screen. Now only the program that asks for the seat gets the replacements.
  - **FAILED FIRST**: dlsym(RTLD_NEXT) does not find libdrm if only the graphics driver loaded it. All programs of cutefish crashed. dlopen is the fallback.
  - The mouse only reports its position, so games that lock the pointer will not work well. No touch.
- **Bug of window-relay, for all guests**: after a logout, the next desktop got no mouse until the mouse left the window and came back. wlroots forgets a program that has destroyed all its wl_seat objects, but not that the mouse is in its window. The relay keeps one of its own now.
- **Mac applications** (Reef, package cutefish-reef): SIGILL. It is built for ARMv8.4 and newer (stlur, ldapur, pointer authentication), and a Raspberry Pi 5 has ARMv8.2. A real one would crash too.
  With an experiment that performs these instructions in software (`scratchpad/cutefish/newer-arm.c`, LD_PRELOAD), CotEditor 7.1.2, NetNewsWire 7.2.1, Keka 1.6.8, IINA 1.5.2 and Sloth 3.6 all start. Text input was tested in CotEditor and downloading in NetNewsWire, nothing more. Not part of vdesktop.

### GNOME with fake-screen.c, 2026-12-30

- **SUCCESS (idea of Botspot)**: gnome-shell runs in its normal mode, without --devkit. An untouched Ubuntu image needs no extra package now, and the title bar "Mutter Development Kit" is gone. Tested: Ubuntu 26.04 (login, desktop, Files, Firefox, resizing, logout, second login, closing the window), openSUSE (login screen).
- gnome uses no libseat. It asks logind (TakeControl, TakeDevice) with functions of libgio, and finds the graphics card with libgudev. The library answers both. The real /dev/dri/renderD128 pretends to be the card with the monitor.
- It reads the mouse in one thread and shows pictures in another, so the library has a lock.
- **Login screen froze after the password**: seat0 has no virtual terminals, so logind makes the new session the active one immediately. The login screen paused before it told gdm to start the desktop. The library says "Active" to whoever has the window.
- **Resizing crashed it**: libgudev uses the libudev function that is replaced for libseat programs, so it got our fake device.
- Clipboard: --devkit did that. Now clipboardsync uses the X server inside of gnome, for text only.
- --devkit and --nested are still used without a GPU (emulated guests).

### Disk images: qcow2, network shares, fixed addresses, 2026-12-30

- **qcow2** is opened with qemu-nbd, so it does not have to be unpacked. Gentoo (di-arm64-console) boots this way: systemd is "running", nothing failed.
- **Images on a network share** of the file manager (gvfs): root cannot read them, so qemu-nbd runs as the user and passes the image on through a socket. Change lists stay next to the link to the image. Read-ahead of 16 MB doubled the speed (9.5 to 19.5 MB/s while another copy was running).
  Cutefish needs 40 to 60 seconds from there, instead of 9 from the SSD.
- **Images for virtual machines often have a fixed address** (/etc/network/interfaces). If the router is 10.0.2.2, like in most programs for virtual machines, vdesktop uses that range.

- The first start of a change list copies /boot and the other subvolumes, which is slow from a share (Fedora: 700 MB, about 23 seconds). burn needs them there.

### Installing Cutefish, 2026-12-30

- **FAILURE**: "No disk was found to install on". Its installer skips drives called nbd, loop, zram and dm-. This kernel has no module that makes a file look like sda or nvme0n1 (no nvmet, no tcm_loop, no scsi_debug, no ublk).
- **Works with DRIVE_NAME=nvme9n1**: the list of drives in the guest (/sys/block) consists of links that vdesktop makes, so the link can have any name. The real name must stay in the list too, or `lsblk /dev/nvme9n1` fails. nvme0n1 did not work on a Pi that boots from its own nvme0n1: the installer unmounted the folders that the guest gets from there. vdesktop refuses names of real drives now. Not the default, because Calamares and distinst work with nbd, and may show the drive twice.

- The installed system boots to its desktop. vdesktop logs in the first user, because it cannot show the login screen: cutefish-dm insists on a virtual terminal. logind refuses that in a container ("Seat has no VTs but VT number not 0"), and with Vt=0 its helper refuses ("Incomplete login request"). Removing XDG_VTNR with pam_env did not help.

### newer-arm.c, 2026-12-30

- **RESULT**: the experiment for the Mac applications is a part of vdesktop now, on by default (Botspot's decision). CotEditor starts from the launcher of Cutefish without any setting.
- /etc/ld.so.preload loads it into every program (47 of 48 processes; the other one has no glibc). It adds 0.25 ms to the start of a program. One instruction takes 1 microsecond.
- **Checked against qemu-aarch64 -cpu max**: 200,000 random inputs for 27 kinds of instructions, same results. Unsigned pointers crash in qemu and not here: there is no key, so nothing is checked.
- A program's own SIGILL function still works, and unknown instructions still end the program.
- It only uses GLIBC_2.17 symbols, the first version for arm64. It is left out if the processor has all of the instructions, in guests with 32-bit libraries (ld.so would complain in each of those programs), with an emulator, and in install mode (the installer could copy the setting).
- Not covered: SVE, SME, sha512, bf16, i8mm, fcma, memory tagging. LSE2 (unaligned atomics) gives SIGBUS, not SIGILL.
- **No distribution found that needs more than ARMv8.2**: Amazon Linux 2023 and 2027 need ARMv8.2 with crypto, which a Raspberry Pi 5 has. openEuler names the Kunpeng 920 as its minimum. CachyOS plans ARMv8.2 and ARMv9 repositories.

### Test tools, 2026-12-30

- dev/test-screen uses the hidden-screen skill now, so Botspot can watch with `dev/test-screen show`. Only TEST_COMPOSITOR=labwc still uses the old code.

### Whonix 18.2.4.3 LXQt, 2026-12-30

There is no arm64 image to download, so this is the amd64 one for KVM, with FEX. Both qcow2 files boot directly.

- **Gateway**: desktop works, Tor gets to 100 %, https://check.torproject.org/api/ip says IsTor. 1.5 GB of RAM are enough in cli mode.
- **Workstation**: desktop works, and its traffic goes through the Gateway (IsTor without any proxy setting). Start the Gateway first.
- **How guests are connected**: every other network card in the guest's /etc/network/interfaces becomes a bridge. A guest with another router than 10.0.2.2 gets its cable plugged into the running guest that has this address. If there is none, it gets a warning and no network. vdesktop must never play the router then: the Workstation would reach the internet without Tor.
- **FAILURE (fixed), a DNS leak**: vdesktop replaced /etc/resolv.conf, but Whonix has none on purpose. Names could be looked up without Tor. Now a guest with a fixed network keeps its own file.
- **greetd did not start**: it locks its memory (mlockall), which an emulated guest may not do. syscall-helper --no-memory-lock says that it worked. So passwords could end up in the swap space of the host.
- Systems with greetd use wayland even without a GPU. X11 was chosen before, and failed.
- "The DBus Activation Environment wasn't updated" appears at every start. The same command works later, so it is probably only too slow while everything starts. Click OK.
- **Tor Browser**: the window opens, but the processes for pages crash (signal 11) in FEX. With `MOZ_DISABLE_CONTENT_SANDBOX=1 torbrowser` pages work. Not done automatically, because it makes the browser less safe. Perhaps this was also the problem in Tails (not tried).
- For real anonymity use a real virtual machine: all guests share the kernel of the host.

### qemu compared to FEX, 2026-12-30

- sudo in scripts and free file numbers: no problem with qemu, the fixes for FEX are not needed.
- **Sandboxes (bwrap, flatpak) are impossible with qemu**: it refuses to create namespaces and seccomp filters.
- **NetworkManager 1.52 cannot start in qemu**: "Protocol not supported" for NETLINK_GENERIC. vdesktop sets up the network from outside in this case. The desktop then shows no connection, but everything is online.

### Programs of the guest look like programs of the host, 2026-12-30

- `killall chromium` on the host also ends the one in the guest: the kernel shows them to the host, and both users have the number 1000. `pkill --ns $$ chromium` only matches programs of the host. (checked with pgrep)
- **DECISION (Botspot)**: other user numbers for the guest (private-users with idmapped mounts) are not worth it.

### Pictures for the README, 2026-12-30

- All 1280x720, fastfetch in the lower right corner, one per system in `screenshots/`. `dev/frame-screenshot` adds the title bar and converts to webp. The title bar is a photo of labwc 0.8.4 with the theme
  settings of /etc/xdg/labwc/rc.xml (PiXflat, PibotoLt 12, no borders: 26 pixels on top, nothing else).
- armhf systems run on a 64-bit kernel, so fastfetch says aarch64 there, like on a real Pi 5. `dpkg --print-architecture` tells the truth.
- **X11 guests were called Xephyr in the taskbar**: Xephyr ignores -name for its window class. vdesktop now sets it with XSetClassHint. Only GNOME in an emulated guest still opens a window in the window
  ("Mutter Development Kit"), because without a GPU it cannot use the fake screen.
- **Trixie cuts off window titles in its taskbar** ("tester@rasp"). grim inside the guest shows the same, so it is a bug of wf-panel-pi 1.43 and not of vdesktop.
- **KWin 6.8 (Fedora KDE) exits on sway 1.7**, which the hidden-screen skill uses: it offers wl_compositor 4 and xdg_wm_base 2. On labwc it works. (Fixed later the same day, see the end of this file)
- Changing the size of a hidden screen while it runs ends its wayvnc, and with it mouse and keyboard.
- cosmic-comp: the places to resize a window are about 8 pixels inside of its frame.

### Booting from the internet, 2026-12-30

Question of Botspot: boot an image from a web server without downloading it, even if it is compressed. Is that useful?

- **Prototype**: `scratchpad/stream/image-stream URL cache-file socket` serves the image as a read-only nbd drive, and downloads (HTTP range requests) and unpacks only the blocks that are read. A small qcow2
  file with `nbd+unix:///?socket=...` as its backing file makes unchanged vdesktop boot it. Blocks stay in a sparse cache file, so nothing is downloaded twice.
- **Formats**: .iso, .img and qcow2 allow reading anywhere. .xz only does if it was made with several blocks (`xz -T`), and then the smallest piece is one block. The index of an .xz is at its end; one more
  range request gets it. gzip, and zip with one big file inside, can only be unpacked from the beginning. ultiflash does that (wget | xz -d | dd): it needs no index, but cannot skip anything.
- **Results** (downloaded until the desktop, compared to the whole file):

| Image | Blocks | Downloaded | Time to the login screen or desktop |
| --- | --- | --- | --- |
| Raspberry Pi OS for PCs, .iso, 2.77 GB | 1 MB each, chosen by us | 0.50 GB (18 %) | 4 minutes, emulated, part of it was already in the cache |
| Kali, .img.xz, 3.24 GB | 920, up to 17 MB | 1.24 GB (38 %) | 6.5 minutes |
| Raspberry Pi OS Trixie arm64, .img.xz, 1.19 GB | 29, up to 201 MB | 1.11 GB (93 %), and the wizard was not up yet | stopped after 7 minutes, another guest was busy |

- **CONCLUSION**: it saves bandwidth for discs and for archives with small blocks, but not time: a download runs at full speed, while a boot asks for one small thing after the other. For Raspberry Pi OS it saves
  nothing. Good for a quick look at a big .iso.
- **FAILURE (fixed)**: "Found no Linux system" with slow drives. udev needed 13 seconds to tell what is on the partitions, and vdesktop only waited 5. Now up to 60 for nbd drives. Slow network folders could
  fail in the same way.

### Gentoo is not supported, 2026-12-30

- The desktop disc of Gentoo (LiveGUI, amd64) uses OpenRC and has no systemd, so vdesktop cannot boot it.
- The arm64 console image does have systemd and boots, but it has no desktop. Installing KDE Plasma into it was started and then stopped.
- **DECISION (Botspot)**: a desktop that we install ourselves is not what Gentoo ships, and showing it would mislead users. Gentoo is not in the list of supported systems, and there is no picture of it.

### Services that were enabled by accident, 2026-12-30

- **FAILURE (fixed)**: at the first boot of Trixie, vdesktop's guests enabled fio (a server of a disk speed test, running as root on port 8765), ssh, rsync, RealVNC, wayvnc and cups-browsed. Botspot checked a
  real Raspberry Pi: fio is disabled there.
- **Why**: /etc/machine-id of the image says `uninitialized`, so systemd detects a first boot and enables everything that is on by default. (all Trixie images that were checked: 2025-10-01, 2026-11-30, 2026-12-24)
  On a real Pi that fails: "Failed to populate /etc with preset unit settings, ignoring: Read-only file system", because the kernel mounts the root folder read-only unless its options say `rw`. In a container it
  can be written to from the beginning. Plain systemd-nspawn has the same problem.
- **How it was found**: the unchanged image booted with its own kernel in `qemu-system-aarch64 -M raspi3b` (16G qcow2 on top of the image as SD card, console=ttyS0, and
  `initcall_blacklist=bcm2835_wdt_driver_init,bcm2835_pm_driver_init`, or qemu resets at "Disarming watchdog"). Slow, but it shows what real hardware does. systemd starts after 60 s.
- **Fix**: if it is a first boot, and the boot files have kernel options without `rw`, /etc/systemd is read-only until vdesktop-writable.service unmounts that before local-fs-pre.target.
- **RESULT**: same message as on the emulated Pi, fio, ssh and VNC stay disabled, wizard appears, shutdown takes 2 s instead of 30 s. Also tested at a first boot: Trixie armhf and Fedora KDE (protected),
  Bookworm, openSUSE and Manjaro (not affected, login manager starts). Ubuntu is not affected, but its login manager was not up within 95 s.
- Change lists that were made before keep the services that were enabled. `systemctl disable fio ssh rsync wayvnc vncserver-x11-serviced vncserver-virtuald` or start fresh.
- Two guests with images on a network folder that start in the same second can both want the same nbd drive, and then one fails. Not fixed.

### Compared with a real Raspberry Pi 4, 2026-12-30

- A Pi 4 with Trixie (image 2025-12-04, updated and used since) and a fresh guest (image 2026-12-24) ran the same read-only checks: services, active units, sysctl, limits, mounts, warnings in the log.
- **RESULT**: no other service was enabled by accident. fio, rsync and RealVNC are disabled on both. All links in /etc/systemd/system of the guest are from the day its image was built.
  cups-browsed is on by default in the image 2025-12-04, but not in 2026-12-24. No failed units on either.
- Remaining differences: the guest sees the swap devices of the host in /proc/swaps (only udisks complains; rpi-zram-writeback.timer runs, but /sys is read-only, so the zram of the host is safe).
  NetworkManager cannot change the IPv6 settings of eth0, because /proc/sys is read-only. vm.max_map_count, vm.swappiness and net.core.*mem_max are those of the host, not of the image. None of these is fixed.
- Not compared: a Pi at its very first boot, and Bookworm.

### First tests on an x86 computer, 2026-12-30

- Host: Debian 13 base, systemd 257, Xfce on X11, NVIDIA driver. Tested on Xvfb with `xtest NAME IMAGE DISPLAY-NUMBER` in ~/vdesktop/scratchpad there. The real desktop was not used.
- **FAILURE (fixed)**: rpd.iso started its desktop, and then vdesktop shut it down as if the window had been closed. The guest got the NVIDIA card, but Mesa cannot use the driver from NVIDIA. labwc then
  finds no picture format ("Failed to pick primary buffer format for output 'X11-1'"). Now such a card is not given to the guest, with a warning. Without a card, vdesktop chooses the X11 session, in Xephyr.
- **FAILURE (fixed)**: every emulated guest stopped with "Failed to mount proc (type proc) on /proc: Operation not permitted". The kernel allows a new /proc in a user namespace only while another complete one is
  visible. systemd-nspawn 257 has already removed the one of the host by then, 252 has not. namespaces_start now gives it one of a pid namespace that has ended, and start-emulated unmounts it.
  A Raspberry Pi with Trixie as host should have had the same problem (not tested).
- **RESULT**: rpd.iso (native): desktop, clipboard in both directions, logout to the login screen in the same window, closing the window turns the guest off in 2 s. Trixie arm64 with qemu: background after 48 s,
  then the wizard, network works, off in 5 s. Trixie armhf with qemu: background within 50 s, wizard not waited for. fio is disabled there too.
- **Does not work**: Fedora KDE on this host. It only has wayland, and KWin wants DRI3 from an X11 host: "X11 server is missing support for DRI3 1.2+". labwc has the format problem there too, so using Xephyr for
  wayland desktops was tried and removed again. (CORRECTED 2026-12-30: a wayland host in an X11 window does not help KDE, see 'Wayland desktops on X11 hosts')
- NetworkManager crashes in qemu (known). The network works anyway, because vdesktop sets the address.
- `machinectl poweroff` does nothing in emulated guests, use `systemctl poweroff` inside. A failed systemd-nspawn 257 leaves its machine registered: `machinectl terminate NAME`.

### Wayland desktops on X11 hosts, 2026-12-30

- automaton opens a wayland screen on X11 with `WLR_BACKENDS=x11 WLR_RENDERER=pixman sway`. That needs shared pixmaps (`xdpyinfo -ext MIT-SHM`). The NVIDIA driver on the T7600 does not offer them, which is
  normal. Without MIT-SHM, sway fails with "Failed to init output render". Xephyr always has them, so sway starts in there and takes connections from guests. (tried on Xvfb, with sway 1.10 unpacked in a folder)
- **FAILED**: Fedora KDE through that. KWin 6.8 connects to sway and quits: "The used windowing system requires compositing". Without a GPU that the guest can use it draws nothing, also with KWIN_COMPOSE=Q or
  O2ES and LIBGL_ALWAYS_SOFTWARE=1. So a helper between the X server and the guest does not fix KDE on NVIDIA. (KWin on a GPU with a Mesa driver on X11 was not tested)
- **FAILED**: labwc 0.20 of rpd.iso through that: "Failed to pick primary buffer format for output 'WL-1'", the same as directly on X11. Its CPU renderer does not work in a window of any kind.
- Decision: no helper. Without a usable GPU, guests with an X11 session work (all Raspberry Pi OS images that were tried), guests with only wayland do not.

### Raspberry Pi 4 with Trixie as the host, and the NVIDIA computer, 2026-12-30

The Pi 4 is also the router of the test network, so its firewall, routes and rules were compared before and after every guest.

- **Trixie arm64** (native, from the network share) reaches the setup wizard, **rpd.iso** (x86_64 with FEX) reaches the desktop after about 5 minutes. Without the /proc fix, rpd.iso fails with "Failed to mount proc", so emulated guests did not work on any Trixie host before.
- **Firewall**: identical after every normal shutdown. Pinging the internet through the Pi 4 while guests ran: 1 lost ping in about 660.
- **BUG, fixed**: guests could reach the internet, but not the Pi 4 or its network. The Pi 4 has a rule `from 10.42.0.1/24 lookup 100`, and table 100 does not know the guest, so answers left through wlan1. VPNs can do the same. network_start now adds `ip rule to <guest range> lookup main priority 900`, network_stop removes it.
- **OPEN**: after `kill -9` of vdesktop the guest runs on, and its mounts, nbd device, nftables table and helpers stay. The next start with the same name is refused ("still mounted from last time").
- **DECISION (Botspot)**: all packages are in one list and get installed at the first start. Now always: qemu-utils gcc libc6-dev wget xz-utils, and for windows xauth wlr-randr.
- "mount: /sys/devices/virtual/net: permission denied" with systemd 257 is harmless, the folder is already writable. Hidden.
- **NVIDIA (t7600)**: with `nvidia-drm modeset=0` (the default of Debian's driver 550) no program can allocate picture memory with gbm, so Wayland desktops cannot work. `/etc/modprobe.d/nvidia-drm-modeset.conf` sets it to 1. Works since the reboot, see below.

### NVIDIA for guests, GNOME without a GPU, 2026-12-30

- **SUCCESS: guests use the RTX 3060** (nvidia_prepare). The driver only works with files of exactly its version, so the guest gets those of the host in /run/vdesktop/nvidia, read-only, and finds them with environment variables. Nothing is written to the guest.
  Tested on the T7600 with rpd.iso (labwc) and Tails (GNOME 48). OpenGL for X11 and wayland, gbm and vulkan report the RTX 3060. Hosts: sway on the GPU, and an X11 screen with DRI3 (Xwayland, only rpd.iso). NOT tested: a window on the real Xfce desktop.
  - **FAILED FIRST**: the desktop crashed after the login screen had worked. ssh-agent removes LD_LIBRARY_PATH, like LD_PRELOAD, so session-wrapper sets it again after Xsession.
  - **FAILED FIRST**: wayland programs used the CPU. The library egl-wayland looks for the monitor device card0. The guest gets a file with that name that is the render device: SET_MASTER and GETRESOURCES are refused.
- **SUCCESS: GNOME without a GPU has no window in the window anymore.** fake-screen.c has a software mode: /dev/null pretends to be the graphics card, dumb buffers are parts of one memfd, and the host shows them with wl_shm.
  Tested: Tails on the T7600 with ENABLE_GPU=no, Tails in FEX on the Pi 5 (welcome screen, mouse click, login, desktop), openSUSE and Ubuntu in qemu on the T7600 (login screen only). With a GPU on the Pi 5: openSUSE (login screen) and Cutefish still work.
  - gbm only accepts character devices, so the memfd itself cannot be the card. mutter reads the property DEVTYPE, not g_udev_device_get_devtype.
  - The library has to be made for the processor of the guest. vdesktop asks to install a cross compiler (160 MB), only for guests with gnome-shell.
  - gdm 48 did not run with the fake screen, so Tails skipped its welcome screen. session-start now replaces gnome-shell itself for these versions, as it did for --nested.
  - X11 hosts have no window-relay, so GNOME still uses --nested or --devkit there.

### Cleaner settings, and cleaning up after a crash, 2026-12-30

vdesktop 2.0 is a new project: nothing is kept for compatibility with the old one. It stays one script.

- **Settings have one name**, the one with VDESKTOP_. settings.env holds the real values instead of comments, and what is set in the terminal wins. Removed: UMOUNT_ON_EXIT, MOUNTPOINT, another settings file as third argument. EMULATE is now TEST_EMULATE and only for tests.
- **Guests are named after their image**, plus the change list if that is not main. So different images can run at once without any setting.
  Network cables were named after the first 12 letters of that, which would be the same for two images of the same day. They have a checksum now.
- **guest_file** writes all files that the guest gets, and enables services. Verified: Raspberry Pi OS trixie gets exactly the same 104 files and the same flags of systemd-nspawn as before.
- **SUCCESS: the next start cleans up after a vdesktop that was killed** (`kill -9`, out of memory). Everything that needs undoing is written to $XDG_RUNTIME_DIR/vdesktop-NAME.state.
  vdesktop keeps this file open, and its background jobs inherit that. So if the owner has it closed, vdesktop is dead, and whoever still has it open is a leftover helper. No process number can be mistaken for another program.
  - If the guest itself survived, vdesktop refuses to start instead of ending it: it may hold unsaved work.
  - Tested: Lite killed while another guest kept its network, an installation with virtual drive and loop devices, an X11 guest with Xephyr, an emulated guest with its own namespaces. No mounts, rules, drives or helpers stayed. Of two starts at the same moment, one wins.
  - After a power cut there is no state file. Then only the folder of a guest with DISCARD_ON_EXIT=yes stays in /var/tmp.
- `burn` failed for systems without other partitions, like folders. Fixed.
- `burn` skipped changed files that had the same size and date as the old ones, and then deleted the change list. It compares the contents now. Tested with a folder and an image with a FAT and an ext4 partition.
- **The window title shows how the desktop is displayed**: NAME (X11), (Wayland), (Wayland, fake screen) or (Wayland, fake screen, fake GPU). fake-screen.c tells window-relay its mode in its app_id, `vdesktop:MODE`. The host still only sees the app_id `vdesktop`.
  Tested with buster, trixie (also after a logout), Cutefish, and openSUSE with ENABLE_GPU=no. GNOME before 49 on an X11 host runs inside Xephyr: (Wayland in Xephyr), tested with Tails.

### Every guest is in a window of vdesktop, 2026-12-31

Botspot wants one wrapper around all windows, to add a menu later (shut down, settings, resource usage).

- **window-frame** is window-relay for X servers. It replaces output-watch, lockscreen-follow, wlr-randr, and the search for the Xephyr window by its title. Now every guest is in a window of vdesktop:
  | guest | Wayland host | X11 host |
  | --- | --- | --- |
  | Wayland desktop | window-relay | window-frame, connection passed through |
  | X11 desktop | window-frame, Xephyr -parent | window-frame, Xephyr -parent |
- Wayland desktops on X11 hosts talk to the X server through window-frame, which only changes the parent in CreateWindow. So there is no need to find their window or to fight with the window manager. Pictures are file descriptors, so it uses almost no CPU.
- **REJECTED**: Xwayland instead of Xephyr, to have only window-relay. Version 22.1 of bookworm cannot change the size of its window, and the T7600 has none.
- Bugs found by testing: requests of 4 bytes were held back (every program hung), and keys went to the desktop below the lock screen. After changing window-frame, type something while the screen is locked and check that the desktop did not get it.
- The title change of 2026-12-30 broke window-relay for guests that open a second window. Fixed, tested with a GTK program with two windows.
- Tested: buster on sway (typing, resizing, lock screen, closing), rpd.iso on the NVIDIA card on an X11 host (Xwayland without a window manager: typing, resizing, logout, closing), Tails and rpd.iso without GPU on Xvfb (picture only). Not tested: the real Xfce desktop of the T7600.

### fake-screen.c on X11 hosts, 2026-12-31

Until now it needed a Wayland host. On X11, GNOME before 49 ran nested in Xephyr, newer GNOME got the developer mode that has its own title bar and looks for a Wayland socket that did not exist, and Cutefish had no window at all.

- fake-screen.c did not change, except that it connects to host-x11.sock if there is no wayland.sock. window-frame answers the few Wayland messages that it uses (class Screen). The first byte tells who is calling: programs for X11 begin with "l" or "B".
- Pictures: memory of the GPU goes to the X server with DRI3, and without a GPU all pictures are in one shared memory (MIT-SHM). Both are copied by the X server, not by Python.
- **REJECTED**: speaking X11 in fake-screen.c. That would be a second implementation of windows, input and pictures inside of the guest.
- **Bug of the fake GPU, also on Wayland hosts**: GNOME ignored a new window size. /dev/null pretends to be the graphics card, but its subsystem is "mem", and GNOME 51 only listens to "drm". Fixed with g_udev_device_get_subsystem.
- `machinectl poweroff` does not stop emulated guests (known, see power_off). dev/stop-test and window closing are fine, but test tools must not use it.
- Tested on X11: Cutefish on the Pi 5 with GPU (mouse, wheel, typing, resizing, session end), Tails on the NVIDIA card (login screen, desktop, resizing, closing), openSUSE with GNOME 51 in qemu without GPU (mouse, typing, resizing, closing). On Wayland: openSUSE with and without GPU (resizing).
- Not tested: the real Xfce desktop of the T7600, games or videos, X servers without DRI3 1.2 but with a GPU.

### Tails on x86 had no network, 2026-12-31

Found by Botspot on the T7600: no network, no Tor Connection. On the Pi 5 it worked, because Tails is emulated there and those guests own their network. Native guests did not get the same. Five problems, and only the last two were visible after fixing the first ones:

- /proc/sys/net was read-only, so Tails could not make its network namespaces. The network belongs to the guest, so vdesktop-network.service makes it writable, like systemd-nspawn --private-network does.
- `udevadm trigger` failed, so the script of Tails stopped before it started NetworkManager. Native guests have no udev, so guest/udevadm does nothing there, like the real one in a chroot. It is in /usr/local/bin: a file mounted over /usr/bin/udevadm would break updates of udev.
  **REJECTED**: a real udev in native guests. Without a user namespace it gets the events of all hardware of the host.
- **AppArmor of the host**: Tor of the guest got the system_tor profile of the T7600, which does not allow it to save its settings, and Tor Connection stopped at 93 %. The kernel has one list of profiles for everybody. Guests are now told that AppArmor is off. Profiles that the host attaches to a path, without being asked, still apply.
- **flatpak and bwrap did not start in native guests**: "Can't mount proc on /proc". vdesktop-proc.service mounts a complete one where only root can enter.
- vdesktop-writable.service failed once (umount: /etc/systemd is busy). It uses umount -l now.
- "Error while checking for upgrades" was not the network: Tails reads the version from /lib/live/mount/rootfs/filesystem.squashfs, where live-boot mounts the system. vdesktop now provides that folder, and /run/live/rootfs for newer versions.
  **FAILED**: providing /lib/live/mount/medium too. Tails looks for the drive of it, does not find it in the guest, and shuts down because the USB stick was pulled out.
- Not fixed, harmless: sometimes Tails says that it cannot set the clock (that is the clock of the host).
- Lesson: test images on the computer they are made for too. An emulated guest is set up in another way.

### RustDesk on the host disconnects when a guest starts its desktop, 2026-12-31

- RustDesk before 1.5.0 looks for any process with the name Xwayland, and reads XAUTHORITY from the newest one of the logged in user. The first user of most guests has the same number (1000), so it takes the Xwayland of the guest for the screen of the host, and restarts its server. The times in its log match the starts of Tails exactly.
- On X11 hosts RustDesk 1.5.0 and newer do not do this. (read in its source code, not tried) On Wayland hosts they still take the newest Xwayland of the same user.
- Not worked around in vdesktop: only other user numbers for the guest would hide its programs from such searches.

### Raspberry Pi OS for PC had no window on the real desktop of the T7600, 2026-12-31

- labwc was running, but its window never got a picture, so window-frame never showed the window, and there was no message. The X server of the NVIDIA driver has the DRI3 extension but refuses DRI3Open, and it has no shared pixmaps. wlroots needs one of them.
  Earlier tests missed it: they ran with ENABLE_GPU=no, or on Xwayland, where DRI3Open works. Xvfb with the GPU turned on has the same problem.
- **FAILED**: labwc in Xephyr, also with WLR_RENDERER=pixman. The wlroots of raspberry pi os lacks a picture format there. **FAILED**: labwc on fake-screen.c. It wants a complete drm device.
- **FIX**: window-frame tries DRI3Open (opens_gpu). If it fails, lightdm starts the X11 session of the image, as it does without a GPU. Programs then draw with the CPU.
  Not solved: images that only have a wlroots desktop, on such a host.
- The console logged in as root on openSUSE, because the image has no user. On real hardware it asks for a login: root has a password there (linux). Now root is only logged in automatically if neither root nor the first user has a password.
- Tested: rpd.iso on Xvfb with GPU, detection on the real X server of the T7600 (without a window) and on Xwayland of the Pi 5, console of openSUSE. NOT tested: rpd.iso in a window on the real desktop of the T7600.

### Lost keypresses in the console, and the login of live discs, 2026-12-31

- **Most letters typed in the console were lost** on the T7600 ("user" arrived as "se"). The sudo of clipboardsync still had the terminal as stdin, and took part of the keys. **FIX**: `clipboard_watch </dev/null`.
  Measured with rpd.iso on a real pty: 23 of 24 words wrong with the clipboard, 0 without it, 0 of 24 with the fix (openSUSE: 0 of 10).
  Misleading: small scripts with a sudo in the background did not lose anything. Also check that the guest really runs: with a wrong image path, the terminal echoed all keys itself, which looked like success.
- **rpd.iso asked for a login in the console**, but on real hardware it logs in by itself. live-config sets that up with a systemd generator, which wants boot=live in /proc/cmdline. guest/console-login runs it with the options of the boot menu. (user: user, password: live)
- A guest whose systemd-nspawn was killed left /run/systemd/nspawn/unix-export/NAME mounted, and the next start with that name was refused. cleanup removes it. Tested by closing the terminal of a running guest twice.
- openSUSE in qemu on the T7600: the window opens after about 41 s, stays black until about 86 s, and the pointer lags until about 103 s. It follows the mouse without a click. (tested on Xvfb, not with a window manager)

### Emulated ARM images on the T7600: Chromium, and unreadable text in the terminal, 2026-12-31

- **Wrong fonts in armhf guests** (thin FreeMono instead of Liberation Mono, for sans too): fontconfig saw /etc/fonts/conf.d as empty. ext4 numbers the files in a folder with 64 bits, and readdir of older 32-bit programs gives up on such numbers. A 32-bit kernel interface would get smaller ones, but qemu uses the 64-bit one.
  This is not only about fonts: every older 32-bit program that lists a folder has it.
  - **FIX**: overlayfs numbers the files itself if a folder is in more than one layer. For 32-bit guests in qemu, the lowest layer has all folders of the image, empty (/run/vdesktop-NAME/folders, about 9000 folders, 3 s). Now the fonts are the same as natively on the Pi 5.
  - Still affected: folders that the guest creates itself. A library in ld.so.preload could solve that, but would need a compiler for armhf on the host.
  - Tested: new, deleted and renamed files and folders are still there after a second start.
- **Chromium did not start in buster**: "No usable sandbox", and "GPU process isn't usable" with --no-sandbox. The flags for emulators were only added to /etc/chromium.d, older images have /etc/chromium-browser/customizations.
- **Chromium could not be installed or updated in emulated guests**: /etc/chromium.d was mounted read-only as a whole, so dpkg failed. Now only the file zz-vdesktop is mounted. Lesson: never mount over a folder that belongs to a package.
- Trixie images have no browser, the wizard installs it.
- Tested with a website: Chromium 88 (buster armhf), 113 (bullseye armhf), the one of bookworm arm64, and 156 (trixie arm64, installed with apt in the guest).

### Systems without systemd, 2026-12-31

- systemd-nspawn starts any init. What the unit files in /run/systemd/system do for systemd guests, `guest/start-plain` does for all others before it starts /sbin/init: it covers single programs with bind mounts, so nothing in the guest is changed.
  - getty: the terminal of vdesktop is the first virtual terminal. busybox has all programs in one file, so there /etc/inittab is covered instead. The sysvinit of 2013 has a login without getty: /dev/tty1 is a link to the console, and raspi-config can change the inittab.
  - Xorg, X and lightdm get the window of vdesktop. Compositors that are started by a script (labwc of Batocera) too, see `guest/compositor`.
  - udev: replaced with a program that does nothing. It has to go to the background with `-d`, or else the start scripts of Recalbox wait forever.
  - fstab without drives, because the others would ask for the root password.
  - rpc.nfsd: **a guest that starts the file server of the kernel cannot be stopped for minutes** (rpcbind hangs in svc_unregister in the kernel, Batocera). It is replaced with nothing.
- Tested: Void (runit), Devuan and Raspbian Wheezy (sysvinit), Alpine and Artix (OpenRC), Batocera and Recalbox (busybox scripts).
- Disc images with more than one part: Artix and Manjaro (rootfs, desktopfs, mhwdfs, livefs), Ubuntu (NOT tested), Batocera (all emulators are in `rufomaculata`; without it the menu works, and only the games do not start). See `squashfs_layers`.
- NixOS is not supported: there is no /sbin/init, no /bin/bash and no /usr/lib. The disc only has the store, and the boot menu says which init it is.

### Kodi and game consoles: programs that open the monitor by themselves, 2026-12-31

- They have no login manager and no desktop, they open /dev/dri/card0 and /dev/input/event0. fake-screen.c does this too now (VDESKTOP_NO_SEAT), for systems without a login manager that have libgbm.
- systemd passes the two variables to all services (no-seat.conf). The others inherit them from init. login removes them, so `guest/console-login` puts them in /etc/environment.
- **What real monitors answer, but the render device does not**. Each of these stopped one program:
  - SDL 2.30 gives up if DRM_CAP_ASYNC_PAGE_FLIP is an error. It has to be "no". (Recalbox)
  - wlroots: drmIsKMS, drmModeCreateLease (for its own number of the same device), more libinput settings. A missing libinput function crashes, because the real library gets our device. (Batocera)
    With this, labwc runs on fake-screen.c. The failed attempt from the X11 tests above could work now, but that was not tried.
  - Batocera starts no game if the monitor has no refresh rate. Compositors in a window have none, so there labwc uses fake-screen.c.
  - Batocera starts no game without /dev/uinput. The real one would type on the host. The guest has a link to /dev/null, and fake-screen.c says yes to everything.
  - The game launcher of Batocera waits until udev has news about a gamepad. fake-screen.c says "nothing" once.
- **A program closes the monitor and opens it again** when a game starts and ends: that has to be a new window (reopen_window).
- **BUG, crash of GTK programs**: fake-screen.c replaces some functions of gio, and looked for the original in libgbm if gio was loaded late by a plugin. RetroArch crashed in Batocera (libdecor loads GTK, which loads gvfs), but not when it was started by hand.
- The terminal has to be /dev/tty1 for many of them, but logind refuses a session with a virtual terminal. fake-screen.c renames it when the shell starts, after the login.
- `startx` in the terminal opens the window (`guest/startx`). DietPi starts its desktop like that.
- LibreELEC and Lakka expect the boot partition in /flash, and put overlays on /storage, which fails on top of the overlay of vdesktop. So /storage is a bind mount of the folder in the change list. The same for the games of Batocera (/userdata) and Recalbox (/recalbox/share): both would use a RAM disk, their own setting "sharedevice=NETWORK" removes it.
- RetroPie: Mesa of buster does not know the V3D 7 of the Pi 5, it would draw nothing. fake-screen.c tries the driver first, and draws with the CPU if it fails.
- Keys on the invisible screen have to be held for a moment, games ask for them once per picture. hidden-screen cannot do that.

### Second big test on the T7600, 2026-12-31

- 21 images, three at a time, every one with: first picture, failed services, name lookup, HTTP, sessions, crashes, clean shutdown, and what is left on the host. Found:
  - **Tails without GPU was black**: the environment variables of the NVIDIA driver stayed when vdesktop turned the GPU off for the X server.
  - **CachyOS black on Wayland**: kwin_wayland has cap_sys_nice, and linux ignores LD_LIBRARY_PATH for such programs, so the driver files of the host were not found. vdesktop starts a copy without the capability. This affects every new KDE on NVIDIA.
  - **KDE 7 image without a desktop on X11 hosts**: the X11 session of KDE has another name (plasmax11) than the Wayland one (plasma), so the first file was taken, and that one starts a program named "default".
  - Two guests that start at the same time took the same nbd drive (found on the Pi).
  - KDE of CachyOS stays black on X servers without DRI3. vdesktop shows a warning.
- NetworkManager ends with an assertion in armhf guests in qemu. The network works anyway.
- `machinectl poweroff` does not reach guests in qemu: it uses a realtime signal, and qemu has other numbers for them. Use `systemctl poweroff` in the guest.

### Processors without ARMv8.2, 2026-12-31

- Amazon Linux 2023 for arm64 needs ARMv8.2 with LSE. It runs natively on the Pi 5, and on the Pi 4 with qemu, which vdesktop chooses by itself. There, bash of the host loaded libnss_sss of the guest and crashed, because systemd-nspawn starts the shell in $SHELL. Now SHELL is /bin/sh.
- There is no CachyOS for ARM, only a proposal. The one for PCs works.

### Containers in the guest, and Home Assistant OS, 2026-12-31

- **Docker did not work in any guest before**. Four reasons, each hidden behind the one before:
  - keyctl: systemd-nspawn says EPERM, but runc only continues with ENOSYS. A second filter with ENOSYS does not help while the one of systemd-nspawn also refuses: with the same kind of answer, the filter that was installed last wins. So systemd-nspawn allows it, and syscall-helper refuses it. The keyrings of the host stay out of reach.
  - bpf: on cgroup v2, the device rules of a container are a bpf program. syscall-helper only lets those through. Older versions of runc also load a network filter and attach it to nothing, to test the kernel. Without that test they say "requires >= v4.10".
    Not for systemd of the guest: it works without, and its rules could block the devices of vdesktop. NOT a protection against an evil guest: a program can change the request after the check.
  - Storage: overlayfs on top of the overlay of vdesktop fails, and docker silently takes vfs, which copies everything. /var/lib/docker, containerd and containers are bind mounts of the folders in the change list. burn copies them exactly, because docker uses the same whiteouts and attributes as the change list.
  - Tested: hello-world and nginx in Trixie, page opened on the host. podman in Fedora IoT.
- **Home Assistant OS 19 works**: supervisor, 5 containers, downloads its core, onboarding page on 127.0.0.1:8123, poweroff in 15 s. It needed, besides docker:
  - Its partitions are in .mount units, not in fstab (mount_units).
  - rauc (updates) only starts if /dev/disk/by-partlabel has every partition, and rauc.slot is in /proc/cmdline. The first are empty files, the second is cmdline.txt of the image. Without rauc, the supervisor does not start.
  - Its NetworkManager.conf ignores all veth cards. The rule gets an exception for eth0.
- A test tool that enters the guest with nsenter is not in its cgroups: podman then fails with "Failed to add PIDs to scope's control group". Use `systemd-run --pipe --wait` in the guest.

### Systems with ostree, Chimera Linux, 2026-12-31

- **Fedora IoT works**: the root is a folder in ostree/deploy. /var is next to it, and is copied into a new change list. **FAILED**: both as layers of one overlay ("Too many levels of symbolic links": the kernel refuses layers that contain each other). NOT tested: Silverblue, Kinoite, Endless OS.
- **Chimera Linux** (dinit, musl): the base system starts without changes. No desktop: the initramfs of the disc turns that on, and fake-screen.so is made for glibc. The arm64 disc cannot be opened by the kernel of Raspberry Pi OS: EROFS is built without LZMA there.

### More bugs from this night, 2026-12-31

- **The sudo of port-forward took keys from the terminal**, like the one of clipboardsync before. Fedora IoT became unusable after typing during the boot. All background jobs have stdin from /dev/null now.
- Two guests that start in the same second took the same nbd drive: one showed a black window, the other one ended. There is a lock now.
- Ubuntu starts sysinit.target twice, and the mounts of vdesktop failed the second time. Its units have RemainAfterExit=yes now.
- Ubuntu in qemu needs more than 90 s to shut down: snapd does not react, and systemd of the guest waits that long.

### Old Raspbian, Lite, mutter, pi-topOS, 2026-12-31

- **Bullseye uses mutter instead of openbox on computers with 2 GB or more**, and that was never tested, because startlxde-pi asks vcgencmd for the memory and got no answer. guest/bin/vcgencmd answers now. With it, three things failed:
  - mutter was black: Mesa shares its memory (MIT-SHM) with an X server that is outside of the container. The extension is off if the guest has mutter.
  - Xsession of the guest resets PATH, and the one of Stretch refuses a command with arguments. session-wrapper writes the whole command into a script with a one-word name.
  - The session name "default" has to become x-session-manager. **FAILED**: starting "default" itself, it returned to the login screen forever.
  - Tested: menu, typing, resizing, logout, login again.
- **The setup dialog of Raspberry Pi OS Lite Bullseye failed if vdesktop was started from foot**: "Unknown terminal". The guest is older than the terminal. If the guest has no terminfo for $TERM, it gets xterm-256color.
- "object '/usr/lib/arm-linux-gnueabihf/libarmmem' cannot be preloaded" in emulated guests: an empty /etc/ld.so.preload is on top while the emulator starts, and is unmounted before the init of the guest.
- "Found no Linux system" while a USB drive of the host kept resetting: lsblk without root asks udev, which was busy. It is sudo lsblk now.
- Raspbian Wheezy: the image of 2013 (lxpanel 0.5.10) has no volume button. The one of 2015 (0.7.1+rpi2) has one, and its panel crashes in volumealsa.so without a sound card. Also a PolicyKit dialog, because ConsoleKit wants virtual consoles. NOT fixed.
- Work without changes: Raspbian Jessie, Stretch, Lite of Jessie to Trixie, pi-topOS (its services for the pi-top hardware fail).
- postmarketOS: Phosh maximizes every window, and its home screen is the app grid. For a picture like the others: `gsettings set sm.puri.phoc auto-maximize false`. The setting of the same name in org.gnome.mutter does nothing.
- Test images on a network share boot very slowly: ldconfig at the first boot reads every library. Copy them first.
- **Shutting down sometimes took 90 seconds** (3 of 27 times, Raspberry Pi OS for PCs): mpris-proxy, a helper for bluetooth headphones, hangs in a futex when it should stop. It is masked now, like bluetooth itself.
  After that: 83 of 84 shutdowns took 2 to 9 seconds. One was still running after 15 seconds, reason NOT known: its record was deleted too early.
- Pictures of Kodi, RetroPie and Lakka show their home screens now. RetroPie only shows consoles that have a game, so it got three free ones from Batocera.
- **The title bars in the pictures were wrong**: all said "vdesktop". Now each has the title that the window really gets, see `dev/screenshot-titles`. Text systems were photographed again in LXTerminal, because their window is just a terminal and vdesktop does not rename it.
  LXTerminal shows what the shell of the guest asks for ("pi@raspberrypi: ~"). Raspbian Jessie does not ask, so it stays "LXTerminal".
- **Fedora KDE works on sway 1.7 now** (idea of Botspot). KWin 6.8 wants wl_compositor 5, xdg_wm_base 3 and wp_single_pixel_buffer_manager_v1, and sway of Debian bookworm has 4, 2 and none. window-relay offers them anyway:
  it tells the host about `offset` the old way, in `attach`, ignores requests that move an open menu, and makes pictures of one color itself. Tested: wizard, resizing, login, terminal.
  Trixie, COSMIC and Ubuntu on sway and Fedora KDE on labwc still work. Newer versions of sway were not tested.

### Other projects with the first boot problem, 2026-12-31

- ethanjli/pinspawn-action (`boot: true`) and chapmanjacobd/nspawn-loop (`--boot`) boot images with systemd-nspawn, so services that are on by default are enabled for good, as in "Services that were enabled by accident".
  Reports for Botspot to post: `scratchpad/reports/`. sdm, arm-runner-action, CustomPiOS and pimod do not boot the image.
- **How it was proven**: systemd-nspawn inside of a vdesktop guest (Trixie Lite in install mode, with a copy of the image as its drive), so that the scripts of others cannot reach the host. They ran unchanged, except that `losetup` was
  replaced by a script that prints the name of the drive: partitions of loop devices have the same major number as the real NVMe partitions, so guests may not use them.
- **RESULT**: Trixie desktop: fio listens on 0.0.0.0:8765 as root, ssh, rsync, RealVNC and wayvnc are enabled. Lite: ssh, rsync, systemd-networkd. pinspawn also leaves the machine-id and SSH host keys in the image.
  With an empty /etc/machine-id instead of `uninitialized`, none of this happens. (Lite, pinspawn)
  Reported by Botspot: https://github.com/chapmanjacobd/nspawn-loop/issues/4 and https://github.com/ethanjli/pinspawn-action/issues/9
- **MISTAKE**: programs started with dev/guest-run stay in a cgroup of the host, and systemd in the guest cannot move them. Nested systemd-nspawn then waits 25 s each time. Use `dev/guest-run systemd-run --wait --pipe --collect COMMAND`.
- **drive_links did all its work twice per second** (install mode): 20 to 30 new processes per second, 6% of one core. Now only if the data of udev changed.

### Netboot, 2026-12-31

`vdesktop https://...` is a feature now (`netboot`, made from the prototype in "Booting from the internet").

- **How it is stored**: `VDESKTOP_NETBOOT_FOLDER/<checksum of the link>/` has the image with holes, `.map` (one byte per block, 1 = downloaded) and `.netboot` (where it is from). When everything is there, `.map` is
  removed and it is a normal image. The rest of vdesktop only sees a file name, so change lists and all commands work.
- **.xz with blocks of more than 32 MB** (Raspberry Pi OS) is downloaded completely before it boots: see the measurements above.
- **.gz and .zip cannot be read from the middle** (question of Botspot): deflate always refers to the 32 KB before, and nothing says where in the image a compressed byte belongs. An index can only be made by reading
  everything once. Booting while the download runs does not help either: looking for partitions reads the end of the drive. Only a .zip that stores its image without compression gets random reads.
- **BUG, fixed**: qemu hangs at the end of an nbd drive whose size is not a multiple of 512. The size is rounded up now.
- **casper-md5check** (installation discs of Ubuntu and Pop!_OS) reads the whole disc at every boot. It is masked for netboot, or it would download everything.
- **Tested** against a web server of our own: plain, .xz (many blocks, one block, two files in one), .gz (also two in one, and cut off), .bz2, .zst, .zip (deflate, lzma, stored, without an image), redirects, a server
  that cannot send parts, and one that drops 20 % of the connections.
- **Read-only shares**: a share that was mounted by the system and not by the file manager made vdesktop fail, because it wanted to create the change list there. It goes to ~/.local/share/vdesktop now.
- **Real boots** (Pi 5, connection of about 4 MB/s): Pop!_OS .iso showed its wallpaper after 5.5 minutes and 0.87 of 2.9 GB. Kali .img.xz: its login screen, 337 of 920 blocks read up to the terminal login. Raspberry Pi OS
  Lite: interrupted, continued, and identical to the original afterwards (sha256). Keeping changes, `list` and `burn` work with the link. `install` with a link was not tried.
- **--password-store=basic** was given to Chromium in emulated guests, so it saved passwords without real encryption. Removed (Botspot): it asks for the keyring there too now, like in all other guests.
- **VDESKTOP_CHANGES_FOLDER** (idea of Botspot): all change lists in one folder. Images with the same name in different folders would get each other's change list there, and break. So `<name>.changes/.image` says which image
  it belongs to, and vdesktop stops if that is another one that still exists. This also protects the old case, images on read-only shares.

### The icon in the taskbar, 2026-12-31

- **How the panel of Raspberry Pi OS finds it**: Bookworm (wf-panel-pi 0.102) looks for `<app_id>.desktop`, then for a .desktop file with a **similar** name, and only then for an icon with the name of the app_id.
  Trixie (1.43) does not try the last one. It only compares what is after the last dot, so `org.telegram.desktop.desktop` and `app.organicmaps.desktop.desktop` (Flatpak) match `vdesktop`, and it got their icon.
- **SUCCESS**: `install_icon` copies icon.svg and writes a hidden vdesktop.desktop, because an exact match wins. It has no Exec: Gio ignores the whole file if the program is not there. Tested with both panels, without
  restarting them. The app_id stays `vdesktop`.
- **Cache**: running programs notice new icons by the date of the hicolor folder. icon-theme.cache is only updated if it exists. A new one would hide icons that other programs add later without updating it.
- labwc of Raspberry Pi OS is built without libsfdo, so its title bars have no icons at all.
- wf-panel-pi needs about 20 seconds with an empty home folder on a test screen, because it waits for the keyring.

### The window of vdesktop, 2026-12-31

- `vdesktop` without arguments opens it (from a terminal without a desktop, it prints the help). Made with yad-py: the list on the left, everything else in one pane on the right. It is part of the main script, and only calls
  commands that also exist without it. New ones for that: `files`, `rename`, `save`, `delete` (links only).
- **From Pi Power Tools**: recently used images, downloading, booting drives, looking at files, settings, updates. **Left out**: flashing (Raspberry Pi Imager does that), gparted, repairing and shrinking partitions, SD card to image.
  Free space is not needed: the guest uses that of the host, and `save` and `burn` make the image bigger.
- **User data is outside of the folder of vdesktop**: `~/.config/vdesktop/{settings.env,recent}`. The only thing in the folder that users changed was settings.env. It has the defaults now, and the window only stores what is different.
- The list of systems is the one of Raspberry Pi Imager, filtered by the model of this Raspberry Pi.
- Every button starts a new shell, which has the functions but not the settings: functions that need them call `load_settings`. Settings from the terminal win because they are exported.
- **Folder fields**: DIR replaces an empty or missing folder with the current one. The window of CDIR cannot choose an existing folder. MDIR does both.
- **Icons**: full paths to .png files. With only the name `vdesktop`, yad took the script of that name in the current folder for the icon. Colors are those of picad, with its gray for lines, because white ones are invisible on light themes.
- Tests: `dev/start-test` uses its own config and menu folder. The window was tested with an empty home folder on a hidden screen, also with a `sudo` that needs a password.
- **Hidden from the download list**, checked with `vdesktop LINK files` (Found no Linux system): Alpine for Raspberry Pi and piCorePlayer (the system is in an initramfs), Ubuntu Core (several snaps), OSMC, info-beamer and the installer for
  Home Assistant Yellow (they download it). Android and RISC OS have their own kernel. OpenCCU does have a system. The others in the list were not all tried. `dev/make-system-icons` gets the icons.
- `vdesktop LINK files` is a quick way to find out if an image has a chance, without a desktop.
- A double click in the list shows the image again. Without an action, yad would close the window.
- `vdesktop IMAGE check` mounts read-only and says if there is a Linux system. It needs about a second. The window does this in the background for images without change lists, and replaces the buttons with a warning if there is none.
  It remembers the answer until the window closes. Links are not checked (that would need the network), and neither is anything while sudo needs a password.
- **Folders with images** can be added to the window too (Botspot expected that from "Choose a folder"). They are in `~/.config/vdesktop/folders`, one per line, and searched two levels deep. A folder with `sbin/init` is a system instead.
- **Removed from the list**: `~/.config/vdesktop/hidden`, one per line. Files by path, drives by model, serial number, size and PTUUID, because `/dev/sda` can be another drive later. `remember_image` takes them out again.
- **Image folders** are the setting `VDESKTOP_IMAGE_FOLDERS` now, one per line (`\n` in the file), instead of `~/.config/vdesktop/folders` and a row in the list. Adding a folder with images appends to it.
- No grey in the icons: it is hard to see on dark themes. Blue for normal buttons, red for remove, trash and cancel.
- **Installation discs** are recognized by their iso9660 filesystem (`is_disc`: blkid for files, lsblk for drives), not by name. Links and images that are only partly downloaded still go by `.iso`. The small icons in the list do too, because reading every image on a network share would be slow.
- **No title bar on labwc with the fake screen** (Cutefish, GNOME): fake-screen.c did not use zxdg_decoration_manager_v1, so labwc thought that the window draws its own. Fixed, tested with `TEST_COMPOSITOR=labwc`. sway shows its own borders, so tests there never noticed.
- **Boot as installer** is a checkbox for every image, ticked if `is_disc`. Boot then asks for the drive file: it suggests a free name, refuses the image itself, and asks before it uses an existing file.
- The choices for an image are remembered when it is booted from the window: `~/.config/vdesktop/options` (start, forget, installer, image; separated by tabs), and the change list in `recent`. They win over the settings and over `is_disc`.
- The page of a link says how much has to be downloaded first: `netboot probe`, which uses the same code (`look`) as `netboot prepare`. The answer is kept until the window closes, a failure for 30 seconds.

### newer-arm.c for the Raspberry Pi 4, 2026-12-31

- The Pi 4 is ARMv8.0 without the encryption instructions. Before this, only what a Pi 5 lacks was covered, so Mac applications still crashed on a Pi 4. Added: atomics (cas, casp, ldadd and so on, swp, ldapr, ldlar, stllr), sqrdmlah/sqrdmlsh, dot product, half-precision numbers, aes, sha1, sha2, pmull, dc cvap.
- **Test**: `dev/test-newer-arm.c`, 60 kinds of instructions with 3000 random inputs each. No wrong result compared with `qemu-aarch64 -cpu max`, with a real Pi 5 (for what it has), and on a Pi 4 through real traps. qemu also knows fmlal (FEAT_FHM), which is not covered. The exception flags of half-precision numbers are not set.
- Atomics between threads: two threads with traps and two with ldaxr/stlxr added 800000 times to the same number, nothing was lost. 3.6 microseconds each on the Pi 4.
- Linux kills a program that blocks SIGILL and then needs it, so the library does not let programs block it. It is also loaded first (`-z initfirst`), because constructors of other libraries may use atomics.
- **SUCCESS**: on a Pi 4 (Debian 13), Cutefish starts, and its Mac applications CotEditor (typed a text) and NetNewsWire (loaded its news) run. Without the library: "Illegal instruction".
- **Cannot help Windows 11 in bvm**: that runs in KVM, where the guest uses the processor directly. Its kernel does not know this library.

### Screen size and "maximized", 2026-12-31

- VDESKTOP_SCREEN_SIZE can be `maximized`. window-relay and window-frame ask the host for it, so it works for all kinds of guests. GNOME in Xephyr (--nested) cannot resize itself, so window-frame writes the size to /run/vdesktop/screen-size.
- **FAILED FIRST**: asking before the window has a picture. labwc then shows it as maximized, but with the size of the first picture. Now window-relay asks after the first picture, and window-frame half a second after the window appears.
- **Old bug found**: guests based on wlroots always started with 1280x720 on labwc, whatever the setting said, because labwc repeats the size of the first picture. window-relay replaces that in the first second.

### patch-libc: whole distributions for newer arm64 processors, 2026-12-31

- **Amazon Linux 2023 boots natively on a Raspberry Pi 4** (ARMv8.0), in 26 seconds to the login. With qemu it took about 2 minutes. bash, Python with 16 threads, curl, openssl, dnf and g++ work, and programs that it compiles with `-march=armv8.2-a+crypto` too. The same two services fail as on a Pi 5 (auditd, cloud-init).
- It refused to start because of a check in `_dl_sysdep_start` of ld-linux-aarch64.so.1, which looks at AT_HWCAP. uname has nothing to do with it, and the kernel gives AT_HWCAP directly to the program, so it cannot be changed from outside. patch-libc removes the jump to the message.
- Trapping is not enough for the C library: it uses atomics before newer-arm.so is loaded, and while all signals are blocked (pthread_create), where SIGILL always kills. So they become ldaxr/stlxr loops in a new part of the file. Its place in the header is that of a PT_NOTE.
- Changing the entry point of ld.so breaks running it as a command, like ldd does: it compares AT_ENTRY with its own _start.
- dnf was slow, because OpenSSL counts references with atomics: 4 µs each when trapped. So OpenSSL, GLib and libstdc++ are replaced too. What is left is C++ code in libdnf and its Python module. Installing g++ took 150 s, with the downloads.
- AES-128-GCM of openssl: 70 MB/s on the Pi 4, 2658 MB/s on a Pi 5. openssl looks at AT_HWCAP by itself and uses its code without AES instructions.
- Only used if the programs of the guest fail without it. `dev/test-patch-libc` compares all atomics with the real ones: 124,800 results, no difference.
- If you kill the terminal of vdesktop while it cleans up, things are left behind. The next start with the same name removes them.

### Updates, 2026-12-31

- vdesktop updates like bvm now: at every start, with `git restore .` and a restart of the script, instead of only if nothing was edited. The `version` file is gone. vdesktop 1 compared with it: it says "Failed to check for updates!" now and continues.

### sudo with a password, 2027-01-01

- **Problem**: sudo forgets the password after 15 minutes (5 on some distros), and remembers it per terminal. After that, closing the window did not shut down the guest: a password prompt appeared in the middle of its console. Closing the terminal left the guest, its mounts and its network behind, even within the 15 minutes, because the terminal that sudo remembers is gone. Then cleanup deleted the state file, so the next start could not clean up either.
- **Not good enough**: renewing it every minute with `sudo -n true`. That does not help if the terminal is closed or the computer was suspended. pkexec asks again for nearly every command, and there are over 100.
- **First fix, rejected**: a root shell that reads commands from a pipe. Botspot noticed that it is a backdoor: every program of the same user can open that pipe through /proc/PID/fd and run anything as root.
- **Fix**: `helper_start` starts a root process while sudo still knows the password. It gets its code and all paths at the start, and then only understands power_off, x_bind, answered, stop_guest and undo, with checked arguments. It is in its own session, and ends when nobody has the pipe open anymore. clipboard_watch and drive_links run as root from the start (`root_job`), so they need no pipe. Before the guest starts, cleanup uses sudo directly.
- **Attack test**: another program of the same user wrote 8 kinds of commands to all pipes of vdesktop. None of them ran. It could only shut down the guest.
- The state file is only deleted if cleanup worked.
- **Tested** on a Pi 5 that needs a password, with `sudo -k` in the terminal of vdesktop instead of waiting: closing the window, closing the terminal, clipboard and reboot of a guest. On the T7600 with passwordless sudo: no change.
- Test tools on a computer that needs a password: sudo uses the program in SUDO_ASKPASS if there is no terminal and DISPLAY is set.
