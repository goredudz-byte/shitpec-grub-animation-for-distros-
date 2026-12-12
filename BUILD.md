# Building SHITPSEC

WARNING: Experimental software. Test in QEMU first.

## Build the GRUB animation engine

    cd source
    autoreconf -fi
    mkdir -p build
    cd build

    ../configure --with-platform=efi --target=x86_64 \
        --disable-werror --disable-nls --disable-grub-mkfont

    make -j4

    ./grub-mkimage \
        -O x86_64-efi \
        -d grub-core \
        -p /boot/grub-animated \
        -o SHITPSEC.efi \
        part_gpt part_msdos fat ext2 normal \
        configfile search search_fs_uuid \
        search_fs_file efi_gop gfxterm gfxmenu \
        font png jpeg bitmap bitmap_scale linux chain

## Build REPY

    cd repy

    cc -O2 -Wall -Wextra \
        -D_FORTIFY_SOURCE=2 \
        -fstack-protector-strong \
        repy.c -o repy

## Safety

Never overwrite an existing EFI bootloader.
Keep an independent recovery method available.

The experimental binary is not a standalone installer.
Build dependencies and hardware compatibility may vary.
