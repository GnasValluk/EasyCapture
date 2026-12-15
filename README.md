<p align="center">
  <img src="docs/icon.png" width="96" height="96" alt="EasyCapture">
</p>

<h1 align="center">EasyCapture</h1>

<p align="center">
  <b>Screen, window and custom-scene recorder for Windows.</b><br>
  <sub>Ghi màn hình, cửa sổ và cảnh tự chọn trên Windows — gọn nhẹ, không watermark.</sub>
</p>

<p align="center">
  <a href="https://github.com/GnasValluk/EasyCapture/releases"><img alt="Download" src="https://img.shields.io/badge/download-latest-7C3AED"></a>
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011-0078D4?logo=windows11&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white">
  <img alt="License Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Version 1.4.0" src="https://img.shields.io/badge/version-1.4.0-7C3AED">
</p>

<p align="center">
  <a href="docs/screenshot.png"><img src="docs/screenshot.png" width="520" alt="EasyCapture main window"></a>
</p>

<p align="center"><a href="#english">English</a> · <a href="#tiếng-việt">Tiếng Việt</a></p>

| Main window / Cửa sổ chính — light | Scene editor / Sửa cảnh — light |
| --- | --- |
| ![Main, light](docs/screenshot.png) | ![Scene, light](docs/scene.png) |

| Main window / Cửa sổ chính — dark | Settings / Cài đặt — light |
| --- | --- |
| ![Main, dark](docs/screenshot-dark.png) | ![Settings, light](docs/settings.png) |

| Scene editor / Sửa cảnh — dark | Settings / Cài đặt — dark |
| --- | --- |
| ![Scene, dark](docs/scene-dark.png) | ![Settings, dark](docs/settings-dark.png) |

<p>
  <img src="docs/hud.png" width="300" alt="HUD recording">
  <img src="docs/hud-paused.png" width="300" alt="HUD paused">
</p>

---

## English

**EasyCapture** is a portable Windows 10/11 recorder (one `.exe`, no install) for a display, a single app window or a custom scene, with app-only, system or mixed audio — even when a window is covered or the system volume is muted. Built with C++20, Windows Graphics Capture, WASAPI and Media Foundation (H.264 + AAC → MP4).

### Highlights

- **Sources**: full display (multi-monitor, native resolution), one app window, or a **custom scene**.
- **Custom scene**: a display or app window as the background, then other windows layered on top; drag to move, drag a corner to resize, set opacity and remove a solid background color (green / magenta / blue). Live preview while editing.
- **Audio**: app-only (WASAPI process loopback, works with the system muted), system audio, both mixed together, or `Off`. In a scene, each layer has its own audio switch.
- **Pause / resume**: paused time is removed from video, audio and timer.
- **HUD**: small always-on-top bar with timer and controls. Excluded from capture (`WDA_EXCLUDEFROMCAPTURE`), so it never appears in the video.
- **Tray**: closing the window hides it in the notification area, so an accidental close cannot end a recording; quit from the tray menu.
- **Interface**: one compact window — pick a source, pick the audio, press record. Everything else (theme, language, FPS, quality, save folder, tray behaviour, the scene editor) sits behind a single gear. System / Light / Dark, Vietnamese / English, DPI-aware, keyboard navigation.
- **Hotkeys**: `F9` start/stop, `F8` pause/resume, `Ctrl+Alt+E` show the window (global).
- **Recording**: 30 / 60 FPS, Standard / High quality, adaptive bitrate.
- **Private by design**: no account, no ads, no telemetry.

### Download

Grab `EasyCapture.exe` from [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) and run it. The binary is unsigned, so SmartScreen may warn once: **More info → Run anyway**.

### Usage

1. Click the **source card** and pick a display, an app window or the custom scene (scroll the list or press **Refresh** to update it).
2. Choose the audio source from the four options under it.
3. Click **Start recording** or press `F9`.
4. Pause/resume from the window, the HUD or `F8`; stop from the window, the HUD or `F9`.
5. Saved as `EasyCapture_YYYYMMDD_HHMMSS.mp4`; the footer link reveals the file.

To build a scene, open the source list and pick **Custom scene** (or the gear → **Edit scene**): choose a background, then **Add window** to layer an app on top, drag it into place and tweak opacity, chroma key and audio. Press the back arrow and record as usual — a scene source always records the composition.

| Key | Action |
| --- | --- |
| `F9` | Start / stop (global) |
| `F8` | Pause / resume (global) |
| `Ctrl+Alt+E` | Show EasyCapture (global) |
| `Tab` / `Shift+Tab`, arrows, `Space` | Navigate and change controls |

### Settings & files

Settings (the gear): theme, language, FPS, quality, save folder, minimize on start, close to tray; the same panel opens the scene editor and the log.
Default folder: `%USERPROFILE%\Videos\EasyCapture` (falls back to `%USERPROFILE%\EasyCapture`, then `%LOCALAPPDATA%\EasyCapture\Videos`).
Config: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`. The last scene (background and layers) is restored on the next launch.

### Command line

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4

EasyCapture.exe --record --scene --monitor 0 --layer 0x00123456 --layer 0x00654321 ^
                --audio both --fps 60 --seconds 10 --out D:\scene.mp4
```

Flags: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|both|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`. Scene mode: `--scene`, repeatable `--layer <hwnd>`, optional `--bg-hwnd <hwnd>` for a window background instead of a monitor.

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
- Exclusive-fullscreen games and DRM content can appear black — use borderless mode, full-screen recording or a display background in a scene.
- Chroma key removes one solid background color; it is not AI segmentation, so hair and semi-transparent pixels need a clean, evenly lit background.
- A scene holds up to 8 layers (background not included).
- No webcam, microphone, GIF export or on-video timestamp.

Support and guidelines: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Licensed under [Apache-2.0](LICENSE).

---

## Tiếng Việt

**EasyCapture** là ứng dụng desktop nhỏ gọn cho Windows 10/11 (một file `.exe`, không cần cài) để quay toàn màn hình, một cửa sổ hoặc một cảnh tự chọn, kèm âm thanh riêng của ứng dụng, âm thanh hệ thống hoặc trộn cả hai — kể cả khi cửa sổ bị che hoặc đã tắt âm lượng hệ thống. Viết bằng C++20, Windows Graphics Capture, WASAPI và Media Foundation (H.264 + AAC → MP4).

### Điểm chính

- **Nguồn quay**: toàn bộ màn hình (nhiều màn hình, độ phân giải gốc), một cửa sổ ứng dụng, hoặc một **cảnh tự chọn**.
- **Cảnh tự chọn**: lấy màn hình hoặc cửa sổ làm nền, rồi xếp các cửa sổ khác lên trên; kéo để di chuyển, kéo góc để đổi kích thước, chỉnh độ mờ và tách một màu nền đặc (xanh lá / hồng / xanh dương). Có xem trước trực tiếp khi chỉnh.
- **Âm thanh**: riêng ứng dụng (WASAPI process loopback, thu được khi tắt âm lượng hệ thống), toàn hệ thống, trộn cả hai, hoặc tắt. Trong cảnh, mỗi lớp có công tắc âm thanh riêng.
- **Tạm dừng / tiếp tục**: thời gian tạm dừng bị loại khỏi video, âm thanh và đồng hồ.
- **HUD**: thanh nổi nhỏ gọn có đồng hồ và nút điều khiển, bị loại khỏi mọi API chụp màn hình (`WDA_EXCLUDEFROMCAPTURE`) nên không lọt vào video.
- **Khay hệ thống**: đóng cửa sổ chỉ ẩn xuống khay, nên lỡ tay đóng cũng không làm mất bản quay; thoát hẳn từ menu khay.
- **Giao diện**: một cửa sổ gọn — chọn nguồn, chọn âm thanh, bấm quay. Mọi thứ khác (chủ đề, ngôn ngữ, FPS, chất lượng, thư mục lưu, hành vi khay, trình sửa cảnh) nằm sau một nút cài đặt duy nhất. Chủ đề Hệ thống / Sáng / Tối, Tiếng Việt / English, hỗ trợ DPI, điều hướng bàn phím.
- **Phím tắt**: `F9` quay/dừng, `F8` tạm dừng/tiếp tục, `Ctrl+Alt+E` mở cửa sổ (toàn cục).
- **Ghi hình**: 30 / 60 FPS, chất lượng Chuẩn / Cao, bitrate tự động.
- **Riêng tư**: không tài khoản, không quảng cáo, không telemetry.

### Tải về

Tải `EasyCapture.exe` tại [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) và chạy trực tiếp. File chưa ký số nên SmartScreen có thể cảnh báo lần đầu: **More info → Run anyway**.

### Cách dùng

1. Bấm vào **thẻ nguồn** rồi chọn màn hình, cửa sổ ứng dụng hoặc cảnh tự chọn (cuộn danh sách hoặc bấm **Làm mới** để cập nhật).
2. Chọn nguồn âm thanh trong bốn lựa chọn bên dưới.
3. Bấm **Bắt đầu quay** hoặc nhấn `F9`.
4. Tạm dừng/tiếp tục bằng cửa sổ, HUD hoặc `F8`; dừng bằng cửa sổ, HUD hoặc `F9`.
5. Video lưu thành `EasyCapture_YYYYMMDD_HHMMSS.mp4`; liên kết ở chân cửa sổ mở nhanh tệp vừa quay.

Để dựng cảnh, mở danh sách nguồn và chọn **Cảnh tự chọn** (hoặc nút cài đặt → **Sửa cảnh**): chọn nền, bấm **Thêm cửa sổ** để đưa ứng dụng khác lên trên, kéo vào vị trí rồi chỉnh độ mờ, tách màu và âm thanh. Bấm mũi tên quay lại và quay như bình thường — nguồn cảnh luôn quay đúng phần đã dựng.

| Phím | Tác dụng |
| --- | --- |
| `F9` | Bắt đầu / dừng (toàn cục) |
| `F8` | Tạm dừng / tiếp tục (toàn cục) |
| `Ctrl+Alt+E` | Mở EasyCapture (toàn cục) |
| `Tab` / `Shift+Tab`, mũi tên, `Space` | Di chuyển và đổi điều khiển |

### Cài đặt & tệp

Cài đặt (nút bánh răng): chủ đề, ngôn ngữ, FPS, chất lượng, thư mục lưu, thu nhỏ khi bắt đầu quay, đóng cửa sổ thì ẩn xuống khay; cũng tại đây mở trình sửa cảnh và tệp log.
Thư mục mặc định: `%USERPROFILE%\Videos\EasyCapture` (tự chuyển sang `%USERPROFILE%\EasyCapture`, rồi `%LOCALAPPDATA%\EasyCapture\Videos` nếu bị chặn).
Cấu hình: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`. Cảnh gần nhất (nền và các lớp) được khôi phục ở lần mở sau.

### Dòng lệnh

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4

EasyCapture.exe --record --scene --monitor 0 --layer 0x00123456 --layer 0x00654321 ^
                --audio both --fps 60 --seconds 10 --out D:\scene.mp4
```

Cờ: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|both|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`. Chế độ cảnh: `--scene`, `--layer <hwnd>` (lặp lại được), `--bg-hwnd <hwnd>` nếu muốn lấy cửa sổ làm nền thay cho màn hình.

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
- Game fullscreen độc quyền và nội dung DRM có thể ra màu đen — dùng borderless, quay toàn màn hình hoặc lấy màn hình làm nền cảnh.
- Tách màu chỉ bỏ một màu nền đặc; đây không phải AI tách nền, nên tóc và vùng bán trong suốt cần phông nền sạch, chiếu sáng đều.
- Mỗi cảnh tối đa 8 lớp (không tính nền).
- Chưa có webcam, micro, xuất GIF hay dấu thời gian trên video.

Hướng dẫn: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Giấy phép [Apache-2.0](LICENSE).
