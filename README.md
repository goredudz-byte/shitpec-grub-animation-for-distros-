# SHITPSEC

Rice your bootloader, not your chances of booting.

A native animation engine for GNU GRUB, written in C,
designed for ricers who care about recoverability.

## WARNING: EXPERIMENTAL - NOT PRODUCTION READY

Current version: v0.6.0-alpha
REPY version: v0.3

Do not replace your existing EFI bootloader.
Test inside QEMU first.

## Features

- Native animated GIF playback
- PNG image and sequence support
- Programmable pixel movement
- Approximately 23 FPS movement refresh
- Custom configuration through config.p
- REPY configuration validation
- Independent SafeBoot recovery architecture
- Funny error messages

## Configuration example

    [distro]
    name = "Arch Linux"
    image = "tux.gif"
    effect = custom
    movement = x30 y100 300ms > x90 y150 300ms
    effect_loop = true

## REPY

REPY validates configurations before applying them.

Invalid distro names and unsafe asset paths are rejected.

## License

GPL-3.0-or-later, consistent with GNU GRUB.

## Development status

Tested in QEMU and on the developer's physical laptop.
Broader hardware compatibility and security testing
are still required.

This project is not affiliated with GNU GRUB.
