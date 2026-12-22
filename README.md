<p align="center">
  <img src="icon.png" alt="Device Info icon" width="128" height="128">
</p>
<h1 align="center">Device Info</h1>

Read-only diagnostics for SNOWSKY DISC firmware 2.73. Uses the same LVGL menus as [SDCR](https://github.com/linuxct/snowsky-disc-custom-recovery).

[Download disc-device-info.zip](https://github.com/linuxct/snowsky-disc-device-info-applet/releases/latest/download/disc-device-info.zip), extract `disc-device-info` to the microSD card and open the folder in the DISC file browser to install. Leave the folder on the card. If you installed the former SDK example, remove its old launcher entry separately.

Use **VOL+ / VOL−** to move up or down. Hold to scroll. **PLAY** opens a reading or goes back to the menu. On a reading, use the volume buttons to switch pages. You can also tap a menu item or **Back**.

Choose **Exit** to return to the player, or wait two minutes without input. Opening an app stops playback.

![Device Info menu and live readings under QEMU](previews/pages.png)

| Page | Readings |
| --- | --- |
| Battery | Charge level and status, voltage, battery temperature, screen brightness |
| SD card | Percent used, available, used and total space, filesystem and read-only/read-write state |
| Card ID | Product code, manufacturing month, manufacturer and OEM IDs reported by the card |
| User data | Space left for settings, databases and logs on internal storage, not total NAND capacity |
| Memory | RAM in use, available and total RAM, CPU busy time over the last sample interval |
| System | Uptime, main firmware and recovery versions reported by the OS, running Linux kernel |

Missing readings show `--`. CPU load needs a second sample. RAM usage excludes memory Linux estimates can be reclaimed. Storage uses binary units; reserved blocks can make available space smaller than total minus used.

## Build

On Linux, put the [Ingenic MIPS toolchain](https://github.com/ballaswag/k1-discovery/releases/download/1.0.0/mips-gcc720-glibc229.tar.gz) on `PATH` and run `make -j4`. Requires Make, CMake, Git, Bash, curl, sha256sum, zip and Python with FontTools. The build fetches pinned UI sources, fonts and firmware libraries. The ZIP includes the applet and license notices.

GitHub Actions builds on pushes to `main` and pull requests. A `vX.Y.Z` tag publishes the ZIP and SHA-256 checksum.

## License

Device Info is licensed under the [GNU Affero General Public License v3.0 (AGPL-3.0)](LICENSE).
