<p align="center">
  <img src="docs/icon.png" width="96" height="96" alt="EasyCapture">
</p>

<h1 align="center">EasyCapture</h1>

<p align="center">
  <b>Screen, window and app-audio recorder for Windows.</b><br>
  <sub>Ghi màn hình, cửa sổ và âm thanh ứng dụng trên Windows — gọn nhẹ, không watermark.</sub>
</p>

<p align="center">
  <a href="https://github.com/GnasValluk/EasyCapture/releases"><img alt="Download" src="https://img.shields.io/badge/download-latest-7C3AED"></a>
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011-0078D4?logo=windows11&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white">
  <img alt="License Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Version 1.2.0" src="https://img.shields.io/badge/version-1.2.0-7C3AED">
</p>

<p align="center">
  <a href="docs/screenshot.png"><img src="docs/screenshot.png" width="620" alt="EasyCapture — Record tab"></a>
</p>

<p align="center"><a href="#english">English</a> · <a href="#tiếng-việt">Tiếng Việt</a></p>

| Record / Quay — light | Settings / Cài đặt — light |
| --- | --- |
| ![Record, light](docs/screenshot.png) | ![Settings, light](docs/settings.png) |

| Record / Quay — dark | Settings / Cài đặt — dark |
| --- | --- |
| ![Record, dark](docs/screenshot-dark.png) | ![Settings, dark](docs/settings-dark.png) |

<p>
  <img src="docs/hud.png" width="300" alt="HUD recording">
  <img src="docs/hud-paused.png" width="300" alt="HUD paused">
</p>

---

## English

**EasyCapture** is a portable Windows 10/11 recorder (one `.exe`, no install) for a single app window or a full display, with app-only or system audio — even when the window is covered or the system volume is muted. Built with C++20, Windows Graphics Capture, WASAPI and Media Foundation (H.264 + AAC → MP4).

### Highlights

- **Source**: full display (multi-monitor, native resolution) or one app window; recording continues while the window is covered.
- **Audio**: app-only (WASAPI process loopback, works with the system muted) or system audio; optional `Off`.
- **Pause / resume**: paused time is removed from video, audio and timer.
- **HUD**: small always-on-top bar with timer and controls. Excluded from capture (`WDA_EXCLUDEFROMCAPTURE`), so it never appears in the video.
- **Interface**: two tabs like Snipping Tool, System / Light / Dark theme, Vietnamese / English, DPI-aware, keyboard navigation.
- **Hotkeys**: `F9` start/stop, `F8` pause/resume (global).
- **Recording**: 30 / 60 FPS, Standard / High quality, adaptive bitrate.
- **Private by design**: no account, no ads, no telemetry.

### Download

Grab `EasyCapture.exe` from [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) and run it. The binary is unsigned, so SmartScreen may warn once: **More info → Run anyway**.

### Usage

1. Open **Record** and pick **All screens** or **App window** (refresh the list if needed).
2. Choose the audio source.
3. Click **Start recording** or press `F9`.
4. Pause/resume from the HUD or `F8`; stop from the HUD or `F9`.
5. Saved as `EasyCapture_YYYYMMDD_HHMMSS.mp4`; **Open folder** reveals the file.

| Key | Action |
| --- | --- |
| `F9` | Start / stop (global) |
| `F8` | Pause / resume (global) |
| `Tab` / `Shift+Tab`, arrows, `Space` | Navigate and change controls |

### Settings & files

Settings: theme, language, audio, FPS, quality, save folder, minimize on start.
Default folder: `%USERPROFILE%\Videos\EasyCapture` (falls back to `%USERPROFILE%\EasyCapture`, then `%LOCALAPPDATA%\EasyCapture\Videos`).
Config: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`.

### Command line

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4
```

Flags: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`.

### Build

Requires **Visual Studio 2022 Build Tools** with *Desktop development with C++*.

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

Set `VCVARS` to `vcvars64.bat` if Build Tools are installed elsewhere. Regenerate the icon with `tools\make-icon.ps1` and run `tools\smoke.ps1` for the smoke test (needs `ffmpeg`/`ffprobe`).

### Requirements

| Component | Minimum |
| --- | --- |
| OS | Windows 10 2004+ / Windows 11 |
| Window capture | Windows 10 1903+ |
| App-only audio | Windows 11 or Windows 10 build 20348+ |
| HUD excluded from capture | Windows 10 2004+ |

### Known limitations

- Minimized windows freeze (WGC does not render hidden content); the window may be covered.
- Exclusive-fullscreen games and DRM content can appear black — use borderless mode or full-screen recording.
- No webcam, microphone, GIF export or on-video timestamp.

Support and guidelines: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Licensed under [Apache-2.0](LICENSE).

---

## Tiếng Việt

**EasyCapture** là ứng dụng desktop nhỏ gọn cho Windows 10/11 (một file `.exe`, không cần cài) để quay một cửa sổ hoặc toàn màn hình, kèm âm thanh riêng của ứng dụng hoặc âm thanh hệ thống — kể cả khi cửa sổ bị che hoặc đã tắt âm lượng hệ thống. Viết bằng C++20, Windows Graphics Capture, WASAPI và Media Foundation (H.264 + AAC → MP4).

### Điểm chính

- **Nguồn quay**: toàn bộ màn hình (nhiều màn hình, độ phân giải gốc) hoặc một cửa sổ ứng dụng; vẫn quay khi cửa sổ bị che.
- **Âm thanh**: riêng ứng dụng (WASAPI process loopback, thu được khi tắt âm lượng hệ thống) hoặc toàn hệ thống; có thể tắt.
- **Tạm dừng / tiếp tục**: thời gian tạm dừng bị loại khỏi video, âm thanh và đồng hồ.
- **HUD**: thanh nổi nhỏ gọn có đồng hồ và nút điều khiển, bị loại khỏi mọi API chụp màn hình (`WDA_EXCLUDEFROMCAPTURE`) nên không lọt vào video.
- **Giao diện**: hai tab như Snipping Tool, chủ đề Hệ thống / Sáng / Tối, Tiếng Việt / English, hỗ trợ DPI, điều hướng bàn phím.
- **Phím tắt**: `F9` quay/dừng, `F8` tạm dừng/tiếp tục (toàn cục).
- **Ghi hình**: 30 / 60 FPS, chất lượng Chuẩn / Cao, bitrate tự động.
- **Riêng tư**: không tài khoản, không quảng cáo, không telemetry.

### Tải về

Tải `EasyCapture.exe` tại [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) và chạy trực tiếp. File chưa ký số nên SmartScreen có thể cảnh báo lần đầu: **More info → Run anyway**.

### Cách dùng

1. Mở tab **Quay**, chọn **Toàn bộ màn hình** hoặc **Cửa sổ ứng dụng** (bấm **Làm mới** nếu cần).
2. Chọn nguồn âm thanh.
3. Bấm **Bắt đầu quay** hoặc nhấn `F9`.
4. Tạm dừng/tiếp tục bằng HUD hoặc `F8`; dừng bằng HUD hoặc `F9`.
5. Video lưu thành `EasyCapture_YYYYMMDD_HHMMSS.mp4`; nút **Mở thư mục** mở nhanh tệp vừa quay.

| Phím | Tác dụng |
| --- | --- |
| `F9` | Bắt đầu / dừng (toàn cục) |
| `F8` | Tạm dừng / tiếp tục (toàn cục) |
| `Tab` / `Shift+Tab`, mũi tên, `Space` | Di chuyển và đổi điều khiển |

### Cài đặt & tệp

Cài đặt: chủ đề, ngôn ngữ, âm thanh, FPS, chất lượng, thư mục lưu, thu nhỏ khi bắt đầu quay.
Thư mục mặc định: `%USERPROFILE%\Videos\EasyCapture` (tự chuyển sang `%USERPROFILE%\EasyCapture`, rồi `%LOCALAPPDATA%\EasyCapture\Videos` nếu bị chặn).
Cấu hình: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`.

### Dòng lệnh

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4
```

Cờ: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`.

### Build

Cần **Visual Studio 2022 Build Tools** với workload *Desktop development with C++*.

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

Đặt biến `VCVARS` trỏ tới `vcvars64.bat` nếu Build Tools nằm ở vị trí khác. Sinh lại icon bằng `tools\make-icon.ps1`; chạy `tools\smoke.ps1` để kiểm thử nhanh (cần `ffmpeg`/`ffprobe`).

### Yêu cầu hệ thống

| Thành phần | Mức tối thiểu |
| --- | --- |
| Hệ điều hành | Windows 10 2004+ / Windows 11 |
| Quay cửa sổ | Windows 10 1903+ |
| Âm thanh riêng ứng dụng | Windows 11 hoặc Windows 10 build 20348+ |
| Loại HUD khỏi video | Windows 10 2004+ |

### Giới hạn đã biết

- Cửa sổ thu nhỏ không cập nhật khung hình (WGC không vẽ nội dung ẩn); cửa sổ có thể bị che.
- Game fullscreen độc quyền và nội dung DRM có thể ra màu đen — dùng borderless hoặc quay toàn màn hình.
- Chưa có webcam, micro, xuất GIF hay dấu thời gian trên video.

Hướng dẫn: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Giấy phép [Apache-2.0](LICENSE).
