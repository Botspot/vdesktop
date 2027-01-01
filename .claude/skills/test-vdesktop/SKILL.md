---
name: test-vdesktop
description: Test vdesktop by itself, without the human user watching - boot an operating system image in systemd-nspawn on an invisible GPU accelerated screen, look at screenshots, click, type, run commands inside, find out why something fails, fix it, repeat. Use after changing vdesktop, guest/, port-forward, window-relay, window-frame or clipboardsync, when adding support for another image, or when asked to test or reproduce a problem with a guest.
---

# The test loop

All tools are in `dev/`, and each explains itself in its first comment lines. Work from the repo folder.

1. **Check the start state**: `machinectl list; ls -d /run/vdesktop-*; df -h .` No old test guest may be left over, and keep 25 GB free.
2. **Pick an image** in `scratchpad/images/`. Get more with `dev/fetch-image scratchpad/images URL.img.xz` (it verifies the checksum).
3. **Boot it**: `VDESKTOP_CHANGES=test dev/start-test IMAGE [gui|cli]`. This starts the invisible screen, returns once the machine is up, and throws away all changes at the end.
4. **Look**: `sleep 12; dev/test-screen shot scratchpad/1.png`, then Read the picture. Always look. A running process does not mean that something is on the screen.
5. **Use it**: `dev/oobe` clicks through the first-run wizard of Raspberry Pi OS. `dev/test-screen click X Y | type TEXT | key enter` for the rest.
6. **Ask the guest**: `dev/guest-run COMMAND` as root, or `GUEST_USER=tester dev/guest-run COMMAND` inside the user's desktop session. Good first questions:
   `systemctl --failed`, `journalctl -b -p warning`, `/var/log/lightdm/lightdm.log`, `~/.xsession-errors`, `ps -eo pid,etimes,user,wchan:20,args`.
7. **Find the cause before changing anything**. Compare timestamps (25 seconds is a D-Bus timeout), `strace -p` from the host, read the guest's scripts.
8. **Follow the guest**: vdesktop should look like the image on real hardware. Never override a setting of the guest unless the window or the container makes it necessary. **Fix it in general**: detect a capability, never the name or version of an operating system. Never write to the original image.
9. **Stop**: `dev/stop-test`, or `dev/stop-test poweroff` to test a clean shutdown. Read its output: it warns if the guest changed the sound settings of the host.
10. **Repeat from 3 with a fresh boot**, then run the regression below. Write what you learned to `dev/RESEARCH_LOG.md` (rules are at its top).

## Regression

Run after every change that could affect other images. Run 2 guests at a time, each with its own machine name and screen. (3 fit in 8 GB, but then clicks get lost and wizards time out)

```bash
dev/test-image bookworm scratchpad/images/... >scratchpad/bookworm.log 2>&1 &
dev/test-image bullseye scratchpad/images/... >scratchpad/bullseye.log 2>&1 &
wait; tail -n 5 scratchpad/{bookworm,bullseye}.log
```

Then join the last screenshots with `montage` and look at them. Cover at least one image with a Wayland desktop and one with X11: they use different code.
Change lists survive between tests: `VDESKTOP_CHANGES=oobe VDESKTOP_DISCARD_ON_EXIT=no dev/start-test IMAGE; dev/oobe; dev/stop-test poweroff` once, and later tests with
`VDESKTOP_CHANGES=oobe` start at the finished desktop, and still from the same state every time.

# Rules

- **Never make noise.** start-test switches sound off, keep it so. To test sound, use `VDESKTOP_ENABLE_SOUND=yes` with a change list where the wizard is already done: the wizard talks.
  Compare `dev/host-sound` before and after. A guest once unmuted the host and switched it to HDMI at 100 %.
- Test `burn` only on a copy of an image.
- Stop only what you started: `dev/stop-test` with the right VDESKTOP_MACHINE_NAME. No `pkill Xephyr` or `pkill sway`.
- The invisible screen is the default. Use the real one only if a problem does not happen on the invisible one.
- A test must be able to fail. If it passes on the first try, make sure that it looked at the right machine: check `machinectl list` and the picture.

- **Never fill up this computer's RAM.** A leaking program in a test guest once froze this computer for 30 minutes. start-test limits a guest to 3 GB (`VDESKTOP_MAX_MEMORY`), keep that. Look at `free -m` during a test, and stop the guest below 1.5 GB available.

# Known traps

- memory-guard only looks at programs in the cgroup of the guest. What `dev/guest-run` starts is outside of it. To test with a leak: `dev/guest-run systemd-run ...`.
- Type without clicking first after a logout too: the second login screen once had a mouse but no keyboard, and a click hid nothing. `TEST_RELAY=file` runs another version of window-relay, for example one that prints events.
- Programs that look at the clipboard can take the keyboard away for a moment (wl-paste opens a window if it does not know the data_control of the compositor). Lost keys can come from there.
- "Seat has no VTs but VT number not 0" in the journal: the login manager claimed a virtual terminal, so there is no session and no XDG_RUNTIME_DIR.
- What the guest reads in /sys is about the host. gdm acted on the active terminal of the host that way.
- Log out and in twice, and look at the list of processes after it: what stays behind from a login screen may leak memory.

- Environment variables do not survive from one Bash tool call to the next: repeat VDESKTOP_MACHINE_NAME and VDESKTOP_SCREEN. Without a name, all tools use the machine `test`. vdesktop itself names a guest after its image.
- To test the cleanup after a crash: `kill -KILL` the vdesktop process, end the guest, and start it again.
- The blank screen: the test screen needs the GPU (gles2). With TEST_RENDERER=pixman a guest that uses the GPU stays blank.
- Before the wizard has created a user, the console logs in root, not `pi`. That is on purpose.
- A picture of a desktop is not proof either: open a terminal from its panel, type `echo hi > ~/typed`, and read that file with `dev/guest-run`.
- Test logout too: `dev/guest-run pkill -TERM -x labwc` (X11: `lxsession`), look at the login screen, type the password, and do it all a second time.
- Systems for another processor: `TEST_EMULATE=yes` runs any arm image with qemu, which is how to test the way it would work on a PC. Allow two minutes for the desktop, and never run two of these at once.
- PC systems run with FEX. Test them with `VDESKTOP_EMULATOR=qemu` too. In FEX, `pgrep NAME` misses many programs because they are all named `exe`: use `pgrep -f`.
- A test guest is ended after 40 minutes (`TEST_TIME=15m` changes that), so that it does not keep running if you get interrupted.
- After changing memory-guard: check that it only sees programs of the guest. It ended Claude and the human user's browser once.
- `dev/no-32bit dev/start-test ARMHF.img` acts like a computer that cannot run 32-bit programs, to test the fallback to qemu.
- Never leave a program running in the guest with your own nsenter (like `journalctl -f`): the guest cannot shut down until it is gone. `dev/guest-run` has a timeout.
- gdm and mutter-devkit ignore the first jump of the mouse, and the first key only selects the user. Log in with: enter, wait 2 s, password, enter.
- Wait until `/run/vdesktop-NAME` is gone before the next start. Otherwise you test the old guest, with the old code.
- `dev/start-test` runs a copy: add every new file of vdesktop to its `cp` line.
- `wlrctl toplevel maximize` never restores. Click the maximize button to toggle. Clicking the empty labwc desktop opens a menu that takes the keyboard.
- Test guests of Twister OS boot for the first time every run, and sometimes need 90 s: wait for `light-locker` before testing.
- Test the lock screen of X11 guests too: `light-locker-command -l`, wait 8 s, type the password.
- `pkill -f` inside `dev/guest-run sh -c '...'` kills its own shell, because the pattern is part of that command line.
- PASS is not proof. Always look at the last picture of every image: a wizard once stayed stuck in front of the desktop and the test passed.
- A blank window can mean 'still loading'. Take another picture after 20 seconds, and look at `top` in the guest, before searching for a bug.
- `dev/test-screen` is the hidden-screen skill with a few extra commands. If the human user wants to watch: `dev/test-screen show`, and `hide` afterwards. Keep VDESKTOP_SCREEN unset then, so that you work on the screen of this session.
- `dev/test-screen` plugs in a new mouse for every click. If a click does nothing right after the desktop has changed, try it again before searching for a bug.
- `key esc` crashed sway once. Avoid it.
- `VDESKTOP_DISCARD_ON_EXIT` is `yes` in dev/start-test. Set it to nothing to test what vdesktop chooses by itself.
- `dev/test-screen` and `dev/guest-run` need matching VDESKTOP_SCREEN and VDESKTOP_MACHINE_NAME. With only one of them set you look at the wrong guest.
- Try a new kind of desktop on the invisible screen first, never on the real one: the test screen crashed once while it showed COSMIC.
- `dev/console-test` runs a command in a pretend terminal and presses keys. Use it for text setups like Raspberry Pi OS Lite.
- `TEST_COMPOSITOR=labwc dev/test-screen start` (without SWAYSOCK in the environment) uses labwc like the real desktop. Use it before calling a blank window a bug.
- Screenshots do not show a low frame rate: KDE once passed every test and had 1 frame every 10 seconds. Run something that moves, and count how often window-relay passes on wl_surface.attach (`strace`), also while another window covers it.
- An installation disc: `dev/start-test DISC.iso install scratchpad/inst/NEW.img`. Check that the installer lists only the virtual drive before choosing to erase it.
- An image can restart by itself at its first boot. Count `Welcome to` in the log of start-test before searching for a slow start.
- `resize2fs_once` always fails in a guest. That is harmless.
- The hidden screen ends by itself after 2 hours, also while the human user watches. For long sessions: `HIDDEN_SCREEN_TIME=6h dev/test-screen start 1280x720 --show`. Never change its size while it runs, that ends its mouse and keyboard.
- Stop a guest completely before you remove whatever serves its image.
- `dev/guest-run` stops commands after a few seconds. Long jobs: `dev/guest-run systemd-run --unit=job -p StandardOutput=file:/root/job.log /root/job.sh`.
- Containers in the guest: `systemd-run --pipe --wait docker run ...`. Started directly with `dev/guest-run`, podman fails because it is outside of the cgroups of the guest.
- Test an empty and a normal image after every change: a loop over an empty list once broke all images that did not use the new feature.
- Type into the terminal of a guest while it boots, and see if all letters arrive. Every `sudo` in the background needs `</dev/null`, or it takes part of the keys.
- Games and Kodi ask for keys once per picture, so a key has to be held: `dev/test-screen key right 0.2`.
- Systems without systemd have no `systemctl`: stop them with `poweroff`.
- Look at a picture before it goes into the README: Armbian shows the human user's public IP address in its greeting.
- Pictures for the README: 1280x720, fastfetch in the lower right corner, no other windows. Systems that only have a text console: fastfetch in the whole window, normal text size. Systems that cannot run fastfetch, like Kodi and game consoles: their home screen, not a settings or information page. (RetroPie only shows consoles that have a game.) Text systems run in `lxterminal --no-remote` (without that option the window opens on the real desktop of the human user). Put the title that the window really had into `dev/screenshot-titles` (`dev/test-screen windows` shows it): `image name (mode)` for desktops, the title of the terminal for text systems. Then `dev/frame-screenshot picture.png` adds the title bar of Raspberry Pi OS and saves it in `screenshots/`. The originals are in `scratchpad/screenshots-png`.

## Danger

`dev/guest-run` as root is not held back by the device rules of the guest: `mknod` there reaches the real drives of the host. Never write to device files with it. To test what the guest may do, use `dev/guest-run systemd-run --pipe --wait ...`.

Never start a desktop or compositor directly on the host without an empty config folder. `labwc` without `-C <empty folder>` runs the human user's autostart a second time, on an invisible screen: browser, chat programs, their own scripts. That happened on 2026-12-29.
