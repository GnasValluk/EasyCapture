<p align="center">
  <img src="docs/icon.png" width="88" height="88" alt="EasyCapture">
</p>

<h1 align="center">EasyCapture</h1>

<p align="center">
  <b>Quay màn hình và âm thanh ứng dụng trên Windows — gọn, nhanh, không watermark.</b>
</p>

<p align="center">
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011-0078D4?logo=windows11&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white">
  <img alt="Giấy phép Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Phiên bản 1.1.0" src="https://img.shields.io/badge/version-1.1.0-5B6CFF">
</p>

<p align="center">
  <a href="docs/screenshot.png"><img src="docs/screenshot.png" width="620" alt="Giao diện EasyCapture — tab Quay"></a>
</p>

EasyCapture là ứng dụng desktop nhỏ gọn (một file `.exe`, không cần cài đặt), tập
trung vào đúng nhu cầu: **quay một cửa sổ ứng dụng cụ thể — kể cả khi cửa sổ đó bị
che khuất — và thu âm thanh riêng của ứng dụng đó, kể cả khi đã tắt âm lượng tổng
của máy.** Giao diện hai tab như Snipping Tool: chọn nguồn, bấm quay, xong.

- 🎬 **Quay toàn màn hình hoặc một cửa sổ** bằng Windows Graphics Capture (WGC).
- 🔊 **Tiếng ứng dụng hoặc tiếng hệ thống**, video H.264 + AAC trong MP4.
- ⏸️ **Tạm dừng / tiếp tục** — thời gian tạm dừng bị loại khỏi cả video lẫn âm thanh.
- 🟣 **Thanh điều khiển nhỏ khi quay** (đồng hồ, chấm đỏ nhấp nháy, tạm dừng, dừng)
  và **không bao giờ xuất hiện trong video**.
- 🌗 **Chủ đề Hệ thống / Sáng / Tối**, **Tiếng Việt / English**.
- ⌨️ Phím tắt toàn cục **F9** (quay/dừng), **F8** (tạm dừng/tiếp tục).
- 🚫 Không quảng cáo, không tài khoản, không telemetry.

## Ảnh giao diện

| Quay — sáng | Cài đặt — sáng |
| --- | --- |
| ![Tab Quay, giao diện sáng](docs/screenshot.png) | ![Tab Cài đặt, giao diện sáng](docs/settings.png) |

| Quay — tối | Cài đặt — tối |
| --- | --- |
| ![Tab Quay, giao diện tối](docs/screenshot-dark.png) | ![Tab Cài đặt, giao diện tối](docs/settings-dark.png) |

Thanh điều khiển khi quay (HUD):

<p>
  <img src="docs/hud.png" width="300" alt="HUD đang quay: chấm đỏ, đồng hồ, tạm dừng, dừng">
  <img src="docs/hud-paused.png" width="300" alt="HUD đang tạm dừng: chấm vàng, nút tiếp tục, dừng">
</p>

> HUD luôn nổi trên cùng, kéo được bằng chuột, và được loại khỏi mọi API chụp màn
> hình bằng `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)` — nên video quay ra
> sạch, không dính nút bấm hay đồng hồ.

## Tính năng

- **Nguồn quay**
  - **Toàn bộ màn hình**: chọn màn hình cụ thể (hỗ trợ nhiều màn hình), quay ở độ
    phân giải gốc.
  - **Cửa sổ ứng dụng**: WGC vẫn quay đúng nội dung khi cửa sổ bị cửa sổ khác che,
    khi bạn alt-tab sang app khác, hoặc khi app ở chế độ borderless/maximized.
  - Cửa sổ đích đóng → tự dừng và lưu video, kèm thông báo.
- **Âm thanh**
  - `Tiếng ứng dụng` — thu riêng tiếng của cửa sổ đã chọn (và các tiến trình con)
    bằng WASAPI *process loopback*; không lẫn tiếng app khác và vẫn thu được khi
    âm lượng tổng đang tắt.
  - `Toàn hệ thống` — thu mọi âm thanh phát ra loa (WASAPI loopback).
  - `Tắt`.
  - Khi quay toàn màn hình, chỉ có `Toàn hệ thống` / `Tắt` (không có tiến trình đích).
- **Tạm dừng / tiếp tục** mà không tạo khoảng lặng: mốc thời gian video, đồng hồ
  âm thanh và frame cuối đều được dời đúng bằng thời gian đã tạm dừng.
- **HUD khi quay**: chấm đỏ nhấp nháy, đồng hồ `mm:ss` (hoặc `h:mm:ss`), nút
  tạm dừng/tiếp tục và nút dừng. Không chiếm focus, không hiện trong Alt-Tab.
- **Giao diện**
  - Hai tab **Quay** / **Cài đặt**, bố cục theo Snipping Tool.
  - Chủ đề **Hệ thống / Sáng / Tối**; màu nhấn cố định đồng bộ với logo.
  - **Tiếng Việt / English** (mặc định theo ngôn ngữ Windows).
  - Hỗ trợ DPI (125 %, 150 %…), điều hướng bằng bàn phím, focus ring.
- **Ghi hình**: 30/60 FPS, chất lượng `Chuẩn`/`Cao`, bitrate tự tính theo độ phân
  giải (bội số 100 kbps, kẹp 3–90 Mbps).
- **Tự thu nhỏ khi bắt đầu quay** để cửa sổ chính không lọt vào video (tuỳ chọn).
- **Kiểm tra thư mục lưu** trước khi quay: nếu không ghi được (ví dụ *Controlled
  folder access*), báo ngay thay vì tạo file lỗi.
- **Chế độ dòng lệnh** để tự động hoá/kiểm thử.

## Yêu cầu hệ thống

| Thành phần | Yêu cầu |
| --- | --- |
| Hệ điều hành | Windows 10 2004+ hoặc Windows 11 (khuyến nghị Windows 11) |
| Quay cửa sổ (WGC) | Windows 10 1903+ |
| Âm thanh riêng của ứng dụng | Windows 11, hoặc Windows 10 build **20348+** |
| Loại bỏ HUD khỏi video | Windows 10 2004+ (bản cũ hơn sẽ làm HUD thành ô đen trong video) |
| Chạy | Không cần cài đặt, không cần .NET; build tĩnh `/MT` |

## Tải và chạy

Tải `EasyCapture.exe` mới nhất ở trang
[**Releases**](https://github.com/GnasValluk/EasyCapture/releases) rồi chạy trực
tiếp (portable, không cần cài).

> File phát hành chưa ký số nên Windows SmartScreen có thể cảnh báo lần đầu. Chọn
> **More info → Run anyway**, hoặc tự build từ mã nguồn bên dưới.

## Sử dụng

1. Mở tab **Quay**.
2. Chọn **Toàn bộ màn hình** hoặc **Cửa sổ ứng dụng**.
3. Với cửa sổ: chọn cửa sổ trong danh sách (bấm **Làm mới** nếu app vừa mở). Danh
   sách chỉ hiện cửa sổ đang mở, không bị thu nhỏ.
4. Chọn **âm thanh** ngay trên tab Quay (FPS, chất lượng và thư mục lưu nằm trong
   **Cài đặt**).
5. Bấm **Bắt đầu quay** hoặc nhấn **F9**. Cửa sổ chính tự thu nhỏ (nếu bật tuỳ chọn).
6. Dùng HUD hoặc phím tắt để **tạm dừng/tiếp tục** và **dừng**. Video được lưu với
   tên `EasyCapture_YYYYMMDD_HHMMSS.mp4`.
7. Bấm **Mở thư mục** để mở thư mục và chọn sẵn file vừa quay.

### Phím tắt

| Phím | Tác dụng |
| --- | --- |
| `F9` | Bắt đầu / dừng quay (toàn cục, kể cả khi cửa sổ đang thu nhỏ) |
| `F8` | Tạm dừng / tiếp tục (toàn cục) |
| `Tab` / `Shift+Tab` | Di chuyển focus giữa các nhóm điều khiển |
| `←` `→` | Chọn tab, đổi chủ đề/ngôn ngữ, FPS, chất lượng |
| `↑` `↓` | Chọn cửa sổ/màn hình hoặc đổi tuỳ chọn âm thanh |
| `Space` / `Enter` | Kích hoạt điều khiển đang focus |

### Cài đặt

| Mục | Nội dung |
| --- | --- |
| **Giao diện → Chủ đề** | Hệ thống, Sáng, Tối |
| **Giao diện → Ngôn ngữ** | Tiếng Việt, English |
| **Ghi hình → Âm thanh** | Tiếng ứng dụng, Toàn hệ thống, Tắt |
| **Ghi hình → Tốc độ khung hình** | 30 FPS, 60 FPS |
| **Ghi hình → Chất lượng** | Chuẩn, Cao |
| **Ghi hình → Thư mục lưu** | Chọn thư mục bất kỳ có quyền ghi |
| **Ghi hình → Thu nhỏ khi bắt đầu quay** | Bật/tắt |
| **Giới thiệu** | Phiên bản, phím tắt, mở file log |

Mọi thay đổi được lưu ngay vào `%LOCALAPPDATA%\EasyCapture\settings.ini`.

### Nơi lưu dữ liệu

- **Video mặc định**: `%USERPROFILE%\Videos\EasyCapture`.
- Nếu Windows/Defender chặn ghi vào Videos (ví dụ bật *Controlled folder access*),
  app tự chuyển sang `%USERPROFILE%\EasyCapture`, rồi `%LOCALAPPDATA%\EasyCapture\Videos`.
  Bạn luôn có thể chọn thư mục khác trong **Cài đặt**.
- **Cấu hình**: `%LOCALAPPDATA%\EasyCapture\settings.ini`.
- **Log**: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`.

## Chế độ dòng lệnh

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4
```

- `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`
- `--audio app|system|none`, `--pid <pid>` (mặc định lấy pid của cửa sổ)
- `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`

Chế độ này không mở giao diện, phù hợp cho kiểm thử tự động.

Các cờ dành cho phát triển tài liệu (không mở cửa sổ):

```bat
EasyCapture.exe --preview out.png --preview-theme dark --preview-tab settings --preview-lang vi --preview-demo
EasyCapture.exe --preview-hud hud.png --preview-lang vi
EasyCapture.exe --preview-hud hud-paused.png --preview-lang vi --preview-hud-paused
```

## Build từ mã nguồn

Cần **Visual Studio 2022 Build Tools** với workload *Desktop development with C++*
(MSVC v143 + Windows SDK 10). Sau đó:

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

`build.cmd` tự tìm MSVC qua `vswhere`. Nếu bạn cài ở vị trí khác, đặt biến `VCVARS`:

```bat
set VCVARS=C:\duong\dan\VC\Auxiliary\Build\vcvars64.bat
build.cmd
```

### Smoke test

```bat
powershell -ExecutionPolicy Bypass -File tools\smoke.ps1
```

Script build app, mở Notepad, quay cửa sổ đó 3 giây kèm âm thanh ứng dụng rồi kiểm
tra MP4 bằng `ffprobe`. Cần `ffmpeg`/`ffprobe` trong `PATH` và desktop đang mở khoá.

### Biểu tượng ứng dụng

`src\icon.ico` và ảnh xem trước `src\icon_preview.png` được sinh bằng script:

```bat
powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
```

Script vẽ vector ở độ phân giải siêu mẫu rồi hạ mẫu, xuất đủ 10 kích thước
(16–256 px). Thêm `-Sheet` để xuất ảnh so sánh các phương án, hoặc `-Variant A|B|C`
để chọn phong cách khác. Nhớ chạy lại `build.cmd` sau khi đổi icon.

### Cấu trúc mã nguồn

| File | Nội dung |
| --- | --- |
| `src/main.cpp` | Giao diện GDI+, HUD, hit-testing, luồng quay, chế độ dòng lệnh |
| `src/l10n.h` | Toàn bộ chuỗi giao diện tiếng Việt + tiếng Anh |
| `src/recorder.cpp` | Ghép video/audio, tạm dừng, đồng bộ mốc thời gian, frame cuối |
| `src/wgc.cpp` | Windows Graphics Capture (cửa sổ / màn hình) |
| `src/audio.cpp` | WASAPI loopback hệ thống + process loopback |
| `src/mfwriter.cpp` | Media Foundation SinkWriter (H.264/AAC → MP4) |
| `src/d3d.cpp` | Thiết bị D3D11 và bộ chuyển đổi khung hình |
| `src/winlist.cpp` | Liệt kê cửa sổ, icon, màn hình |
| `src/util.cpp` | Tiện ích, đường dẫn, log |
| `tools/make-icon.ps1` | Sinh icon đa kích thước |
| `tools/smoke.ps1` | Smoke test tự động |

## Giới hạn đã biết

- **Cửa sổ đang thu nhỏ**: WGC không cập nhật nội dung, khung hình sẽ đứng yên. Hãy
  để cửa sổ hiển thị (có thể bị che) khi quay.
- **Game fullscreen độc quyền**: WGC có thể trả về khung đen vì cửa sổ không đi qua
  DWM. Dùng **Borderless / Windowed fullscreen**, hoặc quay **Toàn bộ màn hình**.
- Nội dung có bảo vệ DRM (Netflix, một số app UWP) sẽ bị đen — giới hạn của Windows.
- Một số app UWP vẽ nội dung ở tiến trình/cửa sổ con: chọn đúng cửa sổ hiển thị nội
  dung chính.
- Chưa có dấu thời gian trên video, chưa quay webcam/micro, chưa xuất GIF.

## Xử lý sự cố

- **Không lưu được video**: kiểm tra quyền ghi thư mục; nếu bật *Controlled folder
  access*, cho phép `EasyCapture.exe`.
- **Không thu được tiếng ứng dụng**: cần Windows 11 hoặc Windows 10 build 20348+;
  app phải đang phát âm thanh; thử `Toàn hệ thống`.
- **Video đen**: xem *Giới hạn đã biết* (fullscreen độc quyền, DRM, cửa sổ thu nhỏ).
- **HUD biến mất khi thu nhỏ cửa sổ chính**: đã sửa ở 1.1.0 — HUD là cửa sổ topmost
  độc lập, không bị ẩn theo cửa sổ chính.
- Log chi tiết: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` (mở nhanh từ **Cài đặt →
  Mở tệp log**).

## Đóng góp

Mọi đóng góp đều được hoan nghênh. Đọc [CONTRIBUTING.md](CONTRIBUTING.md) trước khi
mở PR, tuân theo [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), và báo lỗ hổng bảo mật
riêng theo [SECURITY.md](SECURITY.md).

## Giấy phép

Phát hành dưới [Apache License 2.0](LICENSE). Bạn được dùng, sửa và phân phối lại,
kể cả cho mục đích thương mại, miễn là giữ thông báo bản quyền và giấy phép.

---

## English

**EasyCapture** is a lightweight, portable screen & app-audio recorder for Windows
10/11, built with C++20, Windows Graphics Capture, WASAPI and Media Foundation.

- Record a full display or a single app window (window keeps recording when covered).
- Record app-only audio (process loopback, works even with the system muted) or
  system audio.
- Pause/resume without leaving a gap in the video or audio timeline.
- Small always-on-top HUD with timer, blinking dot, pause/resume and stop. The HUD
  is excluded from capture via `WDA_EXCLUDEFROMCAPTURE`, so it never ends up in the
  recording.
- Light/dark/system theme, Vietnamese and English UI.
- Global hotkeys: **F9** start/stop, **F8** pause/resume.
- Download from [Releases](https://github.com/GnasValluk/EasyCapture/releases),
  or build with `build.cmd` (Visual Studio 2022 Build Tools, C++ workload).

Licensed under [Apache-2.0](LICENSE).
