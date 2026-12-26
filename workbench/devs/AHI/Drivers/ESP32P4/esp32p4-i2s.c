/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: I2S0 transmitter of the ESP32-P4, fed by AHB DMA.
*/

/*
 * I2S0 is the clock master: MCLK, BCLK and WS come from it, 16 bits per
 * slot, two slots, Philips format. AHB DMA channel 0 (its transmit half)
 * reads the ring. Nothing else in the system uses either block.
 *
 * The register layout is that of chip revisions before 3, as ESP-IDF 6.0.1
 * describes it (soc/esp32p4/register/hw_ver1).
 */

#include <aros/debug.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <proto/exec.h>
#include <proto/kernel.h>

#include "DriverData.h"

#define HPPERIPH0               0x50000000UL
#define HPPERIPH1               0x500C0000UL

/* System clocks and resets. Other drivers' bits are in the same registers. */
#define CLKRST                  (HPPERIPH1 + 0x26000)
#define SOC_CLK_CTRL1           (CLKRST + 0x18)
#define  AHB_PDMA_SYS_CLK_EN    (1UL << 3)
#define SOC_CLK_CTRL2           (CLKRST + 0x1C)
#define  I2S0_APB_CLK_EN        (1UL << 14)
#define PERI_CLK_CTRL13         (CLKRST + 0x4C)
#define  I2S0_TX_CLK_EN         (1UL << 10)
#define  I2S0_TX_CLK_SRC_M      (3UL << 11)     /* 0: the 40 MHz crystal */
#define  I2S0_TX_DIV_N_S        13
#define  I2S0_TX_DIV_N_M        (0xFFUL << I2S0_TX_DIV_N_S)
#define  I2S0_TX_DIV_X_S        21
#define  I2S0_TX_DIV_X_M        (0x1FFUL << I2S0_TX_DIV_X_S)
#define PERI_CLK_CTRL14         (CLKRST + 0x50)
#define  I2S0_TX_DIV_Y_S        0
#define  I2S0_TX_DIV_Z_S        9
#define  I2S0_TX_DIV_YN1        (1UL << 18)
#define  I2S0_TX_DIV_M          0x7FFFFUL
#define  I2S0_MST_CLK_SEL       (1UL << 19)     /* MCLK pad: transmitter's */
#define HP_RST_EN1              (CLKRST + 0xC4)
#define  RST_EN_AHB_PDMA        (1UL << 1)
#define HP_RST_EN2              (CLKRST + 0xC8)
#define  RST_EN_I2S0_APB        (1UL << 4)
#define LP_HP_CLK_CTRL          (0x50110000UL + 0x1000 + 0x40)
#define  HP_PAD_I2S0_MCLK_EN    (1UL << 12)
#define XTAL_HZ                 40000000UL

#define I2S0                    (HPPERIPH1 + 0x6000)
#define I2S_INT_ENA             (I2S0 + 0x14)
#define I2S_TX_CONF             (I2S0 + 0x24)
#define  TX_RESET               (1UL << 0)
#define  TX_FIFO_RESET          (1UL << 1)
#define  TX_START               (1UL << 2)
#define  TX_STOP_EN             (1UL << 4)
#define  TX_UPDATE              (1UL << 8)
#define  TX_PCM_BYPASS          (1UL << 12)
#define  TX_MSB_SHIFT           (1UL << 13)
#define  TX_BCK_NO_DLY          (1UL << 14)
#define  TX_LEFT_ALIGN          (1UL << 15)
#define  TX_TDM_EN              (1UL << 19)
#define  TX_BCK_DIV_S           21
#define I2S_TX_CONF1            (I2S0 + 0x2C)
#define  TX_WS_WIDTH_S          0
#define  TX_BITS_MOD_S          14
#define  TX_HALF_SAMPLE_S       19
#define  TX_CHAN_BITS_S         27
#define I2S_TX_PCM2PDM_CONF     (I2S0 + 0x40)
#define  TX_PCM2PDM_CONV_EN     (1UL << 25)
#define I2S_TX_TDM_CTRL         (I2S0 + 0x54)
#define  TX_TOT_CHAN_S          16

/* MCLK is 256 times the rate, BCLK 2 * 16 times */
#define MCLK_FS                 256
#define SLOT_BITS               16
#define BCLK_DIV                (MCLK_FS / (2 * SLOT_BITS))
#define TX_CONF_STD             (TX_STOP_EN | TX_PCM_BYPASS | TX_MSB_SHIFT | \
                                 TX_BCK_NO_DLY | TX_LEFT_ALIGN | TX_TDM_EN | \
                                 ((BCLK_DIV - 1UL) << TX_BCK_DIV_S))

#define AHBDMA                  (HPPERIPH0 + 0x85000)
#define DMA_OUT_INT_ST          (AHBDMA + 0x34)
#define DMA_OUT_INT_ENA         (AHBDMA + 0x38)
#define DMA_OUT_INT_CLR         (AHBDMA + 0x3C)
#define  DMA_OUT_EOF            (1UL << 1)
#define DMA_MISC_CONF           (AHBDMA + 0x64)
#define  DMA_REG_CLK_EN         (1UL << 3)
#define DMA_OUT_CONF0           (AHBDMA + 0xD0)
#define  DMA_OUT_RST            (1UL << 0)
#define  DMA_OUT_EOF_POPPED     (1UL << 3)      /* EOF: left the FIFO */
#define DMA_OUT_CONF1           (AHBDMA + 0xD4)
#define DMA_OUT_LINK            (AHBDMA + 0xE0)
#define  DMA_LINK_STOP          (1UL << 0)
#define  DMA_LINK_START         (1UL << 1)
#define DMA_OUT_EOF_DESC        (AHBDMA + 0xE8)
#define DMA_OUT_PERI_SEL        (AHBDMA + 0x100)
#define  DMA_PERI_I2S0          3
#define  DMA_PERI_NONE          0x3F
#define DMA_OUT_LINK_ADDR       (AHBDMA + 0x3B8)
#define DMA_MEM_START           (AHBDMA + 0x3C4)
#define DMA_MEM_END             (AHBDMA + 0x3C8)

/* PSRAM through internal SRAM */
#define DMA_REACH_START         0x40000000UL
#define DMA_REACH_END           0x4FFC0000UL

/* Pads */
#define GPIO                    (HPPERIPH1 + 0x20000)
#define GPIO_OUT_SET(n)         (GPIO + ((n) < 32 ? 0x08 : 0x14))
#define GPIO_OUT_CLEAR(n)       (GPIO + ((n) < 32 ? 0x0C : 0x18))
#define GPIO_ENABLE_SET(n)      (GPIO + ((n) < 32 ? 0x24 : 0x30))
#define GPIO_ENABLE_CLEAR(n)    (GPIO + ((n) < 32 ? 0x28 : 0x34))
#define GPIO_FUNC_OUT(n)        (GPIO + 0x558 + (n) * 4)
#define  FUNC_OUT_M             0xFFFUL
#define  FUNC_OUT_OEN_GPIO      (1UL << 10)     /* enable: GPIO_ENABLE */
#define  FUNC_OUT_GPIO          256UL
#define IOMUX(n)                (HPPERIPH1 + 0x21000 + 4 + (n) * 4)
#define  IOMUX_PULL_M           (3UL << 7)
#define  IOMUX_FUNC_M           (7UL << 12)
#define  IOMUX_FUNC_GPIO        (1UL << 12)
#define SIG_BCLK_OUT            25
#define SIG_MCLK_OUT            26
#define SIG_WS_OUT              27
#define SIG_SD_OUT              28

/* The DMA's interrupt, and the CLIC line it goes to on CPU 0 */
#define INTMTX(cpu, source)     (HPPERIPH1 + 0x16000 + (cpu) * 0x800UL \
                                 + (source) * 4)
#define INTMTX_LINE_M           0x3FUL
#define INTMTX_SOURCES          128
#define DMA_OUT_SOURCE          59
#define DMA_OUT_LINE            27

struct P4AudioDesc {
    ULONG               control;
    ULONG              *buffer;
    struct P4AudioDesc *next;
};
#define DESC_SIZE_S             0
#define DESC_LENGTH_S           12
#define DESC_EOF                (1UL << 30)
#define DESC_OWNER_DMA          (1UL << 31)
/* The length has 12 bits and the FIFO takes whole words */
#define DESC_MAX_BYTES          4092UL
#define DESC_COUNT(bytes)       (((bytes) + DESC_MAX_BYTES - 1) / DESC_MAX_BYTES)

/* The L2 cache's. Buffers and descriptors must not share a line with
 * anything else, or with each other. */
#define CACHE_LINE              128UL
#define LINES(bytes)            (((bytes) + CACHE_LINE - 1) & ~(CACHE_LINE - 1))

static inline ULONG rd(IPTR reg)
{
    ULONG value = *(volatile ULONG *) reg;

    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return value;
}

static inline void wr(IPTR reg, ULONG value)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    *(volatile ULONG *) reg = value;
}

/* Not to be interrupted by another user of the same register on this CPU.
 * There is no lock that covers the other one; all users of the clock
 * registers live with that. */
static void update(IPTR reg, ULONG clear, ULONG set)
{
    Disable();
    wr(reg, (rd(reg) & ~clear) | set);
    (void) rd(reg);
    Enable();
}


/******************************************************************************
** The ring *******************************************************************
******************************************************************************/

static BOOL write_back(APTR address, ULONG bytes)
{
    ULONG length = LINES(bytes);

    return CachePreDMA(address, &length, DMA_ReadFromRAM) != NULL
           && length >= LINES(bytes);
}

BOOL p4audio_ring_alloc(struct P4AudioRing *ring, ULONG frames)
{
    ULONG bytes = frames * P4AUDIO_FRAME_BYTES;
    ULONG data = LINES(bytes);
    ULONG desc = LINES(DESC_COUNT(bytes) * sizeof(struct P4AudioDesc));
    ULONG size = (data + desc) * P4AUDIO_BUFFERS + CACHE_LINE;
    UBYTE *p;
    ULONG i;

    /* Internal SRAM if there is some: the display's DMA keeps the PSRAM
     * busy. The DMA reaches both. */
    ring->memory = AllocVec(size, MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR);
    if (ring->memory == NULL)
        ring->memory = AllocVec(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (ring->memory == NULL)
        return FALSE;

    p = (UBYTE *) (((IPTR) ring->memory + CACHE_LINE - 1) & ~(CACHE_LINE - 1));
    for (i = 0; i < P4AUDIO_BUFFERS; i++) {
        ring->desc[i] = (struct P4AudioDesc *) p;
        p += desc;
        ring->data[i] = (ULONG *) p;
        p += data;
    }
    ring->frames = frames;

    for (i = 0; i < P4AUDIO_BUFFERS; i++) {
        if (!p4audio_ring_queue(ring, i, frames)) {
            p4audio_ring_free(ring);
            return FALSE;
        }
    }
    return TRUE;
}

void p4audio_ring_free(struct P4AudioRing *ring)
{
    FreeVec(ring->memory);
    ring->memory = NULL;
}

BOOL p4audio_ring_queue(struct P4AudioRing *ring, ULONG slot, ULONG frames)
{
    struct P4AudioDesc *desc = ring->desc[slot];
    ULONG *data = ring->data[slot];
    ULONG bytes = frames * P4AUDIO_FRAME_BYTES;
    ULONG count = DESC_COUNT(bytes);
    BOOL ok = write_back(data, bytes);

    while (bytes != 0) {
        ULONG part = bytes > DESC_MAX_BYTES ? DESC_MAX_BYTES : bytes;

        bytes -= part;
        desc->buffer = data;
        desc->control = (part << DESC_SIZE_S) | (part << DESC_LENGTH_S)
                        | (bytes == 0 ? DESC_EOF : 0) | DESC_OWNER_DMA;
        desc->next = bytes != 0 ? desc + 1
                     : ring->desc[(slot + 1) % P4AUDIO_BUFFERS];
        data += part / sizeof(ULONG);
        desc++;
    }
    return write_back(ring->desc[slot], count * sizeof(struct P4AudioDesc))
           && ok;
}

LONG p4audio_ring_playing(const struct P4AudioRing *ring)
{
    IPTR ended = rd(DMA_OUT_EOF_DESC);
    ULONG i;

    for (i = 0; i < P4AUDIO_BUFFERS; i++) {
        if (ended >= (IPTR) ring->desc[i] && ended < (IPTR) ring->data[i])
            return (i + 1) % P4AUDIO_BUFFERS;
    }
    return -1;
}


/******************************************************************************
** I2S and DMA ****************************************************************
******************************************************************************/

static void pad_output(LONG gpio, ULONG signal)
{
    if (gpio < 0)
        return;
    update(GPIO_FUNC_OUT(gpio), FUNC_OUT_M, signal | FUNC_OUT_OEN_GPIO);
    update(IOMUX(gpio), IOMUX_FUNC_M | IOMUX_PULL_M, IOMUX_FUNC_GPIO);
    wr(GPIO_ENABLE_SET(gpio), 1UL << (gpio & 31));
}

static void pad_release(LONG gpio)
{
    if (gpio < 0)
        return;
    wr(GPIO_ENABLE_CLEAR(gpio), 1UL << (gpio & 31));
    update(GPIO_FUNC_OUT(gpio), FUNC_OUT_M, FUNC_OUT_GPIO | FUNC_OUT_OEN_GPIO);
}

void p4audio_amplifier(const struct P4BoardAudio *board, BOOL on)
{
    LONG gpio = board->ba_Amplifier;
    BOOL high = on ? board->ba_AmplifierOn : !board->ba_AmplifierOn;

    if (gpio < 0)
        return;
    /* The level first, so that the pad never shows the other one */
    wr(high ? GPIO_OUT_SET(gpio) : GPIO_OUT_CLEAR(gpio), 1UL << (gpio & 31));
    pad_output(gpio, FUNC_OUT_GPIO);
}

void p4audio_i2s_open(const struct P4BoardAudio *board)
{
    update(SOC_CLK_CTRL1, 0, AHB_PDMA_SYS_CLK_EN);
    update(HP_RST_EN1, RST_EN_AHB_PDMA, 0);
    update(DMA_MISC_CONF, 0, DMA_REG_CLK_EN);
    wr(DMA_MEM_START, DMA_REACH_START);
    wr(DMA_MEM_END, DMA_REACH_END);

    update(SOC_CLK_CTRL2, 0, I2S0_APB_CLK_EN);
    update(HP_RST_EN2, 0, RST_EN_I2S0_APB);
    update(HP_RST_EN2, RST_EN_I2S0_APB, 0);
    wr(I2S_INT_ENA, 0);
    update(LP_HP_CLK_CTRL, 0, HP_PAD_I2S0_MCLK_EN);

    pad_output(board->ba_MCLK, SIG_MCLK_OUT);
    pad_output(board->ba_BCLK, SIG_BCLK_OUT);
    pad_output(board->ba_WS, SIG_WS_OUT);
    pad_output(board->ba_DataOut, SIG_SD_OUT);
}

void p4audio_i2s_close(const struct P4BoardAudio *board)
{
    pad_release(board->ba_DataOut);
    pad_release(board->ba_WS);
    pad_release(board->ba_BCLK);
    pad_release(board->ba_MCLK);

    update(LP_HP_CLK_CTRL, HP_PAD_I2S0_MCLK_EN, 0);
    update(PERI_CLK_CTRL13, I2S0_TX_CLK_EN, 0);
    /* The two bus clocks stay on: a register access without them hangs. */
}

/*
 * MCLK is the crystal divided by N + b / a. The fraction switches between
 * two neighbouring dividers; the registers want it as x, y, z and yn1.
 */
void p4audio_i2s_rate(ULONG rate)
{
    ULONG mclk = rate * MCLK_FS;
    ULONG n = XTAL_HZ / mclk;
    ULONG rest = XTAL_HZ % mclk;
    ULONG a, best_a = 1, best_b = 0;
    ULONG x = 0, y = 0, z = 0, yn1 = 0;
    UQUAD best_error = rest;     /* times mclk * best_a */

    for (a = 2; a < 512 && best_error != 0; a++) {
        UQUAD want = (UQUAD) rest * a;
        ULONG b = (want + mclk / 2) / mclk;
        UQUAD have = (UQUAD) b * mclk;
        UQUAD error = want > have ? want - have : have - want;

        if (error * best_a < best_error * a) {
            best_error = error;
            best_a = a;
            best_b = b;
        }
    }
    if (best_b == best_a) {
        n++;
        best_b = 0;
    }
    if (best_b != 0) {
        yn1 = best_b * 2 > best_a;
        z = yn1 ? best_a - best_b : best_b;
        x = best_a / z - 1;
        y = best_a % z;
    }

    /* A small whole divider while the fraction changes piece by piece */
    update(PERI_CLK_CTRL13, I2S0_TX_CLK_SRC_M | I2S0_TX_DIV_N_M,
           I2S0_TX_CLK_EN | (2UL << I2S0_TX_DIV_N_S));
    update(PERI_CLK_CTRL14, I2S0_TX_DIV_M,
           I2S0_MST_CLK_SEL | (1UL << I2S0_TX_DIV_Y_S));
    update(PERI_CLK_CTRL13, I2S0_TX_DIV_X_M, 0);

    update(PERI_CLK_CTRL14, I2S0_TX_DIV_M,
           (yn1 ? I2S0_TX_DIV_YN1 : 0) | (z << I2S0_TX_DIV_Z_S)
           | (y << I2S0_TX_DIV_Y_S));
    update(PERI_CLK_CTRL13, I2S0_TX_DIV_X_M, x << I2S0_TX_DIV_X_S);
    update(PERI_CLK_CTRL13, I2S0_TX_DIV_N_M, n << I2S0_TX_DIV_N_S);
}

BOOL p4audio_i2s_start(struct P4AudioRing *ring)
{
    ULONG spins = 100000;

    wr(I2S_TX_CONF, TX_CONF_STD | TX_RESET);
    wr(I2S_TX_CONF, TX_CONF_STD);
    wr(I2S_TX_CONF1, ((SLOT_BITS - 1UL) << TX_WS_WIDTH_S)
       | ((SLOT_BITS - 1UL) << TX_BITS_MOD_S)
       | ((SLOT_BITS - 1UL) << TX_HALF_SAMPLE_S)
       | ((SLOT_BITS - 1UL) << TX_CHAN_BITS_S));
    wr(I2S_TX_TDM_CTRL, 3UL | (1UL << TX_TOT_CHAN_S));
    update(I2S_TX_PCM2PDM_CONF, TX_PCM2PDM_CONV_EN, 0);

    wr(DMA_OUT_INT_ENA, 0);
    wr(DMA_OUT_CONF0, DMA_OUT_EOF_POPPED | DMA_OUT_RST);
    wr(DMA_OUT_CONF0, DMA_OUT_EOF_POPPED);
    wr(DMA_OUT_CONF1, 0);
    wr(DMA_OUT_PERI_SEL, DMA_PERI_I2S0);
    wr(DMA_OUT_INT_CLR, ~0UL);
    wr(I2S_TX_CONF, TX_CONF_STD | TX_FIFO_RESET);
    wr(I2S_TX_CONF, TX_CONF_STD);
    wr(DMA_OUT_LINK_ADDR, (IPTR) ring->desc[0]);
    wr(DMA_OUT_LINK, DMA_LINK_START);

    /* The configuration crosses into the bit clock's domain; without the
     * clock this never ends */
    wr(I2S_TX_CONF, TX_CONF_STD | TX_UPDATE);
    while (rd(I2S_TX_CONF) & TX_UPDATE) {
        if (--spins == 0) {
            p4audio_i2s_stop();
            return FALSE;
        }
    }
    wr(I2S_TX_CONF, TX_CONF_STD | TX_START);
    wr(DMA_OUT_INT_ENA, DMA_OUT_EOF);
    return TRUE;
}

void p4audio_i2s_stop(void)
{
    wr(DMA_OUT_INT_ENA, 0);
    wr(I2S_TX_CONF, TX_CONF_STD);
    wr(DMA_OUT_LINK, DMA_LINK_STOP);
    wr(DMA_OUT_CONF0, DMA_OUT_EOF_POPPED | DMA_OUT_RST);
    wr(DMA_OUT_CONF0, DMA_OUT_EOF_POPPED);
    wr(DMA_OUT_PERI_SEL, DMA_PERI_NONE);
    wr(DMA_OUT_INT_CLR, ~0UL);
    (void) rd(DMA_OUT_INT_ST);
}


/******************************************************************************
** Interrupt ******************************************************************
******************************************************************************/

static void dma_interrupt(void *data, void *unused)
{
    ULONG status = rd(DMA_OUT_INT_ST);

    if (status != 0) {
        const struct P4AudioWake *wake = data;

        wr(DMA_OUT_INT_CLR, status);
        (void) rd(DMA_OUT_INT_ST);
        Signal(wake->task, wake->signals);
    }
}

/* The interrupt controller is per CPU, and a line is enabled on the one
 * that asks. */
struct irq_setup {
    struct P4AudioWake *wake;
    struct Task        *parent;
    APTR                handle;
    volatile BOOL       done;
};

static void irq_install(struct irq_setup *setup)
{
    struct Task *parent = setup->parent;
    BOOL free = TRUE;
    ULONG source;

    if ((rd(INTMTX(0, DMA_OUT_SOURCE)) | rd(INTMTX(1, DMA_OUT_SOURCE)))
        & INTMTX_LINE_M)
        free = FALSE;
    for (source = 0; source < INTMTX_SOURCES; source++) {
        if ((rd(INTMTX(0, source)) & INTMTX_LINE_M) == DMA_OUT_LINE)
            free = FALSE;
    }
    if (!free)
        bug("[ESP32P4 audio] interrupt line %d or its source is in use\n",
            DMA_OUT_LINE);
    else if (KrnGetCPUNumber() == 0) {
        setup->handle = KrnAddIRQHandler(DMA_OUT_LINE, dma_interrupt,
                                         setup->wake, NULL);
        if (setup->handle != NULL)
            wr(INTMTX(0, DMA_OUT_SOURCE), DMA_OUT_LINE);
    }

    /* The parent may be running on the other CPU: *setup is gone as soon
     * as it sees this. */
    Forbid();
    setup->done = TRUE;
    Signal(parent, SIGF_SINGLE);
}

APTR p4audio_irq_add(struct P4AudioWake *wake)
{
    struct irq_setup setup = { wake, FindTask(NULL), NULL, FALSE };
    APTR mask = KrnAllocCPUMask();

    if (mask == NULL)
        return NULL;
    KrnClearCPUMask(mask);
    KrnGetCPUMask(0, mask);

    /* The mask is the task's from here on, freed with it */
    if (NewCreateTask(TASKTAG_NAME, "ESP32-P4 audio interrupt setup",
                      TASKTAG_AFFINITY, mask,
                      TASKTAG_PC, irq_install,
                      TASKTAG_ARG1, &setup,
                      TAG_DONE)) {
        while (!setup.done)
            Wait(SIGF_SINGLE);
    } else
        KrnFreeCPUMask(mask);

    return setup.handle;
}

void p4audio_irq_remove(APTR irq)
{
    wr(DMA_OUT_INT_ENA, 0);
    wr(INTMTX(0, DMA_OUT_SOURCE), 0);
    (void) rd(INTMTX(0, DMA_OUT_SOURCE));
    KrnRemIRQHandler(irq);
}
