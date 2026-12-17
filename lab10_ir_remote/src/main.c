/*
 * Lab 10 - Giải mã tín hiệu Remote Hồng ngoại (chuẩn NEC 38kHz) trên D9/PC7
 * - Dùng Ngắt ngoài 2 cạnh (GPIO_INT_EDGE_BOTH) + k_cycle_get_32() đo xung micro-giây
 * - Hiển thị Address, Command và mã Raw 32-bit HEX lên LCD 16x2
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
static const struct gpio_dt_spec ir_rx = GPIO_DT_SPEC_GET(DT_ALIAS(ir0), gpios);

static struct gpio_callback ir_cb_data;
K_SEM_DEFINE(ir_sem, 0, 1);

/* Máy trạng thái giải mã xung NEC ngay trong ngắt */
enum nec_state {
    NEC_IDLE = 0,
    NEC_WAIT_SPACE,
    NEC_DATA
};

static volatile enum nec_state rx_state = NEC_IDLE;
static volatile uint32_t last_cyc = 0;
static volatile uint32_t rx_raw   = 0;
static volatile int      bit_idx  = 0;

static atomic_t last_frame  = ATOMIC_INIT(0);
static atomic_t frame_ready = ATOMIC_INIT(0);
static atomic_t is_repeat   = ATOMIC_INIT(0);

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

/* Hàm phục vụ ngắt 2 cạnh cho mắt đọc IR */
static void ir_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    int level = gpio_pin_get_dt(&ir_rx); /* 1 = vừa kết thúc xung LOW, 0 = vừa kết thúc khoảng HIGH */
    uint32_t now = k_cycle_get_32();
    uint32_t diff = now - last_cyc;
    last_cyc = now;

    /* Nếu nghỉ lâu hơn 50ms thì coi như bắt đầu khung truyền mới */
    if (diff > (sys_clock_hw_cycles_per_sec() / 20U)) {
        rx_state = NEC_IDLE;
        return;
    }

    uint32_t us = k_cyc_to_us_near32(diff);

    if (level == 1) {
        /* Vừa kết thúc mức LOW (Mark) */
        if (us >= 7500U && us <= 10500U) {
            /* Xung mở đầu 9ms */
            rx_state = NEC_WAIT_SPACE;
            bit_idx = 0;
            rx_raw = 0;
        } else if (rx_state == NEC_DATA && us >= 250U && us <= 950U) {
            /* Xung 560us mở đầu cho mỗi bit dữ liệu -> chờ khoảng HIGH tiếp theo */
        } else {
            rx_state = NEC_IDLE;
        }
    } else {
        /* Vừa kết thúc mức HIGH (Space) */
        if (rx_state == NEC_WAIT_SPACE) {
            if (us >= 3500U && us <= 5500U) {
                /* Khoảng chờ 4.5ms -> Bắt đầu nhận 32 bit */
                rx_state = NEC_DATA;
                bit_idx = 0;
                rx_raw = 0;
            } else if (us >= 1700U && us <= 2800U) {
                /* Khoảng chờ 2.25ms -> Repeat Code khi giữ phím */
                atomic_set(&is_repeat, 1);
                rx_state = NEC_IDLE;
                k_sem_give(&ir_sem);
            } else {
                rx_state = NEC_IDLE;
            }
        } else if (rx_state == NEC_DATA) {
            if (us >= 250U && us <= 1050U) {
                /* Bit 0 (~560us) */
                bit_idx++;
            } else if (us >= 1200U && us <= 2300U) {
                /* Bit 1 (~1690us) */
                rx_raw |= ((uint32_t)1U << bit_idx);
                bit_idx++;
            } else {
                rx_state = NEC_IDLE;
                return;
            }

            if (bit_idx >= 32) {
                atomic_set(&last_frame, (atomic_val_t)rx_raw);
                atomic_set(&is_repeat, 0);
                atomic_set(&frame_ready, 1);
                rx_state = NEC_IDLE;
                gpio_pin_toggle_dt(&led2);
                k_sem_give(&ir_sem);
            }
        }
    }
}

int main(void)
{
    char line1[32];
    char line2[32];

    if (!device_is_ready(i2c_dev) || !gpio_is_ready_dt(&led1) ||
        !gpio_is_ready_dt(&led2) || !gpio_is_ready_dt(&ir_rx)) {
        return 0;
    }

    gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&led2, GPIO_OUTPUT_INACTIVE);
    gpio_pin_configure_dt(&ir_rx, GPIO_INPUT);

    last_cyc = k_cycle_get_32();
    gpio_pin_interrupt_configure_dt(&ir_rx, GPIO_INT_EDGE_BOTH);
    gpio_init_callback(&ir_cb_data, ir_isr, BIT(ir_rx.pin));
    gpio_add_callback(ir_rx.port, &ir_cb_data);

    k_msleep(150);
    i2c_recover_bus(i2c_dev);
    lcd_init();

    lcd_set_cursor(0, 0);
    lcd_print("IR NEC Ready!   ");
    lcd_set_cursor(0, 1);
    lcd_print("Press Remote... ");

    while (1) {
        k_sem_take(&ir_sem, K_MSEC(1000));

        if (atomic_get(&frame_ready)) {
            uint32_t raw = (uint32_t)atomic_get(&last_frame);
            uint8_t addr = (uint8_t)(raw & 0xFFU);
            uint8_t cmd  = (uint8_t)((raw >> 16) & 0xFFU);
            long rpt     = atomic_get(&is_repeat);

            snprintf(line1, sizeof(line1), "IR A:%02X C:%02X %s",
                     addr, cmd, rpt ? "RPT" : "   ");
            snprintf(line2, sizeof(line2), "Raw: 0x%08X ", (unsigned int)raw);

            lcd_set_cursor(0, 0);
            lcd_print(line1);
            lcd_set_cursor(0, 1);
            lcd_print(line2);
        }

        gpio_pin_toggle_dt(&led1);
    }

    return 0;
}