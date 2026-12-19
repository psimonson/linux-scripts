#!/bin/sh
set -euo pipefail

### ==============================================================================
### Copyright (C) 2026, Philip R. Simonson. All rights reserved.
### Offline Arch Linux Bare-Metal Installer
### Clones the running live environment, configures LUKS/partitions, installs
### systemd-boot + syslinux + auto-update pacman hook, hardens the OS, sets up
### automounting for /boot & /efi, updates credentials, and unmounts cleanly.
### ==============================================================================

TARGET_USER="user"
TARGET_MNT="/mnt"
CRYPT_NAME="cryptroot"

if [ "$(id -u)" -ne 0 ]; then
    printf 'Error: install.sh must be run as root.\n' >&2
    exit 1
fi

### ------------------------------------------------------------------------------
### Cleanup / Unmount Function (Used at start and at exit)
### ------------------------------------------------------------------------------
cleanup_mounts() {
    printf '==> Unmounting any active target filesystems and closing LUKS...\n'
    swapoff -a 2>/dev/null || true

    if mountpoint -q "$TARGET_MNT/efi" 2>/dev/null; then
        umount -R "$TARGET_MNT/efi" 2>/dev/null || umount -l "$TARGET_MNT/efi" 2>/dev/null || true
    fi
    if mountpoint -q "$TARGET_MNT/boot" 2>/dev/null; then
        umount -R "$TARGET_MNT/boot" 2>/dev/null || umount -l "$TARGET_MNT/boot" 2>/dev/null || true
    fi
    if mountpoint -q "$TARGET_MNT" 2>/dev/null; then
        umount -R "$TARGET_MNT" 2>/dev/null || umount -l "$TARGET_MNT" 2>/dev/null || true
    fi

    udevadm settle 2>/dev/null || true

    if [ -e "/dev/mapper/$CRYPT_NAME" ]; then
        cryptsetup close "$CRYPT_NAME" 2>/dev/null || true
    fi
    for dm in /dev/mapper/*; do
        [ -e "$dm" ] || continue
        base=$(basename "$dm")
        if [ "$base" != "control" ] && cryptsetup status "$base" >/dev/null 2>&1; then
            cryptsetup close "$base" 2>/dev/null || true
        fi
    done
}

cleanup_mounts

### ------------------------------------------------------------------------------
### Disk Selection & Partitioning
### ------------------------------------------------------------------------------
printf '\nAvailable block devices:\n'
lsblk -d -p -n -o NAME,SIZE,MODEL,TYPE | grep "disk" || true
printf '\nEnter target disk device (e.g., /dev/nvme0n1 or /dev/sda): '
read -r TARGET_DISK

if [ ! -b "$TARGET_DISK" ]; then
    printf 'Error: %s is not a valid block device.\n' "$TARGET_DISK" >&2
    exit 1
fi

printf 'WARNING: All data on %s will be destroyed! Type '\''YES'\'' to continue: ' "$TARGET_DISK"
read -r CONFIRM
if [ "$CONFIRM" != "YES" ]; then
    printf 'Aborted.\n'
    exit 1
fi

printf 'Encrypt root partition with LUKS2? (y/n): '
read -r USE_LUKS

case "$TARGET_DISK" in
    *nvme*|*mmcblk*|*loop*) PART_PREFIX="${TARGET_DISK}p" ;;
    *) PART_PREFIX="${TARGET_DISK}" ;;
esac

# Partition 1: 1M BIOS Boot (ef02)
# Partition 2: 512M EFI (ef00)
# Partition 3: 1024M /boot (ea00) - Legacy BIOS bootable attribute set
# Partition 4: Remainder / (8309)
BIOS_PART="${PART_PREFIX}1"
EFI_PART="${PART_PREFIX}2"
BOOT_PART="${PART_PREFIX}3"
ROOT_PART="${PART_PREFIX}4"

printf '==> Partitioning %s (GPT: 1M BIOS, 512M /efi, 1G /boot, remainder /)...\n' "$TARGET_DISK"
wipefs -af "$TARGET_DISK"
sgdisk --zap-all "$TARGET_DISK"
sgdisk -n 1:0:+1M    -t 1:ef02 -c 1:"BIOS" "$TARGET_DISK"
sgdisk -n 2:0:+512M  -t 2:ef00 -c 2:"EFI"  "$TARGET_DISK"
sgdisk -n 3:0:+1024M -t 3:ea00 -c 3:"BOOT" "$TARGET_DISK"
sgdisk -n 4:0:0      -t 4:8309 -c 4:"ROOT" "$TARGET_DISK"
sgdisk --attributes=3:set:2 "$TARGET_DISK"
partprobe "$TARGET_DISK"
udevadm settle 2>/dev/null || sleep 2

printf '==> Formatting /efi and /boot...\n'
mkfs.fat -F32 -n EFI "$EFI_PART"
mkfs.ext4 -F -L BOOT "$BOOT_PART"

if [ "$USE_LUKS" = "y" ] || [ "$USE_LUKS" = "Y" ]; then
    CRYPT_PASS=""
    CRYPT_PASS_CONFIRM=""
    while [ "$CRYPT_PASS" == "" ] || [ "$CRYPT_PASS_CONFIRM" == "" ] || [ "$CRYPT_PASS" != "$CRYPT_PASS_CONFIRM" ]; do
        printf '==> Enter your crypto passphrase: '
        stty -echo
        read -r CRYPT_PASS
        stty echo
        printf '\n==> Confirm your crypto passphrase: '
        stty -echo
        read -r CRYPT_PASS_CONFIRM
        stty echo
        printf '\n'
    done
    if [ "$CRYPT_PASS" != "$CRYPT_PASS_CONFIRM" ]; then
        printf '==> Cryptography password not set!\n'
        cleanup_mounts
        exit 1
    else
        printf '==> Cryptography password set!\n'
    fi
    printf '==> Setting up LUKS2 encryption on %s...\n' "$ROOT_PART"
    echo -e "${CRYPT_PASS}\n${CRYPT_PASS}\n" | cryptsetup luksFormat --type luks2 --pbkdf argon2id "$ROOT_PART"
    printf '==> Opening LUKS container...\n'
    echo -e "${CRYPT_PASS}\n" | cryptsetup open "$ROOT_PART" "$CRYPT_NAME"
    ROOT_DEV="/dev/mapper/$CRYPT_NAME"
else
    ROOT_DEV="$ROOT_PART"
fi

printf '==> Formatting root filesystem (ext4)...\n'
mkfs.ext4 -F -L ARCHROOT "$ROOT_DEV"

printf '==> Mounting target filesystems...\n'
mount "$ROOT_DEV" "$TARGET_MNT"
mkdir -p "$TARGET_MNT/boot" "$TARGET_MNT/efi"
mount "$BOOT_PART" "$TARGET_MNT/boot"
mount "$EFI_PART" "$TARGET_MNT/efi"

### ------------------------------------------------------------------------------
### Offline System Copy
### ------------------------------------------------------------------------------
printf '==> Copying offline system image to %s...\n' "$TARGET_MNT"
rsync -aHAX --info=progress2 \
    --exclude="/dev/*" \
    --exclude="/proc/*" \
    --exclude="/sys/*" \
    --exclude="/tmp/*" \
    --exclude="/run/*" \
    --exclude="/mnt/*" \
    --exclude="/media/*" \
    --exclude="/lost+found" \
    --exclude="/etc/mkinitcpio.conf.d/archiso.conf" \
    --exclude="/boot/archiso/x86_64/*" \
    / "$TARGET_MNT/"

mkdir -m 755 -p "$TARGET_MNT/dev" "$TARGET_MNT/proc" "$TARGET_MNT/sys" "$TARGET_MNT/tmp" "$TARGET_MNT/run" "$TARGET_MNT/mnt" "$TARGET_MNT/media"
chmod 1777 "$TARGET_MNT/tmp"

### ------------------------------------------------------------------------------
### Setup root and standard user accounts
### ------------------------------------------------------------------------------

arch-chroot $TARGET_MNT /bin/sh <<EOF
groupadd "$TARGET_USER"
useradd -m -s /bin/bash -g "$TARGET_USER" "$TARGET_USER"
usermod -a -G users,wheel,audio,video,optical,storage,input,adbusers,vboxusers "$TARGET_USER"
EOF

for USER in root $TARGET_USER; do
    NEW_PASS=""
    NEW_PASS_CONFIRM=""

    while [ "$NEW_PASS" == "" ] || [ "$NEW_PASS_CONFIRM" == "" ] || [ "$NEW_PASS" != "$NEW_PASS_CONFIRM" ]; do
        printf 'Enter new password for '%s': ' "$USER"
        stty -echo
        read -r NEW_PASS
        stty echo
        printf '\nConfirm new password for '%s': ' "$USER"
        stty -echo
        read -r NEW_PASS_CONFIRM
        stty echo
        printf '\n'
    done

    printf '%s:%s\n' "$USER" "$NEW_PASS" | arch-chroot "$TARGET_MNT" chpasswd
    printf '%s password updated.\n' "$USER"
done

# For System Rescue ISO
#BOOT_SRC="/run/archiso/bootmnt/archiso/boot/x86_64"
#if [ -f "$BOOT_SRC/vmlinuz-linux" ]; then
#    cp "$BOOT_SRC/vmlinuz-linux" "$TARGET_MNT/boot/vmlinuz-linux"
#fi

# For Arch Linux ISO
BOOT_SRC="/boot/archiso/boot/x86_64"
if [ -f "$BOOT_SRC/vmlinuz-linux-lts" ]; then
     cp "$BOOT_SRC/vmlinuz-linux-lts" "$TARGET_MNT/boot/vmlinuz-linux-lts"
     chown -R root:root "$TARGET_MNT/boot"
     chmod 600 "$TARGET_MNT/boot/vmlinuz-linux-lts"
fi

rm -f "$TARGET_MNT/root/customize_airootfs.sh"

### ------------------------------------------------------------------------------
### Generate fstab with Systemd Automount for /boot and /efi
### ------------------------------------------------------------------------------
printf '==> Generating fstab with on-demand automounting for /boot and /efi...\n'
ROOT_UUID=$(blkid -s UUID -o value "$ROOT_DEV")
BOOT_UUID=$(blkid -s UUID -o value "$BOOT_PART")
EFI_UUID=$(blkid -s UUID -o value "$EFI_PART")

cat <<FSTAB_EOF > "$TARGET_MNT/etc/fstab"
### <file system> <dir> <type> <options> <dump> <pass>
UUID=$ROOT_UUID /     ext4  rw,relatime,errors=remount-ro 0 1
UUID=$BOOT_UUID /boot ext4  rw,relatime,noauto,x-systemd.automount,x-systemd.idle-timeout=10 0 2
UUID=$EFI_UUID  /efi  vfat  rw,relatime,umask=0177,fmask=0077,dmask=0077,codepage=437,iocharset=ascii,shortname=mixed,utf8,errors=remount-ro,noauto,x-systemd.automount,x-systemd.idle-timeout=10 0 2
FSTAB_EOF

### mkinitcpio.d/linux-lts.preset
mkdir -p "$TARGET_MNT/etc/mkinitcpio.d"
cat <<'PRESET_EOF' > "$TARGET_MNT/etc/mkinitcpio.d/linux-lts.preset"
# mkinitcpio preset file for the 'linux-lts' package

ALL_config="/etc/mkinitcpio.conf"
ALL_kver="/boot/vmlinuz-linux-lts"
ALL_kerneldest="/boot/vmlinuz-linux-lts"

#PRESETS=('default')
PRESETS=('default' 'fallback')

#default_config="/etc/mkinitcpio.conf"
default_image="/boot/initramfs-linux-lts.img"
#default_uki="/efi/EFI/Linux/arch-linux-lts.efi"
default_options="--splash /usr/share/systemd/bootctl/splash-arch.bmp"

#fallback_config="/etc/mkinitcpio.conf"
fallback_image="/boot/initramfs-linux-lts-fallback.img"
#fallback_uki="/efi/EFI/Linux/arch-linux-lts-fallback.efi"
fallback_options="-S autodetect"
PRESET_EOF

### mkinitcpio.conf
mkdir -p "$TARGET_MNT/etc"
cat <<CPIO_EOF > "$TARGET_MNT/etc/mkinitcpio.conf"
# vim:set ft=sh:
# MODULES
# The following modules are loaded before any boot hooks are
# run.  Advanced users may wish to specify all system modules
# in this array.  For instance:
#     MODULES=(usbhid xhci_hcd)
MODULES=($(lsmod | awk '{NR > 1; print $1;}' | sort -u | tr '\n' ' ' | sed 's/Module //'))

# BINARIES
# This setting includes any additional binaries a given user may
# wish into the CPIO image.  This is run last, so it may be used to
# override the actual binaries included by a given hook
# BINARIES are dependency parsed, so you may safely ignore libraries
BINARIES=()

# FILES
# This setting is similar to BINARIES above, however, files are added
# as-is and are not parsed in any way.  This is useful for config files.
FILES=()

# HOOKS
# This is the most important setting in this file.  The HOOKS control the
# modules and scripts added to the image, and what happens at boot time.
# Order is important, and it is recommended that you do not change the
# order in which HOOKS are added.  Run 'mkinitcpio -H <hook name>' for
# help on a given hook.
# 'base' is _required_ unless you know precisely what you are doing.
# 'udev' is _required_ in order to automatically load modules
# 'filesystems' is _required_ unless you specify your fs modules in MODULES
# Examples:
##   This setup specifies all modules in the MODULES setting above.
##   No RAID, lvm2, or encrypted root is needed.
#    HOOKS=(base)
#
##   This setup will autodetect all modules for your system and should
##   work as a sane default
#    HOOKS=(base udev autodetect microcode modconf block filesystems fsck)
#
##   This setup will generate a 'full' image which supports most systems.
##   No autodetection is done.
#    HOOKS=(base udev microcode modconf block filesystems fsck)
#
##   This setup assembles a mdadm array with an encrypted root file system.
##   Note: See 'mkinitcpio -H mdadm_udev' for more information on RAID devices.
#    HOOKS=(base udev microcode modconf keyboard keymap consolefont block mdadm_udev encrypt filesystems fsck)
#
##   This setup loads an lvm2 volume group.
#    HOOKS=(base udev microcode modconf block lvm2 filesystems fsck)
#
##   This will create a systemd based initramfs which loads an encrypted root filesystem.
#    HOOKS=(base systemd autodetect microcode modconf kms keyboard sd-vconsole block sd-encrypt filesystems fsck)
#
##   NOTE: If you have /usr on a separate partition, you MUST include the
#    usr and fsck hooks.
HOOKS=(base systemd autodetect microcode modconf kms keyboard sd-vconsole block filesystems fsck)

# COMPRESSION
# Use this to compress the initramfs image. By default, zstd compression
# is used for Linux ≥ 5.9 and gzip compression is used for Linux < 5.9.
# Use 'cat' to create an uncompressed image.
#COMPRESSION="zstd"
#COMPRESSION="gzip"
#COMPRESSION="bzip2"
COMPRESSION="lzma"
#COMPRESSION="xz"
#COMPRESSION="lzop"
#COMPRESSION="lz4"

# COMPRESSION_OPTIONS
# Additional options for the compressor
COMPRESSION_OPTIONS=()

# MODULES_DECOMPRESS
# Decompress loadable kernel modules and their firmware during initramfs
# creation. Switch (yes/no).
# Enable to allow further decreasing image size when using high compression
# (e.g. xz -9e or zstd --long --ultra -22) at the expense of increased RAM usage
# at early boot.
# Note that any compressed files will be placed in the uncompressed early CPIO
# to avoid double compression.
MODULES_DECOMPRESS="yes"
CPIO_EOF

### ------------------------------------------------------------------------------
### Configure Bootloaders (systemd-boot + syslinux), Hook & Hardening
### ------------------------------------------------------------------------------
printf '==> Configuring modules, hooks, initramfs, bootloaders, and hardening...\n'

if [ "$USE_LUKS" = "y" ] || [ "$USE_LUKS" = "Y" ]; then
    RAW_ROOT_UUID=$(blkid -s UUID -o value "$ROOT_PART")
    sed -i 's/^HOOKS=.*/HOOKS=(base udev autodetect microcode modconf kms keyboard keymap consolefont block encrypt filesystems fsck)/' "$TARGET_MNT/etc/mkinitcpio.conf"
    KERNEL_OPTS="cryptdevice=UUID=${RAW_ROOT_UUID}:${CRYPT_NAME} root=/dev/mapper/${CRYPT_NAME} rw loglevel=3 quiet nvidia_drm.modeset=1"
else
    sed -i 's/^HOOKS=.*/HOOKS=(base udev autodetect microcode modconf kms keyboard keymap consolefont block filesystems fsck)/' "$TARGET_MNT/etc/mkinitcpio.conf"
    KERNEL_OPTS="root=UUID=${ROOT_UUID} rw loglevel=3 quiet nvidia_drm.modeset=1"
fi

### systemd-boot configuration (EFI partition is mounted at /efi, /boot is separate XBOOTLDR)
mkdir -p "$TARGET_MNT/boot/loader/entries" "$TARGET_MNT/efi/loader"
cat <<'LOADER_EOF' > "$TARGET_MNT/efi/loader/loader.conf"
default arch.conf
timeout 3
console-mode max
editor no
LOADER_EOF

cat <<ENTRY_EOF > "$TARGET_MNT/boot/loader/entries/arch.conf"
title   Arch Linux
linux   /archiso/boot/x86_64/vmlinuz-linux-lts
initrd  /archiso/boot/x86_64/initramfs-linux-lts.img
options ${KERNEL_OPTS}
ENTRY_EOF

cat <<FALLBACK_EOF > "$TARGET_MNT/boot/loader/entries/arch-fallback.conf"
title   Arch Linux (fallback initramfs)
linux   /archiso/boot/x86_64/vmlinuz-linux-lts
initrd  /archiso/boot/x86_64/initramfs-linux-lts-fallback.img
options ${KERNEL_OPTS}
FALLBACK_EOF

### syslinux configuration (Paths are relative to /boot partition root!)
mkdir -p "$TARGET_MNT/boot/syslinux"
cp /usr/lib/syslinux/bios/*.c32 "$TARGET_MNT/boot/syslinux/"
cat <<SYSLINUX_EOF > "$TARGET_MNT/boot/syslinux/syslinux.cfg"
DEFAULT arch
PROMPT 0
TIMEOUT 30

LABEL arch
    MENU LABEL Arch Linux
    LINUX /archiso/boot/x86_64/vmlinuz-linux-lts
    INITRD /archiso/boot/x86_64/initramfs-linux-lts.img
    APPEND ${KERNEL_OPTS}

LABEL archfallback
    MENU LABEL Arch Linux (fallback initramfs)
    LINUX /archiso/boot/x86_64/vmlinuz-linux-lts
    INITRD /archiso/boot/x86_64/initramfs-linux-lts-fallback.img
    APPEND ${KERNEL_OPTS}
SYSLINUX_EOF

### Pacman hook to auto-update systemd-boot and syslinux on upgrades
mkdir -p "$TARGET_MNT/etc/pacman.d/hooks"
cat <<'HOOK_EOF' > "$TARGET_MNT/etc/pacman.d/hooks/99-bootloader-update.hook"
[Trigger]
Type = Package
Operation = Upgrade
Operation = Install
Target = linux
Target = systemd
Target = syslinux

[Action]
Description = Updating systemd-boot and syslinux bootloaders...
When = PostTransaction
Exec = /bin/sh -c 'if [ -d /sys/firmware/efi/efivars ]; then bootctl --esp-path=/efi --boot-path=/boot --variables=true update || true; else bootctl --esp-path=/efi --boot-path=/boot --no-variables update || true; fi; syslinux-install_update -i -a -m || true'
HOOK_EOF

### Kernel & Network Security Hardening (sysctl)
cat <<'SYSCTL_EOF' > "$TARGET_MNT/etc/sysctl.d/99-hardening.conf"
kernel.kptr_restrict = 2
kernel.dmesg_restrict = 1
kernel.printk = 3 3 3 3
kernel.unprivileged_bpf_disabled = 1
net.core.bpf_jit_harden = 2
kernel.yama.ptrace_scope = 1
kernel.kexec_load_disabled = 1
net.ipv4.conf.all.rp_filter = 1
net.ipv4.conf.default.rp_filter = 1
net.ipv4.conf.all.accept_redirects = 0
net.ipv4.conf.default.accept_redirects = 0
net.ipv6.conf.all.accept_redirects = 0
net.ipv6.conf.default.accept_redirects = 0
net.ipv4.conf.all.send_redirects = 0
net.ipv4.conf.default.send_redirects = 0
net.ipv4.icmp_echo_ignore_broadcasts = 1
net.ipv4.tcp_syncookies = 1
fs.protected_hardlinks = 1
fs.protected_symlinks = 1
fs.protected_fifos = 2
fs.protected_regular = 2
SYSCTL_EOF

### Strict Default-Drop nftables Firewall
cat <<'NFT_EOF' > "$TARGET_MNT/etc/nftables.conf"
#!/usr/sbin/nft -f
flush ruleset

table inet filter {
    chain input {
        type filter hook input priority filter; policy drop;
        iif "lo" accept
        ct state established,related accept
        ct state invalid drop
        ip protocol icmp icmp type { echo-request, destination-unreachable, time-exceeded } accept
        ip6 nexthdr icmpv6 icmpv6 type { echo-request, destination-unreachable, packet-too-big, time-exceeded, parameter-problem, nd-router-advert, nd-neighbor-solicit, nd-neighbor-advert } accept
    }
    chain forward {
        type filter hook forward priority filter; policy drop;
    }
    chain output {
        type filter hook output priority filter; policy accept;
    }
}
NFT_EOF

### SSH Hardening
mkdir -p "$TARGET_MNT/etc/ssh/sshd_config.d"
cat <<'SSH_EOF' > "$TARGET_MNT/etc/ssh/sshd_config.d/99-hardening.conf"
PermitRootLogin no
PasswordAuthentication no
PermitEmptyPasswords no
X11Forwarding no
MaxAuthTries 3
SSH_EOF

### Create /home/user/.xinitrc and /home/user/.xsession before chroot
mkdir -p "$TARGET_MNT/home/user"
cat <<'XINIT_EOF' > "$TARGET_MNT/home/user/.xinitrc"
#!/bin/sh
exec stackwm
XINIT_EOF

arch-chroot "$TARGET_MNT" /bin/sh <<'EOF'
    set -euo pipefail
    ln -sf /usr/share/zoneinfo/America/Detroit /etc/localtime
    hwclock --systohc
    locale-gen
    mkinitcpio -P

    if [ -d /sys/firmware/efi/efivars ]; then
        bootctl --esp-path=/efi --boot-path=/boot --variables=true install || true
    else
        bootctl --esp-path=/efi --boot-path=/boot --no-variables install || true
    fi
    syslinux-install_update -i -a -m

    systemctl disable sshd.service
    systemctl enable dbus.service
    systemctl enable NetworkManager.service
#   systemctl enable bluetooth.service
    systemctl enable nftables.service
#   systemctl enable syslog-ng@default.service
    systemctl enable good-rules.service
    systemctl enable xdm-archlinux.service
#   systemctl enable polkit.service
#   systemctl enable rtkit.service
#   systemctl enable auditd.service
    systemctl enable systemd-timesyncd.service
#   systemctl enable fstrim.timer

    chown -R user:user /home/user
    echo 'exec stackwm' > /home/user/.xinitrc
    ln -sf /home/user/.xinitrc /home/user/.xsession
    chown -h user:user /home/user/.xsession
    chmod 755 /home/user/.xsession

    chmod 755 /opt
    chmod -R 755 /opt/stackwm
    ln -sf /opt/stackwm/bin/legacy_stackwm /usr/bin/stackwm
    chmod 755 /usr/bin/stackwm

    # Copy the kernel and initramfs images to /efi
    cp -a /boot/loader /efi/
    cp /boot/initramfs-linux-lts*.img /efi/
    cp /boot/vmlinuz-linux-lts /efi/

    bootctl --esp-path=/efi --boot-path=/boot --variables=true install
    syslinux-install_update -iam
EOF

### ------------------------------------------------------------------------------
### Installation finalized!
### ------------------------------------------------------------------------------
printf '\n===================================================================\n'
printf '=       System synced to disk... Installation complete!            =\n'
printf '====================================================================\n'

### ------------------------------------------------------------------------------
### Final Unmount & LUKS Close
### ------------------------------------------------------------------------------
cleanup_mounts
printf '\n==> All filesystems unmounted and LUKS containers closed. Safe to reboot!\n'
