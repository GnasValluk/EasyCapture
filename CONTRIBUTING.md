# Đóng góp cho EasyCapture

Cảm ơn bạn đã quan tâm! Mọi đóng góp — báo lỗi, đề xuất tính năng, bản dịch,
tài liệu hay mã nguồn — đều được hoan nghênh.

Trước khi tham gia, hãy đọc [Quy tắc ứng xử](CODE_OF_CONDUCT.md). Lỗ hổng bảo
mật vui lòng báo riêng theo [SECURITY.md](SECURITY.md), **không** mở issue công
khai.

## Báo lỗi / đề xuất

Mở issue với:

- Phiên bản EasyCapture (xem trong **Cài đặt → Giới thiệu**) và phiên bản Windows.
- Các bước tái hiện càng ngắn càng tốt.
- Kết quả mong đợi và kết quả thực tế.
- Ảnh chụp hoặc video nếu lỗi liên quan đến giao diện/hình ảnh.
- Nội dung `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` (nhớ xoá thông tin riêng tư).

Với đề xuất tính năng, mô tả **vấn đề bạn đang gặp** trước, rồi mới đến giải
pháp bạn nghĩ ra. Điều này giúp thảo luận cởi mở hơn.

## Môi trường phát triển

- Windows 10 2004+ hoặc Windows 11 (khuyến nghị Windows 11 để thu âm thanh
  riêng của ứng dụng).
- Visual Studio 2022 Build Tools với workload **Desktop development with C++**
  (MSVC v143, Windows SDK 10).
- CMake/Make **không** cần thiết; dự án build bằng `build.cmd`.

## Build

```bat
git clone https://github.com/GnasValluk/EasyCapture.git
cd EasyCapture
build.cmd
bin\EasyCapture.exe
```

`build.cmd` tự tìm MSVC qua `vswhere`. Nếu máy bạn cài ở vị trí khác, đặt biến
môi trường `VCVARS` trỏ tới `vcvars64.bat`:

```bat
set VCVARS=C:\duong\dan\VC\Auxiliary\Build\vcvars64.bat
build.cmd
```

## Kiểm thử

Chưa có bộ test tự động; mọi thay đổi cần được kiểm tra thủ công theo checklist:

1. Quay **toàn bộ màn hình** 10 giây, có và không có âm thanh.
2. Quay **một cửa sổ ứng dụng**; thử thu nhỏ cửa sổ đó (phải dừng và lưu video).
3. **Tạm dừng/tiếp tục** (F8) vài lần: thời lượng video phải bằng tổng thời gian
   không bị tạm dừng; âm thanh không bị lệch.
4. Thanh điều khiển (HUD) **không được xuất hiện** trong video quay toàn màn hình.
5. Đổi **chủ đề** (Hệ thống/Sáng/Tối) và **ngôn ngữ** (Tiếng Việt/English), khởi
   động lại để kiểm tra lưu cài đặt.
6. Đổi **thư mục lưu**, **FPS 30/60**, **chất lượng Chuẩn/Cao**.
7. Chạy thử chế độ headless:

```bat
bin\EasyCapture.exe --record --source screen --audio none --seconds 3 --out _tmp\smoke.mp4
ffprobe -v error -show_entries format=duration,size -of default=noprint_wrappers=1 _tmp\smoke.mp4
```

Ảnh chụp tài liệu được tạo lại bằng các lệnh:

```bat
bin\EasyCapture.exe --preview docs\screenshot.png --preview-theme light --preview-tab record --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\screenshot-dark.png --preview-theme dark --preview-tab record --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\settings.png --preview-theme light --preview-tab settings --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview docs\settings-dark.png --preview-theme dark --preview-tab settings --preview-lang vi --preview-demo
bin\EasyCapture.exe --preview-hud docs\hud.png --preview-lang vi
bin\EasyCapture.exe --preview-hud docs\hud-paused.png --preview-lang vi --preview-hud-paused
```

`--preview-demo` thay danh sách cửa sổ thật bằng dữ liệu mẫu, để ảnh tài liệu không
lộ tiêu đề cửa sổ của người tạo ảnh.

## Quy ước mã nguồn

- C++20, biên dịch bằng MSVC với `/W3`; không thêm thư viện bên thứ ba nếu
  không thật sự cần.
- Giữ phong cách hiện có: 4 dấu cách, `PascalCase` cho hàm/kiểu, `snake_case_`
  cho thành viên lớp, hàm tiện ích trong namespace ẩn danh.
- Giao diện được vẽ bằng GDI+ thủ công; hit-testing nằm trong `App::HitTest`.
- **Mọi chuỗi hiển thị** phải nằm trong `src/l10n.h` và có đủ bản `vi` + `en`.
- Bố cục dùng đơn vị logic và nhân với `App::S()` để hỗ trợ DPI.
- Không commit `bin/`, `obj/`, video hay log; xem `.gitignore`.
- Nếu sửa logo, chạy `tools\make-icon.ps1` để sinh lại `src/icon.ico` và
  `src/icon_preview.png`.

## Commit và Pull Request

- Commit nhỏ, mỗi commit một mục đích; tiêu đề ngắn gọn ở thể mệnh lệnh
  (ví dụ: `Fix HUD hiding when main window is minimized`).
- Mô tả PR gồm: vấn đề, cách giải quyết, cách kiểm thử và ảnh chụp trước/sau
  nếu có thay đổi giao diện.
- Giữ tương thích Windows 10; ghi rõ nếu tính năng chỉ chạy trên Windows 11.
- Bằng việc gửi PR, bạn đồng ý đóng góp theo giấy phép [Apache-2.0](LICENSE).

## Liên hệ

- Issue: https://github.com/GnasValluk/EasyCapture/issues
- Bảo mật: xem [SECURITY.md](SECURITY.md)
