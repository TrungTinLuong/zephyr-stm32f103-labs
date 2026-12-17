/*
 * Lab 03 - Đọc cảm biến nhiệt độ, độ ẩm DHT20 qua Zephyr Sensor API
 *          và hiển thị trực tiếp lên màn hình LCD 16x2 (0x21)
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>

#define LCD_ADDR 0x21

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));
static const struct device *dht_dev = DEVICE_DT_GET(DT_NODELABEL(dht20));

static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);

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

int main(void)
{
    struct sensor_value temp, hum;
    char line1[32];
    char line2[32];
    int ret;

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);

    k_msleep(150);
    i2c_recover_bus(i2c_dev); /* Tự giải phóng bus I2C nếu slave bị kẹt từ lần nạp trước */
    lcd_init();

    if (!device_is_ready(dht_dev)) {
        lcd_set_cursor(0, 0);
        lcd_print("DHT20 Not Ready!");
        return 0;
    }

    gpio_pin_set_dt(&led2, 1);

    while (1) {
        ret = sensor_sample_fetch(dht_dev);
        if (ret == 0) {
            sensor_channel_get(dht_dev, SENSOR_CHAN_AMBIENT_TEMP, &temp);
            sensor_channel_get(dht_dev, SENSOR_CHAN_HUMIDITY, &hum);

            int t_dec = (temp.val2 < 0 ? -temp.val2 : temp.val2) / 100000;
            int h_dec = (hum.val2 < 0 ? -hum.val2 : hum.val2) / 100000;

            snprintf(line1, sizeof(line1), "Temp: %2d.%d C    ", temp.val1, t_dec);
            snprintf(line2, sizeof(line2), "Humi: %2d.%d %%    ", hum.val1, h_dec);

            lcd_set_cursor(0, 0);
            lcd_print(line1);
            lcd_set_cursor(0, 1);
            lcd_print(line2);

            gpio_pin_toggle_dt(&led1);
        } else {
            snprintf(line1, sizeof(line1), "Fetch Err: %d   ", ret);
            lcd_set_cursor(0, 0);
            lcd_print(line1);
        }

        k_msleep(2000);
    }

    return 0;
}