# Đặc tả Phần cứng & Sơ đồ chân (LOTUS-F103 + OhStem Shield + AIoT Kit)

Tài liệu này tổng hợp sơ đồ chân **đã kiểm chứng thực tế trên phần cứng**, dùng làm chuẩn chung cho toàn bộ mã nguồn trong repo (cũng như dùng làm ngữ cảnh khi tra cứu tài liệu kỹ thuật).

## 1. Cấu hình Zephyr chuẩn của dự án
- **Zephyr RTOS:** `v4.4.0`
- **Zephyr SDK:** `1.0.1` (toolchain `arm-zephyr-eabi`)
- **Board target:** `stm32_min_dev/stm32f103xb`
- **Công cụ nạp mặc định:** `openocd` qua mạch nạp ST-LINK/V2 onboard (cắm cổng **STLINK** trên board).

## 2. Sơ đồ chân Kit `LOTUS-F103` (STM32F103)
Theo bảng chú thích Jumper in mặt sau và sơ đồ chân in mặt trước bo mạch:
- **`JP1 = USER LED`:**
  - `LED1` (xanh lá): **`PA5`** (trùng chân Arduino `SCK/D13`), tích cực mức cao (`GPIO_ACTIVE_HIGH`).
  - `LED2`: **`PC9`**, tích cực mức cao (`GPIO_ACTIVE_HIGH`).
- **`JP2 = USB`:** `PA12`, `PA11`, `PD2`.
- **`JP3 = STLINK`:** Nối `SWDIO`, `SWCLK` (lưu ý: mạch nạp onboard **không** nối chân Reset cứng `NRST` sang chip chính).
- **`JP4 = USER BUTTON`:** Nút `USER` nằm ở **`PC13`**, tích cực mức thấp, cần bật điện trở kéo lên nội (`GPIO_ACTIVE_LOW | GPIO_PULL_UP`).
- **Mạch nạp & Công tắc khác:**
  - Cổng nạp: Micro-USB nhãn **`STLINK`** (không có Virtual COM Port UART trên mạch nạp này).
  - Cổng **`USB`**: USB thiết bị của MCU chính (không dùng để nạp ST-Link).

## 3. Ánh xạ chân `Arduino Uno Shield` (OhStem) khi cắm lên `LOTUS-F103`
> ⚠️ **Lưu ý cực kỳ quan trọng:** Gạt công tắc nguồn **`3V3 _ VCC _ 5V`** ở góc Shield về phía **`3V3`** trước khi cắm các module AIoT Kit (LCD, DHT20, Ánh sáng, Độ ẩm đất, PIR, Relay, Quạt mini đều dùng 3.3V).

### Bus I2C (4 cổng màu ĐỎ nhãn `I2C` trên Shield)
- Tất cả 4 cổng đỏ đấu song song vào chân Arduino `SCL/D15` & `SDA/D14` ➔ trên `LOTUS-F103` tương ứng **`PB8 (SCL)`** và **`PB9 (SDA)`** (`&i2c1`).
- **Bắt buộc** remap `&i2c1` trong `app.overlay` sang `i2c1_scl_remap1_pb8` và `i2c1_sda_remap1_pb9` (vì mặc định `stm32_min_dev.dts` dùng `PB6/PB7`).

### Cổng Analog ADC (4 cổng màu VÀNG trên Shield)
- `A0` ➔ **`PA0`** (`&adc1` kênh `0`)
- `A1` ➔ **`PA1`** (`&adc1` kênh `1`)
- `A2` ➔ **`PA4`** (`&adc1` kênh `4`)
- `A3` ➔ **`PB0`** (`&adc1` kênh `8`)

### Cổng Digital (4 cổng màu TRẮNG trên Shield)
- `D3-D4` ➔ `D3 = PB3`, `D4 = PB5` *(Lưu ý bẫy JTAG: `PB3` mặc định bị JTAG `JTDO` chiếm dụng, cần cấu hình `swj-cfg = "jtag-disable"` nếu dùng).*
- `D5-D6` ➔ `D5 = PB4`, `D6 = PB10` *(Lưu ý bẫy JTAG: `PB4` mặc định bị JTAG `JNTRST` chiếm dụng).*
- `D7-D8` ➔ `D7 = PA8` (`TIM1_CH1`), `D8 = PA9` (`TIM1_CH2` / lưu ý trùng `USART1_TX`, cần tắt `&usart1` và `CONFIG_SERIAL=n` nếu dùng `PA9` làm PWM/GPIO).
- `D9-D10` ➔ `D9 = PC7`, `D10 = PB6`.

## 4. Thông số thực tế các module OhStem AIoT Kit đã kiểm chứng
| Thiết bị | Chuẩn giao tiếp | Điện áp | Cổng cắm / Địa chỉ | Ghi chú thực nghiệm |
| :--- | :--- | :--- | :--- | :--- |
| **LCD 16x2** | I2C (`PCF8574`) | 3.3V | Cổng Đỏ `I2C` — Địa chỉ **`0x21`** | Vặn biến trở **`CONTRAST`** sau lưng nếu sáng đèn nhưng chưa thấy chữ. |
| **DHT20** | I2C (`aosong,dht20`) | 3.3V | Cổng Đỏ `I2C` — Địa chỉ **`0x38`** | Hỗ trợ sẵn Zephyr Sensor API (`CONFIG_SENSOR=y`, `CONFIG_DHT20=y`). |
| **Cảm biến Ánh sáng** | ADC (`GL5528`) | 3.3V | Cổng Vàng **`A0` (`PA0`)** | Trở kháng tối lên tới `1 MΩ`, cần `ADC_ACQ_TIME_MAX` + lọc trung bình nhiều mẫu. |
| **Cảm biến Độ ẩm đất** | ADC | 3.3V | Cổng Vàng **`A2` (`PA4`)** | Cần `ADC_REF_INTERNAL` cho `st,stm32f1-adc`. |
| **Cảm biến PIR** | Digital Input (Ngắt) | 3.3V | Cổng Trắng **`D7-D8` (`PA8`)** | Chờ 5–10 giây ổn định sau khi cấp điện; kích cạnh lên khi có chuyển động. |
| **Module Relay** | Digital Output | 3.3V | Cổng Trắng **`D9-D10` (`PC7`)** | Tích cực mức cao (không đấu tải 220V khi thực hành). |
| **Quạt mini** | PWM (`20 kHz`) | 3.3V | Cổng Trắng **`D7-D8` (`PA8`)** | Kiểm chứng thực tế trên cả GPIO & PWM: module chỉ quay **1 chiều thuận** (`0–100%`). |