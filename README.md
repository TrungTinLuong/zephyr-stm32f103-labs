# Thực hành STM32F103 với Zephyr RTOS

Repo lưu mã nguồn các bài lab và ghi chú cài đặt cho bộ kit **LOTUS-F103** + **Arduino Uno Shield** + **AIoT Kit (OhStem)** chạy trên **Zephyr RTOS v4.4.0**.

> Chi tiết sơ đồ chân xem tại [`HARDWARE_SPEC.md`](./HARDWARE_SPEC.md).

---

## 1. Công cụ cần có trên máy (Windows 10/11 64-bit)
- **VS Code** + 6 Extensions:
  `ms-vscode.cpptools-extension-pack`, `ms-vscode.cmake-tools`, `plorefice.devicetree`, `nordic-semiconductor.nrf-kconfig`, `ms-vscode.vscode-serial-monitor`, `marus25.cortex-debug`.
- **Bộ công cụ nền:** `CMake`, `Ninja`, `Python 3.12` (nên dùng `3.10–3.12`), `Git`, `dtc`, `wget`, `7-Zip`.
- **Zephyr RTOS `v4.4.0`** + **Zephyr SDK `1.0.1`** (`arm-zephyr-eabi`, đã kèm sẵn `OpenOCD`).

---

## 2. Hướng dẫn cài đặt từ đầu (làm theo nếu máy mới cài lần đầu)

> **Mẹo tránh đầy ổ C:** Bộ mã nguồn Zephyr + SDK nặng khoảng 10–12 GB. Nếu ổ C ít chỗ trống hoặc tên user Windows có dấu cách, hãy cài toàn bộ vào một thư mục riêng ở ổ khác (ví dụ `D:\DoAn`).

### Bước 1: Cài công cụ nền và Extensions
Mở `cmd.exe` (quyền bình thường) chạy:
```cmd
winget install Kitware.CMake Ninja-build.Ninja oss-winget.gperf Python.Python.3.12 Git.Git oss-winget.dtc wget 7zip.7zip
```
Cài xong nhớ **đóng `cmd` và mở lại `cmd` mới** để cập nhật `PATH`, rồi cài nhanh 6 extension cho VS Code:
```cmd
code --install-extension ms-vscode.cpptools-extension-pack && code --install-extension ms-vscode.cmake-tools && code --install-extension plorefice.devicetree && code --install-extension nordic-semiconductor.nrf-kconfig && code --install-extension ms-vscode.vscode-serial-monitor && code --install-extension marus25.cortex-debug
```

### Bước 2: Tạo môi trường ảo `.venv` và tải Zephyr `v4.4.0`
Ví dụ tạo workspace tại `D:\DoAn` (nếu dùng thư mục khác thì đổi đường dẫn tương ứng):
```cmd
D:
mkdir D:\DoAn
cd D:\DoAn
python -m venv .venv
D:\DoAn\.venv\Scripts\activate.bat
pip install west ninja
```
*(Cài `pip install ninja` trực tiếp vào `.venv` để tránh lỗi mất symlink `ninja.exe` của WinGet).*

Tiếp tục tải Zephyr v4.4.0:
```cmd
cd D:\DoAn
west init -m https://github.com/zephyrproject-rtos/zephyr --mr v4.4.0 .
west update
west zephyr-export
cmd /c zephyr\scripts\utils\west-packages-pip-install.cmd
```
*(Nếu bước `west zephyr-export` báo thiếu `cmake`, chạy `set "PATH=C:\Program Files\CMake\bin;%PATH%"`).*

### Bước 3: Cài Zephyr SDK vào chung Workspace
Dùng `--install-dir` để không bị giải nén nhầm 1.5 GB vào ổ C:
```cmd
cd D:\DoAn\zephyr
west sdk install --install-dir D:\DoAn\zephyr-sdk -t arm-zephyr-eabi
```
*(Nếu báo thiếu `7z`, chạy `set "PATH=C:\Program Files\7-Zip;%PATH%"` trước rồi chạy lại).*

### Bước 4: Kéo Repo này về `applications` và khóa board mặc định
```cmd
cd D:\DoAn
git clone https://github.com/TrungTinLuong/zephyr-stm32f103-labs.git applications
cd D:\DoAn\applications
west config build.board stm32_min_dev/stm32f103xb
```
Từ giờ bên trong mỗi bài lab, chỉ cần gõ **`west build`** (hoặc **`west build -p`** khi sửa `app.overlay`) và **`west flash`**.

> **Lưu ý về đường dẫn:**
> - Nếu mở terminal mới trong VS Code bị báo thiếu `cmake` hoặc `7z`, mở file `<workspace>\.venv\Scripts\activate.bat` và thêm ở dòng cuối: `set "PATH=C:\Program Files\CMake\bin;C:\Program Files\7-Zip;%PATH%"`.
> - Trong `.vscode/settings.json` và `.vscode/tasks.json` của từng bài đã dùng đường dẫn tương đối `${workspaceFolder}\..\..` (giả định bạn mở đúng thư mục `<workspace>\applications\<tên_bài>`). Nếu đặt khác cấu trúc này hoặc cài CMake ở ổ khác `C:\Program Files\CMake\bin`, hãy sửa lại trong 2 file `.vscode` đó.

---

## 3. Lưu ý nhanh khi dùng VS Code
1. Luôn mở đúng thư mục của từng bài (**File ▸ Open Folder...**), không mở chung thư mục với các môn khác.
2. Kiểm tra Terminal (`Ctrl + `` `) phải có chữ **`(.venv)`** ở đầu dòng (nếu thấy PowerShell thì bấm mũi tên `v` cạnh dấu `+` chọn **`Zephyr (cmd)`**).
3. Bỏ qua các thông báo/nút đỏ của extension khác (nRF Connect / ESP-IDF) nếu có cài trên máy, chỉ build/nạp qua Terminal hoặc **Terminal ▸ Run Task...**.

---

## 4. Danh sách các bài Lab đã chạy thực tế
- `bkit_blinky`: Nháy `LED1` (`PA5`), đọc nút `USER` (`PC13`) có `PULL_UP` chống nhiễu và debounce.
- `lab02_i2c`: Remap `&i2c1` sang `PB8/PB9`, quét địa chỉ I2C và hiển thị chữ lên LCD 16x2 (`0x21`).
- `lab03_i2c_dht20`: Đọc nhiệt độ/độ ẩm `DHT20` (`aosong,dht20`) bằng Sensor API + `i2c_recover_bus` + hiện lên LCD.
- `lab04_adc`: Đọc cảm biến Ánh sáng (`A0/PA0`) & Độ ẩm đất (`A2/PA4`) dùng `ADC_ACQ_TIME_MAX` và lấy trung bình 16 mẫu lọc nhiễu 50Hz.
- `lab05_gpio_interrupt`: Ngắt ngoài PIR (`PA8`) + Ngắt nút `USER` (`PC13`), đóng/cắt Relay (`PC7`), đồng bộ bằng `k_sem`.
- `lab06_pwm`: Xuất PWM `20 kHz` trên `TIM1_CH1` (`PA8`) chỉnh 5 cấp tốc độ Quạt mini.
- `lab07_ultrasonic`: Đo khoảng cách bằng Siêu âm `HC-SR04` (`PC7`/`PB6`) qua Sensor API, cảnh báo gần và nút `HOLD/LIVE`.
- `lab08_servo`: Điều khiển góc quay Servo MG90 `0°–180°` bằng PWM `50 Hz` (`st,prescaler = <71>`, xung `500–2500 µs`).
- `lab09_rgb_led`: Điều khiển 4 LED RGB `WS2812` trên `PC7` bằng bộ đếm chu kỳ `DWT->CYCCNT` (72 MHz) + `GPIOC->BSRR`.
- `lab10_ir_remote`: Giải mã tín hiệu Remote hồng ngoại chuẩn NEC (38 kHz) bằng ngắt ngoài 2 cạnh và `k_cycle_get_32()`.
- `lab11_rtos_multithread`: Chạy đồng thời 4 luồng (`K_THREAD_DEFINE`), bảo vệ bus I2C dùng chung bằng `k_mutex` và truyền tin qua `k_msgq`.

---

## 5. Kinh nghiệm xử lý các lỗi hay gặp
1. **Lỗi OpenOCD (`Not halted` / `read at 0xe0042004 failed`):** Do `LOTUS-F103` không nối chân `NRST` vào ST-Link và mặc định Zephyr tắt debug khi ngủ `k_msleep()`. Cần bật `CONFIG_STM32_ENABLE_DEBUG_SLEEP_STOP=y` trong `prj.conf` (lúc làm sản phẩm chạy pin nhớ tắt đi). Ở lần nạp đầu tiên hoặc khi lỡ bị trượt nhịp, nhấn giữ `RST`, gõ `west flash`, thấy nhận `Cortex-M3 detected` thì thả `RST`. Không dùng `--runner stm32cubeprogrammer` trên bo này vì dính `DEV_TARGET_CMD_ERR`.
2. **LCD bị đơ chữ cũ sau khi nạp lại I2C:** Gọi `i2c_recover_bus(i2c_dev);` trước `lcd_init()`, hoặc rút cắm lại cáp USB. Chưa thấy chữ thì vặn biến trở `CONTRAST` sau lưng LCD.
3. **Nút bấm hoặc ADC nhảy số loạn:** Không để chân input thả nổi; quang trở trở kháng cao (`1 MΩ`) phải đặt `ADC_ACQ_TIME_MAX`, dùng `ADC_REF_INTERNAL` cho STM32F1 (tránh lỗi `-22`) và lấy trung bình nhiều mẫu; tránh chạm tay trần vào mặt mạch cảm biến ánh sáng.
4. **Cảnh báo `[-Wformat-truncation=]` khi dùng `snprintf`:** Đặt buffer chuỗi cỡ `32` byte trở lên thay vì `17`.
5. **Tràn Timer 16-bit khi làm PWM 50Hz (Servo):** `TIM1` chạy 72 MHz, nếu giữ `st,prescaler = <0>` chu kỳ 20ms cần 1.440.000 tick sẽ tràn `65535`; phải đặt `st,prescaler = <71>` (1 MHz, 1 tick = 1 µs).
6. **Xung đột `PA9` (`D8`) với `USART1_TX`:** Nếu dùng `D8` làm PWM/GPIO thì tắt `CONFIG_SERIAL=n` (cùng console) trong `prj.conf` và `&usart1 { status = "disabled"; };` trong `app.overlay`.