# Security · Bảo mật

[English](#english) · [Tiếng Việt](#tiếng-việt)

---

## English

### Supported versions

| Version | Supported |
| --- | --- |
| 1.4.x | ✅ |
| < 1.4 | ❌ |

Security fixes land in the latest release only.

### Reporting a vulnerability

**Do not open a public issue.** Report privately through **GitHub Security Advisories** (repo → *Security* → *Report a vulnerability*) or email **GnasValluk@outlook.com** with the subject `[EasyCapture] Security`.

Include the EasyCapture and Windows versions, reproduction steps, estimated impact, and a suggested fix if you have one. We acknowledge within **72 hours** and aim to ship a fix within **30 days**, depending on severity. Credit is given on request.

### Scope

EasyCapture runs fully local: no servers, no telemetry, no network calls. It captures only while the user starts a recording. Config lives in `%LOCALAPPDATA%\EasyCapture\settings.ini`; the log in `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` may contain folder paths, window titles and error codes — review it before sharing.

Out of scope: video quality, audio sync, and third-party screen-protection/DRM behaviour.

---

## Tiếng Việt

### Phiên bản được hỗ trợ

| Phiên bản | Được hỗ trợ |
| --- | --- |
| 1.4.x | ✅ |
| < 1.4 | ❌ |

Chỉ bản phát hành mới nhất nhận bản sửa bảo mật.

### Báo cáo lỗ hổng

**Không mở issue công khai.** Báo riêng qua **GitHub Security Advisories** (repo → *Security* → *Report a vulnerability*) hoặc email **GnasValluk@outlook.com**, tiêu đề `[EasyCapture] Security`.

Ghi rõ phiên bản EasyCapture và Windows, các bước tái hiện, tác động ước tính và cách khắc phục đề xuất (nếu có). Chúng tôi phản hồi trong **72 giờ** và cố gắng phát hành bản sửa trong **30 ngày**, tuỳ mức độ. Ghi công theo yêu cầu.

### Phạm vi

EasyCapture chạy hoàn toàn cục bộ: không máy chủ, không telemetry, không gọi mạng. Chỉ ghi khi người dùng bắt đầu. Cấu hình tại `%LOCALAPPDATA%\EasyCapture\settings.ini`; log tại `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` có thể chứa đường dẫn, tiêu đề cửa sổ và mã lỗi — kiểm tra trước khi chia sẻ.

Không thuộc phạm vi: chất lượng video, đồng bộ âm thanh, hành vi bảo vệ màn hình/DRM của bên thứ ba.
