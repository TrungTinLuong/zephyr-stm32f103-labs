/*
 * Lab 02 - Kiểm tra Bus I2C (PB8/PB9) & Điều khiển LCD 16x2 (OhStem)
 * - Quét địa chỉ LCD (0x21, 0x27, 0x3F) -> Nháy LED1 (PA5) nếu tìm thấy
 * - Quét địa chỉ DHT20 (0x38)           -> Bật sáng LED2 (PC9) nếu tìm thấy
 * - Khởi tạo màn hình LCD 16x2 và in kết quả + bộ đếm thời gian lên màn hình
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>

#define I2C_NODE DT_NODELABEL(i2c1)
static const struct device *i2c_dev = DEVICE_DT_GET(I2C_NODE);

static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);

static uint8_t lcd_addr = 0;

/* Các hàm giao tiếp LCD 1602 qua chip mở rộng PCF8574 (chuẩn OhStem) */
static void lcd_write_nibble(uint8_t nibble_with_ctrl)
{
    uint8_t data_en  = nibble_with_ctrl | 0x04 | 0x08;  /* EN=1, Backlight=1 */
    uint8_t data_dis = (nibble_with_ctrl & ~0x04) | 0x08; /* EN=0, Backlight=1 */

    i2c_write(i2c_dev, &data_en, 1, lcd_addr);
    k_busy_wait(20);
    i2c_write(i2c_dev, &data_dis, 1, lcd_addr);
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
    lcd_write_nibble(0x20); /* Chuyển sang chế độ 4-bit */
    k_msleep(1);

    lcd_send_byte(0x28, 0); /* 4-bit, 2 dòng, font 5x8 */
    lcd_send_byte(0x08, 0); /* Tắt hiển thị tạm thời */
    lcd_send_byte(0x01, 0); /* Xóa sạch màn hình */
    k_msleep(3);
    lcd_send_byte(0x06, 0); /* Tự động dịch con trỏ sang phải */
    lcd_send_byte(0x0C, 0); /* Bật hiển thị, tắt nhấp nháy con trỏ */
}

static void lcd_set_cursor(uint8_t col, uint8_t row)
{
    uint8_t row_offsets[] = {0x80, 0xC0};
    lcd_send_byte(row_offsets[row & 0x01] + col, 0);
}

static void lcd_print(const char *str)
{
    while (*str) {
        lcd_send_byte((uint8_t)(*str++), 1); /* RS = 1 (Gửi ký tự) */
    }
}

int main(void)
{
    uint8_t dummy = 0;
    bool dht_found = false;
    uint8_t lcd_candidates[] = {0x21, 0x27, 0x3F};
    char line2[17];
    int count = 0;

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);

    /* Chờ cảm biến và màn hình ổn định nguồn sau khi bật điện */
    k_msleep(150);

    /* 1. Quét tìm địa chỉ màn hình LCD 16x2 (mặc định OhStem là 0x21) */
    for (int i = 0; i < 3; i++) {
        if (i2c_read(i2c_dev, &dummy, 1, lcd_candidates[i]) == 0) {
            lcd_addr = lcd_candidates[i];
            break;
        }
    }

    /* 2. Quét tìm cảm biến DHT20 tại địa chỉ 0x38 */
    if (i2c_read(i2c_dev, &dummy, 1, 0x38) == 0) {
        dht_found = true;
        gpio_pin_set_dt(&led2, 1); /* Bật sáng LED2 (PC9) báo đã thấy DHT20! */
    }

    /* 3. Nếu thấy LCD -> Khởi tạo và in chữ lên màn hình */
    if (lcd_addr != 0) {
        gpio_pin_set_dt(&led1, 1); /* Bật sáng LED1 (PA5) báo đã thấy LCD! */
        lcd_init();
        lcd_set_cursor(0, 0);
        lcd_print("Zephyr STM32F103");
    }

    while (1) {
        if (lcd_addr != 0) {
            snprintf(line2, sizeof(line2), "L:%02X DHT:%s %2d",
                     lcd_addr, dht_found ? "OK" : "NO", count % 100);
            lcd_set_cursor(0, 1);
            lcd_print(line2);
            gpio_pin_toggle_dt(&led1); /* LED1 nháy mỗi giây khi màn hình đang chạy */
        }
        count++;
        k_msleep(1000);
    }

    return 0;
}