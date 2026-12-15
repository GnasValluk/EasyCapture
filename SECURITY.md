# Security · Bảo mật

[English](#english) · [Tiếng Việt](#tiếng-việt)

---

## English

### Supported versions

| Version | Supported |
| --- | --- |
| 1.5.x | ✅ |
| < 1.5 | ❌ |

Security fixes land in the latest release only.

### Reporting a vulnerability

**Do not open a public issue.** Report privately through **GitHub Security Advisories** (repo → *Security* → *Report a vulnerability*) or email **GnasValluk@outlook.com** with the subject `[EasyCapture] Security`.

Include the EasyCapture and Windows versions, reproduction steps, estimated impact, and a suggested fix if you have one. We acknowledge within **72 hours** and aim to ship a fix within **30 days**, depending on severity. Credit is given on request.

### Scope

EasyCapture runs locally: no servers of ours, no telemetry, no accounts. It captures only while the user starts a recording or live stream. The only outbound network connection is the RTMP stream to the server the user configures, and only while streaming. Config lives in `%LOCALAPPDATA%\EasyCapture\settings.ini`; stream keys are stored in Windows Credential Manager and are never written to the INI, log or command line by the GUI. The log in `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` may contain folder paths, window titles, the RTMP server URL, and error codes — review it before sharing. The headless `--stream <url> <key>` testing flag does place the key on the command line.

Out of scope: video quality, audio sync, third-party RTMP server behaviour, and third-party screen-protection/DRM behaviour.

---

## Tiếng Việt

### Phiên bản được hỗ trợ

| Phiên bản | Được hỗ trợ |
| --- | --- |
| 1.5.x | ✅ |
| < 1.5 | ❌ |

Chỉ bản phát hành mới nhất nhận bản sửa bảo mật.

### Báo cáo lỗ hổng

**Không mở issue công khai.** Báo riêng qua **GitHub Security Advisories** (repo → *Security* → *Report a vulnerability*) hoặc email **GnasValluk@outlook.com**, tiêu đề `[EasyCapture] Security`.

Ghi rõ phiên bản EasyCapture và Windows, các bước tái hiện, tác động ước tính và cách khắc phục đề xuất (nếu có). Chúng tôi phản hồi trong **72 giờ** và cố gắng phát hành bản sửa trong **30 ngày**, tuỳ mức độ. Ghi công theo yêu cầu.

### Phạm vi

EasyCapture chạy cục bộ: không có máy chủ của chúng tôi, không telemetry, không tài khoản. Chỉ ghi hoặc phát khi người dùng bắt đầu. Kết nối mạng duy nhất là luồng RTMP tới máy chủ người dùng cấu hình và chỉ trong lúc phát trực tiếp. Cấu hình tại `%LOCALAPPDATA%\EasyCapture\settings.ini`; stream key được lưu trong Windows Credential Manager, giao diện không bao giờ ghi key vào INI, log hay dòng lệnh. Log tại `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` có thể chứa đường dẫn, tiêu đề cửa sổ, URL máy chủ RTMP và mã lỗi — kiểm tra trước khi chia sẻ. Cờ thử nghiệm `--stream <url> <key>` không giao diện có đưa key vào dòng lệnh.

Không thuộc phạm vi: chất lượng video, đồng bộ âm thanh, hành vi máy chủ RTMP bên thứ ba và hành vi bảo vệ màn hình/DRM của bên thứ ba.
