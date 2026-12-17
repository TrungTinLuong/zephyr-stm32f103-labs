/*
 * Lab 05 - Xử lý Ngắt ngoài (GPIO Interrupt) & Đồng bộ Semaphore (k_sem)
 * - Cảm biến PIR (D7/PA8): Ngắt cả 2 cạnh lên/xuống -> Tự động đóng/ngắt Relay
 * - Nút USER (PC13)      : Ngắt cạnh xuống -> Đổi chế độ AUTO / MAN_ON / MAN_OFF
 * - Relay (D9/PC7)       : Đóng/cắt tức thì trong ISR, đồng bộ hiển thị lên LCD
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR 0x21
static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));

static const struct gpio_dt_spec led1  = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2  = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec relay = GPIO_DT_SPEC_GET(DT_ALIAS(relay0), gpios);
static const struct gpio_dt_spec pir   = GPIO_DT_SPEC_GET(DT_ALIAS(pir0), gpios);
static const struct gpio_dt_spec btn   = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static struct gpio_callback pir_cb_data;
static struct gpio_callback btn_cb_data;

/* Semaphore đánh thức luồng cập nhật LCD ngay khi có ngắt (không polling lãng phí CPU) */
K_SEM_DEFINE(ui_sem, 1, 1);

static atomic_t irq_count    = ATOMIC_INIT(0);
static atomic_t motion_state = ATOMIC_INIT(0);
static atomic_t relay_state  = ATOMIC_INIT(0);
static atomic_t sys_mode     = ATOMIC_INIT(0); /* 0: AUTO, 1: MAN_ON, 2: MAN_OFF */
static uint32_t last_btn_ms  = 0;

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

/* Hàm phục vụ ngắt (ISR) cho cảm biến chuyển động PIR */
static void pir_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    int motion = gpio_pin_get_dt(&pir);

    atomic_set(&motion_state, (motion > 0) ? 1 : 0);
    if (motion > 0) {
        atomic_inc(&irq_count);
    }

    if (atomic_get(&sys_mode) == 0) { /* Chế độ AUTO */
        int on = (motion > 0) ? 1 : 0;
        gpio_pin_set_dt(&relay, on);
        gpio_pin_set_dt(&led2, on);
        atomic_set(&relay_state, on);
    }

    k_sem_give(&ui_sem); /* Đánh thức main() cập nhật LCD ngay lập tức */
}

/* Hàm phục vụ ngắt (ISR) cho nút bấm USER (PC13) */
static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if ((now - last_btn_ms) < 200U) {
        return; /* Chống dội phím 200ms */
    }
    last_btn_ms = now;

    long mode = (atomic_get(&sys_mode) + 1) % 3;
    atomic_set(&sys_mode, mode);

    int on = 0;
    if (mode == 0) {
        on = (int)atomic_get(&motion_state);
    } else if (mode == 1) {
        on = 1;
    } else {
        on = 0;
    }

    gpio_pin_set_dt(&relay, on);
    gpio_pin_set_dt(&led2, on);
    atomic_set(&relay_state, on);

    k_sem_give(&ui_sem);
}

int main(void)
{
    char line1[32];
    char line2[32];
    const char *mode_str[] = {"AUTO  ", "MAN_ON", "MAN_OF"};

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2) ||
        !gpio_is_ready_dt(&relay) || !gpio_is_ready_dt(&pir) || !gpio_is_ready_dt(&btn)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&relay, GPIO_OUTPUT_INACTIVE);

    gpio_pin_configure_dt(&pir, GPIO_INPUT);
    gpio_pin_configure_dt(&btn, GPIO_INPUT);

    /* Đăng ký ngắt cho cảm biến PIR (cả cạnh lên và cạnh xuống) */
    gpio_pin_interrupt_configure_dt(&pir, GPIO_INT_EDGE_BOTH);
    gpio_init_callback(&pir_cb_data, pir_isr, BIT(pir.pin));
    gpio_add_callback(pir.port, &pir_cb_data);

    /* Đăng ký ngắt cho nút nhấn USER */
    gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
    gpio_add_callback(btn.port, &btn_cb_data);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    while (1) {
        /* Chờ ngắt đánh thức để cập nhật ngay, hoặc tự thức sau 1000ms để nháy LED1 */
        k_sem_take(&ui_sem, K_MSEC(1000));

        long motion = atomic_get(&motion_state);
        long r_on   = atomic_get(&relay_state);
        long mode   = atomic_get(&sys_mode);
        long cnt    = atomic_get(&irq_count);

        snprintf(line1, sizeof(line1), "PIR:%s IRQ:%3ld ", motion ? "YES" : "NO ", cnt % 1000);
        snprintf(line2, sizeof(line2), "%s Relay:%s", mode_str[mode], r_on ? "ON " : "OFF");

        lcd_set_cursor(0, 0);
        lcd_print(line1);
        lcd_set_cursor(0, 1);
        lcd_print(line2);

        gpio_pin_toggle_dt(&led1);
    }

    return 0;
}