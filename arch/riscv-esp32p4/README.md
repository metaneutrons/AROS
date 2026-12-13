# AROS on the ESP32-P4

The `esp32p4-riscv` target brings up the two HP harts of the ESP32-P4
in machine mode on the Guition JC1060P470C. It starts Exec and the
resident timer device and provides diagnostics through USB Serial/JTAG.
It uses the shared native RISC-V context switch and trap entry, with a
platform adapter for the ESP32-P4 interrupt controller and system timer.

## Building the boot core

Use the GNU AROS RISC-V toolchain with RV32IMAFC and the ILP32F ABI,
GNU make 4, Python 3 and Espressif's esptool 5. The commands below run
from a dedicated build directory. Set `AROS_SRC` to the source directory
and `RISCV_AROS_TOOLCHAIN` to the toolchain installation prefix. On hosts
that ship an older `make`, put GNU make 4 on `PATH` as `make` for the
MetaMake sub-builds.

```sh
"$AROS_SRC/configure" --target=esp32p4-riscv --with-aros-toolchain=yes \
    --with-aros-toolchain-install="$RISCV_AROS_TOOLCHAIN"
make P4_BOARD=jc1060p470c-v2 kernel-esp32p4-riscv
```

The target produces `bin/esp32p4-riscv-smp/gen/rom/boot/aros-esp32p4.bin`.
The build checks that code used while PSRAM or its cache is unavailable
is resident in internal SRAM. It also checks the image against the
1 MiB application partition limit in the default factory layout. The
[A/B boot profile](bootloader/README.md) bundles the kernel and BSP
into each OTA image.

## Guition SD distribution

Use a fresh build directory configured as above. Use the same profile
on every make invocation in that directory.

```sh
make P4_PROFILE=guition kernel-distribution-esp32p4-riscv
```

This selects the JC1060 GPIO0-reset wiring (`jc1060p470c-v2`), automatic
JD9165 detection, Wi-Fi, the desktop on SD and 16 MiB A/B flash. The
same `aros-esp32p4.bin` contains both the kernel and its BSP and fits
either 5 MiB OTA slot (0x40000 or 0x540000). Install it in the inactive
slot. The 64 MiB `aros-desktop-sd.img` is separate. Both files are under
`bin/esp32p4-riscv-smp/AROS/boot/esp32p4-smp/`. The bootloader, partition
table and recovery volume are separate from an OTA update.

V2 has passed a cold boot with display and touch. The same image still
needs testing on a labelled V1 panel with compatible wiring.

## Guition panel selection

By default, `P4_PANEL=board` uses the panel specified by `P4_BOARD`.
To use one image for either JD9165 panel on the same GPIO0-reset wiring,
add `P4_PANEL=auto` to the make command in a fresh build directory.
Keep the board setting for the physical wiring, including SDIO and Wi-Fi.
The board name still describes that setting.

Before sending either initialisation table, the kernel reads page 1
register 0x0d and page 0x0a register 2 twice. The console must show two
identical JD9165 factory pairs followed by the selected panel and horizontal
back porch. V1 uses D8/6F and 160 pixels, V2 uses 99/4F and 136 pixels.
Read errors, inconsistent samples and unknown values disable the display.
The porch is programmed by the host and cannot identify the panel.

Run the selector test from this directory on the build host:

```sh
for mode in auto P4_JC1060_PANEL_V1 P4_JC1060_PANEL_V2; do
    flags=
    if [ "$mode" != auto ]; then flags="-D$mode=1"; fi
    cc -std=c11 -Wall -Wextra -Werror $flags tests/test-jd9165.c -o /tmp/test-jd9165 &&
        /tmp/test-jd9165 || exit 1
done
```

For hardware qualification, test the same image on labelled V1 and V2
units after power removal and warm resets. Check the console results
against the labels and inspect both screen edges, colours and stability.
A framebuffer capture alone cannot verify the physical timing.

## Guition boot check

The ESP32-P4 revision 1.x on the Guition uses the existing Espressif
second-stage bootloader. The development layout uses a 16 MiB flash and
a 1 MiB factory application partition at `0x20000`. Confirm the actual
partition layout and back up the running application before replacing
it. The core is an application image for that partition.

The P4 USB Serial/JTAG connector carries the console. After a reset,
look for the PSRAM size, the Exec cold-start message and a successful
`timer.device` VBlank request from each hart. The core remains running
with serial diagnostics and no DOS shell.

## DMA buffer alignment

On the P4, a device writing into RAM must own complete cache lines for
the whole transfer. Use 64-byte alignment in internal SRAM and 128-byte
alignment in PSRAM, including the end of the range. If necessary, the
driver can use an aligned bounce buffer for an unaligned destination.

Check the address and length returned by `CachePreDMA()` before
programming the device. It returns a null address and zero length if it
cannot prepare any bytes. It can also return a shorter contiguous range
at a memory boundary or before a partial cache line. For device writes,
pass the same accepted range to `CachePostDMA()`, even if the device
actually wrote fewer bytes. Keep the CPU out of those lines until the
post-DMA invalidate completes. Device reads do not require alignment.

With `CacheClearE()`, `CACRF_InvalidateD` discards exclusively owned,
aligned data cache lines. Combining it with `CACRF_ClearD` writes back
before discarding. If a discard is refused, the requested data
writeback or instruction clear still runs. Only length `~0` requests a
whole-cache clear. Range and whole-cache maintenance release the cache
lock between chunks of up to 64 KiB.
