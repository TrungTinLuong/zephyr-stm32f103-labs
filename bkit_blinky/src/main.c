/*
    STM32_Programmer_CLI.exe -c port=swd -e all
*/
/*
    STM32_Programmer_CLI.exe -c port=swd -e all
*/

/*
 * BKIT LOTUS - Blinky kết hợp nút bấm USER (PC13) chuẩn chống nhiễu
 * - Nút USER: Chân PC13, tích cực mức thấp (Nhấn = 0, Thả = 1)
 * - LED1: Chân PA5
 */
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>

#define BLINK_INTERVAL_MS 1000  /* Chu kỳ nháy 1 giây */
#define POLL_INTERVAL_MS  20    /* Quét nút bấm mỗi 20ms */

#define LED0_NODE DT_ALIAS(led0)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);

/* Nút USER chính xác là chân PC13 */
static const struct device *gpioc_dev = DEVICE_DT_GET(DT_NODELABEL(gpioc));

int main(void)
{
    bool is_blinking = true;
    int prev_btn_state = 1; /* Mặc định thả ra là mức 1 (PULL_UP) */
    int timer_count = 0;
    int debounce_lock = 0;

    if (!gpio_is_ready_dt(&led)) {
        return 0;
    }
    gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE);

    /* Cấu hình PC13 làm Input có điện trở kéo lên PULL_UP để chống nhiễu */
    if (device_is_ready(gpioc_dev)) {
        gpio_pin_configure(gpioc_dev, 13, GPIO_INPUT | GPIO_PULL_UP);
    }

    while (1) {
        int curr_btn_state = 1;
        if (device_is_ready(gpioc_dev)) {
            curr_btn_state = gpio_pin_get(gpioc_dev, 13);
        }

        /* Giảm bộ đếm khóa phím debounce */
        if (debounce_lock > 0) {
            debounce_lock -= POLL_INTERVAL_MS;
        }

        /* Bắt cạnh xuống (Falling Edge): Chuyển từ Thả (1) sang Nhấn (0) */
        if (prev_btn_state == 1 && curr_btn_state == 0 && debounce_lock <= 0) {
            is_blinking = !is_blinking; /* Đảo trạng thái nháy */
            debounce_lock = 200;        /* Khóa chống rung phím 200ms */

            if (!is_blinking) {
                gpio_pin_set_dt(&led, 0); /* Khi tạm dừng thì tắt LED */
            }
        }
        prev_btn_state = curr_btn_state;

        /* Điều khiển nháy đèn định thời 1 giây */
        if (is_blinking) {
            timer_count += POLL_INTERVAL_MS;
            if (timer_count >= BLINK_INTERVAL_MS) {
                gpio_pin_toggle_dt(&led);
                timer_count = 0;
            }
        }

        k_msleep(POLL_INTERVAL_MS);
    }

    return 0;
}