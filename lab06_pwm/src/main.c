/*
 * Lab 06 - Điều chế độ rộng xung (PWM) điều khiển tốc độ & chiều quay Quạt mini (3.3V)
 * - Nút USER (PC13 - Ngắt ngoài): Chuyển qua lại 5 mức:
 *   0: Dừng (0%) -> 1: Thuận 50% -> 2: Thuận 75% -> 3: Thuận 100% -> 4: Nghịch 75%
 * - Tần số PWM: 20 kHz (chu kỳ 50 us) giúp động cơ chạy êm, không rít tiếng
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR 0x21
static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));

static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2 = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec btn  = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);

static const struct pwm_dt_spec fan_s1 = PWM_DT_SPEC_GET(DT_ALIAS(fan0));
static const struct pwm_dt_spec fan_s2 = PWM_DT_SPEC_GET(DT_ALIAS(fan1));

static struct gpio_callback btn_cb_data;
K_SEM_DEFINE(fan_sem, 1, 1);

static atomic_t fan_mode = ATOMIC_INIT(0);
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

/* Hàm đặt tốc độ % (0..100) cho một kênh PWM */
static void set_pwm_percent(const struct pwm_dt_spec *pwm, uint32_t pct)
{
    if (pct > 100U) {
        pct = 100U;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)pwm->period * pct) / 100U);
    pwm_set_dt(pwm, pwm->period, pulse);
}

/* Ngắt nút bấm USER (PC13) chuyển giữa 5 cấp tốc độ */
static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if ((now - last_btn_ms) < 200U) {
        return;
    }
    last_btn_ms = now;

    long next_mode = (atomic_get(&fan_mode) + 1) % 5;
    atomic_set(&fan_mode, next_mode);
    k_sem_give(&fan_sem);
}

int main(void)
{
    char line1[32];
    char line2[32];
    long prev_mode = -1;

    /* Bảng cấu hình 5 mức: {Tên hiển thị, % quay thuận S1, % quay nghịch S2} */
    const struct {
        const char *label;
        uint32_t s1_pct;
        uint32_t s2_pct;
    } modes[5] = {
        {"STOP   ", 0,   0},
        {"SPD 35%", 35,  0},
        {"SPD 55%", 55,  0},
        {"SPD 80%", 80,  0},
        {"MAX 100", 100, 0},
    };

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2) ||
        !gpio_is_ready_dt(&btn) || !pwm_is_ready_dt(&fan_s1) || !pwm_is_ready_dt(&fan_s2)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&btn, GPIO_INPUT);

    gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
    gpio_add_callback(btn.port, &btn_cb_data);

    /* Tắt an toàn cả 2 chiều quạt lúc khởi động */
    set_pwm_percent(&fan_s1, 0);
    set_pwm_percent(&fan_s2, 0);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    snprintf(line1, sizeof(line1), "PWM Fan: 20kHz  ");
    lcd_set_cursor(0, 0);
    lcd_print(line1);

    while (1) {
        k_sem_take(&fan_sem, K_MSEC(1000));

        long m = atomic_get(&fan_mode);
        if (m != prev_mode) {
            /* Nghỉ ngắn 50ms ở mức 0% khi chuyển trạng thái để bảo vệ mạch cầu H khi đảo chiều */
            set_pwm_percent(&fan_s1, 0);
            set_pwm_percent(&fan_s2, 0);
            k_msleep(50);

            set_pwm_percent(&fan_s1, modes[m].s1_pct);
            set_pwm_percent(&fan_s2, modes[m].s2_pct);
            gpio_pin_set_dt(&led2, (m > 0) ? 1 : 0);

            snprintf(line2, sizeof(line2), "Mode: %s   ", modes[m].label);
            lcd_set_cursor(0, 1);
            lcd_print(line2);

            prev_mode = m;
        }

        gpio_pin_toggle_dt(&led1);
    }

    return 0;
}









// #include <stdio.h>
// #include <zephyr/kernel.h>
// #include <zephyr/drivers/gpio.h>
// #include <zephyr/drivers/i2c.h>
// #include <zephyr/sys/atomic.h>

// #define LCD_ADDR 0x21
// static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));

// static const struct gpio_dt_spec led1   = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
// static const struct gpio_dt_spec led2   = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
// static const struct gpio_dt_spec btn    = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
// static const struct gpio_dt_spec fan_s1 = GPIO_DT_SPEC_GET(DT_ALIAS(fan0), gpios);
// static const struct gpio_dt_spec fan_s2 = GPIO_DT_SPEC_GET(DT_ALIAS(fan1), gpios);

// static struct gpio_callback btn_cb_data;
// K_SEM_DEFINE(fan_sem, 1, 1);

// static atomic_t fan_mode = ATOMIC_INIT(0);
// static uint32_t last_btn_ms = 0;

// static void lcd_write_nibble(uint8_t nibble_with_ctrl)
// {
//     uint8_t data_en  = nibble_with_ctrl | 0x04 | 0x08;
//     uint8_t data_dis = (nibble_with_ctrl & ~0x04) | 0x08;

//     i2c_write(i2c_dev, &data_en, 1, LCD_ADDR);
//     k_busy_wait(20);
//     i2c_write(i2c_dev, &data_dis, 1, LCD_ADDR);
//     k_busy_wait(50);
// }

// static void lcd_send_byte(uint8_t val, uint8_t mode)
// {
//     lcd_write_nibble((val & 0xF0) | mode);
//     lcd_write_nibble(((val << 4) & 0xF0) | mode);
// }

// static void lcd_init(void)
// {
//     k_msleep(50);
//     lcd_write_nibble(0x30);
//     k_msleep(5);
//     lcd_write_nibble(0x30);
//     k_msleep(5);
//     lcd_write_nibble(0x30);
//     k_msleep(1);
//     lcd_write_nibble(0x20);
//     k_msleep(1);

//     lcd_send_byte(0x28, 0);
//     lcd_send_byte(0x08, 0);
//     lcd_send_byte(0x01, 0);
//     k_msleep(3);
//     lcd_send_byte(0x06, 0);
//     lcd_send_byte(0x0C, 0);
// }

// static void lcd_set_cursor(uint8_t col, uint8_t row)
// {
//     uint8_t row_offsets[] = {0x80, 0xC0};
//     lcd_send_byte(row_offsets[row & 0x01] + col, 0);
// }

// static void lcd_print(const char *str)
// {
//     while (*str) {
//         lcd_send_byte((uint8_t)(*str++), 1);
//     }
// }

// static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
// {
//     uint32_t now = k_uptime_get_32();
//     if ((now - last_btn_ms) < 200U) {
//         return;
//     }
//     last_btn_ms = now;

//     long next_mode = (atomic_get(&fan_mode) + 1) % 3;
//     atomic_set(&fan_mode, next_mode);
//     k_sem_give(&fan_sem);
// }

// int main(void)
// {
//     char line2[32];
//     long prev_mode = -1;
//     const char *labels[3] = {"STOP", "FWD ", "REV "};

//     if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2) ||
//         !gpio_is_ready_dt(&btn) || !gpio_is_ready_dt(&fan_s1) || !gpio_is_ready_dt(&fan_s2)) {
//         return 0;
//     }

//     gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
//     gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
//     gpio_pin_configure_dt(&fan_s1, GPIO_OUTPUT_INACTIVE);
//     gpio_pin_configure_dt(&fan_s2, GPIO_OUTPUT_INACTIVE);
//     gpio_pin_configure_dt(&btn, GPIO_INPUT);

//     gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
//     gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
//     gpio_add_callback(btn.port, &btn_cb_data);

//     k_msleep(150);
//     i2c_recover_bus(i2c_dev);
//     lcd_init();

//     lcd_set_cursor(0, 0);
//     lcd_print("Test Fan D9-D10 ");

//     while (1) {
//         k_sem_take(&fan_sem, K_MSEC(1000));

//         long m = atomic_get(&fan_mode);
//         if (m != prev_mode) {
//             gpio_pin_set_dt(&fan_s1, 0);
//             gpio_pin_set_dt(&fan_s2, 0);
//             k_msleep(50);

//             if (m == 1) {
//                 gpio_pin_set_dt(&fan_s1, 1); /* Bật S1 (PC7) */
//             } else if (m == 2) {
//                 gpio_pin_set_dt(&fan_s2, 1); /* Bật S2 (PB6) */
//             }
//             gpio_pin_set_dt(&led2, (m > 0) ? 1 : 0);

//             snprintf(line2, sizeof(line2), "Mode: %s      ", labels[m]);
//             lcd_set_cursor(0, 1);
//             lcd_print(line2);
//             prev_mode = m;
//         }

//         gpio_pin_toggle_dt(&led1);
//     }

//     return 0;
// }