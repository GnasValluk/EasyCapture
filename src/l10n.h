#pragma once

namespace ec {

enum class Lang {
    Vi,
    En,
};

// All user-facing strings. `%` placeholders are fed through FormatString().
struct Strings {
    const wchar_t* subtitle;
    const wchar_t* tabRecord;
    const wchar_t* tabSettings;
    const wchar_t* sourceScreen;
    const wchar_t* sourceWindow;
    const wchar_t* monitorsFmt;
    const wchar_t* windowsFmt;
    const wchar_t* noMonitors;
    const wchar_t* noWindows;
    const wchar_t* noWindowsHint;
    const wchar_t* refresh;
    const wchar_t* audio;
    const wchar_t* audioApp;
    const wchar_t* audioSystem;
    const wchar_t* audioNone;
    const wchar_t* audioHintScreen;
    const wchar_t* audioHintWindow;
    const wchar_t* ready;
    const wchar_t* starting;
    const wchar_t* recording;
    const wchar_t* paused;
    const wchar_t* start;
    const wchar_t* startingButton;
    const wchar_t* stop;
    const wchar_t* openFolder;
    const wchar_t* savedFmt;
    const wchar_t* hintIdle;
    const wchar_t* sectionAppearance;
    const wchar_t* theme;
    const wchar_t* themeSystem;
    const wchar_t* themeLight;
    const wchar_t* themeDark;
    const wchar_t* language;
    const wchar_t* languageVi;
    const wchar_t* languageEn;
    const wchar_t* sectionRecording;
    const wchar_t* frameRate;
    const wchar_t* quality;
    const wchar_t* qualityStandard;
    const wchar_t* qualityHigh;
    const wchar_t* saveFolder;
    const wchar_t* change;
    const wchar_t* minimizeOnStart;
    const wchar_t* minimizeHint;
    const wchar_t* sectionAbout;
    const wchar_t* versionFmt;
    const wchar_t* hotkeyInfo;
    const wchar_t* openLog;
    const wchar_t* done;
    const wchar_t* targetFmt;
    const wchar_t* noTarget;
    const wchar_t* primaryMonitor;
    const wchar_t* rec;
    const wchar_t* pausedShort;
    const wchar_t* errNoWindow;
    const wchar_t* errNoScreen;
    const wchar_t* errFolderFmt;
    const wchar_t* errStart;
    const wchar_t* errClosed;
    const wchar_t* errCapture;
    const wchar_t* confirmStop;
    const wchar_t* folderPicker;
    const wchar_t* logMissing;
    const wchar_t* windowClosedTitle;
    const wchar_t* saving;
    const wchar_t* savingButton;

    // Custom scene mode.
    const wchar_t* tabScene;
    const wchar_t* sourceScene;
    const wchar_t* sceneBg;
    const wchar_t* sceneNoBg;
    const wchar_t* sceneChooseBg;
    const wchar_t* sceneAdd;
    const wchar_t* sceneClear;
    const wchar_t* sceneRemove;
    const wchar_t* sceneOpacity;
    const wchar_t* sceneKey;
    const wchar_t* sceneAudio;
    const wchar_t* sceneEmpty;
    const wchar_t* sceneHint;
    const wchar_t* sceneLayersFmt;
    const wchar_t* sceneSummaryFmt;
    const wchar_t* sceneEdit;
    const wchar_t* sceneAudioOn;
    const wchar_t* keyOff;
    const wchar_t* keyGreen;
    const wchar_t* keyMagenta;
    const wchar_t* keyBlue;
    const wchar_t* audioBoth;
    const wchar_t* errNoSceneBg;
    const wchar_t* sceneBgPicker;
    const wchar_t* sceneWindowPicker;

    // Tray.
    const wchar_t* trayShow;
    const wchar_t* trayHide;
    const wchar_t* trayStart;
    const wchar_t* trayStop;
    const wchar_t* trayPause;
    const wchar_t* trayResume;
    const wchar_t* trayFolder;
    const wchar_t* trayExit;
    const wchar_t* closeToTray;
    const wchar_t* closeToTrayHint;
    const wchar_t* trayBalloonTitle;
    const wchar_t* trayBalloonText;

    // Compact launcher (1.4.0 redesign).
    const wchar_t* sourcesTitle;
    const wchar_t* layersTitle;
    const wchar_t* noLayerSelected;
    const wchar_t* livePreview;
    const wchar_t* audioAppShort;
    const wchar_t* audioSystemShort;
    const wchar_t* audioBothShort;
    const wchar_t* audioNoneShort;

    // Live streaming (1.5.0).
    const wchar_t* liveStart;
    const wchar_t* liveStarting;
    const wchar_t* liveStop;
    const wchar_t* liveEnded;
    const wchar_t* liveBadge;
    const wchar_t* recordShort;
    const wchar_t* microphone;
    const wchar_t* destination;
    const wchar_t* destinationEmpty;
    const wchar_t* destinationReady;
    const wchar_t* destYoutube;
    const wchar_t* destTwitch;
    const wchar_t* destCustom;
    const wchar_t* streamDialogTitle;
    const wchar_t* streamUrlLabel;
    const wchar_t* streamUrlPlaceholder;
    const wchar_t* streamKeyLabel;
    const wchar_t* streamKeyPlaceholder;
    const wchar_t* streamKeySavedNote;
    const wchar_t* streamSave;
    const wchar_t* streamCancel;
    const wchar_t* streamClearKey;
    const wchar_t* streamErrUrl;
    const wchar_t* streamErrKey;
    const wchar_t* streamErrSave;
    const wchar_t* errNoStreamKey;
    const wchar_t* liveStatusFmt;
    const wchar_t* trayLive;
    const wchar_t* trayStopLive;
};

inline const Strings kStringsVi = {
    L"Quay màn hình và âm thanh ứng dụng",
    L"Quay",
    L"Cài đặt",
    L"Toàn bộ màn hình",
    L"Cửa sổ ứng dụng",
    L"Màn hình  ·  %d",
    L"Cửa sổ đang mở  ·  %d",
    L"Không tìm thấy màn hình",
    L"Không có cửa sổ nào đang mở",
    L"Mở ứng dụng bạn muốn quay rồi bấm Làm mới.",
    L"Làm mới",
    L"Âm thanh",
    L"Tiếng ứng dụng",
    L"Toàn hệ thống",
    L"Tắt",
    L"Dùng âm thanh của thiết bị phát",
    L"Thu riêng tiếng của ứng dụng, kể cả khi đã tắt âm lượng tổng",
    L"Sẵn sàng",
    L"Đang bắt đầu…",
    L"Đang quay",
    L"Tạm dừng",
    L"Bắt đầu quay",
    L"Đang bắt đầu…",
    L"Dừng quay",
    L"Mở thư mục",
    L"Đã lưu  ·  %s",
    L"Chọn nguồn rồi nhấn Bắt đầu quay (F9)",
    L"Giao diện",
    L"Chủ đề",
    L"Hệ thống",
    L"Sáng",
    L"Tối",
    L"Ngôn ngữ",
    L"Tiếng Việt",
    L"English",
    L"Ghi hình",
    L"Tốc độ khung hình",
    L"Chất lượng",
    L"Chuẩn",
    L"Cao",
    L"Thư mục lưu",
    L"Thay đổi",
    L"Thu nhỏ khi bắt đầu quay",
    L"Hiện thanh điều khiển nhỏ để tạm dừng, tiếp tục hoặc dừng.",
    L"Giới thiệu",
    L"EasyCapture %s",
    L"F10 phát / dừng  ·  F9 ghi / dừng  ·  F8 tạm dừng  ·  Ctrl+Alt+E mở app",
    L"Mở tệp log",
    L"Xong",
    L"%u × %u  ·  ~%u Mbps",
    L"Chưa chọn nguồn",
    L"Màn hình chính",
    L"REC",
    L"TẠM DỪNG",
    L"Hãy chọn một cửa sổ ứng dụng trong danh sách.",
    L"Không tìm thấy màn hình để quay.",
    L"Không ghi được vào thư mục lưu:\n%s\n\nHãy chọn thư mục khác trong Cài đặt.",
    L"Không thể bắt đầu quay.",
    L"Cửa sổ đang quay đã đóng nên quá trình quay dừng lại.\nVideo đã được lưu.",
    L"Quá trình quay bị dừng do lỗi.",
    L"Đang quay. Dừng và lưu video?",
    L"Chọn thư mục lưu video",
    L"Chưa có tệp log.",
    L"EasyCapture",
    L"Đang lưu video…",
    L"Đang lưu…",

    L"Cảnh",
    L"Cảnh tự chọn",
    L"Nền",
    L"Chưa chọn nền",
    L"Chọn nền",
    L"Thêm cửa sổ",
    L"Xóa hết",
    L"Xóa lớp",
    L"Độ mờ",
    L"Tách màu",
    L"Tiếng",
    L"Chưa có lớp nào. Bấm “Thêm cửa sổ” để đưa một ứng dụng vào cảnh.",
    L"Kéo để di chuyển, kéo góc để đổi cỡ · Ctrl+C/V · Ctrl+Z",
    L"Lớp  ·  %d",
    L"%d lớp trên nền %s",
    L"Sửa cảnh",
    L"Có tiếng",
    L"Tắt",
    L"Xanh lá",
    L"Hồng",
    L"Xanh dương",
    L"Cảnh + Hệ thống",
    L"Cảnh quay chưa có nền. Hãy chọn nền trong trình sửa cảnh.",
    L"Chọn nền cho cảnh",
    L"Thêm cửa sổ vào cảnh",

    L"Mở EasyCapture",
    L"Ẩn xuống khay",
    L"Bắt đầu quay",
    L"Dừng quay",
    L"Tạm dừng",
    L"Tiếp tục",
    L"Mở thư mục",
    L"Thoát EasyCapture",
    L"Đóng cửa sổ thì thu nhỏ xuống khay",
    L"Tránh lỡ tay tắt mất bản quay. Thoát hẳn bằng menu của biểu tượng khay.",
    L"EasyCapture vẫn đang chạy",
    L"Ứng dụng thu nhỏ xuống khay. Mở lại từ biểu tượng cạnh đồng hồ.",

    L"Nguồn quay",
    L"Các lớp",
    L"Chọn một lớp để chỉnh sửa.",
    L"Xem trước trực tiếp",
    L"Ứng dụng",
    L"Hệ thống",
    L"Cả hai",
    L"Tắt",

    L"Phát trực tiếp",
    L"Đang kết nối…",
    L"Dừng phát",
    L"Đã dừng phát trực tiếp",
    L"LIVE",
    L"Ghi",
    L"Micro",
    L"Đích phát",
    L"Chưa có stream key — bấm để cấu hình",
    L"Đã lưu key  ·  %s",
    L"YouTube",
    L"Twitch",
    L"Tuỳ chỉnh",
    L"Cấu hình phát trực tiếp",
    L"URL máy chủ (RTMP)",
    L"rtmp://máy-chủ/ứng-dụng",
    L"Stream key",
    L"Dán stream key…",
    L"Key đã lưu an toàn. Nhập key mới để thay thế.",
    L"Lưu",
    L"Huỷ",
    L"Xoá key",
    L"URL phải bắt đầu bằng rtmp://",
    L"Hãy nhập stream key.",
    L"Không lưu được stream key vào Windows Credential Manager.",
    L"Chưa có stream key. Hãy cấu hình đích phát trước.",
    L"LIVE %s  ·  %u kbps  ·  %llu bỏ",
    L"Phát trực tiếp",
    L"Dừng phát trực tiếp",
};

inline const Strings kStringsEn = {
    L"Screen and app audio recorder",
    L"Record",
    L"Settings",
    L"Full screen",
    L"App window",
    L"Displays  ·  %d",
    L"Open windows  ·  %d",
    L"No display found",
    L"No open windows",
    L"Open the app you want to record, then press Refresh.",
    L"Refresh",
    L"Audio",
    L"App audio",
    L"System audio",
    L"Off",
    L"Uses the playback device audio",
    L"Records only the app audio, even when the master volume is muted",
    L"Ready",
    L"Starting…",
    L"Recording",
    L"Paused",
    L"Start recording",
    L"Starting…",
    L"Stop recording",
    L"Open folder",
    L"Saved  ·  %s",
    L"Pick a source, then press Start recording (F9)",
    L"Appearance",
    L"Theme",
    L"System",
    L"Light",
    L"Dark",
    L"Language",
    L"Tiếng Việt",
    L"English",
    L"Recording",
    L"Frame rate",
    L"Quality",
    L"Standard",
    L"High",
    L"Save folder",
    L"Change",
    L"Minimize when recording starts",
    L"Shows a small control bar to pause, resume or stop.",
    L"About",
    L"EasyCapture %s",
    L"F10 go live / stop  ·  F9 record / stop  ·  F8 pause  ·  Ctrl+Alt+E open app",
    L"Open log",
    L"Done",
    L"%u × %u  ·  ~%u Mbps",
    L"No source selected",
    L"Primary display",
    L"REC",
    L"PAUSED",
    L"Pick an app window from the list.",
    L"No display available to record.",
    L"Can't write to the save folder:\n%s\n\nChoose another folder in Settings.",
    L"Could not start recording.",
    L"The recorded window closed, so recording stopped.\nThe video was saved.",
    L"Recording stopped because of an error.",
    L"Recording. Stop and save the video?",
    L"Choose a video save folder",
    L"No log file yet.",
    L"EasyCapture",
    L"Saving video…",
    L"Saving…",

    L"Scene",
    L"Custom scene",
    L"Background",
    L"No background",
    L"Choose background",
    L"Add window",
    L"Clear all",
    L"Remove layer",
    L"Opacity",
    L"Chroma key",
    L"Audio",
    L"No layers yet. Press “Add window” to put an app into the scene.",
    L"Drag to move, drag a corner to resize · Ctrl+C/V · Ctrl+Z",
    L"Layers  ·  %d",
    L"%d layers over %s",
    L"Edit scene",
    L"Audio on",
    L"Off",
    L"Green",
    L"Magenta",
    L"Blue",
    L"Scene + System",
    L"The scene has no background. Choose one in the scene editor.",
    L"Choose a background for the scene",
    L"Add a window to the scene",

    L"Open EasyCapture",
    L"Hide to tray",
    L"Start recording",
    L"Stop recording",
    L"Pause",
    L"Resume",
    L"Open folder",
    L"Quit EasyCapture",
    L"Closing the window hides it to the tray",
    L"Keeps a recording safe from an accidental close. Quit from the tray menu.",
    L"EasyCapture is still running",
    L"The app is in the notification area. Open it from the tray icon.",

    L"Sources",
    L"Layers",
    L"Select a layer to edit it.",
    L"Live preview",
    L"App",
    L"System",
    L"Both",
    L"Off",

    L"Go live",
    L"Connecting…",
    L"Stop streaming",
    L"Live stream ended",
    L"LIVE",
    L"Record",
    L"Microphone",
    L"Destination",
    L"No stream key yet — click to configure",
    L"Key saved  ·  %s",
    L"YouTube",
    L"Twitch",
    L"Custom",
    L"Live stream settings",
    L"Server URL (RTMP)",
    L"rtmp://host/app",
    L"Stream key",
    L"Paste stream key…",
    L"Key is stored securely. Enter a new one to replace it.",
    L"Save",
    L"Cancel",
    L"Clear key",
    L"URL must start with rtmp://",
    L"Enter a stream key.",
    L"Could not save the stream key in Windows Credential Manager.",
    L"No stream key yet. Configure the destination first.",
    L"LIVE %s  ·  %u kbps  ·  %llu dropped",
    L"Go live",
    L"Stop streaming",
};

inline const Strings& LocalizedStrings(Lang lang) {
    return lang == Lang::En ? kStringsEn : kStringsVi;
}

} // namespace ec
