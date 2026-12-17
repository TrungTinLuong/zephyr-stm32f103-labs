# Ghi chú phần cứng (LOTUS-F103 + Arduino Uno Shield + AIoT Kit)

Tổng hợp sơ đồ chân và thông số linh kiện đã test chạy thực tế trên mạch thật để dùng chung trong nhóm và viết tài liệu hướng dẫn.

## 1. Môi trường chuẩn của Repo
- **Zephyr RTOS:** `v4.4.0`
- **Zephyr SDK:** `1.0.1` (`arm-zephyr-eabi`)
- **Board target:** `stm32_min_dev/stm32f103xb`
- **Nạp code:** `openocd` qua cổng Micro-USB nhãn **`STLINK`** trên board (cổng này chỉ nạp SWD, không có Virtual COM Port UART). Cổng **`USB`** còn lại là USB của MCU, không dùng để nạp.

## 2. Sơ đồ chân trên kit `LOTUS-F103`
Theo bảng jumper in mặt sau và ký hiệu mặt trước bo mạch:
- **`JP1 = USER LED`:** `LED1` = **`PA5`** (trùng chân Arduino `D13`), `LED2` = **`PC9`** (tích cực mức cao).
- **`JP2 = USB`:** `PA12`, `PA11`, `PD2`.
- **`JP3 = STLINK`:** Nối `SWDIO`, `SWCLK` (mạch nạp onboard không nối chân Reset cứng `NRST` sang MCU).
- **`JP4 = USER BUTTON`:** Nút `USER` = **`PC13`** (tích cực mức thấp, cần bật `GPIO_PULL_UP`).

## 3. Chân khi cắm `Arduino Uno Shield` (OhStem) lên `LOTUS-F103`
> Nhớ gạt công tắc nguồn **`3V3 _ VCC _ 5V`** ở góc Shield sang **`3V3`** trước khi cắm các module 3.3V của AIoT Kit. Riêng hàng rào 3 chân ở giữa Shield (`GND - 5V - SIG`) cấp thẳng `5V` cho Servo.

- **4 cổng Đỏ `I2C`:** Đấu chung vào `SCL/D15` & `SDA/D14` ➔ **`PB8 (SCL)`** và **`PB9 (SDA)`** (`&i2c1`). Bắt buộc remap `&i2c1` sang `PB8/PB9` trong `app.overlay` (mặc định Zephyr dùng `PB6/PB7`).
- **4 cổng Vàng `ADC`:** `A0` = **`PA0`** (`CH0`), `A1` = **`PA1`** (`CH1`), `A2` = **`PA4`** (`CH4`), `A3` = **`PB0`** (`CH8`).
- **4 cổng Trắng `Digital`:**
  - `D3-D4` (`PB3`, `PB5`) & `D5-D6` (`PB4`, `PB10`): Lưu ý `PB3`, `PB4` mặc định bị JTAG chiếm, phải tắt JTAG (`swj-cfg = "jtag-disable"`) nếu dùng.
  - `D7-D8` (`PA8`, `PA9`): `PA8` (`TIM1_CH1`) sạch; `PA9` (`TIM1_CH2`) trùng chân `USART1_TX`, nếu dùng `PA9` làm PWM/GPIO thì phải tắt `&usart1` trong `app.overlay` và `CONFIG_SERIAL=n` trong `prj.conf`.
  - `D9-D10` (`PC7`, `PB6`): Sạch, không đụng JTAG hay UART (vì `I2C1` đã chuyển sang `PB8/PB9`).

## 4. Thông số các module đã test thực tế
| Module | Giao tiếp | Nguồn | Cổng cắm / Địa chỉ | Lưu ý thực nghiệm |
| :--- | :--- | :--- | :--- | :--- |
| **LCD 16x2** | I2C (`PCF8574`) | 3.3V | Cổng Đỏ `I2C` (`0x21`) | Sáng đèn mà chưa thấy chữ thì vặn biến trở `CONTRAST` sau lưng LCD. |
| **DHT20** | I2C (`aosong,dht20`) | 3.3V | Cổng Đỏ `I2C` (`0x38`) | Dùng sẵn Zephyr Sensor API (`CONFIG_SENSOR=y`, `CONFIG_DHT20=y`). |
| **Ánh sáng (`GL5528`)** | ADC | 3.3V | Cổng Vàng `A0` (`PA0`) | Trở kháng tối tới `1 MΩ`, dùng `ADC_ACQ_TIME_MAX` + lọc trung bình 16 mẫu. |
| **Độ ẩm đất** | ADC | 3.3V | Cổng Vàng `A2` (`PA4`) | Bắt buộc dùng `ADC_REF_INTERNAL` cho `st,stm32f1-adc`. |
| **Cảm biến PIR** | Digital Input (Ngắt) | 3.3V | Cổng Trắng `D7-D8` (`PA8`) | Đợi 5–10s ổn định sau khi cấp nguồn. |
| **Relay** | Digital Output | 3.3V | Cổng Trắng `D9-D10` (`PC7`) | Tích cực mức cao (chỉ test không tải khi thực hành). |
| **Quạt mini** | PWM (`20 kHz`) | 3.3V | Cổng Trắng `D7-D8` (`PA8`) | Đã test cả GPIO và PWM: module quạt này chỉ quay 1 chiều thuận (`0–100%`). |
| **Siêu âm (`HC-SR04`)** | Sensor API (`hc-sr04`) | 3.3V | Cổng Trắng `D9-D10` (`PC7` Trig, `PB6` Echo) | Vùng mù gần `< 2-3 cm`, đặt mặt vật cản phẳng vuông góc với 2 mắt đo. |
| **Servo MG90 180°** | PWM (`50 Hz` / `20 ms`) | 5V | Hàng giữa cột `7` (`PA8`) | Nhớ đặt `st,prescaler = <71>` cho `TIM1` để không bị tràn bộ đếm 16-bit. |
| **4 LED RGB (`WS2812`)** | Timing nano-giây | 3.3V | Cổng Trắng `D9-D10` (`PC7`) | Dùng `DWT->CYCCNT` (72 MHz) + `GPIOC->BSRR` + `irq_lock()` (vì `WS2812_STRIP_GPIO` chỉ hỗ trợ Nordic nRF). |
| **Mắt đọc IR & Remote** | Ngắt ngoài (`NEC 38kHz`) | 3.3V | Cổng Trắng `D9-D10` (`PC7`) | Giải mã khung 32-bit bằng `k_cycle_get_32()`; giữ phím lâu hiện mã lặp `RPT`. |
| **Hệ thống đa luồng** | `K_THREAD_DEFINE` + `k_mutex` + `k_msgq` | 3.3V | Kết hợp `I2C` + `A0` + `D7-D8` + `D9-D10` | Dùng `k_mutex` bảo vệ bus `I2C1` dùng chung giữa luồng DHT20 và LCD. |