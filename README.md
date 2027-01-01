<a href="https://github.com/Botspot/pi-apps"><img src="https://github.com/Botspot/pi-apps/blob/master/icons/badge.png?raw=true" align="right"/></a>

<div align="center">

<img src="icons/spacer.png" width="200" height="1" align="left" alt=""><img src="icons/vector/logo.svg" width="256" alt="">

# Vdesktop 2.0

**Boot any Linux image in a window, at native speed**

<img src="screenshots/demo.gif" width="800" alt="Vdesktop boots Raspberry Pi OS in a window">

</div>

```
vdesktop ~/raspios-trixie-arm64.img
```

That's it. The image boots like it would on a real Raspberry Pi: first-run wizard, login screen, desktop, sound and all. It just happens to be in a window.

- **Fast.** The guest runs directly on your kernel, not in a virtual machine. On a Raspberry Pi, most Wayland desktops can use the GPU, and so can Chromium.
- **Safe to play with.** Your image is never modified while it runs. Changes are collected next to it, and you can keep, copy, discard or burn them into the image.
- **Not just Raspberry Pi OS.** 38 systems in the pictures below: Ubuntu, Fedora, Kali, Manjaro, openSUSE, Kodi, RetroPie, Home Assistant, and every Raspberry Pi OS release since Wheezy.
- **No download needed.** Give it a link instead of a file, and it boots straight from the web.
- **Installers work too.** Boot an `.iso`, install it to a file, and boot that file.
- **Even systems for another processor.** Boot Raspberry Pi OS on a PC, or a PC system on a Raspberry Pi. Slower, but it works.

## Get started
```
git clone https://github.com/Botspot/vdesktop ~/vdesktop
mkdir -p ~/.local/bin && ln -sf ~/vdesktop/vdesktop ~/.local/bin/vdesktop
```
The second line is optional. It lets you type `vdesktop` instead of `~/vdesktop/vdesktop`. If the command is not found, log out and back in: `~/.local/bin` is only noticed at login if it did not exist before. If packages are missing, Vdesktop offers to install them with `apt`.

Or, [install Vdesktop from Pi-Apps.](https://pi-apps.io/install-app/install-vdesktop-on-raspberry-pi/) It does the same thing, but makes it easier to uninstall. Start it from the menu then, or with `vdesktop`.

**Then run `vdesktop`.** This opens a window where you can do everything without typing commands: choose an image or drive, download a system, boot it, manage its change lists, and change the settings. It also adds Vdesktop to the menu, so you only need the terminal once. The window uses [yad-py](https://github.com/Botspot/yad-py), which Vdesktop installs the first time.

The rest of this page explains the commands, which do the same things.

| To boot... | run |
| --- | --- |
| an image (`.img`, `.qcow2`) | `vdesktop ~/raspios-trixie-arm64.img` |
| a USB drive | `vdesktop /dev/sda` |
| a folder | `vdesktop ~/raspbian-stretch/` |
| an image on the web | `vdesktop https://example.com/some-os.iso`, see [Netboot](#netboot) |
| an installation disc | `vdesktop ~/raspios-trixie-amd64.iso` |
| any of these without its desktop, in this terminal | `vdesktop ~/raspios-trixie-arm64.img cli` |

The desktop opens in a window, and the terminal becomes the console of the guest. If the system is set to boot to the command line, it does that, and the window opens once a desktop starts.  
**To skip the desktop**, add `cli`. This only affects that boot and does not change the guest. To make it the default, set `VDESKTOP_BOOT_MODE=cli` in the [settings](#settings). It also works over SSH.  
**To shut down**, use the menu of the guest, run `sudo poweroff` in the terminal, or close the window.

## Gallery
All 38 in a window on a Raspberry Pi 5. Click for the full size.

<!-- screenshots -->
<table>
<tr>
<td align="center"><a href="screenshots/raspbian-wheezy-armhf.webp"><img src="screenshots/raspbian-wheezy-armhf.webp" width="200" alt="Raspbian Wheezy (armhf)"></a><br><sub>Raspbian Wheezy (armhf)</sub></td>
<td align="center"><a href="screenshots/raspbian-jessie-armhf.webp"><img src="screenshots/raspbian-jessie-armhf.webp" width="200" alt="Raspbian Jessie (armhf)"></a><br><sub>Raspbian Jessie (armhf)</sub></td>
<td align="center"><a href="screenshots/raspbian-stretch-armhf.webp"><img src="screenshots/raspbian-stretch-armhf.webp" width="200" alt="Raspbian Stretch (armhf)"></a><br><sub>Raspbian Stretch (armhf)</sub></td>
<td align="center"><a href="screenshots/raspios-buster-armhf.webp"><img src="screenshots/raspios-buster-armhf.webp" width="200" alt="Raspberry Pi OS Buster (armhf)"></a><br><sub>Raspberry Pi OS Buster (armhf)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/raspios-bullseye-armhf.webp"><img src="screenshots/raspios-bullseye-armhf.webp" width="200" alt="Raspberry Pi OS Bullseye (armhf)"></a><br><sub>Raspberry Pi OS Bullseye (armhf)</sub></td>
<td align="center"><a href="screenshots/raspios-bookworm-arm64.webp"><img src="screenshots/raspios-bookworm-arm64.webp" width="200" alt="Raspberry Pi OS Bookworm (arm64)"></a><br><sub>Raspberry Pi OS Bookworm (arm64)</sub></td>
<td align="center"><a href="screenshots/raspios-trixie-armhf.webp"><img src="screenshots/raspios-trixie-armhf.webp" width="200" alt="Raspberry Pi OS Trixie (armhf)"></a><br><sub>Raspberry Pi OS Trixie (armhf)</sub></td>
<td align="center"><a href="screenshots/raspios-trixie-arm64.webp"><img src="screenshots/raspios-trixie-arm64.webp" width="200" alt="Raspberry Pi OS Trixie (arm64)"></a><br><sub>Raspberry Pi OS Trixie (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/raspios-pc-trixie-amd64.webp"><img src="screenshots/raspios-pc-trixie-amd64.webp" width="200" alt="Raspberry Pi OS Trixie for PCs (amd64)"></a><br><sub>Raspberry Pi OS Trixie for PCs (amd64)</sub></td>
<td align="center"><a href="screenshots/pi-topos-armhf.webp"><img src="screenshots/pi-topos-armhf.webp" width="200" alt="pi-topOS (armhf)"></a><br><sub>pi-topOS (armhf)</sub></td>
<td align="center"><a href="screenshots/twister-arm64.webp"><img src="screenshots/twister-arm64.webp" width="200" alt="Twister OS (arm64)"></a><br><sub>Twister OS (arm64)</sub></td>
<td align="center"><a href="screenshots/kde7-arm64.webp"><img src="screenshots/kde7-arm64.webp" width="200" alt="KDE 7 by leepspvideo (arm64)"></a><br><sub>KDE 7 by leepspvideo (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/kali-arm64.webp"><img src="screenshots/kali-arm64.webp" width="200" alt="Kali Linux (arm64)"></a><br><sub>Kali Linux (arm64)</sub></td>
<td align="center"><a href="screenshots/ubuntu-arm64.webp"><img src="screenshots/ubuntu-arm64.webp" width="200" alt="Ubuntu (arm64)"></a><br><sub>Ubuntu (arm64)</sub></td>
<td align="center"><a href="screenshots/popos-arm64.webp"><img src="screenshots/popos-arm64.webp" width="200" alt="Pop!_OS (arm64)"></a><br><sub>Pop!_OS (arm64)</sub></td>
<td align="center"><a href="screenshots/manjaro-arm64.webp"><img src="screenshots/manjaro-arm64.webp" width="200" alt="Manjaro (arm64)"></a><br><sub>Manjaro (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/fedora-kde-arm64.webp"><img src="screenshots/fedora-kde-arm64.webp" width="200" alt="Fedora KDE (arm64)"></a><br><sub>Fedora KDE (arm64)</sub></td>
<td align="center"><a href="screenshots/fedora-cosmic-arm64.webp"><img src="screenshots/fedora-cosmic-arm64.webp" width="200" alt="Fedora COSMIC (arm64)"></a><br><sub>Fedora COSMIC (arm64)</sub></td>
<td align="center"><a href="screenshots/opensuse-gnome-arm64.webp"><img src="screenshots/opensuse-gnome-arm64.webp" width="200" alt="openSUSE GNOME (arm64)"></a><br><sub>openSUSE GNOME (arm64)</sub></td>
<td align="center"><a href="screenshots/cutefish-arm64.webp"><img src="screenshots/cutefish-arm64.webp" width="200" alt="Cutefish, with a Mac application (arm64)"></a><br><sub>Cutefish, with a Mac application (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/whonix-gateway-amd64.webp"><img src="screenshots/whonix-gateway-amd64.webp" width="200" alt="Whonix Gateway (amd64)"></a><br><sub>Whonix Gateway (amd64)</sub></td>
<td align="center"><a href="screenshots/dietpi-arm64.webp"><img src="screenshots/dietpi-arm64.webp" width="200" alt="DietPi (arm64)"></a><br><sub>DietPi (arm64)</sub></td>
<td align="center"><a href="screenshots/postmarketos-arm64.webp"><img src="screenshots/postmarketos-arm64.webp" width="200" alt="postmarketOS (arm64)"></a><br><sub>postmarketOS (arm64)</sub></td>
<td align="center"><a href="screenshots/libreelec-kodi-arm64.webp"><img src="screenshots/libreelec-kodi-arm64.webp" width="200" alt="LibreELEC, Kodi (arm64)"></a><br><sub>LibreELEC, Kodi (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/lakka-arm64.webp"><img src="screenshots/lakka-arm64.webp" width="200" alt="Lakka (arm64)"></a><br><sub>Lakka (arm64)</sub></td>
<td align="center"><a href="screenshots/retropie-armhf.webp"><img src="screenshots/retropie-armhf.webp" width="200" alt="RetroPie (armhf)"></a><br><sub>RetroPie (armhf)</sub></td>
<td align="center"><a href="screenshots/batocera-arm64.webp"><img src="screenshots/batocera-arm64.webp" width="200" alt="Batocera (arm64)"></a><br><sub>Batocera (arm64)</sub></td>
<td align="center"><a href="screenshots/recalbox-arm64.webp"><img src="screenshots/recalbox-arm64.webp" width="200" alt="Recalbox (arm64)"></a><br><sub>Recalbox (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/home-assistant-arm64.webp"><img src="screenshots/home-assistant-arm64.webp" width="200" alt="Home Assistant OS, in a browser (arm64)"></a><br><sub>Home Assistant OS, in a browser (arm64)</sub></td>
<td align="center"><a href="screenshots/fedora-iot-arm64.webp"><img src="screenshots/fedora-iot-arm64.webp" width="200" alt="Fedora IoT (arm64)"></a><br><sub>Fedora IoT (arm64)</sub></td>
<td align="center"><a href="screenshots/armbian-arm64.webp"><img src="screenshots/armbian-arm64.webp" width="200" alt="Armbian (arm64)"></a><br><sub>Armbian (arm64)</sub></td>
<td align="center"><a href="screenshots/amazon-linux-arm64.webp"><img src="screenshots/amazon-linux-arm64.webp" width="200" alt="Amazon Linux (arm64)"></a><br><sub>Amazon Linux (arm64)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/raspbian-lite-jessie-armhf.webp"><img src="screenshots/raspbian-lite-jessie-armhf.webp" width="200" alt="Raspbian Lite Jessie (armhf)"></a><br><sub>Raspbian Lite Jessie (armhf)</sub></td>
<td align="center"><a href="screenshots/raspbian-lite-stretch-armhf.webp"><img src="screenshots/raspbian-lite-stretch-armhf.webp" width="200" alt="Raspbian Lite Stretch (armhf)"></a><br><sub>Raspbian Lite Stretch (armhf)</sub></td>
<td align="center"><a href="screenshots/raspbian-lite-buster-armhf.webp"><img src="screenshots/raspbian-lite-buster-armhf.webp" width="200" alt="Raspberry Pi OS Lite Buster (armhf)"></a><br><sub>Raspberry Pi OS Lite Buster (armhf)</sub></td>
<td align="center"><a href="screenshots/raspbian-lite-bullseye-armhf.webp"><img src="screenshots/raspbian-lite-bullseye-armhf.webp" width="200" alt="Raspberry Pi OS Lite Bullseye (armhf)"></a><br><sub>Raspberry Pi OS Lite Bullseye (armhf)</sub></td>
</tr>
<tr>
<td align="center"><a href="screenshots/raspios-lite-bookworm-arm64.webp"><img src="screenshots/raspios-lite-bookworm-arm64.webp" width="200" alt="Raspberry Pi OS Lite Bookworm (arm64)"></a><br><sub>Raspberry Pi OS Lite Bookworm (arm64)</sub></td>
<td align="center"><a href="screenshots/raspios-lite-trixie-arm64.webp"><img src="screenshots/raspios-lite-trixie-arm64.webp" width="200" alt="Raspberry Pi OS Lite Trixie (arm64)"></a><br><sub>Raspberry Pi OS Lite Trixie (arm64)</sub></td>
</tr>
</table>
<!-- end of screenshots -->

## This is a total rewrite
Vdesktop started in 2019 and then sat archived for years once Pi OS did not ship with a default `pi` user. Version 2.0 was written from scratch, and shares little more than the name with the old one.

| | Old Vdesktop | Vdesktop 2.0 |
| --- | --- | --- |
| **Runs** | Raspberry Pi OS up to Buster, Twister OS, Kali | most Linux systems, old or new |
| **Desktops** | X11 only | Wayland and X11 |
| **Your image** | was modified directly | is never touched, unless you ask for it |
| **Logging in** | typed `pi` and `raspberry` for you | up to the guest, like on a real computer |
| **Other processors** | no | yes, with FEX or qemu |
| **Installation discs** | no | yes |

Old settings and commands do not carry over. If you still have the old `vdesktop` folder, move it out of the way first.

## Bigger than Pi
Vdesktop was born on a Raspberry Pi, but **nothing about it needs one**. It is built on standard parts of Linux, so it should work anywhere that Linux does: your laptop, your gaming PC, a server, or that other ARM board in your drawer.

- **Any computer.** On a PC, systems made for PCs run at native speed, and those made for a Raspberry Pi are emulated. On an ARM computer, it is the other way around.
- **Any desktop.** Wayland or X11, it opens a window either way. No desktop at all? Use `cli` mode, even over SSH.
- **Any graphics card with a normal Linux driver.** Even the NVIDIA driver works: guests get to use the one you already have.
- **Any distro with systemd.** On Debian, Ubuntu and everything based on them, Vdesktop installs what it needs. On others, install the same programs yourself: `systemd-nspawn`, `nft`, `qemu-nbd`, `gcc`, `wget`, `xz`, `Xephyr`, `xprop`, `xclip`, `wl-copy`, `xauth`, `getcap`, and for the window, [yad-py](https://github.com/Botspot/yad-py).

So far it has been tested on a Raspberry Pi 5 with Raspberry Pi OS Bookworm (64-bit), a Raspberry Pi 4 with Trixie, and a PC with Debian 13 and an NVIDIA card. Running it on something else? [Tell me how it went](https://github.com/Botspot/vdesktop/issues), especially if it did not work.

## What is it good for?
- Customizing an image before you flash it: install packages, change settings, then `save` the result as a new image.
- Trying a new OS, or a new release, before you move to it.
- Testing software on many systems, each one fresh.
- Doing something you might regret, without doing it to your main system.
- Recording a video of a clean desktop.

## Your image stays clean
All changes go to a **change list** next to the image, in `<image>.changes`. The next boot continues from there.

| Command | What it does |
| --- | --- |
| `vdesktop my.img list` | show all change lists |
| `vdesktop my.img fork experiment` | copy the change list to a new one named `experiment` |
| `VDESKTOP_CHANGES=experiment vdesktop my.img` | boot with that one |
| `vdesktop my.img rename tidy` | give the change list another name |
| `vdesktop my.img files` | open the files in your file manager without booting, to look at them or change them |
| `vdesktop my.img check` | find out if there is a system that can be booted. This changes nothing |
| `vdesktop my.img save new.img` | make a new image that includes the change list. The original stays as it is |
| `vdesktop my.img discard` | delete the change list, to start over from the original |
| `vdesktop my.img burn` | write the change list into the image. Makes the image bigger if necessary |
| `VDESKTOP_DISCARD_ON_EXIT=yes vdesktop my.img` | forget everything from this one boot |

For example: click through the first-run wizard once, then make a fork for everything that you want to try.

 - A change list belongs to exactly the image that it was made with. If you modify the image in another way, discard the change list.
 - To keep the change lists of all images in one folder, set `VDESKTOP_CHANGES_FOLDER="$HOME/.local/share/vdesktop"` in the [settings](#settings), or choose any other folder on a Linux filesystem. Change lists that already exist next to an image stay in use. To move one, shut down the guest and run `sudo mv my.img.changes ~/.local/share/vdesktop/`.
 - Installation discs start fresh every time, like on a real computer, unless their boot menu has persistence turned on. To keep the changes, use `VDESKTOP_DISCARD_ON_EXIT=no`.
 - The image can be on a network share, even a read-only one. The change list is then kept in `~/.local/share/vdesktop/<image name>.changes`. If you make a link to the image and boot that, it is kept next to the link instead. Booting from a share takes longer, especially the first time.

## Netboot
Boot an image straight from the web, without downloading it first:
```
#a plain .iso
vdesktop https://iso.pop-os.org/24.04/arm64/generic/3/pop-os_24.04_arm64_generic_3.iso
#a compressed .img.xz
vdesktop https://kali.download/arm-images/kali-2026.4/kali-linux-2026.4-raspberry-pi-arm64.img.xz
```
Only the parts that the guest reads are downloaded, and nothing is downloaded twice. For example, Pop!_OS shows its desktop after 0.9 of 2.9 GB. This saves data, but not always time: a slow server makes the first boot slow. The second boot reads what is already on your drive.

| Type of file | What happens |
| --- | --- |
| `.iso`, `.img`, `.qcow2` | boots right away |
| `.img.xz` | boots right away if it was compressed in small blocks, like Kali. Raspberry Pi OS uses blocks of up to 200 MB, so it is downloaded completely first |
| `.gz`, `.zip`, `.bz2`, `.zst` | downloaded and unpacked first. These formats do not allow reading from the middle of a file |

 - The image and its change list are kept in `~/.local/share/vdesktop/netboot`. To use another folder, change `VDESKTOP_NETBOOT_FOLDER`. To free the space, or to get a newer version from the same link, run `vdesktop <link> delete`. This also deletes the change lists.
 - All other commands work with links too. `burn` and `save` download the rest of the image first.
 - Until everything has been downloaded, the guest needs the connection to that server. If it is interrupted, the guest waits for up to 5 minutes.
 - The download is not compared with a checksum, so prefer `https` links.

## Install a system from its disc
Some distros ship a live image and expect you to install to permanent storage. Vdesktop supports this:
```
vdesktop ~/raspios-trixie-amd64.iso install my.img
```
This creates the file `my.img` and shows it to the guest as an empty drive. Start the installer in the guest and choose that drive: it is the only one in the list. When the installer is done, let it restart: that ends Vdesktop. Then boot the new system with `vdesktop my.img`.  
The drive has 32 GB, but the file only takes the space that is really used. For another size, use `VDESKTOP_DRIVE_SIZE=64G`. If the installer finds no drive (Cutefish), add `VDESKTOP_DRIVE_NAME=nvme9n1`.
 - Your own drives do not exist in the guest, so the installer cannot erase them.
 - Do not choose encryption or LVM. The guest would need access to the device mapper of your computer, and with that to all of your drives.

## Will my system work?
Vdesktop has no list of supported systems. A system is likely to work if it has:
 - **An init system** in `/sbin/init`. systemd is the best tested, but sysvinit, OpenRC, runit and busybox init work too.
 - **A desktop that can run in a window**, a program that draws directly to the monitor (like Kodi or a game console menu), or a desktop started with `startx`. The login managers lightdm, greetd, sddm and gdm are supported. Any other is bypassed: there is no login screen, and logging out shuts down the guest.
 - **Programs for your processor**: arm64, or armhf if your computer can run it. Anything else runs in an emulator, see "Systems for another processor".

These do not work:
 - Systems that need their own kernel, like Android, Windows and RISC OS.
 - The Gentoo desktop disc.
 - Chimera Linux: it boots, but its desktop does not start.
 - NixOS, because it does not keep its programs in the usual folders.

<details>
<summary><b>Notes for every tested system</b></summary>

| System | Result |
| --- | --- |
| [Raspberry Pi OS Buster, Bullseye](https://downloads.raspberrypi.com/raspios_armhf/images/) (32-bit) | works, from the first-run wizard to the desktop |
| [Raspberry Pi OS Bookworm](https://downloads.raspberrypi.com/raspios_arm64/images/) (64-bit) | works, from the first-run wizard to the desktop |
| [Raspberry Pi OS Trixie](https://www.raspberrypi.com/software/operating-systems/) (32-bit and 64-bit) | works, from the first-run wizard to the desktop |
| Raspberry Pi OS Lite [Bullseye](https://downloads.raspberrypi.com/raspios_lite_armhf/images/) (32-bit), [Bookworm and Trixie](https://downloads.raspberrypi.com/raspios_lite_arm64/images/) (64-bit) | works, the first-run setup appears in the terminal |
| [Raspbian Lite Jessie, Stretch, Buster](https://downloads.raspberrypi.com/raspbian_lite/images/) (32-bit) | works, in the terminal. Log in as `pi` with the password `raspberry` |
| [Raspbian Jessie, Stretch](https://downloads.raspberrypi.com/raspbian/images/) (32-bit) | works |
| [pi-topOS](https://www.pi-top.com/resources/download-os) (Bookworm, 32-bit) | works |
| [Twister OS 3.1.0](https://twisteros.com/) (64-bit) | works. The first boot restarts once, like on a real Raspberry Pi. X11, so OpenGL runs on the CPU |
| [Kali Linux 2026.4](https://www.kali.org/get-kali/) (64-bit) | works. The first boot takes half a minute |
| [Ubuntu Desktop 26.04 for Raspberry Pi](https://ubuntu.com/download/raspberry-pi) | works |
| [Pop!_OS 24.04](https://system76.com/pop) (64-bit, COSMIC desktop) | works from its installation disc, and installed. If the mouse wheel does nothing, update the compositor in the guest and restart it: `sudo apt update && sudo apt install cosmic-comp` |
| [KDE 7 by leepspvideo](https://www.youtube.com/watch?v=GMvhaHf8fmo) (64-bit, KDE Plasma on Raspberry Pi OS Trixie) | works. It restarts once at the first boot, which can take two minutes |
| [Fedora 45 KDE](https://fedoraproject.org/kde/download/) (64-bit) | works, from the first-run wizard to the desktop |
| [Fedora 45 COSMIC](https://fedoraproject.org/spins/cosmic/) (64-bit) | works, but the image has no user and no wizard to create one. Do that in the terminal of Vdesktop: `useradd -m -G wheel name; passwd name; systemctl restart display-manager` |
| [openSUSE Tumbleweed](https://get.opensuse.org/tumbleweed/) GNOME for Raspberry Pi | works. Log in as `root` with the password `linux`, then create your own user |
| [Manjaro ARM KDE](https://manjaro.org/products/download/arm) | works, from the first-run wizard to the desktop |
| [Whonix 18](https://www.whonix.org/wiki/Download) (PC version, Gateway and Workstation) | works, slow because it is emulated. Start the Gateway first, with its own machine name. This is not as safe as a real virtual machine |
| [Cutefish 1.0 nightly](https://cutefish.org/) (64-bit) | works, from its installation disc and installed (with `VDESKTOP_DRIVE_NAME=nvme9n1`). It starts without its login screen. Some Mac applications (Reef) run too, although a Raspberry Pi 5 is too old for them: see "Programs for newer processors" |
| [Raspberry Pi OS Trixie for PCs](https://downloads.raspberrypi.com/rpd_x86/images/) (amd64) | works from its installation disc, but slowly, because it is emulated |
| [Raspbian Wheezy](https://downloads.raspberrypi.com/raspbian/images/) (32-bit) | works. raspi-config appears in the terminal, like at the first boot of that time. In the last releases (2015) the panel crashes, because its volume button needs a sound card |
| [DietPi 10](https://dietpi.com/) (64-bit) | works. Its setup runs in the terminal. If a desktop was installed, DietPi starts it in the window |
| [LibreELEC](https://libreelec.tv/downloads/) (Kodi) | works, with graphics acceleration |
| [Lakka](https://www.lakka.tv/get/) | works, with graphics acceleration |
| [RetroPie 4](https://retropie.org.uk/download/) (32-bit) | works, but it draws with the CPU: its graphics driver is older than the Raspberry Pi 5 |
| [Batocera 44](https://batocera.org/download), [Recalbox 10](https://www.recalbox.com/download) | work, with graphics acceleration. Games are in the change list. In Batocera, leave a game with Alt+F4: its own hotkeys do not work |
| [postmarketOS](https://nura.eco/), now called Nura (Phosh) | works |
| [Amazon Linux 2023](https://docs.aws.amazon.com/linux/al2023/ug/outside-ec2.html) (64-bit) | works, in the terminal |
| [Armbian 26.11](https://www.armbian.com/download/) (minimal, 64-bit) | works, with its first-login setup in the terminal |
| [Home Assistant OS 19](https://www.home-assistant.io/installation/) | works, including its containers. Open `http://127.0.0.1:8123` in your browser. USB sticks for Zigbee and the like are not available, and it cannot update its own base system |
| [Fedora 45 IoT](https://fedoraproject.org/iot/download/) (64-bit) | works, in the terminal. `podman` works, `rpm-ostree` does not: it cannot update itself |

These were also tested on a PC with Debian 13 and an NVIDIA card: CachyOS (KDE), Artix with OpenRC (Cinnamon), Void Linux (Xfce), Devuan, Alpine Linux, Tails, openSUSE, Raspberry Pi OS for PCs, and most of the systems above with qemu.

Installation discs (.iso) run as a live system and create their own user, as they would on a real computer. On Debian discs it is `user` with the password `live`, and on Pop!_OS it is `pop_os` with no password. `sudo` does not ask for a password. To choose another name, set `VDESKTOP_USERNAME=name` for the first boot. The window can stay dark for a few minutes the first time, because everything is read from the compressed disc.

</details>

## Good to know
 - **The guest is not a security barrier.** Do not boot images that you do not trust.
 - **Hardware** like Bluetooth, WiFi, GPIO, cameras and gamepads belongs to your main system.
 - **Network**: the guest has its own private network. Other computers cannot reach it, but yours can, through `127.0.0.1`. For example, a web server on port 8000 in the guest is at `http://127.0.0.1:8000`.
 - **Files**: while the guest is running, find its files in `/media/<your username>/NAME`.
 - **Clipboard**: text and pictures are shared in both directions. X11 desktops only share text.
 - **Sound**: the guest has its own volume control, which does not affect yours.
 - **Several guests at once**: just start another image. To run the same image twice, give the second one its own change list: `VDESKTOP_CHANGES=second vdesktop my.img`.
 - **Blank window?** Your desktop may be running without graphics acceleration. Try `VDESKTOP_ENABLE_GPU=no`.

<details>
<summary><b>More details</b></summary>

 - **Ports**: if your computer already uses a port, the guest's port number is raised by 10000. For example, if your computer runs an SSH server too, connect to the guest with `ssh -p 10022 user@127.0.0.1`.
   The complete list is in `/run/vdesktop-NAME/guest/ports`, where NAME is the name in the title of the window, before the brackets.
 - **Disk space**: the guest can use all the free space on the drive that holds its change list, so there is no need to enlarge the image. `burn` enlarges the image if the changes do not fit.
 - **Serial number**: every change list gets its own Raspberry Pi serial number, so that Raspberry Pi Connect does not mistake the guest for your computer.
 - **Memory**: if the guest is about to use up your computer's memory, `memory-guard` ends the guest's biggest program and says so in the terminal. `VDESKTOP_MAX_MEMORY` sets a lower limit.
 - **Containers**: Docker and podman work in the guest. You can reach their web servers from your computer too. This does not work in systems for another processor.
 - **After a crash**: if Vdesktop itself was killed, the next start of the same image removes what it left behind. Other guests that are running are not affected.
 - **Guests that belong together**: if a system has a fixed address and expects another guest as its router, like Whonix-Workstation, start the router first. Vdesktop connects them. Without the router it has no network.
 - **Window title**: the brackets after the name tell how the desktop is shown:
   - `X11`: an X11 desktop, in a Xephyr window.
   - `Wayland in Xephyr`: the Wayland desktop of GNOME before version 49, if `fake-screen.c` cannot be used, for example on 32-bit systems.
   - `Wayland`: a Wayland desktop that can run in a window.
   - `Wayland, fake screen`: a program that wants a real monitor, and gets one from `fake-screen.c`. This includes some desktops, Kodi and game consoles.
   - `Wayland, fake screen, fake GPU`: the same without a graphics processor. The desktop draws with the CPU.
 - A guest may change its own network settings, firewall and VPN. This does not affect yours.
 - NVIDIA: guests for the same type of processor can use the graphics card, with the driver files of your computer. The driver needs the option `modeset=1`, Vdesktop tells you how to set it. If your own desktop uses X11, Raspberry Pi OS starts its X11 desktop instead of the Wayland one, because this driver does not let labwc open a window.
 - On a Raspberry Pi, OpenGL uses the GPU, but Vulkan programs run on the CPU and are slow. The Vulkan driver needs direct access to the monitor, which a guest does not get.
 - Chromium may ask for a keyring password the first time. This is caused by the automatic login. Press Cancel.
 - Installing the package `resolvconf` in a guest fails, because Vdesktop provides `/etc/resolv.conf`.
 - Logging out leads to the login screen of the guest. The window stays open, like a monitor.

</details>
<details>
<summary><b>Systems for another processor</b></summary>

If the guest is made for another type of processor, or if its programs do not run on yours, Vdesktop runs it with an emulator: [FEX](https://github.com/FEX-Emu/FEX) for PC systems on arm64 computers, and [qemu](https://www.qemu.org/docs/master/user/main.html) for everything else, for installers, and if your kernel does not have 4K pages. There is nothing to set up: Vdesktop offers to download them to `~/.local/share/vdesktop/qemu`. They are not installed, so your own programs still run with box64 if you use that. This needs Linux 6.7 or newer.
 - **It is slow**: on a Raspberry Pi 5, most programs take 2 to 4 times as long with FEX, and 5 to 13 times with qemu. The desktop of Raspberry Pi OS for PCs appears after half a minute with FEX, and after a minute with qemu. If something does not work with FEX, try `VDESKTOP_EMULATOR=qemu`.
 - **32-bit systems (armhf)**: some new arm64 processors only run 64-bit programs, and the standard kernel of the Pi 5 has 16K pages, which many programs of Trixie armhf cannot handle. Vdesktop tries it, tells you what failed, and then uses qemu. On a Pi 5, `kernel=kernel8.img` in config.txt is much faster than that.
 - There is no graphics acceleration, and Vdesktop picks the X11 desktop if there is one.
 - **Chromium runs without its sandbox**, because it does not start in an emulator. Do not use it for passwords or for websites that you do not trust.
 - While a system is being installed, the guest cannot change its own network, so a VPN or firewall in it will not work.
 - Raspberry Pi OS on a PC uses the same method. On a PC with 16 threads, the desktop appears after about a minute.

</details>
<details>
<summary><b>Programs for newer processors</b></summary>

Some arm64 programs need a newer processor than a Raspberry Pi 5 (ARMv8.2) or 4 (ARMv8.0) and crash with "Illegal instruction". Vdesktop does the missing instructions in software, so they run anyway. Nothing else gets slower, because this only takes effect when a program would have crashed. Each such instruction takes about a microsecond on a Raspberry Pi 5 and four on a Raspberry Pi 4, so a program that uses many of them is slow.  
This covers the instructions that normal programs for ARMv8.1 to 8.5 use most, and encryption (AES and SHA), which the Raspberry Pi 4 does not have. It does not cover SVE and some other vector extensions. Whole systems for newer processors, like Amazon Linux 2023 on a Raspberry Pi 4, start as well: Vdesktop then also changes their C library, but only while they are running. Because of this, such a system cannot update its C library from the inside. To turn it off, use `VDESKTOP_NEWER_ARM=no`.

</details>

## Settings
Use the Settings button in the window of Vdesktop. Your settings are stored in `~/.config/vdesktop/settings.env`, which you can also edit yourself: [`settings.env`](settings.env) in the Vdesktop folder explains all of them. Do not edit that one, because updates replace it.  
To change something for one boot only, put it in front of the command:
```
VDESKTOP_SCREEN_SIZE=maximized VDESKTOP_ENABLE_SOUND=no vdesktop my.img
```

Nothing of yours is stored in the Vdesktop folder, so you can delete it and clone it again at any time:

| What | Where |
| --- | --- |
| your settings, the recently used images, and what you removed from the list | `~/.config/vdesktop` |
| change lists | next to each image, or in `VDESKTOP_CHANGES_FOLDER` |
| change lists of drives and read-only images, downloaded images, and emulators | `~/.local/share/vdesktop` |

Vdesktop updates itself from GitHub when you start it, unless another system is still running in it. If you have edited its files, an update overwrites your changes. To prevent that, turn off `VDESKTOP_AUTO_UPDATE`.

## How does it work?
The goal is for an image to behave exactly as it would on real hardware. Settings like automatic login and the default desktop are left to the guest. Vdesktop only changes what it has to in order to run the system in a container and show it in a window.

Vdesktop boots the guest with [systemd-nspawn](https://www.freedesktop.org/software/systemd/man/latest/systemd-nspawn.html), which is like `chroot` but with its own process list, services and network. Try it yourself on a drive with Linux installed:
```
sudo systemd-nspawn -bD /media/pi/USB-DRIVE
```
That gives you a login prompt. These are the parts that turn it into a desktop:
 - **The change list** is an overlay filesystem: the image is mounted read-only, and a folder on top of it collects the changes.
 - **Nothing is added to the guest**. Small changes to its services go to `/run`, which is in RAM. The scripts in `guest/` are visible in there as `/run/vdesktop`.
 - **The desktop** is started by the guest itself, with its normal login manager. Vdesktop only wraps the session:
   - Wayland desktops like labwc open a window by themselves if they find another Wayland desktop, so they are given access to yours.
   - X11 desktops get a Xephyr window instead of a monitor.
 - **Automatic login** is up to the guest, for the desktop and for the terminal. Turn it on or off in the guest, for example with `raspi-config`. The one exception: if no user has a password yet, the terminal logs in as root.
 - **No extra services get enabled.** Raspberry Pi OS Trixie images are marked as never booted, which tells systemd to enable every service that is on by default. On a real Raspberry Pi that fails, because the drive is still read-only at that moment. In a container it succeeds, and permanently turns on SSH, rsync, VNC and even a disk benchmark server that runs as root. Vdesktop keeps `/etc/systemd` read-only during that step, so the guest ends up with the same services as on real hardware, and so does an image that you `burn`. Other tools that boot images with systemd-nspawn can have this problem: see the reports for [nspawn-loop](https://github.com/chapmanjacobd/nspawn-loop/issues/4) and [pinspawn-action](https://github.com/ethanjli/pinspawn-action/issues/9).
 - **First-run setup** needs no special treatment: it is an ordinary desktop session of a user named `rpi-first-boot-wizard`. On Raspberry Pi OS Lite it is a text dialog, which Vdesktop moves to your terminal.

<details>
<summary><b>What every file does</b></summary>

 - `vdesktop` The main script, including its window.
 - `settings.env` The default settings, with explanations.
 - `terminal-run` Opens a terminal for the window, whichever one is installed. From [Pi-Apps](https://github.com/Botspot/pi-apps).
 - `icons/` The logo and the icons of the window. `icons/vector/` has the drawings that they are made from, with `dev/make-icons`. Vdesktop copies the logo to `~/.local/share/icons` and adds itself to the menu with `~/.local/share/applications/vdesktop.desktop`, which is also how the taskbar finds the logo.
 - `clipboardsync` Keeps the clipboards of host and guest the same.
 - `netboot` Downloads the parts of an image on the web when the guest reads them.
 - `list-systems` Makes the download list of the window from the one of Raspberry Pi Imager. Its icons come from `dev/make-system-icons`.
 - `memory-guard` Ends the biggest program of the guest before your computer runs out of memory.
 - `port-forward` Makes the network services of the guest available on 127.0.0.1.
 - `window-relay` Owns the window of a Wayland desktop, and lets one desktop or login screen after the other draw into it. Gives it a title and the app_id `vdesktop`, and notices when it is closed.
 - `window-relay.protocols` Tells window-relay what the messages of Wayland look like. Made by `dev/make-protocols`.
 - `window-frame` Does the same as `window-relay` on an X server: for X11 desktops in Xephyr, and for every guest if your own desktop uses X11.
 - `mount-into-guest` Small helper for guests that run with qemu.
 - `newer-arm.c` Does the instructions of newer arm64 processors in software. Loaded into every program of an arm64 guest, if your processor misses any of them.
 - `patch-libc` Changes the C library of a system for newer arm64 processors, so that it starts on an older one.
 - `fake-screen.c` A monitor, mouse and keyboard for desktops that cannot open a window by themselves, like Cutefish, for GNOME, which only can with a developer tool, and for systems without a desktop, like Kodi. The monitor is a window on the host. Vdesktop compiles it the first time, and again if it changes. Without a GPU, the desktop draws with the CPU.
 - `fex-fix.c` Works around bugs of FEX that kept Firefox and other programs from starting. Vdesktop compiles it when it downloads FEX.
 - `syscall-helper` Lets installers use their virtual drive, loads kernel modules for firewalls and virtual network cards when a guest asks for them, lets Docker set the rules for its containers, and works around a problem of qemu.
 - `guest/` Scripts that run inside the guest.
 - `dev/` Tools for testing Vdesktop automatically on an invisible screen, and [notes](dev/RESEARCH_LOG.md) about how everything was found out.
 - `COPYING` The GNU General Public license v3.

</details>

## Something does not work?
Please [open an issue](https://github.com/Botspot/vdesktop/issues) and say which image you used, where you got it, and what the terminal said. Do not assume that I know about it already.
