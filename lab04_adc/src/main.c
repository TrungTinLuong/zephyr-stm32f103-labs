/*
 * Lab 04 - Đọc cảm biến Analog (Ánh sáng ở A0/PA0, Độ ẩm đất ở A2/PA4)
 *          qua Zephyr ADC Devicetree API và hiển thị lên LCD 16x2 (0x21)
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/adc.h>

#if !DT_NODE_EXISTS(DT_PATH(zephyr_user)) || \
    !DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
#error "Thieu khai bao zephyr,user / io-channels trong app.overlay"
#endif

#define DT_SPEC_AND_COMMA(node_id, prop, idx) \
    ADC_DT_SPEC_GET_BY_IDX(node_id, idx),

/* Tự động nạp danh sách tất cả các kênh ADC đã khai báo trong app.overlay */
static const struct adc_dt_spec adc_channels[] = {
    DT_FOREACH_PROP_ELEM(DT_PATH(zephyr_user), io_channels, DT_SPEC_AND_COMMA)
};

#define LCD_ADDR 0x21
static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));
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
    int err;
    uint16_t buf; /* Bắt buộc dùng kiểu 16-bit cho ADC 12-bit STM32 */
    struct adc_sequence sequence = {
        .buffer = &buf,
        .buffer_size = sizeof(buf),
    };
    char line1[32];
    char line2[32];

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    /* Kiểm tra và thiết lập tất cả các kênh ADC (A0 và A2) */
    for (size_t i = 0; i < ARRAY_SIZE(adc_channels); i++) {
        if (!adc_is_ready_dt(&adc_channels[i])) {
            lcd_set_cursor(0, 0);
            lcd_print("ADC Not Ready!  ");
            return 0;
        }
        err = adc_channel_setup_dt(&adc_channels[i]);
        if (err < 0) {
            snprintf(line1, sizeof(line1), "ADC SetupErr:%d ", err);
            lcd_set_cursor(0, 0);
            lcd_print(line1);
            return 0;
        }
    }

    /* Bật sáng LED2 báo hiệu ADC đã khởi tạo xong */
    gpio_pin_set_dt(&led2, 1);

    while (1) {
        uint16_t raw_vals[2] = {0, 0};
        int32_t  mv_vals[2]  = {0, 0};

        for (size_t i = 0; i < ARRAY_SIZE(adc_channels); i++) {
            uint32_t sum = 0;
            int valid = 0;

            /* Đọc 16 mẫu liên tiếp cách nhau 2ms rồi lấy trung bình để lọc nhiễu 50Hz */
            for (int s = 0; s < 16; s++) {
                adc_sequence_init_dt(&adc_channels[i], &sequence);
                if (adc_read_dt(&adc_channels[i], &sequence) == 0) {
                    sum += buf;
                    valid++;
                }
                k_msleep(2);
            }

            if (valid > 0) {
                raw_vals[i] = (uint16_t)(sum / valid);
                mv_vals[i]  = (int32_t)raw_vals[i];
                adc_raw_to_millivolts_dt(&adc_channels[i], &mv_vals[i]);
            }
        }

        /* Dòng 1: L = Light (Ánh sáng - A0), Dòng 2: S = Soil (Độ ẩm đất - A2) */
        snprintf(line1, sizeof(line1), "L:%4u (%4dmV) ", raw_vals[0], (int)mv_vals[0]);
        snprintf(line2, sizeof(line2), "S:%4u (%4dmV) ", raw_vals[1], (int)mv_vals[1]);

        lcd_set_cursor(0, 0);
        lcd_print(line1);
        lcd_set_cursor(0, 1);
        lcd_print(line2);

        gpio_pin_toggle_dt(&led1);
        k_msleep(400);
    }

    return 0;
}