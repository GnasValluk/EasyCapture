# EasyCapture 1.5.0 — kế hoạch & nhật ký làm việc

> Tệp này là “bộ nhớ” của dự án. Nếu phiên làm việc bị mất, đọc từ trên xuống là biết
> đang ở đâu, làm gì tiếp và tại sao lại chọn cách đó. Cập nhật tệp này sau mỗi mốc.

- Phiên bản đang phát hành: **1.5.0** (commit `2682fd2`, tag `v1.5.0`, GitHub release đã đăng)
- Phiên bản tiếp theo: **1.6.0** (chưa bắt đầu — xem mục “Chưa làm”)
- Nhánh: `main`

---

## 1. Mục tiêu 1.5.0

1. **Phát trực tiếp không cần OBS** — RTMP lên YouTube/Twitch, có micro, tự kết nối lại.
2. **“Cảnh tự chọn” là trung tâm** — mở app thấy ngay cảnh, xem trước, sửa cảnh, rồi
   phát/ghi. Không nằm sau danh sách nguồn hay bánh răng.
3. **Quản lý lớp tốt hơn** — cắt/sao chép/dán, nhân bản, hoàn tác/làm lại, phím tắt.
4. **Sửa lỗi hai icon tray** — do thiếu single-instance, mở app lần hai tạo tiến trình mới.
5. **Mượt hơn** — preview 30 fps, chỉ vẽ lại vùng thay đổi, không chạy preview khi ẩn.

Không làm trong 1.5.0: vừa phát vừa ghi MP4, RTMPS/Facebook (để 1.6.0), virtual camera, NDI.

## 2. Quyết định kỹ thuật (đã chốt)

| Vấn đề | Quyết định | Lý do |
| --- | --- | --- |
| Truyền tải | RTMP 1.0 tự viết (`src/rtmp.cpp`) | Một file .exe, không ffmpeg/DLL ngoài |
| Đóng gói | FLV tự viết (`src/flv.cpp`) | RTMP chuẩn dùng FLV tag |
| Mã hoá video | MFT `CLSID_CMSH264EncoderMFT` (NV12 → H.264) | Có sẵn trong Windows, không thêm phụ thuộc |
| Mã hoá audio | MFT `CLSID_CMSAACEncMFT` (PCM 48k/2ch → AAC-LC) | Như trên |
| Key | Windows Credential Manager (`CredWriteW`) | Không lưu plaintext trong settings.ini |
| Micro | WASAPI capture (eCapture, chuyển đổi 48k/2ch/16-bit) | Dùng chung mixer với loopback |
| Ghi/stream | Dùng lại `Recorder` + `ScenePipeline`, chỉ đổi “sink” | Không nhân đôi pipeline capture |
| Bố cục Home | Cảnh là thẻ lớn nhất + preview trực tiếp, dưới là đích phát, audio/micro và 2 nút Phát/Ghi | Yêu cầu UX |
| Single-instance | Mutex `Local\EasyCaptureSingleInstance` + `FindWindowW` + `WM_EC_ACTIVATE` | Mở lần hai đưa cửa sổ cũ lên trước, không thêm icon tray |
| Preview | 30 fps, rộng tối đa 720 px, dừng khi ẩn/thu nhỏ | Giảm CPU/GPU, giữ mượt |

Luồng dữ liệu khi phát trực tiếp:

```
WGC capture ─┐
             ├─ ScenePipeline ─ SceneComposer (BGRA) ─ FrameComposer (NV12)
             │                                             │
             │                                    LiveStreamer.WriteVideo
             │                                             │  (đọc GPU → CPU, hàng đợi)
WASAPI loopback ─┐                                         ▼
                 ├─ AudioMixer (48k/2ch/16-bit) ──► H.264 MFT + AAC MFT → FLV muxer → RtmpClient
WASAPI mic ──────┘
```

## 3. Trạng thái hiện tại

### Đã xong (code + build + test)

- [x] Phát hành 1.4.0 (tag, release, docs, screenshots).
- [x] `src/rtmp.h` + `src/rtmp.cpp`: RTMP client (bắt tay, chunk, AMF0, connect /
      releaseStream / FCPublish / createStream / publish, ACK, ping, hàng đợi gửi,
      luồng đọc riêng, thống kê byte/message, `LastError()`).
- [x] `src/flv.h/.cpp`: FLV header, tag, onMetaData, AVCDecoderConfigurationRecord,
      AAC sequence header, tách NAL Annex-B/length-prefixed.
- [x] `src/live.h/.cpp`: `LiveStreamer` (H.264 MFT + AAC MFT + encode thread + FLV + RTMP
      + reconnect + thống kê `bytes/videoFrames/audioFrames/dropped/reconnects/publishing`).
- [x] `src/creds.h/.cpp`: lưu/đọc/xoá/hỏi stream key qua Windows Credential Manager
      (`EasyCapture/stream/youtube`, `/twitch`, `/custom`), blob lưu UTF-16 thô,
      `CRED_PERSIST_LOCAL_MACHINE`.
- [x] Micro: `StartMicrophone`, `AudioMixer::Source{mic}` trong `src/audio.h/.cpp`.
- [x] `src/recorder.h/.cpp`: `RecordSettings.live/liveUrl/liveKey/mic`, định tuyến sang
      `LiveStreamer`, `Start()` không cần đường dẫn file khi live, `IsLive()`, `LiveStatus()`.
- [x] `l10n.h`: toàn bộ chuỗi Vi + En cho phát trực tiếp, micro, hộp thoại cấu hình,
      trạng thái LIVE, `hotkeyInfo` có F10.
- [x] `main.cpp` — Home mới:
  - [x] thẻ cảnh + preview 16:9 là trung tâm; hàng chọn nguồn trong thẻ
  - [x] thẻ đích phát (YouTube/Twitch/Tuỳ chỉnh + trạng thái key)
  - [x] công tắc micro + hàng âm thanh; nút “Phát trực tiếp”/“Ghi”
  - [x] trạng thái LIVE (thời gian, bitrate, drop) ở Home, footer, tiêu đề, HUD, tray
- [x] `main.cpp` — hộp thoại cấu hình stream: chọn đích, URL + key, placeholder,
      chọn tất cả/dán/xoá key, lỗi validate, lưu Credential Manager, lưu URL vào INI;
      mở từ nút “Phát trực tiếp” khi thiếu key sẽ tự phát sau khi lưu.
- [x] `main.cpp` — phím `F10` phát/dừng, menu tray có mục phát trực tiếp, xác nhận
      dừng khi đóng app lúc đang live.
- [x] `main.cpp` — layer: Ctrl+X/C/V, Ctrl+Z/Y, Ctrl+Shift+Z, Ctrl+D, Delete,
      nút undo/redo/copy/cut/paste/duplicate trong inspector; snapshot undo cho kéo,
      độ mờ, chroma key, audio, phím mũi tên, thêm/xoá/đổi thứ tự.
- [x] `main.cpp` — preview 30 fps / 720 px, throttle 30 ms, chỉ vẽ lại vùng đổi,
      dừng khi ẩn/thu nhỏ, bật lại khi hiện.
- [x] `main.cpp` — single-instance mutex + `WM_EC_ACTIVATE` (bỏ qua cho headless/preview).
- [x] `main.cpp` — headless `--stream <url> <key> [--seconds N] [--mic]`.
- [x] Build sạch (`cmd /c build.cmd`) — 0 lỗi, 0 cảnh báo.
- [x] `tools\smoke.ps1` OK: H.264 + AAC MP4 (~3.1 s, 1354x732) sau thay đổi.
- [x] Test RTMP cục bộ với `ffmpeg -listen 1`: H.264 High 1920x1080, AAC-LC 48 kHz
      stereo, duration 8.096 s, gói video đầu tiên `K__`, 32 video/231 audio frame,
      0 drop, 0 reconnect, app exit 0.
- [x] Test single-instance: mở lần hai thoát ngay, chỉ còn 1 tiến trình EasyCapture.
- [x] Ảnh docs mới (`screenshot*.png`, `scene*.png`, `stream*.png`, `settings*.png`,
      `hud*.png`) đã sinh lại từ UI 1.5.0.
- [x] README, CONTRIBUTING, SECURITY cập nhật cho 1.5.0; `kVersion` và `src/app.rc`
      lên 1.5.0.

### Việc còn lại

- [x] Commit `2682fd2`, tag `v1.5.0`, push `main` + tag, tạo GitHub release kèm
      `bin\EasyCapture.exe` và ghi chú song ngữ; cập nhật mục “Phiên bản đang phát hành”.
- [x] Landing page `docs/index.html` (một tệp tĩnh, song ngữ VI/EN, gallery Sáng/Tối,
      lightbox, không phụ thuộc ngoài) + bật GitHub Pages từ nhánh `main` thư mục `/docs`.
      Địa chỉ: https://gnasvalluk.github.io/EasyCapture/
- [ ] Bắt đầu 1.6.0: RTMPS/Facebook, phát + ghi đồng thời, virtual camera/NDI (theo nhu cầu).

### Chưa làm (để 1.6.0)

- RTMPS (TLS) và Facebook Live.
- Phát trực tiếp + ghi MP4 đồng thời.
- Virtual camera, NDI.

## 4. Cách build & test

```powershell
cmd /c build.cmd                     # -> bin\EasyCapture.exe
powershell -File tools\smoke.ps1     # smoke test MP4 (cần ffprobe)
```

Test phát trực tiếp cục bộ (không cần mạng):

```powershell
# cửa sổ 1: server giả
ffmpeg -listen 1 -i rtmp://127.0.0.1:1935/live/test -c copy _tmp\live.flv
# cửa sổ 2: app phát lên đó (headless cần --source screen ...)
bin\EasyCapture.exe --stream rtmp://127.0.0.1:1935/live test --seconds 8 ^
                    --source screen --monitor 0 --audio system
```

Kiểm tra kết quả:

```powershell
ffprobe -v error -show_entries format=duration:stream=codec_name,profile,width,height,sample_rate,channels _tmp\live.flv
ffprobe -v error -select_streams v:0 -show_entries packet=pts_time,flags -of csv=p=0 _tmp\live.flv | Select-Object -First 5
```

Sinh ảnh docs:

```powershell
bin\EasyCapture.exe --preview docs\screenshot.png --preview-theme light --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\scene.png --preview-theme light --preview-lang vi --preview-tab scene --preview-demo
bin\EasyCapture.exe --preview docs\stream.png --preview-theme light --preview-lang vi --preview-tab stream --preview-demo
bin\EasyCapture.exe --preview docs\settings.png --preview-theme light --preview-lang vi --preview-tab settings --preview-demo
```

## 5. Rủi ro & cách xử lý (đã kiểm chứng)

- **MFT H.264**: unlock async bằng `MF_TRANSFORM_ASYNC_UNLOCK`, nạp
  `MFT_MESSAGE_NOTIFY_BEGIN_STREAMING`; đã ra H.264 High, IDR đầu tiên là keyframe.
- **Dạng NAL**: `flv.cpp` nhận dạng cả Annex-B và length-prefixed, tách SPS/PPS vào
  AVCDecoderConfigurationRecord.
- **AAC**: đọc `MF_MT_USER_DATA`; đủ 2 byte ASC cho AAC-LC 48k stereo (`11 90`).
- **B-frames**: đặt `CODECAPI_AVEncMPVDefaultBPictureCount = 0`; timestamp đơn điệu.
- **Timestamp > 24 bit** sau ~4,6 giờ: `QueueChunked` xử lý extended timestamp.
- **Reconnect**: khi `!IsAlive()` → gửi lại FLV header + sequence header, ép IDR
  (`CODECAPI_AVEncVideoForceKeyFrame`) rồi tiếp tục; timestamp vẫn tăng liên tục.
- **Không có audio**: stream video-only (hợp lệ với YouTube; UI mặc định bật audio).
- **Không có thiết bị micro**: mixer bỏ qua nguồn micro và ghi log, stream vẫn chạy.

## 6. Nhật ký

- **2026-12-15**: tạo tệp kế hoạch; hoàn tất `rtmp.h/.cpp`.
- **2026-12-15**: hoàn tất `creds`, `flv`, `live`; tích hợp vào `recorder`; thêm micro
  vào `audio`; test RTMP cục bộ đạt 1080p60 H.264 + AAC 48k.
- **2026-12-15**: hoàn tất UI 1.5.0 trong `main.cpp`: Home cảnh-là-trung-tâm, thẻ đích
  phát, công tắc micro, hộp thoại stream, trạng thái LIVE, F10/tray, layer clipboard +
  undo, preview 30 fps/720 px, single-instance, headless `--stream`; thêm `streamStartOnSave`
  để tự phát sau khi lưu key lần đầu. Build sạch; smoke test MP4 OK; test RTMP cục bộ OK;
  test single-instance OK; kiểm tra ảnh preview Vi/En/Sáng/Tối.
- **2026-12-15**: bump 1.5.0 (`main.cpp`, `app.rc`); cập nhật README/CONTRIBUTING/SECURITY;
  sinh lại toàn bộ ảnh docs (thêm `stream*.png`). Chờ commit/tag/release.
- **2026-12-15**: phát hành 1.5.0 — commit `2682fd2`, tag `v1.5.0`, đã push `main` + tag,
  GitHub release `EasyCapture 1.5.0` kèm `EasyCapture.exe` (1.15 MB).
  https://github.com/GnasValluk/EasyCapture/releases/tag/v1.5.0
- **2026-12-16**: tạo landing page `docs/index.html` (tĩnh, VI/EN, theme Sáng/Tối cho
  gallery, lightbox, reveal khi cuộn, tôn trọng `prefers-reduced-motion`, ảnh dùng lại
  `docs/*.png`), kiểm tra trong trình duyệt (không lỗi console, mọi ảnh tải được, đổi
  ngôn ngữ/theme OK). Thêm badge Website vào README; commit & push `main`; bật GitHub
  Pages nguồn `main` / `/docs`.
