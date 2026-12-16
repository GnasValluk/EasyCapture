<p align="center">
  <img src="docs/icon.png" width="96" height="96" alt="EasyCapture">
</p>

<h1 align="center">EasyCapture</h1>

<p align="center">
  <b>Screen, window and custom-scene recorder + live streamer for Windows.</b><br>
  <sub>Ghi màn hình, cửa sổ, cảnh tự chọn và phát trực tiếp trên Windows — gọn nhẹ, không watermark.</sub>
</p>

<p align="center">
  <a href="https://github.com/GnasValluk/EasyCapture/releases"><img alt="Download" src="https://img.shields.io/badge/download-latest-7C3AED"></a>
  <a href="https://gnasvalluk.github.io/EasyCapture/"><img alt="Website" src="https://img.shields.io/badge/website-live-7C3AED"></a>
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011-0078D4?logo=windows11&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white">
  <img alt="License Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Version 1.5.0" src="https://img.shields.io/badge/version-1.5.0-7C3AED">
</p>

<p align="center">
  <a href="docs/screenshot.png"><img src="docs/screenshot.png" width="520" alt="EasyCapture main window"></a>
</p>

<p align="center"><a href="#english">English</a> · <a href="#tiếng-việt">Tiếng Việt</a></p>

| Main window / Cửa sổ chính — light | Scene editor / Sửa cảnh — light |
| --- | --- |
| ![Main, light](docs/screenshot.png) | ![Scene, light](docs/scene.png) |

| Main window / Cửa sổ chính — dark | Live stream settings / Cấu hình phát trực tiếp — light |
| --- | --- |
| ![Main, dark](docs/screenshot-dark.png) | ![Stream, light](docs/stream.png) |

| Scene editor / Sửa cảnh — dark | Live stream settings / Cấu hình phát trực tiếp — dark |
| --- | --- |
| ![Scene, dark](docs/scene-dark.png) | ![Stream, dark](docs/stream-dark.png) |

| Settings / Cài đặt — light | Settings / Cài đặt — dark |
| --- | --- |
| ![Settings, light](docs/settings.png) | ![Settings, dark](docs/settings-dark.png) |

<p>
  <img src="docs/hud.png" width="300" alt="HUD recording">
  <img src="docs/hud-paused.png" width="300" alt="HUD paused">
</p>

Localized screenshots: `docs/screenshot-en.png`, `docs/scene-en.png`, `docs/stream-en.png`, `docs/settings-en.png`, `docs/hud-en.png`.

---

## English

**EasyCapture** is a portable Windows 10/11 recorder and live streamer (one `.exe`, no install). Capture a display, a single app window or a custom scene, with app-only, system, mixed or microphone audio — even when a window is covered or the system volume is muted. Go live to YouTube, Twitch or any RTMP server directly from the app, without OBS or external ffmpeg. Built with C++20, Windows Graphics Capture, WASAPI and Media Foundation (H.264 + AAC → MP4 or RTMP/FLV).

### Highlights

- **Live streaming (new in 1.5.0)**: publish straight to YouTube, Twitch or a custom RTMP server — no OBS, no external ffmpeg or DLLs. Up to 1080p60 by default with automatic bitrate selection, H.264 High + AAC-LC 48 kHz stereo, automatic reconnect with a fresh keyframe, and live time / bitrate / dropped-frame stats in the window, HUD and tray. Stream keys are saved in **Windows Credential Manager**, never in `settings.ini`.
- **Microphone (new)**: mix a microphone with app audio, system audio, both, or use it on its own. Captured through WASAPI, 48 kHz stereo.
- **Custom scene is the centerpiece**: the home window opens with the custom scene card and a live 16:9 preview; edit, swap the background/window source and go live or record without digging through menus.
- **Custom scene**: a display or app window as the background, then other windows layered on top; drag to move, drag a corner to resize, set opacity and remove a solid background color (green / magenta / blue). Each layer has its own audio switch.
- **Layer tools**: cut / copy / paste, duplicate, delete, reorder, undo / redo — with buttons and shortcuts (`Ctrl+X`, `Ctrl+C`, `Ctrl+V`, `Ctrl+D`, `Delete`, `Ctrl+Z`, `Ctrl+Y`).
- **Audio**: app-only (WASAPI process loopback, works with the system muted), system audio, both mixed together, `Off`, plus an independent microphone switch. In a scene, each layer has its own audio switch.
- **Pause / resume**: paused time is removed from video, audio and timer (recording mode).
- **HUD**: small always-on-top bar with timer and controls. Excluded from capture (`WDA_EXCLUDEFROMCAPTURE`), so it never appears in the video.
- **Single instance**: launching EasyCapture again wakes and focuses the running window instead of adding a second tray icon.
- **Tray**: closing the window hides it in the notification area, so an accidental close cannot end a recording or live stream; quit from the tray menu.
- **Interface**: one compact window — scene preview, destination, audio/mic, then **Go live** or **Record**. Everything else (theme, language, FPS, quality, save folder, tray behaviour, the scene editor) sits behind a single gear. System / Light / Dark, Vietnamese / English, DPI-aware, keyboard navigation.
- **Hotkeys**: `F10` go live/stop, `F9` record/stop, `F8` pause/resume, `Ctrl+Alt+E` show the window (global).
- **Recording**: 30 / 60 FPS, Standard / High quality, automatic bitrate based on resolution and FPS.
- **Preview performance**: 30 fps, max 720 px wide, redraws only changed regions and stops when the window is hidden or minimized.
- **Private by design**: no account, no ads, no telemetry. The only network connection is the RTMP stream you explicitly start.

### Download

Grab `EasyCapture.exe` from [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) and run it. The binary is unsigned, so SmartScreen may warn once: **More info → Run anyway**.

### Live streaming

1. Click the **Destination** card and pick **YouTube**, **Twitch** or **Custom**. The RTMP server URL is prefilled for YouTube (`rtmp://a.rtmp.youtube.com/live2`) and Twitch (`rtmp://live.twitch.tv/app`); paste your stream key.
2. Press **Save**. The key is stored in Windows Credential Manager under `EasyCapture/stream/youtube`, `EasyCapture/stream/twitch` or `EasyCapture/stream/custom`; it is never written to `settings.ini` or the log. Use **Clear key** in the same dialog to remove it.
3. Choose the source/scene and audio, turn **Microphone** on if wanted, then press **Go live** or `F10`. Press `F10` or **Stop streaming** to end.
4. While live, the window, HUD and tray show the LIVE state, elapsed time, bitrate and dropped frames.

YouTube and Twitch accept the app's H.264 High profile + AAC-LC output directly; no OBS is needed. Only plain RTMP (`rtmp://`) is supported in 1.5.0 — RTMPS and Facebook Live are planned for 1.6.0. Streaming and MP4 recording are mutually exclusive in 1.5.0.

### Usage

1. The home window shows the **Custom scene** card with its live preview. Click **Edit scene** or the scene preview to open the scene editor; use the source row inside the card to pick a display, an app window or the custom scene.
2. Configure a **destination** for live streaming (optional if you only record).
3. Choose the audio source and microphone.
4. Click **Go live** (`F10`) or **Record** (`F9`).
5. For recording: pause/resume from the window, the HUD or `F8`; stop from the window, the HUD or `F9`. Saved as `EasyCapture_YYYYMMDD_HHMMSS.mp4`; the footer link reveals the file.

To build a scene, click **Edit scene**: choose a background, then **Add window** to layer an app on top, drag it into place and tweak opacity, chroma key and audio. Use the layer toolbar (undo / redo / copy / cut / paste / duplicate) or the shortcuts below. Press the back arrow and record or go live as usual — a scene source always records/streams the composition.

| Key | Action |
| --- | --- |
| `F10` | Go live / stop streaming (global) |
| `F9` | Start / stop recording (global) |
| `F8` | Pause / resume recording (global) |
| `Ctrl+Alt+E` | Show EasyCapture (global) |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cut / copy / paste a scene layer |
| `Ctrl+D` | Duplicate the selected layer |
| `Delete` | Remove the selected layer |
| `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) | Undo / redo a layer edit |
| `Tab` / `Shift+Tab`, arrows, `Space` | Navigate and change controls |

### Settings & files

Settings (the gear): theme, language, FPS, quality, save folder, minimize on start, close to tray; the same panel opens the scene editor and the log.
Default folder: `%USERPROFILE%\Videos\EasyCapture` (falls back to `%USERPROFILE%\EasyCapture`, then `%LOCALAPPDATA%\EasyCapture\Videos`).
Config: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`. The last scene (background and layers) is restored on the next launch. Stream keys live only in Windows Credential Manager.

### Command line

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4

EasyCapture.exe --record --scene --monitor 0 --layer 0x00123456 --layer 0x00654321 ^
                --audio both --fps 60 --seconds 10 --out D:\scene.mp4

EasyCapture.exe --stream rtmp://127.0.0.1:1935/live test ^
                --source screen --monitor 0 --audio system --mic --seconds 10
```

Flags: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|both|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`, `--stream <rtmp-url> <stream-key>`, `--mic`. Scene mode: `--scene`, repeatable `--layer <hwnd>`, optional `--bg-hwnd <hwnd>` for a window background instead of a monitor. Headless `--stream` is intended for local RTMP testing (e.g. with `ffmpeg -listen 1`); the key is passed on the command line, so avoid it for real streaming keys.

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
| Live streaming | H.264 + AAC Media Foundation encoders (built into Windows 10/11) and outbound TCP access to the RTMP server (port 1935) |

### Known limitations

- Minimized windows freeze (WGC does not render hidden content); the window may be covered.
- Exclusive-fullscreen games and DRM content can appear black — use borderless mode, full-screen recording or a display background in a scene.
- Chroma key removes one solid background color; it is not AI segmentation, so hair and semi-transparent pixels need a clean, evenly lit background.
- A scene holds up to 8 layers (background not included).
- Live streaming uses plain RTMP only in 1.5.0 (no RTMPS/Facebook yet) and cannot run at the same time as MP4 recording.
- No webcam, GIF export or on-video timestamp.

Support and guidelines: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Licensed under [Apache-2.0](LICENSE).

---

## Tiếng Việt

**EasyCapture** là ứng dụng desktop nhỏ gọn cho Windows 10/11 (một file `.exe`, không cần cài) để quay màn hình, cửa sổ, cảnh tự chọn và phát trực tiếp lên YouTube, Twitch hoặc máy chủ RTMP — kèm âm thanh riêng của ứng dụng, âm thanh hệ thống, trộn cả hai hoặc micro, kể cả khi cửa sổ bị che hoặc đã tắt âm lượng hệ thống. Viết bằng C++20, Windows Graphics Capture, WASAPI và Media Foundation (H.264 + AAC → MP4 hoặc RTMP/FLV).

### Điểm chính

- **Phát trực tiếp (mới trong 1.5.0)**: phát thẳng lên YouTube, Twitch hoặc máy chủ RTMP tuỳ chỉnh — không cần OBS, không cần ffmpeg hay DLL ngoài. Mặc định tới 1080p60, tự chọn bitrate theo độ phân giải/FPS, H.264 High + AAC-LC 48 kHz stereo, tự kết nối lại kèm keyframe mới, hiển thị thời gian / bitrate / số khung bỏ ngay trên cửa sổ, HUD và khay. Stream key được lưu trong **Windows Credential Manager**, không bao giờ ghi vào `settings.ini`.
- **Micro (mới)**: trộn micro với tiếng ứng dụng, tiếng hệ thống, cả hai hoặc chỉ micro. Thu qua WASAPI, 48 kHz stereo.
- **“Cảnh tự chọn” là trung tâm**: mở app thấy ngay thẻ cảnh tự chọn kèm khung xem trước 16:9 trực tiếp; sửa cảnh, đổi nền/nguồn và phát hoặc quay không cần lục menu.
- **Cảnh tự chọn**: lấy màn hình hoặc cửa sổ làm nền, rồi xếp các cửa sổ khác lên trên; kéo để di chuyển, kéo góc để đổi kích thước, chỉnh độ mờ và tách một màu nền đặc (xanh lá / hồng / xanh dương). Mỗi lớp có công tắc âm thanh riêng.
- **Quản lý lớp**: cắt / sao chép / dán, nhân bản, xoá, đổi thứ tự, hoàn tác / làm lại — có nút bấm và phím tắt (`Ctrl+X`, `Ctrl+C`, `Ctrl+V`, `Ctrl+D`, `Delete`, `Ctrl+Z`, `Ctrl+Y`).
- **Âm thanh**: riêng ứng dụng (WASAPI process loopback, thu được khi tắt âm lượng hệ thống), toàn hệ thống, trộn cả hai hoặc tắt, kèm công tắc micro độc lập. Trong cảnh, mỗi lớp có công tắc âm thanh riêng.
- **Tạm dừng / tiếp tục**: thời gian tạm dừng bị loại khỏi video, âm thanh và đồng hồ (khi ghi hình).
- **HUD**: thanh nổi nhỏ gọn có đồng hồ và nút điều khiển, bị loại khỏi mọi API chụp màn hình (`WDA_EXCLUDEFROMCAPTURE`) nên không lọt vào video.
- **Một phiên bản duy nhất**: mở EasyCapture lần hai sẽ đưa cửa sổ đang chạy lên trước thay vì tạo thêm một biểu tượng khay thứ hai.
- **Khay hệ thống**: đóng cửa sổ chỉ ẩn xuống khay, nên lỡ tay đóng cũng không làm mất bản quay hay buổi phát trực tiếp; thoát hẳn từ menu khay.
- **Giao diện**: một cửa sổ gọn — xem trước cảnh, chọn đích phát, âm thanh/micro, rồi **Phát trực tiếp** hoặc **Ghi**. Mọi thứ khác (chủ đề, ngôn ngữ, FPS, chất lượng, thư mục lưu, hành vi khay, trình sửa cảnh) nằm sau một nút cài đặt duy nhất. Chủ đề Hệ thống / Sáng / Tối, Tiếng Việt / English, hỗ trợ DPI, điều hướng bàn phím.
- **Phím tắt**: `F10` phát/dừng trực tiếp, `F9` quay/dừng, `F8` tạm dừng/tiếp tục, `Ctrl+Alt+E` mở cửa sổ (toàn cục).
- **Ghi hình**: 30 / 60 FPS, chất lượng Chuẩn / Cao, bitrate tự động theo độ phân giải và FPS.
- **Xem trước mượt**: 30 fps, rộng tối đa 720 px, chỉ vẽ lại vùng thay đổi và dừng khi cửa sổ bị ẩn hoặc thu nhỏ.
- **Riêng tư**: không tài khoản, không quảng cáo, không telemetry. Kết nối mạng duy nhất là buổi phát RTMP do bạn tự bấm bắt đầu.

### Tải về

Tải `EasyCapture.exe` tại [**Releases**](https://github.com/GnasValluk/EasyCapture/releases) và chạy trực tiếp. File chưa ký số nên SmartScreen có thể cảnh báo lần đầu: **More info → Run anyway**.

### Phát trực tiếp

1. Bấm **thẻ Đích phát**, chọn **YouTube**, **Twitch** hoặc **Tuỳ chỉnh**. URL máy chủ RTMP được điền sẵn cho YouTube (`rtmp://a.rtmp.youtube.com/live2`) và Twitch (`rtmp://live.twitch.tv/app`); dán stream key của bạn.
2. Bấm **Lưu**. Key được lưu trong Windows Credential Manager tại `EasyCapture/stream/youtube`, `EasyCapture/stream/twitch` hoặc `EasyCapture/stream/custom`; không bao giờ ghi vào `settings.ini` hay tệp log. Bấm **Xoá key** trong cùng hộp thoại để xoá.
3. Chọn nguồn/cảnh và âm thanh, bật **Micro** nếu muốn, rồi bấm **Phát trực tiếp** hoặc `F10`. Bấm `F10` hoặc **Dừng phát** để kết thúc.
4. Khi đang phát, cửa sổ, HUD và khay hiển thị trạng thái LIVE, thời gian, bitrate và số khung bỏ.

YouTube và Twitch nhận trực tiếp đầu ra H.264 High + AAC-LC của ứng dụng, không cần OBS. Bản 1.5.0 chỉ hỗ trợ RTMP thường (`rtmp://`) — RTMPS và Facebook Live dự kiến cho 1.6.0. Bản 1.5.0 chưa cho phát trực tiếp và ghi MP4 cùng lúc.

### Cách dùng

1. Cửa sổ chính hiển thị **thẻ Cảnh tự chọn** kèm khung xem trước trực tiếp. Bấm **Sửa cảnh** hoặc vào khung xem trước để mở trình sửa cảnh; dùng hàng nguồn trong thẻ để chọn màn hình, cửa sổ ứng dụng hoặc cảnh tự chọn.
2. Cấu hình **đích phát** nếu muốn phát trực tiếp (có thể bỏ qua nếu chỉ ghi hình).
3. Chọn nguồn âm thanh và micro.
4. Bấm **Phát trực tiếp** (`F10`) hoặc **Ghi** (`F9`).
5. Với ghi hình: tạm dừng/tiếp tục bằng cửa sổ, HUD hoặc `F8`; dừng bằng cửa sổ, HUD hoặc `F9`. Video lưu thành `EasyCapture_YYYYMMDD_HHMMSS.mp4`; liên kết ở chân cửa sổ mở nhanh tệp vừa quay.

Để dựng cảnh, bấm **Sửa cảnh**: chọn nền, bấm **Thêm cửa sổ** để đưa ứng dụng khác lên trên, kéo vào vị trí rồi chỉnh độ mờ, tách màu và âm thanh. Dùng thanh công cụ lớp (hoàn tác / làm lại / sao chép / cắt / dán / nhân bản) hoặc phím tắt bên dưới. Bấm mũi tên quay lại rồi quay hoặc phát như bình thường — nguồn cảnh luôn quay/phát đúng phần đã dựng.

| Phím | Tác dụng |
| --- | --- |
| `F10` | Phát trực tiếp / dừng phát (toàn cục) |
| `F9` | Bắt đầu / dừng ghi hình (toàn cục) |
| `F8` | Tạm dừng / tiếp tục ghi hình (toàn cục) |
| `Ctrl+Alt+E` | Mở EasyCapture (toàn cục) |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cắt / sao chép / dán lớp trong cảnh |
| `Ctrl+D` | Nhân bản lớp đang chọn |
| `Delete` | Xoá lớp đang chọn |
| `Ctrl+Z` / `Ctrl+Y` (hoặc `Ctrl+Shift+Z`) | Hoàn tác / làm lại thao tác lớp |
| `Tab` / `Shift+Tab`, mũi tên, `Space` | Di chuyển và đổi điều khiển |

### Cài đặt & tệp

Cài đặt (nút bánh răng): chủ đề, ngôn ngữ, FPS, chất lượng, thư mục lưu, thu nhỏ khi bắt đầu quay, đóng cửa sổ thì ẩn xuống khay; cũng tại đây mở trình sửa cảnh và tệp log.
Thư mục mặc định: `%USERPROFILE%\Videos\EasyCapture` (tự chuyển sang `%USERPROFILE%\EasyCapture`, rồi `%LOCALAPPDATA%\EasyCapture\Videos` nếu bị chặn).
Cấu hình: `%LOCALAPPDATA%\EasyCapture\settings.ini` · Log: `%LOCALAPPDATA%\EasyCapture\EasyCapture.log`. Cảnh gần nhất (nền và các lớp) được khôi phục ở lần mở sau. Stream key chỉ nằm trong Windows Credential Manager.

### Dòng lệnh

```bat
EasyCapture.exe --record --source window --hwnd 0x00123456 --audio app --pid 1234 ^
                --fps 60 --quality high --seconds 5 --out D:\test.mp4

EasyCapture.exe --record --scene --monitor 0 --layer 0x00123456 --layer 0x00654321 ^
                --audio both --fps 60 --seconds 10 --out D:\scene.mp4

EasyCapture.exe --stream rtmp://127.0.0.1:1935/live test ^
                --source screen --monitor 0 --audio system --mic --seconds 10
```

Cờ: `--source window|screen`, `--hwnd <hex>`, `--monitor <index>`, `--audio app|system|both|none`, `--pid <pid>`, `--fps 30|60`, `--quality high|std`, `--seconds <n>`, `--out <file.mp4>`, `--stream <rtmp-url> <stream-key>`, `--mic`. Chế độ cảnh: `--scene`, `--layer <hwnd>` (lặp lại được), `--bg-hwnd <hwnd>` nếu muốn lấy cửa sổ làm nền thay cho màn hình. `--stream` không giao diện dành cho kiểm thử RTMP cục bộ (ví dụ với `ffmpeg -listen 1`); key nằm trên dòng lệnh nên tránh dùng với key thật.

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
| Phát trực tiếp | Bộ mã hoá Media Foundation H.264 + AAC (có sẵn trong Windows 10/11) và kết nối TCP ra máy chủ RTMP (cổng 1935) |

### Giới hạn đã biết

- Cửa sổ thu nhỏ không cập nhật khung hình (WGC không vẽ nội dung ẩn); cửa sổ có thể bị che.
- Game fullscreen độc quyền và nội dung DRM có thể ra màu đen — dùng borderless, quay toàn màn hình hoặc lấy màn hình làm nền cảnh.
- Tách màu chỉ bỏ một màu nền đặc; đây không phải AI tách nền, nên tóc và vùng bán trong suốt cần phông nền sạch, chiếu sáng đều.
- Mỗi cảnh tối đa 8 lớp (không tính nền).
- Bản 1.5.0 chỉ phát RTMP thường (chưa có RTMPS/Facebook) và chưa thể vừa phát trực tiếp vừa ghi MP4.
- Chưa có webcam, xuất GIF hay dấu thời gian trên video.

Hướng dẫn: [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Giấy phép [Apache-2.0](LICENSE).
