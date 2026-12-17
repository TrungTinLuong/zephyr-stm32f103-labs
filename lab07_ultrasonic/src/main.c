/*
 * Lab 07 - Đo khoảng cách bằng Cảm biến Siêu âm (HC-SR04) qua Zephyr Sensor API
 * - Trigger: D9 (PC7), Echo: D10 (PB6)
 * - Hiển thị khoảng cách (cm) lên LCD 16x2 (0x21)
 * - Bật LED2 (PC9) cảnh báo khi vật thể gần hơn 15.0 cm
 * - Nút USER (PC13): Chuyển giữa LIVE (đo liên tục) và HOLD (giữ số đo hiện tại)
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR 0x21
#define ALERT_DIST_MM 150 /* Ngưỡng cảnh báo vật gần: 150 mm = 15.0 cm */

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));
static const struct device *us_dev  = DEVICE_DT_GET(DT_NODELABEL(us0));

static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec btn  = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static struct gpio_callback btn_cb_data;
static atomic_t hold_mode = ATOMIC_INIT(0);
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

    long next = atomic_get(&hold_mode) ? 0 : 1;
    atomic_set(&hold_mode, next);
}

int main(void)
{
    struct sensor_value dist;
    char line1[32];
    char line2[32];
    int ret;

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) ||
        !gpio_is_ready_dt(&led2) || !gpio_is_ready_dt(&btn)) {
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

    if (!device_is_ready(us_dev)) {
        lcd_set_cursor(0, 0);
        lcd_print("HC-SR04 NotRdy! ");
        return 0;
    }

    while (1) {
        if (atomic_get(&hold_mode) == 0) {
            ret = sensor_sample_fetch(us_dev);
            if (ret == 0) {
                sensor_channel_get(us_dev, SENSOR_CHAN_DISTANCE, &dist);

                /* SENSOR_CHAN_DISTANCE trả về mét (val1) + micromét (val2) */
                int32_t total_mm = (dist.val1 * 1000) + (dist.val2 / 1000);
                if (total_mm < 0) {
                    total_mm = 0;
                }
                int32_t cm_int = total_mm / 10;
                int32_t cm_dec = total_mm % 10;

                bool is_near = (total_mm > 0 && total_mm < ALERT_DIST_MM);
                gpio_pin_set_dt(&led2, is_near ? 1 : 0);

                snprintf(line1, sizeof(line1), "Dist: %3d.%d cm  ", (int)cm_int, (int)cm_dec);
                snprintf(line2, sizeof(line2), "LIVE  %s", is_near ? "NEAR!(<15)" : "Safe      ");
            } else {
                gpio_pin_set_dt(&led2, 0);
                snprintf(line1, sizeof(line1), "Dist: Out Range ");
                snprintf(line2, sizeof(line2), "LIVE  Err:%d    ", ret);
            }
        } else {
            snprintf(line2, sizeof(line2), "HOLD  (Paused)  ");
        }

        lcd_set_cursor(0, 0);
        lcd_print(line1);
        lcd_set_cursor(0, 1);
        lcd_print(line2);

        gpio_pin_toggle_dt(&led1);
        k_msleep(400);
    }

    return 0;
}