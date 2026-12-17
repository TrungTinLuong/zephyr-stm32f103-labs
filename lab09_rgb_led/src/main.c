/*
 * Lab 09 - Điều khiển 4 LED RGB (WS2812-4) trên chân D9/PC7
 * - Dùng ARM Cortex-M3 DWT->CYCCNT (72 MHz, 1 tick ~ 13.89 ns) + GPIOC->BSRR
 * - Khóa ngắt irq_lock() trong ~120 us lúc truyền bit để giữ chuẩn xung WS2812
 * - Nút USER (PC13): Đổi 5 hiệu ứng (OFF -> RED -> GREEN -> BLUE -> CHASE)
 */
#include <stdio.h>
#include <soc.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR 0x21
#define NUM_LEDS 4
#define RGB_PIN  7 /* PC7 */

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));

static const struct gpio_dt_spec led1    = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2    = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec rgb_out = GPIO_DT_SPEC_GET(DT_ALIAS(rgb0), gpios);
static const struct gpio_dt_spec btn     = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static struct gpio_callback btn_cb_data;
K_SEM_DEFINE(rgb_sem, 1, 1);

static atomic_t rgb_mode = ATOMIC_INIT(1); /* Mặc định bật màu Đỏ khi khởi động */
static uint32_t last_btn_ms = 0;

struct rgb_color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

/* --- Bộ hàm điều khiển LCD 16x2 qua I2C --- */
static void lcd_write_nibble(uint8_t nibble_with_ctrl)
{
    uint8_t data_en  = nibble_with_ctrl | 0x04 | 0x08;
    uint8_t data_dis = (nibble_with_ctrl & ~0x04) | 0x08;

    i2c_write(i2c_dev, &data_en, 1, LCD_ADDR);
    k_busy_wait(20);
    i2c_write(i2c_dev, &data_dis, 1, LCD_ADDR);
    k_busy_wait(50);
}

static void lcd_send_byte(uint8_t val, uint8_t mode)
{
    lcd_write_nibble((val & 0xF0) | mode);
    lcd_write_nibble(((val << 4) & 0xF0) | mode);
}

static void lcd_init(void)
{
    k_msleep(50);
    lcd_write_nibble(0x30);
    k_msleep(5);
    lcd_write_nibble(0x30);
    k_msleep(5);
    lcd_write_nibble(0x30);
    k_msleep(1);
    lcd_write_nibble(0x20);
    k_msleep(1);

    lcd_send_byte(0x28, 0);
    lcd_send_byte(0x08, 0);
    lcd_send_byte(0x01, 0);
    k_msleep(3);
    lcd_send_byte(0x06, 0);
    lcd_send_byte(0x0C, 0);
}

static void lcd_set_cursor(uint8_t col, uint8_t row)
{
    uint8_t row_offsets[] = {0x80, 0xC0};
    lcd_send_byte(row_offsets[row & 0x01] + col, 0);
}

static void lcd_print(const char *str)
{
    while (*str) {
        lcd_send_byte((uint8_t)(*str++), 1);
    }
}

/* --- Bộ hàm phát xung nano-giây cho WS2812 bằng DWT (72 MHz) --- */
static void dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static inline void ws2812_send_byte(uint8_t byte_val)
{
    for (int i = 7; i >= 0; i--) {
        if (byte_val & BIT(i)) {
            /* Bit 1: HIGH ~690ns (46 ticks + exit), LOW ~550ns */
            GPIOC->BSRR = BIT(RGB_PIN);
            uint32_t t0 = DWT->CYCCNT;
            while ((DWT->CYCCNT - t0) < 46U) {
            }
            GPIOC->BSRR = BIT(RGB_PIN + 16);
            while ((DWT->CYCCNT - t0) < 82U) {
            }
        } else {
            /* Bit 0: HIGH ~330ns (20 ticks + exit), LOW ~850ns */
            GPIOC->BSRR = BIT(RGB_PIN);
            uint32_t t0 = DWT->CYCCNT;
            while ((DWT->CYCCNT - t0) < 20U) {
            }
            GPIOC->BSRR = BIT(RGB_PIN + 16);
            while ((DWT->CYCCNT - t0) < 78U) {
            }
        }
    }
}

static void ws2812_show(const struct rgb_color *leds, int count)
{
    /* Khóa ngắt trong ~120us lúc phát xung để đảm bảo sai số < 150ns */
    unsigned int key = irq_lock();
    for (int i = 0; i < count; i++) {
        /* Thứ tự bit chuẩn của WS2812 là GRB (Green -> Red -> Blue) */
        ws2812_send_byte(leds[i].g);
        ws2812_send_byte(leds[i].r);
        ws2812_send_byte(leds[i].b);
    }
    irq_unlock(key);

    /* Giữ mức LOW > 50us để LED chốt màu (Latch) */
    k_usleep(80);
}

static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if ((now - last_btn_ms) < 200U) {
        return;
    }
    last_btn_ms = now;

    long next = (atomic_get(&rgb_mode) + 1) % 5;
    atomic_set(&rgb_mode, next);
    k_sem_give(&rgb_sem);
}

int main(void)
{
    char line2[32];
    long prev_mode = -1;
    int step = 0;

    const char *mode_names[5] = {
        "OFF       ",
        "RED       ",
        "GREEN     ",
        "BLUE      ",
        "4-COLOR   ",
    };

    const struct rgb_color palette[4] = {
        {40, 0,  0 }, /* Đỏ */
        {35, 30, 0 }, /* Vàng */
        {0,  40, 0 }, /* Xanh lá */
        {0,  0,  40}, /* Xanh dương */
    };

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) ||
        !gpio_is_ready_dt(&led2) || !gpio_is_ready_dt(&rgb_out) ||
        !gpio_is_ready_dt(&btn)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&rgb_out, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&btn, GPIO_INPUT);

    gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
    gpio_add_callback(btn.port, &btn_cb_data);

    dwt_init();

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    lcd_set_cursor(0, 0);
    lcd_print("WS2812 4-RGB LED");

    while (1) {
        k_sem_take(&rgb_sem, K_MSEC(400));

        long m = atomic_get(&rgb_mode);
        struct rgb_color leds[NUM_LEDS];

        if (m == 0) {
            for (int i = 0; i < NUM_LEDS; i++) leds[i] = (struct rgb_color){0, 0, 0};
        } else if (m == 1) {
            for (int i = 0; i < NUM_LEDS; i++) leds[i] = (struct rgb_color){40, 0, 0};
        } else if (m == 2) {
            for (int i = 0; i < NUM_LEDS; i++) leds[i] = (struct rgb_color){0, 40, 0};
        } else if (m == 3) {
            for (int i = 0; i < NUM_LEDS; i++) leds[i] = (struct rgb_color){0, 0, 40};
        } else {
            for (int i = 0; i < NUM_LEDS; i++) {
                leds[i] = palette[(i + step) % 4];
            }
            step = (step + 1) % 4;
        }

        ws2812_show(leds, NUM_LEDS);
        gpio_pin_set_dt(&led2, (m > 0) ? 1 : 0);

        if (m != prev_mode) {
            snprintf(line2, sizeof(line2), "Mode: %s", mode_names[m]);
            lcd_set_cursor(0, 1);
            lcd_print(line2);
            prev_mode = m;
        }

        gpio_pin_toggle_dt(&led1);
    }

    return 0;
}