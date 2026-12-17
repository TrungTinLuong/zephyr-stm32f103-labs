/*
 * Lab 11 - Lập trình Đa luồng & Đồng bộ hóa trong Zephyr RTOS
 * - 4 Thread độc lập (K_THREAD_DEFINE): Heartbeat, DHT20, ADC Light, UI & Controller
 * - k_mutex: Bảo vệ bus I2C1 dùng chung giữa luồng đọc DHT20 và luồng hiển thị LCD
 * - k_msgq : Hàng đợi truyền bản tin cảm biến giữa các luồng (Inter-thread Communication)
 * - Ngắt nút USER (PC13): Đổi trang màn hình LCD (Trang 0: Thông số, Trang 1: Thống kê RTOS)
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/atomic.h>

#define LCD_ADDR        0x21
#define LIGHT_DARK_RAW  400U /* Ngưỡng tối đóng Relay */

enum msg_type {
    MSG_DHT20 = 1,
    MSG_LIGHT = 2
};

struct sensor_msg {
    uint8_t type;
    int32_t v1; /* DHT20: Temp*10 | Light: Raw 0..4095 */
    int32_t v2; /* DHT20: Humi*10 | Light: mV */
};

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c1));
static const struct device *dht_dev = DEVICE_DT_GET(DT_NODELABEL(dht20));
static const struct adc_dt_spec adc_light = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0);

static const struct gpio_dt_spec led1  = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec led2  = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec relay = GPIO_DT_SPEC_GET(DT_ALIAS(relay0), gpios);
static const struct gpio_dt_spec btn   = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static const struct pwm_dt_spec  fan   = PWM_DT_SPEC_GET(DT_ALIAS(fan0));

static struct gpio_callback btn_cb_data;

/* Các đối tượng đồng bộ và giao tiếp liên tiến trình */
K_MUTEX_DEFINE(i2c_mutex);
K_MSGQ_DEFINE(sensor_q, sizeof(struct sensor_msg), 8, 4);

static atomic_t hw_ready    = ATOMIC_INIT(0);
static atomic_t lcd_page    = ATOMIC_INIT(0);
static atomic_t dht_packets = ATOMIC_INIT(0);
static atomic_t adc_packets = ATOMIC_INIT(0);
static uint32_t last_btn_ms = 0;

/* --- Bộ hàm LCD 16x2 --- */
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

static void set_fan_percent(uint32_t pct)
{
    if (pct > 100U) {
        pct = 100U;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)fan.period * pct) / 100U);
    pwm_set_dt(&fan, fan.period, pulse);
}

static void btn_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if ((now - last_btn_ms) < 200U) {
        return;
    }
    last_btn_ms = now;

    long next = atomic_get(&lcd_page) ? 0 : 1;
    atomic_set(&lcd_page, next);
}

/* THREAD 1: Nháy LED1 báo hệ điều hành sống (độc lập với mọi cảm biến) */
static void thread_heartbeat_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);
    while (!atomic_get(&hw_ready)) {
        k_msleep(50);
    }

    while (1) {
        gpio_pin_toggle_dt(&led1);
        k_msleep(1000);
    }
}

/* THREAD 2: Đọc DHT20 mỗi 2 giây, dùng Mutex bảo vệ I2C1 rồi gửi qua Message Queue */
static void thread_dht20_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);
    struct sensor_value temp, hum;
    struct sensor_msg msg;

    while (!atomic_get(&hw_ready)) {
        k_msleep(50);
    }

    while (1) {
        int ret;

        /* Khóa bus I2C1 trước khi nói chuyện với DHT20 */
        k_mutex_lock(&i2c_mutex, K_FOREVER);
        ret = sensor_sample_fetch(dht_dev);
        k_mutex_unlock(&i2c_mutex);

        if (ret == 0) {
            sensor_channel_get(dht_dev, SENSOR_CHAN_AMBIENT_TEMP, &temp);
            sensor_channel_get(dht_dev, SENSOR_CHAN_HUMIDITY, &hum);

            int t_dec = (temp.val2 < 0 ? -temp.val2 : temp.val2) / 100000;
            int h_dec = (hum.val2 < 0 ? -hum.val2 : hum.val2) / 100000;

            msg.type = MSG_DHT20;
            msg.v1   = temp.val1 * 10 + t_dec;
            msg.v2   = hum.val1 * 10 + h_dec;

            k_msgq_put(&sensor_q, &msg, K_NO_WAIT);
            atomic_inc(&dht_packets);
        }

        k_msleep(2000);
    }
}

/* THREAD 3: Đọc ADC cảm biến Ánh sáng mỗi 500ms (lọc 16 mẫu) rồi gửi qua Message Queue */
static void thread_adc_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);
    uint16_t buf;
    struct adc_sequence seq = {
        .buffer = &buf,
        .buffer_size = sizeof(buf),
    };
    struct sensor_msg msg;

    while (!atomic_get(&hw_ready)) {
        k_msleep(50);
    }

    while (1) {
        uint32_t sum = 0;
        int valid = 0;

        for (int s = 0; s < 16; s++) {
            adc_sequence_init_dt(&adc_light, &seq);
            if (adc_read_dt(&adc_light, &seq) == 0) {
                sum += buf;
                valid++;
            }
            k_msleep(2);
        }

        if (valid > 0) {
            uint16_t raw = (uint16_t)(sum / valid);
            int32_t mv   = (int32_t)raw;
            adc_raw_to_millivolts_dt(&adc_light, &mv);

            msg.type = MSG_LIGHT;
            msg.v1   = (int32_t)raw;
            msg.v2   = mv;

            k_msgq_put(&sensor_q, &msg, K_NO_WAIT);
            atomic_inc(&adc_packets);
        }

        k_msleep(450);
    }
}

/* THREAD 4: Nhận bản tin từ k_msgq, điều khiển Quạt/Relay và hiển thị LCD (có Mutex) */
static void thread_ui_ctrl_fn(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);
    struct sensor_msg msg;
    char line1[32];
    char line2[32];

    int32_t temp_x10  = 0;
    int32_t humi_x10  = 0;
    uint32_t light_raw = 0;
    uint32_t fan_pct   = 0;
    int relay_on       = 0;

    while (!atomic_get(&hw_ready)) {
        k_msleep(50);
    }

    while (1) {
        /* Chờ nhận gói tin từ bất kỳ luồng cảm biến nào gửi tới (tối đa 250ms) */
        if (k_msgq_get(&sensor_q, &msg, K_MSEC(250)) == 0) {
            if (msg.type == MSG_DHT20) {
                temp_x10 = msg.v1;
                humi_x10 = msg.v2;

                /* Điều tốc quạt tự động theo nhiệt độ */
                if (temp_x10 >= 300) {
                    fan_pct = 85;
                } else if (temp_x10 >= 280) {
                    fan_pct = 55;
                } else {
                    fan_pct = 0;
                }
                set_fan_percent(fan_pct);
            } else if (msg.type == MSG_LIGHT) {
                light_raw = (uint32_t)msg.v1;

                /* Đóng Relay và bật LED2 tự động khi trời tối */
                relay_on = (light_raw < LIGHT_DARK_RAW) ? 1 : 0;
                gpio_pin_set_dt(&relay, relay_on);
                gpio_pin_set_dt(&led2, relay_on);
            }
        }

        if (atomic_get(&lcd_page) == 0) {
            snprintf(line1, sizeof(line1), "T:%2d.%dC  H:%2d.%d%%",
                     (int)(temp_x10 / 10), (int)(temp_x10 % 10),
                     (int)(humi_x10 / 10), (int)(humi_x10 % 10));
            snprintf(line2, sizeof(line2), "L:%4u F:%2u%% R:%d",
                     (unsigned int)light_raw, (unsigned int)fan_pct, relay_on);
        } else {
            snprintf(line1, sizeof(line1), "RTOS Threads: 4 ");
            snprintf(line2, sizeof(line2), "DHT:%3ld ADC:%3ld ",
                     atomic_get(&dht_packets) % 1000,
                     atomic_get(&adc_packets) % 1000);
        }

        /* Khóa bus I2C1 trước khi cập nhật LCD */
        k_mutex_lock(&i2c_mutex, K_FOREVER);
        lcd_set_cursor(0, 0);
        lcd_print(line1);
        lcd_set_cursor(0, 1);
        lcd_print(line2);
        k_mutex_unlock(&i2c_mutex);
    }
}

/* Khai báo tĩnh 4 Thread chạy song song ngay từ cấp độ Kernel */
K_THREAD_DEFINE(tid_heartbeat, 512,  thread_heartbeat_fn, NULL, NULL, NULL, 8, 0, 0);
K_THREAD_DEFINE(tid_dht20,     1536, thread_dht20_fn,     NULL, NULL, NULL, 7, 0, 0);
K_THREAD_DEFINE(tid_adc,       1536, thread_adc_fn,       NULL, NULL, NULL, 7, 0, 0);
K_THREAD_DEFINE(tid_ui_ctrl,   2048, thread_ui_ctrl_fn,   NULL, NULL, NULL, 6, 0, 0);

int main(void)
{
    if (!device_is_ready(i2c_dev) || !device_is_ready(dht_dev) ||
        !adc_is_ready_dt(&adc_light) || !pwm_is_ready_dt(&fan) ||
        !gpio_is_ready_dt(&led1) || !gpio_is_ready_dt(&led2) ||
        !gpio_is_ready_dt(&relay) || !gpio_is_ready_dt(&btn)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&relay, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&btn, GPIO_INPUT);

    gpio_pin_interrupt_configure_dt(&btn, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&btn_cb_data, btn_isr, BIT(btn.pin));
    gpio_add_callback(btn.port, &btn_cb_data);

    adc_channel_setup_dt(&adc_light);
    set_fan_percent(0);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    /* Mở khóa cho cả 4 Thread bắt đầu chạy đa nhiệm, sau đó main() thoát */
    atomic_set(&hw_ready, 1);
    return 0;
}