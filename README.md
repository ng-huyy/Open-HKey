# Open-HKey

[Tiếng Việt](README.md) | [English](README.en.md)

> [!WARNING]
> Bộ gõ hoạt động dưới quyền cao nhất của hệ thống. Ứng dụng chỉ được phân phối tại website [apps.vnapps.com](https://apps.vnapps.com/?q=windows.hkey) và mã nguồn tại [GitHub](https://github.com/ng-huyy/Open-HKey). Chúng tôi không chịu trách nhiệm về các vấn đề bảo mật đối với mọi bản phân phối từ website khác.

Bộ gõ tiếng việt cho Windows

Yêu cầu Windows 7 SP1 trở lên (x86/x64) và Visual C++ v14 Runtime. Trên Windows 7/8/8.1, dùng [Visual C++ 2015 Update 3](https://www.microsoft.com/en-us/download/details.aspx?id=53587); bộ cài sẽ dẫn đến phiên bản này khi cần.

Tải HKey Windows bản build sẵn tại: [https://apps.vnapps.com/?q=windows.hkey](https://apps.vnapps.com/?q=windows.hkey).

Nếu bạn muốn fork một bản mới, vui lòng vô hiệu hóa module cập nhật HKey từ máy chủ: mở `HKey/AppConfig.h`, đổi `HKEY_ENABLE_UPDATES` từ `1` thành `0`, rồi build lại. Khi tắt, ứng dụng không kiểm tra hoặc tải cập nhật và ẩn mục cập nhật trong tray menu.

Chúng tôi *chỉ* hỗ trợ.

+ Kiểu gõ Telex.
+ Mã Unicode dựng sẵn
+ Kiểu gõ Telex đơn giản.
+ Không UI, chỉ có trayicon, mọi thứ đã quá đủ phiền.

*Chúng ta chỉ cần tập trung và việc sử dụng một công cụ gõ luôn chạy chứ không cần quá nhiều thứ linh tinh vô nghĩa, hay những điều chỉ còn là quá khứ của 10 năm về trước*

Phiên bản cho Android:
https://play.google.com/store/apps/details?id=huynguyen.hkey


## Sử dụng

Mở `HKey.exe`. Biểu tượng **V** ở khay hệ thống là đang bật Telex, **E** là đang tắt.

- Bấm trái biểu tượng hoặc nhấn **Ctrl + Shift** để chuyển VI/EN.
- Bấm phải để đổi ngôn ngữ Anh/Việt, bật/tắt badge, tự khởi động cùng Windows, kiểm tra cập nhật hoặc thoát.
- HKey ghi nhớ các lựa chọn của bạn. Ngôn ngữ lần mở đầu theo lựa chọn khi cài đặt.

Khi gõ xen tiếng Anh, lặp phím dấu để trả lại chữ gốc: `uss` → `us`, `usser` → `user`, `aaa` → `aa`.

Khi có phiên bản mới, chọn **Tải cập nhật**. HKey tải bộ cài vào `%TEMP%\HKey\update`, mở setup GUI rồi thoát để chờ cập nhật. Nếu tải lỗi hoặc bạn hủy mở bộ cài, HKey vẫn tiếp tục chạy. Các tệp cập nhật tạm được dọn khi mở HKey; tệp còn đang được setup sử dụng sẽ được dọn ở lần mở sau.

## Cài đặt

Chạy bộ cài và chọn **English** hoặc **Tiếng Việt**. Bộ cài tự chọn bản x86/x64 phù hợp với Windows. Nếu máy thiếu Visual C++ Runtime, bộ cài sẽ hướng dẫn tải từ Microsoft.

## Build

Cần Visual Studio 2015 (VC++ v140, Windows SDK 8.1) để biên dịch ứng dụng. Để biên dịch bộ cài, cần **Inno Setup 6**.

**Gradle là tùy chọn**, chỉ cần nếu muốn chạy các task tự động. Chạy `gradle windows-deploy` trong thư mục chứa `HKey.sln` để tăng version, build Release x64/x86 và tạo bộ cài chung trong `dist`.
Gradle tự cập nhật `ManifestVersion.h` từ manifest trước khi build.

## Hình ảnh

Hiệu ứng chuyển chế độ gõ:

![Hiệu ứng chuyển chế độ gõ](screenshot/badge.jpg)

![Hiệu ứng chuyển chế độ gõ thứ hai](screenshot/badge2.jpg)

Menu khay hệ thống:

![Menu khay hệ thống HKey](screenshot/tray.jpg)
