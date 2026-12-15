# Contributing · Đóng góp

[English](#english) · [Tiếng Việt](#tiếng-việt)

---

## English

Thanks for helping! Bug reports, feature ideas, translations, docs and code are all welcome.
Please follow the [Code of Conduct](CODE_OF_CONDUCT.md) and report vulnerabilities privately via [SECURITY.md](SECURITY.md) — **not** in a public issue.

### Issues

Include the EasyCapture version (**Settings → About**), Windows version, minimal reproduction steps, expected vs. actual result, and the log from `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` (remove private data). For feature requests, describe the problem first.

### Environment & build

- Windows 10 2004+ / Windows 11 (Windows 11 recommended for app-only audio).
- Visual Studio 2022 Build Tools, workload *Desktop development with C++* (MSVC v143, Windows SDK 10).
- No CMake needed; the project builds with `build.cmd` (set `VCVARS` if Build Tools live elsewhere).

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

### Testing

No automated suite; check your change manually:

1. Record the full screen for 10 s with and without audio.
2. Record an app window; minimize it (recording should stop and save).
3. Pause/resume (F8) a few times: duration matches unpaused time, audio stays in sync.
4. The HUD must not appear in a full-screen recording.
5. Switch theme, language, save folder, FPS and quality.

Headless smoke test (needs `ffmpeg`/`ffprobe`, unlocked desktop):

```bat
powershell -ExecutionPolicy Bypass -File tools\smoke.ps1
```

Regenerate icon and documentation screenshots:

```bat
powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
bin\EasyCapture.exe --preview docs\screenshot.png --preview-theme light --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\screenshot-en.png --preview-theme light --preview-lang en --preview-demo
bin\EasyCapture.exe --preview docs\screenshot-dark.png --preview-theme dark --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\scene.png --preview-theme light --preview-lang vi --preview-tab scene --preview-demo
bin\EasyCapture.exe --preview docs\scene-en.png --preview-theme light --preview-lang en --preview-tab scene --preview-demo
bin\EasyCapture.exe --preview docs\scene-dark.png --preview-theme dark --preview-lang vi --preview-tab scene --preview-demo
bin\EasyCapture.exe --preview docs\settings.png --preview-theme light --preview-lang vi --preview-tab settings
bin\EasyCapture.exe --preview docs\settings-en.png --preview-theme light --preview-lang en --preview-tab settings
bin\EasyCapture.exe --preview docs\settings-dark.png --preview-theme dark --preview-lang vi --preview-tab settings
bin\EasyCapture.exe --preview-hud docs\hud.png --preview-lang vi
bin\EasyCapture.exe --preview-hud docs\hud-paused.png --preview-lang vi --preview-hud-paused
bin\EasyCapture.exe --preview-hud docs\hud-en.png --preview-lang en
```

`--preview-demo` swaps the real window list for sample data so screenshots leak no window titles.

### Code style

- C++20, MSVC `/W3`; avoid third-party dependencies unless really needed.
- Match the existing style: 4 spaces, `PascalCase` types/functions, `snake_case_` members, helpers in an anonymous namespace.
- UI is hand-drawn with GDI+; hit-testing lives in `App::HitTest`. Scale with `App::S()` for DPI.
- Every visible string belongs in `src/l10n.h` with both `vi` and `en` entries.
- Do not commit `bin/`, `obj/`, videos or logs.
- After changing the logo, run `tools\make-icon.ps1` and rebuild.

### Pull requests

Keep commits small and imperative (`Fix HUD hiding when main window is minimized`). A PR should state the problem, the fix, how it was tested, and before/after screenshots for UI changes. Keep Windows 10 compatibility and note anything Windows 11-only. Contributions are accepted under [Apache-2.0](LICENSE).

---

## Tiếng Việt

Cảm ơn bạn đã đóng góp! Báo lỗi, đề xuất tính năng, bản dịch, tài liệu và mã nguồn đều được hoan nghênh.
Vui lòng tuân theo [Quy tắc ứng xử](CODE_OF_CONDUCT.md) và báo lỗ hổng bảo mật riêng theo [SECURITY.md](SECURITY.md) — **không** mở issue công khai.

### Issue

Ghi rõ phiên bản EasyCapture (**Cài đặt → Giới thiệu**), phiên bản Windows, các bước tái hiện ngắn gọn, kết quả mong đợi và thực tế, kèm log `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` (xoá thông tin riêng tư). Với đề xuất tính năng, hãy mô tả vấn đề trước.

### Môi trường & build

- Windows 10 2004+ / Windows 11 (nên dùng Windows 11 để thu âm thanh riêng ứng dụng).
- Visual Studio 2022 Build Tools, workload *Desktop development with C++* (MSVC v143, Windows SDK 10).
- Không cần CMake; dự án build bằng `build.cmd` (đặt `VCVARS` nếu Build Tools ở vị trí khác).

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

### Kiểm thử

Chưa có bộ test tự động; kiểm tra thủ công các mục sau:

1. Quay toàn màn hình 10 giây, có và không có âm thanh.
2. Quay một cửa sổ; thu nhỏ cửa sổ đó (phải tự dừng và lưu video).
3. Tạm dừng/tiếp tục (F8) vài lần: thời lượng khớp thời gian không tạm dừng, âm thanh không lệch.
4. HUD không được xuất hiện trong video quay toàn màn hình.
5. Đổi chủ đề, ngôn ngữ, thư mục lưu, FPS và chất lượng.

Smoke test headless (cần `ffmpeg`/`ffprobe`, desktop đang mở khoá):

```bat
powershell -ExecutionPolicy Bypass -File tools\smoke.ps1
```

Sinh lại icon và ảnh tài liệu: dùng các lệnh ở phần English phía trên (script `tools\make-icon.ps1` và các cờ `--preview`, `--preview-hud`).

### Quy ước mã nguồn

- C++20, MSVC `/W3`; hạn chế thư viện bên thứ ba.
- Giữ phong cách hiện có: 4 dấu cách, `PascalCase` cho hàm/kiểu, `snake_case_` cho thành viên lớp, hàm tiện ích trong namespace ẩn danh.
- Giao diện vẽ bằng GDI+ thủ công; hit-testing nằm trong `App::HitTest`. Nhân kích thước với `App::S()` để hỗ trợ DPI.
- Mọi chuỗi hiển thị nằm trong `src/l10n.h` và có đủ bản `vi` + `en`.
- Không commit `bin/`, `obj/`, video hay log.
- Sau khi đổi logo, chạy `tools\make-icon.ps1` rồi build lại.

### Pull Request

Commit nhỏ, tiêu đề ngắn ở thể mệnh lệnh (`Fix HUD hiding when main window is minimized`). Mô tả PR gồm: vấn đề, cách giải quyết, cách kiểm thử và ảnh trước/sau nếu đổi giao diện. Giữ tương thích Windows 10, ghi rõ tính năng chỉ chạy trên Windows 11. Đóng góp theo giấy phép [Apache-2.0](LICENSE).
