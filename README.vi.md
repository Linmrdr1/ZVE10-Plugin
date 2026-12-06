# ZVE10-Plugin cho Sony ZV-E10 đời đầu

[English](README.en.md) · [简体中文](README.md) · **Tiếng Việt**

Plugin bổ sung bảng chỉnh màu, điều khiển cảm ứng, khung bố cục và âm màn trập cho Sony ZV-E10 đời đầu (`ILCE-ZV-E10`). Bản Việt hóa dịch các menu và thông báo của plugin. Menu gốc của Sony dùng ngôn ngữ đã chọn trên máy.

## Dùng giao diện

- Nhấn **C1** để mở hoặc đóng menu plugin. Có thể đặt C1 ở chế độ nhấn giữ để dành thao tác nhấn ngắn cho chức năng khác.
- Trong **Bộ lọc**, chọn một trong ba gói cài sẵn (56 mẫu mặc định, 12 mẫu Fuji, 10 mẫu ARRI) hoặc nhập gói `.zplook` từ thư mục `/ZVP/` trên thẻ SD (tải thêm hoặc tự đóng gói bộ `.zplook` tại [Chợ Bộ Lọc Trực Tuyến / ZVE10-Looks](https://nolan2628.github.io/ZVE10-Looks/)) rồi giữ **Fn** để mở bảng chỉnh **Tông** hoặc **WB** (cân bằng trắng). Chọn mục **00 Gốc** trong danh sách để quay về màu gốc.
- Trong **Tỷ lệ**, chọn khung bố cục như 9:16 hoặc 2.39:1 để căn hình trước khi chụp hay quay.
- Trong **Màu**, cân chỉnh màn hình LCD. Hai nhãn thu gọn **BH** và **TP** trên thanh chỉnh là độ bão hòa và độ tương phản. Các điều chỉnh ở trang này chỉ tác động đến màn hình.
- Trong **Lấy mẫu**, chọn chế độ lấy mẫu vượt mức **4.9K** (máy đặt `4K 30p`) hoặc **Gộp 3x3 1080p toàn khung** (`Full-FOV Binning`, máy đặt `HD 24p/25p/30p` — dùng gộp điểm ảnh phần cứng 12-bit `3×3` để giữ góc nhìn APS-C 1.00× và giảm đáng kể hiện tượng méo hình rolling shutter; hỗ trợ `8bit 420 100–200M` và `8/10bit 422 50–200M`). Lưu ý: phát lại xem trước trên máy ảnh hiện chỉ hỗ trợ `8bit 420`, các chế độ `422` cần xem trên máy tính. Trang **Khung** có các chế độ Open Gate 3:2. Với tệp 16:9 chứa hình 3:2 nén ngang, đặt tỷ lệ hiển thị về 3:2 khi dựng.
- Trong **Cần zoom**, gán chức năng riêng cho hai hướng W và T, chẳng hạn phóng đại lấy nét hoặc khóa AE.
- Trong **Âm**, chọn hoặc nghe thử tiếng màn trập. Trong **Cài đặt**, có thể bật cảm ứng cho menu gốc và chọn cách mở plugin.

## Biên dịch bản tiếng Việt

Bản tiếng Việt hiện được cung cấp dưới dạng mã nguồn. Trên Linux hoặc WSL2, chuẩn bị môi trường biên dịch ARM của dự án theo [hướng dẫn dành cho nhà phát triển](README.en.md#%EF%B8%8F-installation--developer-guide), rồi chạy các lệnh sau từ thư mục gốc của repo.

```sh
cmake -S . -B build-arm-vi -DCMAKE_TOOLCHAIN_FILE=cmake/zve10_arm_soft.cmake -DZVP_LANG_VI=ON
cmake --build build-arm-vi -j
```

Thư viện được tạo tại `build-arm-vi/libzve10plugin.so`. Bộ chọn `--lang vi` dùng tệp này. Ba cỡ phông tiếng Việt đã có sẵn trong mã nguồn.

Để kiểm tra trên máy tính, chạy bộ kiểm thử chung và hai bộ kiểm thử giao diện.

```sh
cmake -S . -B build-host -DZVP_BUILD_HOST_TESTS=ON
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure
```
