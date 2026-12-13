# Bảo mật

## Phiên bản được hỗ trợ

| Phiên bản | Được hỗ trợ |
| --------- | ----------- |
| 1.1.x     | ✅          |
| < 1.1     | ❌          |

Chúng tôi chỉ sửa lỗi bảo mật trên bản phát hành mới nhất.

## Báo cáo lỗ hổng

**Vui lòng không mở issue công khai cho lỗ hổng bảo mật.**

Hãy báo cáo riêng qua một trong hai cách:

1. **GitHub Security Advisories** (khuyến nghị): vào tab **Security** của repo →
   **Report a vulnerability**.
2. **Email**: `GnasValluk@outlook.com` với tiêu đề `[EasyCapture] Security`.

Trong báo cáo, cố gắng ghi rõ:

- Phiên bản EasyCapture và phiên bản Windows.
- Các bước tái hiện, kèm ảnh/video/log nếu có.
- Tác động ước tính (ví dụ: ghi đè tệp, leo thang quyền, lộ dữ liệu).
- Cách khắc phục đề xuất (nếu bạn có).

Chúng tôi sẽ xác nhận trong vòng **72 giờ** và cố gắng phát hành bản sửa trong
vòng **30 ngày**, tùy mức độ nghiêm trọng. Bạn sẽ được ghi công trong bản phát
hành nếu muốn.

## Phạm vi

EasyCapture là ứng dụng desktop chạy hoàn toàn cục bộ:

- Không có máy chủ, không có telemetry, không gửi dữ liệu ra ngoài.
- Chỉ ghi màn hình/âm thanh khi người dùng bấm bắt đầu.
- Cấu hình lưu tại `%LOCALAPPDATA%\EasyCapture\settings.ini`.
- Log tại `%LOCALAPPDATA%\EasyCapture\EasyCapture.log` có thể chứa đường dẫn
  thư mục, tiêu đề cửa sổ và mã lỗi. Hãy kiểm tra trước khi chia sẻ công khai.

Các vấn đề sau **không** thuộc phạm vi bảo mật: chất lượng video, đồng bộ âm
thanh, hoặc hành vi của tính năng bảo vệ màn hình/DRM của bên thứ ba.

## English summary

Please report vulnerabilities privately through GitHub Security Advisories or
`GnasValluk@outlook.com`. Do not open a public issue. Supported version: 1.1.x.
EasyCapture is fully local (no telemetry, no network calls) and only captures
when the user starts a recording.
