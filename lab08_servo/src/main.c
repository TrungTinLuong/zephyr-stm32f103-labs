/*
 * Lab 08 - Điều khiển góc quay Động cơ Servo MG90 180° qua PWM 50Hz (D7/PA8)
 * - Nút USER (PC13): Bấm để xoay lần lượt các góc 0° -> 45° -> 90° -> 135° -> 180°
 * - Hiển thị góc hiện tại và độ rộng xung (us) lên LCD 16x2
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR           0x21
#define SERVO_MIN_PULSE_NS (500U * 1000U)   /* 500 us = góc 0 độ */
#define SERVO_MAX_PULSE_NS (2500U * 1000U)  /* 2500 us = góc 180 độ */

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));

static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec btn  = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static const struct pwm_dt_spec servo = PWM_DT_SPEC_GET(DT_ALIAS(servo0));
static const uint32_t min_pulse_ns = SERVO_MIN_PULSE_NS;
static const uint32_t max_pulse_ns = SERVO_MAX_PULSE_NS;

static struct gpio_callback btn_cb_data;
K_SEM_DEFINE(servo_sem, 1, 1);

static atomic_t angle_idx = ATOMIC_INIT(0);
static uint32_t last_btn_ms = 0;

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

static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if ((now - last_btn_ms) < 200U) {
        return;
    }
    last_btn_ms = now;

    long next = (atomic_get(&angle_idx) + 1) % 5;
    atomic_set(&angle_idx, next);
    k_sem_give(&servo_sem);
}

int main(void)
{
    char line2[32];
    long prev_idx = -1;
    const uint32_t angles[5] = {0, 45, 90, 135, 180};

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) ||
        !gpio_is_ready_dt(&led2) || !gpio_is_ready_dt(&btn) ||
        !pwm_is_ready_dt(&servo)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&btn, GPIO_INPUT);

    gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
    gpio_add_callback(btn.port, &btn_cb_data);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    lcd_set_cursor(0, 0);
    lcd_print("Servo MG90 50Hz ");

    while (1) {
        k_sem_take(&servo_sem, K_MSEC(1000));

        long idx = atomic_get(&angle_idx);
        if (idx != prev_idx) {
            uint32_t deg = angles[idx];
            uint32_t pulse_ns = min_pulse_ns +
                (uint32_t)(((uint64_t)(max_pulse_ns - min_pulse_ns) * deg) / 180U);

            int err = pwm_set_dt(&servo, servo.period, pulse_ns);
            gpio_pin_set_dt(&led2, (err == 0) ? 1 : 0);

            if (err == 0) {
                snprintf(line2, sizeof(line2), "Ang:%3u P:%4uus",
                         (unsigned int)deg, (unsigned int)(pulse_ns / 1000U));
            } else {
                snprintf(line2, sizeof(line2), "PWM Err: %d     ", err);
            }

            lcd_set_cursor(0, 1);
            lcd_print(line2);
            prev_idx = idx;
        }

        gpio_pin_toggle_dt(&led1);
    }

    return 0;
}