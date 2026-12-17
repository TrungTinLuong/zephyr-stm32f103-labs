# Hiện thực các Module Thực hành trên Kit STM32 dựa trên Zephyr RTOS

- **Mã đề tài:** `HK261-DCLV-001` & `HK261-DAGD1-594`
- **Cán bộ hướng dẫn:** TS. Lê Trọng Nhân
- **Sinh viên thực hiện:** Lương Trung Tín (`1852203`), Vĩnh Khang
- **Nền tảng:** Kit `LOTUS-F103` (STM32F103) + `Arduino Uno Shield` & `AIoT Kit` (OhStem) + `Zephyr RTOS v4.4.0`

> Tài liệu phần cứng chi tiết xem tại: [`HARDWARE_SPEC.md`](./HARDWARE_SPEC.md)

---

## 1. Yêu cầu phần cứng & phần mềm

### Phần cứng
- Kit thí nghiệm **LOTUS-F103** (MCU STM32F103, tích hợp mạch nạp ST-LINK/V2 onboard).
- **Arduino Uno Shield** (OhStem) + **Bộ AIoT Kit** (LCD 16x2 I2C, DHT20, Cảm biến Ánh sáng, Độ ẩm đất, PIR, Relay, Quạt mini, dây tín hiệu 4-pin).
- Cáp **Micro-USB** có truyền dữ liệu (cắm vào cổng **`STLINK`** trên bo mạch).

### Phần mềm (trên Windows 10/11 64-bit)
- **Visual Studio Code** + 6 Extensions:
  - `ms-vscode.cpptools-extension-pack` (C/C++ Extension Pack)
  - `ms-vscode.cmake-tools` (CMake Tools)
  - `plorefice.devicetree` (DeviceTree)
  - `nordic-semiconductor.nrf-kconfig` (Kconfig for the Zephyr Project)
  - `ms-vscode.vscode-serial-monitor` (Serial Monitor)
  - `marus25.cortex-debug` (Cortex-Debug)
- **Công cụ nền:** `CMake`, `Ninja`, `Python 3.12` (khuyên dùng `3.10–3.12`), `Git`, `dtc` (Device Tree Compiler), `wget`, `7-Zip`.
- **Mã nguồn & Toolchain:** Zephyr RTOS **`v4.4.0`** + Zephyr SDK **`1.0.1`** (`arm-zephyr-eabi`, kèm sẵn `OpenOCD`).

---

## 2. Hướng dẫn cài đặt môi trường từ đầu (Dành cho thành viên mới / Khóa sau)

> 💡 **Lưu ý dung lượng:** Bộ mã nguồn Zephyr + SDK chiếm khoảng **10–12 GB**. Nếu ổ `C:` bị đầy hoặc tên người dùng Windows có dấu/khoảng trắng, hãy cài toàn bộ vào một thư mục riêng ở ổ khác (ví dụ **`D:\DoAn`** hoặc **`D:\zephyrproject`**) như hướng dẫn dưới đây.

### Bước 1: Cài công cụ nền & VS Code Extensions
Mở **Command Prompt (`cmd.exe`)** chạy:
```cmd
winget install Kitware.CMake Ninja-build.Ninja oss-winget.gperf Python.Python.3.12 Git.Git oss-winget.dtc wget 7zip.7zip
```
Cài xong, **đóng `cmd` và mở lại `cmd` mới** để cập nhật biến môi trường `PATH`, rồi cài 6 Extension cho VS Code:
```cmd
code --install-extension ms-vscode.cpptools-extension-pack && code --install-extension ms-vscode.cmake-tools && code --install-extension plorefice.devicetree && code --install-extension nordic-semiconductor.nrf-kconfig && code --install-extension ms-vscode.vscode-serial-monitor && code --install-extension marus25.cortex-debug
```

### Bước 2: Tạo môi trường ảo Python (`.venv`) và cài `west` + `ninja`
Ví dụ cài đặt tại `D:\DoAn` (nếu dùng thư mục khác, thay `D:\DoAn` tương ứng):
```cmd
D:
mkdir D:\DoAn
cd D:\DoAn
python -m venv .venv
D:\DoAn\.venv\Scripts\activate.bat
pip install west ninja
```
*(Việc cài thêm `pip install ninja` giúp đặt sẵn `ninja.exe` trong `.venv\Scripts`, tránh lỗi đứt liên kết symlink của WinGet).*

### Bước 3: Tải mã nguồn Zephyr `v4.4.0`
```cmd
cd D:\DoAn
west init -m https://github.com/zephyrproject-rtos/zephyr --mr v4.4.0 .
west update
west zephyr-export
cmd /c zephyr\scripts\utils\west-packages-pip-install.cmd
```
*(Nếu `west zephyr-export` báo không tìm thấy `cmake`, mở lại `cmd` mới hoặc thêm `set "PATH=C:\Program Files\CMake\bin;%PATH%"`).*

### Bước 4: Cài Zephyr SDK (`arm-zephyr-eabi`) cùng vào Workspace
Để tránh giải nén 1.5 GB vào ổ `C:`, dùng cờ `--install-dir`:
```cmd
cd D:\DoAn\zephyr
west sdk install --install-dir D:\DoAn\zephyr-sdk -t arm-zephyr-eabi
```
*(Nếu báo thiếu `7z`, chạy `set "PATH=C:\Program Files\7-Zip;%PATH%"` trước khi chạy lại lệnh trên).*

### Bước 5: Kéo Repo bài thực hành này về Workspace
Tại thư mục gốc workspace (`D:\DoAn`), kéo toàn bộ repo này vào thư mục **`applications`**:
```cmd
cd D:\DoAn
git clone <LINK_REPO_GITHUB> applications
```
Sau đó thiết lập board mặc định một lần duy nhất cho toàn bộ workspace:
```cmd
cd D:\DoAn\applications
west config build.board stm32_min_dev/stm32f103xb
```
Từ giờ trở đi, bên trong bất kỳ thư mục bài lab nào, bạn chỉ cần gõ **`west build`**, **`west build -p`** (build sạch khi sửa `app.overlay`) và **`west flash`**!

> **Ghi chú cố định đường dẫn (nếu máy bạn không tự nhận `cmake` hoặc `7z` trong terminal mới):**
> Có thể mở file `<workspace>\.venv\Scripts\activate.bat` và chèn thêm ở cuối file:
> `set "PATH=C:\Program Files\CMake\bin;C:\Program Files\7-Zip;%PATH%"`
> Trong `.vscode/settings.json` và `.vscode/tasks.json` của mỗi bài lab đã dùng đường dẫn tương đối `${workspaceFolder}\..\..` (giả định bài lab nằm tại `<workspace>\applications\<ten_bai>`). Nếu đặt thư mục ở vị trí khác, hãy mở 2 file đó và chỉnh lại đường dẫn.

---

## 3. Quy tắc thao tác an toàn trong VS Code
1. **Mở đúng thư mục bài Lab:** Dùng **File ▸ Open Folder...** trỏ vào từng bài cụ thể (ví dụ `applications\lab03_i2c_dht20`), không mở thư mục cha hay môn khác chung cửa sổ.
2. **Kiểm tra Terminal `(.venv)`:** Bấm `` Ctrl + ` `` và đảm bảo đầu dòng có chữ **`(.venv)`** (nếu hiện `PowerShell`, bấm mũi tên `v` cạnh dấu `+` chọn **`Zephyr (cmd)`**).
3. **Không bấm nút đỏ nRF ở góc dưới phải** (nếu máy có cài extension khác như ESP-IDF hay nRF Connect, bỏ qua thông báo của chúng và chỉ gõ `west build` / `west flash` trong Terminal hoặc dùng **Terminal ▸ Run Task...**).

---

## 4. Danh mục các Module đã hoàn thành & kiểm chứng
| Thư mục | Chủ đề | Nội dung chính |
| :--- | :--- | :--- |
| `bkit_blinky` | **Lab 01 — GPIO cơ bản** | Nháy LED1 (`PA5`), đọc nút `USER` (`PC13`) có Pull-up chống nhiễu & Debounce. |
| `lab02_i2c` | **Lab 02 — I2C & LCD 16x2** | Remap `&i2c1` sang `PB8/PB9`, quét địa chỉ I2C (`0x21`, `0x38`), hiển thị LCD 16x2. |
| `lab03_i2c_dht20` | **Lab 03 — Zephyr Sensor API** | Đọc nhiệt độ/độ ẩm `DHT20` (`aosong,dht20`), giải cứu treo I2C (`i2c_recover_bus`), hiển thị LCD. |
| `lab04_adc` | **Lab 04 — ADC cảm biến** | Đọc Ánh sáng (`A0/PA0`) & Độ ẩm đất (`A2/PA4`) với `ADC_ACQ_TIME_MAX` và lọc trung bình 16 mẫu. |
| `lab05_gpio_interrupt` | **Lab 05 — Ngắt ngoài & RTOS Sync** | Ngắt PIR (`PA8`) + Ngắt nút `USER` (`PC13`), điều khiển Relay (`PC7`), đồng bộ bằng `k_sem`. |
| `lab06_pwm` | **Lab 06 — Timer / PWM** | Xuất PWM `20 kHz` trên `TIM1_CH1` (`PA8`) điều tốc Quạt mini 5 cấp tốc độ. |

---

## 5. Tổng hợp các "Bẫy" & Xử lý sự cố thực tế (Troubleshooting)
1. **Lỗi nạp OpenOCD (`TARGET: stm32f1x.cpu - Not halted` / `read at 0xe0042004 failed`):**
   - *Nguyên nhân:* Mạch nạp ST-Link trên `LOTUS-F103` không nối chân `NRST`. Mặc định Zephyr tắt khối debug khi ngủ `k_msleep()` (`WFI`).
   - *Cách xử lý chuẩn:* Bật **`CONFIG_STM32_ENABLE_DEBUG_SLEEP_STOP=y`** trong `prj.conf` (chú ý tắt cờ này khi làm sản phẩm thực tế chạy pin). Ở lần nạp đầu tiên (hoặc nếu thỉnh thoảng bị trượt nhịp SWD), **nhấn giữ nút `RST`**, gõ `west flash`, thấy OpenOCD nhận `Cortex-M3 detected` thì **nhả nút `RST`**.
   - *Lưu ý:* Không dùng `--runner stm32cubeprogrammer` trên bo mạch này vì sẽ gặp lỗi `DEV_TARGET_CMD_ERR`.
2. **Màn hình LCD bị đơ chữ cũ sau khi nạp lại code:**
   - Gọi **`i2c_recover_bus(i2c_dev);`** trước `lcd_init()` để phát 9 xung clock giải cứu slave đang giữ chân `SDA`, hoặc rút cắm lại cáp USB trong 2 giây.
   - Nếu sáng đèn nền nhưng không thấy chữ: chỉnh biến trở **`CONTRAST`** phía sau màn hình LCD.
3. **Nút bấm hoặc chân ADC đọc bị nhảy loạn xạ:**
   - Tuyệt đối không cấu hình `GPIO_INPUT` thả nổi (phải kèm `GPIO_PULL_UP` hoặc `GPIO_PULL_DOWN`).
   - Với cảm biến quang trở trở kháng cao (`GL5528`), bắt buộc dùng `ADC_ACQ_TIME_MAX` trong `app.overlay`, `ADC_REF_INTERNAL` cho `st,stm32f1-adc` (tránh lỗi `-22`), và lấy trung bình nhiều mẫu.
4. **Cảnh báo `[-Wformat-truncation=]` ở `snprintf`:**
   - Khai báo mảng chuỗi kích thước tối thiểu `char buf[32];` thay vì `17`.
5. **Xung đột chân `PA9` (`D8`) với `USART1_TX`:**
   - Nếu dùng `D8 (PA9)` làm PWM/GPIO, phải tắt `CONFIG_SERIAL=n`, `CONFIG_CONSOLE=n`, `CONFIG_UART_CONSOLE=n` trong `prj.conf` và `&usart1 { status = "disabled"; };` trong `app.overlay`.