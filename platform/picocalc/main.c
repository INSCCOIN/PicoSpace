/* PicoCalc platform layer (Raspberry Pi Pico 2 / Pico 2 W, RP2350).
 *   LCD:      320x320 ST7365P/ILI9488-compatible on SPI1, RGB565
 *   Keyboard: STM32 "south bridge" on I2C1, address 0x1F
 * The LCD and keyboard code follows PicoMarket / CalcIDE, which run on this
 * hardware. Frames go out by DMA so the keyboard is polled while they send. */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/i2c.h"
#include "hardware/dma.h"
#include "hardware/structs/dma.h"
#include "hardware/sync.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/structs/qmi.h"
#include "../../src/platform.h"
#include "../../src/app.h"
#include "../../src/prof.h"
#include "ff.h"
#include "sd_spi.h"

/* ---------------- LCD ---------------- */
#define LCD_SPI   spi1
#define LCD_SCK   10
#define LCD_MOSI  11
#define LCD_MISO  12
#define LCD_CS    13
#define LCD_DC    14
#define LCD_RST   15

static inline void cs_lo(void) { gpio_put(LCD_CS, 0); }
static inline void cs_hi(void) { gpio_put(LCD_CS, 1); }
static void wr_cmd(uint8_t c) { gpio_put(LCD_DC, 0); spi_write_blocking(LCD_SPI, &c, 1); }
static void wr_dat(const uint8_t *d, size_t n) { if (!n) return; gpio_put(LCD_DC, 1); spi_write_blocking(LCD_SPI, d, n); }
static void reg(uint8_t c, const uint8_t *d, size_t n) { wr_cmd(c); wr_dat(d, n); }
#define REG(c, ...) do { static const uint8_t _d[] = { __VA_ARGS__ }; reg((c), _d, sizeof _d); } while (0)

static uint32_t lcd_hz(void) {
    uint32_t hz = clock_get_hz(clk_peri) / 4u;
    return hz > 37500000u ? 37500000u : hz;
}

static void lcd_init(void) {
    spi_init(LCD_SPI, lcd_hz());
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(LCD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(LCD_MISO, GPIO_FUNC_SPI);
    gpio_init(LCD_CS);  gpio_set_dir(LCD_CS, GPIO_OUT);
    gpio_init(LCD_DC);  gpio_set_dir(LCD_DC, GPIO_OUT);
    gpio_init(LCD_RST); gpio_set_dir(LCD_RST, GPIO_OUT);
    cs_hi();
    gpio_put(LCD_DC, 0);
    gpio_put(LCD_RST, 1); sleep_ms(10);
    gpio_put(LCD_RST, 0); sleep_ms(10);
    gpio_put(LCD_RST, 1); sleep_ms(150);

    cs_lo();
    REG(0xE0, 0x00,0x03,0x09,0x08,0x16,0x0A,0x3F,0x78,0x4C,0x09,0x0A,0x08,0x16,0x1A,0x0F);
    REG(0xE1, 0x00,0x16,0x19,0x03,0x0F,0x05,0x32,0x45,0x46,0x04,0x0E,0x0D,0x35,0x37,0x0F);
    REG(0xC0, 0x17, 0x15);
    REG(0xC1, 0x41);
    REG(0xC5, 0x00, 0x12, 0x80);
    REG(0x36, 0x48);                   /* MADCTL */
    REG(0x3A, 0x55);                   /* RGB565 */
    REG(0xB0, 0x00);
    REG(0xB1, 0xA0);
    wr_cmd(0x21);                      /* inversion on */
    REG(0xB4, 0x02);
    REG(0xB6, 0x02, 0x02, 0x3B);
    REG(0xB7, 0xC6);
    REG(0xE9, 0x00);
    REG(0xF7, 0xA9, 0x51, 0x2C, 0x82);
    wr_cmd(0x11);                      /* sleep out */
    cs_hi();
    sleep_ms(120);
    cs_lo();
    wr_cmd(0x29);                      /* display on */
    cs_hi();
    sleep_ms(20);
}

static int dma_ch = -1;
static volatile int sending;
static const uint16_t *sending_fb;
static void kbd_service(void);

/* Frames go out by DMA. plat_present starts the transfer and returns at once,
 * so the next frame's work that does not touch the framebuffer (movement,
 * star generation, the Milky Way glow) overlaps the ~50 ms the panel needs. */
void plat_wait(void) {
    if (!sending) return;
    uint32_t t0 = time_us_32();
    while (dma_channel_is_busy(dma_ch)) kbd_service();
    while (spi_is_busy(LCD_SPI)) tight_loop_contents();
    while (spi_is_readable(LCD_SPI)) (void)spi_get_hw(LCD_SPI)->dr;
    spi_get_hw(LCD_SPI)->icr = SPI_SSPICR_RORIC_BITS;
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    cs_hi();
    sending = 0;
    prof_acc[PF_WAIT] += time_us_32() - t0;
}

/* Rows the DMA has already read can be redrawn while it sends the rest. */
void plat_wait_rows(int y) {
    if (!sending) return;
    uintptr_t need = (uintptr_t)(sending_fb + (y + 1) * SCR_W);
    if (!dma_channel_is_busy(dma_ch) || (uintptr_t)dma_hw->ch[dma_ch].read_addr >= need) return;
    uint32_t t0 = time_us_32();
    while (dma_channel_is_busy(dma_ch) && (uintptr_t)dma_hw->ch[dma_ch].read_addr < need) kbd_service();
    prof_acc[PF_CHASE] += time_us_32() - t0;
}

void plat_present(const uint16_t *f) {
    uint8_t b[4];
    plat_wait();
    cs_lo();
    b[0] = 0; b[1] = 0; b[2] = (SCR_W - 1) >> 8; b[3] = (SCR_W - 1) & 255; reg(0x2A, b, 4);
    b[0] = 0; b[1] = 0; b[2] = (SCR_H - 1) >> 8; b[3] = (SCR_H - 1) & 255; reg(0x2B, b, 4);
    wr_cmd(0x2C);
    gpio_put(LCD_DC, 1);
    spi_set_format(LCD_SPI, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    if (dma_ch < 0) dma_ch = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(dma_ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, spi_get_dreq(LCD_SPI, true));
    sending = 1;
    sending_fb = f;
    dma_channel_configure(dma_ch, &c, &spi_get_hw(LCD_SPI)->dr, f, SCR_W * SCR_H, true);
    kbd_service();
}

/* ---------------- keyboard & battery (I2C south bridge) ---------------- */
#define KBD_I2C   i2c1
#define KBD_SDA   6
#define KBD_SCL   7
#define KBD_ADDR  0x1F
#define KBD_HZ    20000            /* as CalcIDE; each poll blocks the CPU on the bus */
#define REG_FIFO  0x09
#define REG_BAT   0x0B

static int bat_pct = -1;
static int kq[32], kq_h, kq_t;
static uint8_t held[256];
static uint8_t pending_reg;
static uint32_t pending_at, next_poll, next_bat;

static void kbd_init(void) {
    i2c_init(KBD_I2C, KBD_HZ);
    gpio_set_function(KBD_SDA, GPIO_FUNC_I2C);
    gpio_set_function(KBD_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(KBD_SDA);
    gpio_pull_up(KBD_SCL);
}

static int norm_key(int k) { return k == 0x0D ? K_ENTER : k; }

/* each transaction is split in two so nothing stalls waiting on the bus */
static void kbd_service_(void);
static void kbd_service(void) {
    uint32_t t0 = time_us_32();
    kbd_service_();
    prof_acc[PF_KBD] += time_us_32() - t0;
}

static void kbd_service_(void) {
    uint32_t now = plat_ms();
    if (!pending_reg) {
        if ((int32_t)(now - next_poll) < 0) return;
        uint8_t r = REG_FIFO;
        if ((int32_t)(now - next_bat) >= 0) { r = REG_BAT; next_bat = now + 30000; }
        if (i2c_write_timeout_us(KBD_I2C, KBD_ADDR, &r, 1, false, 20000) != 1) { next_poll = now + 100; return; }
        pending_reg = r; pending_at = now;
        return;
    }
    if (now - pending_at < 6) return;
    uint8_t b[2] = { 0, 0 };
    int n = i2c_read_timeout_us(KBD_I2C, KBD_ADDR, b, 2, false, 20000);
    uint8_t r = pending_reg;
    pending_reg = 0;
    next_poll = now + 8;                         /* each poll blocks the CPU ~1-2 ms */
    if (n != 2) { next_poll = now + 100; return; }
    if (r == REG_BAT) { bat_pct = b[1] & 0x7F; return; }
    uint8_t state = b[0];
    if (!state && !b[1]) { next_poll = now + 10; return; }   /* FIFO empty */
    int k = norm_key(b[1]);
    int hk = k >= 'A' && k <= 'Z' ? k + 32 : k;  /* held state ignores shift */
    if (state == 1) {                       /* pressed */
        held[hk & 255] = 1;
        int nt = (kq_t + 1) & 31;
        if (nt != kq_h) { kq[kq_t] = k; kq_t = nt; }
    } else if (state == 2) held[hk & 255] = 1;  /* still held */
    else if (state == 3) {                      /* released: shifted or not */
        held[hk & 255] = 0;
        if (k == '+') held['='] = 0;
        if (k == '=') held['+'] = 0;
        if (k == '_') held['-'] = 0;
        if (k == '-') held['_'] = 0;
    }
}

int plat_key(void) {
    kbd_service();
    if (kq_h == kq_t) return -1;
    int k = kq[kq_h]; kq_h = (kq_h + 1) & 31;
    return k;
}

int plat_held(int key) { return held[key & 255]; }
int plat_battery(void) { return bat_pct; }
uint32_t plat_ms(void) { return to_ms_since_boot(get_absolute_time()); }
uint32_t plat_us(void) { return time_us_32(); }
int plat_mhz(void) { return (int)(clock_get_hz(clk_sys) / 1000000); }

/* ---------------- CPU speed ----------------
 * 300 MHz at 1.30 V (the most the RP2350 allows without unlocking), flash at
 * 300/3 = 100 MHz. Important: set_sys_clock_pll() moves clk_peri to the 48 MHz
 * USB PLL, which left the LCD's SPI at 12 MHz (~130 ms a frame). clk_peri is
 * put back on the system PLL, divided by 2 (150 MHz), so SPI runs at
 * 150/4 = 37.5 MHz. */
#define CPU_MHZ 300
static void __no_inline_not_in_flash_func(flash_div)(int div) {
    uint32_t t = qmi_hw->m[0].timing;
    qmi_hw->m[0].timing = (t & ~QMI_M0_TIMING_CLKDIV_BITS) | ((uint32_t)div << QMI_M0_TIMING_CLKDIV_LSB);
    (void)*(volatile uint32_t *)XIP_NOCACHE_NOALLOC_BASE;
    __asm volatile("dsb; isb" ::: "memory");
}

static void set_cpu(void) {
    uint vco, p1, p2;
    if (!check_sys_clock_khz(CPU_MHZ * 1000, &vco, &p1, &p2)) return;
    vreg_set_voltage(VREG_VOLTAGE_1_30);
    busy_wait_us_32(1000);
    flash_div(3);
    uint32_t irq = save_and_disable_interrupts();
    set_sys_clock_pll(vco, p1, p2);
    clock_configure_int_divider(clk_peri, 0, CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLKSRC_PLL_SYS,
                                CPU_MHZ * 1000000u, CPU_MHZ > 150 ? 2 : 1);
    restore_interrupts(irq);
}

/* ---------------- SD card (FatFs), files in /PicoSpace ---------------- */
static FATFS fs;
static int fs_mounted;
static uint32_t fs_retry_at;
static FIL files[2];
static uint8_t file_used[2];

static void fs_rescan(void) {
    if (fs_mounted) f_unmount("");
    fs_mounted = 0;
    sd_deinit();
    fs_retry_at = 0;
}

int plat_fs_ready(void) {
    if (fs_mounted) return 1;
    uint32_t now = plat_ms();
    if (fs_retry_at && (int32_t)(now - fs_retry_at) < 0) return 0;   /* don't stall every frame */
    fs_retry_at = now + 5000;
    if (f_mount(&fs, "", 1) != FR_OK) { sd_deinit(); return 0; }
    FRESULT r = f_mkdir("PicoSpace");
    if (r != FR_OK && r != FR_EXIST) { f_unmount(""); sd_deinit(); return 0; }
    fs_mounted = 1;
    return 1;
}

void *plat_fopen(const char *name, int mode) {
    if (!plat_fs_ready()) return NULL;
    int i = !file_used[0] ? 0 : !file_used[1] ? 1 : -1;
    if (i < 0) return NULL;
    char path[96]; snprintf(path, sizeof path, "PicoSpace/%s", name);
    FRESULT r = f_open(&files[i], path, mode == 2 ? (FA_WRITE | FA_OPEN_APPEND) : mode ? (FA_WRITE | FA_CREATE_ALWAYS) : FA_READ);
    if (r != FR_OK) {
        if (r == FR_NOT_READY || r == FR_DISK_ERR) fs_rescan();
        return NULL;
    }
    file_used[i] = 1;
    return &files[i];
}

int plat_fwrite(void *f, const void *data, int len) {
    UINT bw = 0;
    if (f_write((FIL *)f, data, (UINT)len, &bw) != FR_OK) return -1;
    return (int)bw;
}

int plat_fread(void *f, void *data, int len) {
    UINT br = 0;
    if (f_read((FIL *)f, data, (UINT)len, &br) != FR_OK) return -1;
    return (int)br;
}

int plat_fclose(void *f) {
    FRESULT r = f_close((FIL *)f);
    for (int i = 0; i < 2; i++) if ((FIL *)f == &files[i]) file_used[i] = 0;
    if (r != FR_OK) fs_rescan();
    return r == FR_OK;
}

int plat_fremove(const char *name) {
    if (!plat_fs_ready()) return 0;
    char path[96]; snprintf(path, sizeof path, "PicoSpace/%s", name);
    return f_unlink(path) == FR_OK;
}

int plat_frename(const char *from, const char *to) {
    if (!plat_fs_ready()) return 0;
    char a[96], b[96];
    snprintf(a, sizeof a, "PicoSpace/%s", from);
    snprintf(b, sizeof b, "PicoSpace/%s", to);
    f_unlink(b);
    return f_rename(a, b) == FR_OK;
}

int main(void) {
    set_cpu();
    lcd_init();
    kbd_init();
    app_init(0);                    /* the seed from settings.txt */
    for (;;) app_frame();
}
