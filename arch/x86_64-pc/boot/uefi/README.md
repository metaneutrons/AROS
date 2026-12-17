# AROS x86-64 EFI boot experiment

BOOTX64.EFI starts the native PC SMP kernel in long mode. The application
reads the original kernel.xz and five version 1 .pkg.xz files from its FAT
volume. It links the shared AROS ELF loader directly into the EFI image,
relocates the modules and builds the kernel tag list from the EFI memory
map, system table and GOP framebuffer. The live CD supplies SYS:.

The handoff installs an identity map and a temporary GDT, selects a new
stack and calls the kernel with the tags and AROS boot magic. It clears
CR0.WP after leaving firmware because early kernel setup writes through
read-only mappings, as in the existing PC boot path. The kernel replaces
the initial page tables.

## Native EFI live ISO

### UEFI only

Configure a separate build directory with the usual toolchain options
and `--target=pc-x86_64 --enable-target-variant=smp --with-bootloader=uefi`.
Install xorriso, xz, mtools (mformat and mcopy) and the EFI compiler
tools listed below. For an offline build set `AROS_XZ_EMBEDDED` to
the absolute path of a Git clone containing the pinned revision.

```sh
src=/path/to/AROS/arch/x86_64-pc/boot/uefi
gmake
gmake bootiso
python3 "$src/check-iso.py" --uefi-only distfiles/aros-smp-pc-x86_64.iso
```

When using an existing LLVM cross compiler, the default make target
may try to rebuild host LLVM for the runtime libraries. To build the
system with the installed runtimes instead, run these targets in order
in place of the first `gmake` above.

```sh
for target in boot workbench-complete workbench compiler-stdc compiler-stdcio \
              compiler-posixc external-openurl demos
do
    gmake "$target" || exit 1
done
```

The boot target builds the PC kernel packages without the 32-bit
Multiboot bootstrap or GRUB. The ISO target compiles BOOTX64.EFI
and creates one UEFI El Torito entry. The GPT protective MBR has
no boot code. Write the same image to optical media or a USB stick.
DOS checks the x86_64 signature in `AROS.boot` at the volume root.

### Installing the UEFI-only build on a blank QEMU disk

Create a new raw disk with `qemu-img create -f raw disk.raw 4G`. Attach
it as the primary IDE disk and boot the ISO under x86-64 OVMF. Use a
writable copy of the firmware variable store.

1. Open InstallAROS. Select the blank disk, GPT, Create EFI ESP and
   DH0. Complete partitioning and reboot from the ISO.
2. Run InstallAROS again. Use the existing AROS partitions, select the
   core system and UEFI bootloader, and format the new system partition.
   Select Format on the **new, empty** ESP and enable boot file copying.
   The native installer disables formatting on a mounted ESP.
3. Finish the installation and shut down QEMU. Check the ESP against
   the ISO. For the default blank disk with 512-byte sectors the ESP
   begins at LBA 2048. Adjust the byte offset for other layouts.

```sh
python3 "$src/check-iso.py" --uefi-only --installed disk.raw@@1048576 "$iso"
```

4. Start a new QEMU process with a fresh copy of the firmware variables
   and only the IDE disk attached. The firmware should find
   `EFI/BOOT/BOOTX64.EFI` without a saved boot entry. After Wanderer
   starts, run `CD SYS:`, `Version` and `Info` in a shell to verify the
   system volume and the empty CD drive.

The installer copies the configured kernel and modules, then the menu
configuration and the fallback loader. It obtains the file list from
`modules.default` at build time. Keep these ESP files in sync when
updating the installed system. The UEFI-only partitioner reserves no
BIOS boot partition.

### Using an existing EFI system partition

On a nonempty ESP the UEFI-only installer puts the loader, configuration
and boot files under `EFI/AROS/`. It requires a new directory. A previous
installation or a partial copy there must be reviewed before retrying.
The installed loader opens `EFI/AROS/aros.cfg` and resolves the module
paths relative to that directory. The ISO also contains this installer
binary, separate from the live boot image.

The installer preserves the fallback loader and other boot managers'
menus. As an alternative to the firmware entry, select
`\EFI\AROS\BOOTX64.EFI` manually or configure the existing manager. For example,
a systemd-boot entry in `loader/entries/aros.conf` can contain

```text
title AROS
efi /EFI/AROS/BOOTX64.EFI
```

For regression testing, snapshot the disk **before** installation.
Use the existing AROS partitions option with a disposable DH0 and the
existing ESP. Leave ESP formatting off. After shutting down, compare
the two images before adding any menu entry. Example for LBA 2048 on
512-byte sectors

```sh
python3 "$src/check-iso.py" --uefi-only --before before.raw@@1048576 \
    --installed after.raw@@1048576 "$iso"
```

Boot the original default system before and after the install. Then
select the AROS loader and verify SYS: with the ISO removed.

### Firmware boot registration

After copying the native loader to a GPT partition, InstallAROS uses
EFI runtime services to create an active AROS entry with the partition
number, starting LBA, length, unique GPT partition GUID and the actual
loader path. It appends the new number to BootOrder without changing
the prior entries or BootNext. An identical entry in BootOrder is reused.
If writing BootOrder fails, the installer attempts to remove only its new
variable. A warning gives the manual boot path if registration fails.

To check a new registration under QEMU, keep a writable OVMF variable
store across launches. Snapshot it after the installer ISO has booted
and again after installation, before rebooting or removing the ISO.
Firmware can remove unused entries and change the DVD entry on restart.
For the 512-byte-sector test disk use

```sh
virt-fw-vars -i pre.fd --output-json pre.json
virt-fw-vars -i post.fd --output-json post.json
python3 "$src/check-boot-order.py" --shared pre.json post.json disk.raw
```

Omit `--shared` for an empty ESP. Use `--partition N` for a GPT slot other
than 1. Boot once without input to verify the existing default, then
select AROS in the firmware boot manager with the ISO removed.

### Hybrid BIOS and UEFI

For a GRUB2 or GRUB2 graphics build with XZ boot files, use
`gmake bootiso AROS_NATIVE_UEFI=yes` to combine the existing BIOS
loader with native UEFI. Omit `--uefi-only` from the checker command.
The default PC build still uses the original GRUB recipe.

### Image layout and tests

The UEFI entry uses a 16 MiB FAT image, also exposed as the EFI system
partition in the GPT. The ISO and FAT roots contain matching copies of
`EFI/BOOT/BOOTX64.EFI` and `aros.cfg`. The ISO recipe generates the
kernel and module paths in each entry from `../modules.default` in the
same order as GRUB. It stages the files outside the shared AROS tree.
The checker verifies the boot catalog and compares the loader, configuration
and configured module files on the two filesystems.

For automated QEMU validation, use a disposable staging tree.
For hybrid images only, add `debug=serial` to the default BIOS kernel
arguments in grub.cfg. Put the following commands in `S/User-Startup`
before packaging the test ISO. The regular recipe adds no test commands.

```
Echo >DEBUG: "AROS-ISO-SHELL-OK"
SYS:Tools/ShowConfig >DEBUG:
Version >DEBUG:
```

```sh
python3 "$src/smoke.py" --uefi-only /path/to/test.iso \
    /path/to/edk2-x86_64-code.fd /path/to/edk2-i386-vars.fd
```

The UEFI-only test runs OVMF once each with CD, EHCI and xHCI.
For hybrid testing, replace `--uefi-only` with `--iso` for CD or
`--usb` to attach the image
as a removable USB disk on an EHCI controller. Use `--xhci` to test
the same disk on an xHCI controller. Each hybrid test boots OVMF
and SeaBIOS with only the selected medium and checks the startup
marker, loader identity reported by ShowConfig and Workbench version.
The USB disk uses a temporary write overlay.

For USB boot, the mass-storage class must recognize the hybrid disk
as a whole-device CD filesystem. The GPT exposes the firmware partition
but it contains only boot files. The probe expects 512-byte sectors,
the xorriso Gap0 mapping at LBA 64, the AROS Live CD volume identifier
and an El Torito boot record. A different partition layout requires
retesting this path.

## Standalone build and run

Use an empty output directory, the generated headers of an LLVM pc-x86_64
SMP build and its matching ISO. Use absolute paths. The host needs Clang
with COFF support, lld-link, Git, tar, xxd, xorriso, Python 3 with lzma, QEMU
and OVMF.

The build fetches a pinned revision of [XZ Embedded](https://github.com/tukaani-project/xz-embedded)
under 0BSD. For offline builds pass an absolute path to a local clone
containing that revision as the third argument to build.sh. The build
exports the source and license into xz-src in the output directory.

```sh
src=/path/to/AROS/arch/x86_64-pc/boot/uefi
"$src/build.sh" /path/to/build/bin/pc-x86_64-smp/gen /path/to/AROS-nightly-smp.iso
python3 "$src/smoke.py" /path/to/edk2-x86_64-code.fd /path/to/edk2-i386-vars.fd
```

The test uses QEMU TCG, four CPUs, fresh OVMF variables and a FAT snapshot.
The data ISO omits the EFI boot files, GRUB, the PC bootstrap and the El
Torito boot catalog. At 512 and 256 MiB the test checks the direct handoff,
six successful decompressions, four usable APICs and shell output from Echo
and Version. A third boot uses uncompressed files at 256 MiB.

Disposable FAT copies exercise a missing filesystem package, a truncated
base package and a malformed kernel. XZ tests cover a bad block CRC,
a truncated footer, concatenated streams, oversized output and a missing
block check. Each must fail before the handoff. The bad CRC case also
provides a valid uncompressed kernel to check the fallback policy.

## Boot menu

The supplied configuration selects the first entry after three seconds.
The second entry adds `nomonitors` to skip disk-based display drivers.
Both use the same SMP files. In the UEFI text console, Up and Down move
the selection and wrap around. The first key stops the countdown.
Press Enter to boot or E to edit the selected arguments for one boot.
Left, Right, Home, End, Backspace and Delete work in the editor. Enter
boots with the edited line. Esc discards it and returns to the menu.
The loader never writes the configuration back to the volume.

The QEMU tests send keys through the emulated keyboard and verify the
resulting arguments with ShowConfig. Tests also cover a non-first
default, automatic startup, cancellation and skipping the menu.

## Boot configuration

Edit `aros.cfg` in the root of the EFI FAT volume. The build copies the
[default file](aros.cfg) there and embeds the same configuration in the
EFI executable for volumes without this file. A present but invalid file
stops the boot with a serial diagnostic.

Use ASCII text up to 8192 bytes. Blank lines and lines starting with
`#` after optional whitespace are ignored. LF and CRLF both work.
Use lowercase directives with a space or tab before the value.

* `default N` chooses an entry by number, starting at 1. The default is 1.
* `timeout N` sets 0 to 300 seconds. Zero boots immediately. Named entries
  default to five seconds. Put both global settings before the entries.
* `entry title` begins a self-contained boot entry. Use up to 12 entries
  with unique titles of up to 60 printable characters. Each entry has
  its own kernel, modules and arguments. The original single profile
  without an entry heading still boots immediately unless a timeout is set.
* `kernel path` selects one ELF kernel. It must precede all modules.
* `module path` adds a version 1 package or a single relocatable ELF
  object in file order. The limit is 64 files including the kernel.
* `args text` supplies the kernel command line once. Omitting it gives
  an empty command line. Keep `debug=serial` for the serial smoke tests.

Paths are relative to the FAT root. Use forward slashes for directories
and at most 240 characters. Spaces within a path are literal. Use no
quotes, drive names or dot components. An explicit lowercase `.xz`
suffix requires that exact compressed file. For other names the loader
tries the compressed variant and falls back as described below.

The custom QEMU case relocates the kernel, splits one ELF member out
of the USB package and checks the additional argument through the
running system's ShowConfig command. Other cases check missing and
invalid configuration files. Run the standalone parser tests with

```sh
clang -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    "$src/config.c" "$src/test_config.c" -o test-config
./test-config
```

## Compression

The loader tries the .xz name first and opens the plain file only when
the compressed file is absent. It accepts a single LZMA2 stream with
CRC32 and requires the decoder to consume the whole file. XZ_SINGLE uses
the output as its dictionary. The compressed input and decoder state are
released after each file. Each input is limited to 16 MiB.

## Limits

Use trusted local images only. The parser checks package boundaries and
ELF section extents. It relies on the shared loader for relocation and
assumes valid symbol and relocation records. The configured files must fit
in a 16 MiB staging area with at most 512 modules. Kickstart and the
transition tables are allocated below 2 GiB. Transition memory remains
reserved. The test assumes four-level paging, COM1 and a 32-bit RGB or
BGR GOP mode. It uses private EFI declarations and a COFF type adapter
for the generated AROS headers. Physical hardware, Secure Boot,
and 32-bit EFI are outside this test.
