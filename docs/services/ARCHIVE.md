# ARCHIVE – kho tệp của phi đội, truyền tin cậy trên UDP

ARCHIVE giữ hai loại tệp: **báo cáo trận đấu** `battles/<số trận>.log` (game ghi khi trận kết thúc, ai cũng tải được) và **tệp phi công chia sẻ** `shared/<phi công>/<tên>`, ví dụ kế hoạch tác chiến đã mã hóa qua VAULT.
Tệp tới 5 MB không được chen vào đường đi của lệnh bắn, nên chúng có đường riêng trên UDP. UDP có thể làm mất, lặp, đảo thứ tự gói và không biết bên kia còn sống hay không, nên giao thức **STP** do nhóm thiết kế dưới đây tự lo những việc đó.
Mã nguồn: `common/stp.h/.c` (bên gửi và bên nhận, hai phía dùng chung, không đụng tới socket và đồng hồ), `src/services/archive.c`, `src/client/archive_menu.c`.

## 1. Khuôn dạng gói

Mỗi datagram là một gói: 22 byte đầu (số theo thứ tự byte mạng), sau đó 0–1200 byte dữ liệu.

| byte 0–1 | 2 | 3 | 4–7 | 8–11 | 12–15 | 16–17 | 18–21 |
|---|---|---|---|---|---|---|---|
| `"ST"` | phiên bản = 1 | loại | số hiệu phiên | `seq` | `ack` | độ dài dữ liệu | CRC32 của 18 byte đầu + dữ liệu |

| Loại | Chiều | `seq` | `ack` | Dữ liệu |
|---|---|---|---|---|
| 1 OPEN | client → server | 0 | cookie (0: chưa có) | `LIST`, `GET <tệp>` hoặc `PUT <tên> <số byte> <vé>` |
| 2 COOKIE | server → client | cookie | 0 | – |
| 3 DATA | bên gửi → bên nhận | số thứ tự khối | kích thước cả tệp | 1200 byte, khối cuối có thể ngắn hơn |
| 4 END | bên gửi → bên nhận | số khối dữ liệu | kích thước cả tệp | CRC32 của cả tệp |
| 5 ACK | bên nhận → bên gửi | 0 | khối đầu tiên còn thiếu | 64 bit, bit *i* = đã có khối `ack`+1+*i* |
| 6 RESULT | server → client | 0 | 0 | câu trả lời cuối cùng: 201, 400, 401, 404, 413, 500, 503, 507 |
| 7 RESET | hai chiều | 0 | 0 | – (phiên không còn; từ client: người dùng hủy) |

Câu trả lời của `LIST` là văn bản, mỗi dòng một tệp: `<đường dẫn> <số byte> <lúc ghi, giây từ 1970>`, ví dụ `battles/12.log 557 1798577006` hoặc `shared/ann/Plan.txt 1500 1798577066`. Báo cáo mới nhất đứng đầu, sau đó là tệp dùng chung theo thứ tự tên. Tên tệp tải lên dài 1–64 ký tự; trên Windows, tên gõ trong client phải là chữ không dấu.

Gói thật, mở phiên 9f767c45: `5354 01 01 9f767c45 00000000 00000000 0012 b729a0c5` rồi 18 byte `GET battles/12.log`.

## 2. Diễn biến một phiên (chép từ lần chạy thật)

```
TẢI VỀ                                              TẢI LÊN
client OPEN   "GET battles/12.log"                  client OPEN   "PUT Plan.txt 1500 55a3c3ea...7e1d"
server COOKIE seq 682727282                         server COOKIE seq 2342568584
client OPEN   ack 682727282, cùng yêu cầu           client OPEN   ack 2342568584, cùng yêu cầu
server DATA 0 (1200 byte)    client ACK 1           server ACK 0      (game xác nhận vé: được phép gửi)
server DATA 1 (960 byte)     client ACK 2           client DATA 0, DATA 1, END 2
server END 2 (CRC32)         client ACK 3 -> xong   server RESULT "201 Da luu shared/ann/plan.txt (1500 byte)."
```
- **Client**: MỞ (lặp OPEN sau 0,2 – 0,4 – 0,8 – 1 – 1… giây) → TRUYỀN (có DATA hoặc ACK đầu tiên) → XONG hoặc LỖI.
- **Server**: *không nhớ gì* → OPEN có cookie đúng → CHỜ VÉ (chỉ PUT, tối đa 3 s) → NHẬN / GỬI → ĐÃ XONG (nhớ kết quả 60 s) → *không nhớ gì*.

## 3. Đủ và đúng, nhưng không làm nghẽn đường truyền

- **Cửa sổ trượt** 8–64 khối. ACK vừa tích lũy vừa có bản đồ bit nên bên gửi chỉ gửi lại đúng khối bị mất.
- **Phát hiện mất**: 3 gói phát *sau* nó đã tới (gửi lại nhanh như TCP), hoặc hết giờ RTO = RTT + max(4 × độ lệch, 50 ms). RTT chỉ đo trên khối gửi đúng một lần (quy tắc Karn). RTO ban đầu 300 ms, gấp đôi mỗi lần hết giờ, tối đa 1 s; mỗi khi có tiến triển thì đồng hồ được đặt lại.
- **Chống nghẽn**: cửa sổ gấp đôi mỗi RTT tới ngưỡng rồi tăng 1 mỗi RTT; mất gói thì giảm nửa (một lần cho mỗi đợt), hết giờ thì về 8 khối.
- Bên nhận ghi từng khối thẳng vào đúng chỗ trong tệp (`pwrite`) nên không cần bộ đệm sắp xếp lại trong RAM.

| Sự cố | Cách xử lý |
|---|---|
| Lặp, đảo thứ tự | số khối và bản đồ bit; khối đã có chỉ được ACK lại |
| Gói hỏng / tệp bị sửa lúc đang gửi | CRC32 của gói: coi như mất; CRC32 của cả tệp: trả `400`, không lưu |
| Gói muộn của phiên cũ | phiên = {IP, cổng, số ngẫu nhiên 32 bit}. Phiên đã xong được nhớ 60 s, còn cookie hết hạn trong 60 s, nên một OPEN cũ không mở được lần truyền thứ hai |
| Mất xác nhận cuối | tải lên: client lặp END, server lặp đúng câu RESULT và chỉ lưu một lần; tải về: server lặp END cho tới khi có ACK |
| Bên kia biến mất | client bỏ cuộc sau 10 s, server sau 30 s không *tiến triển* (gói lặp vô ích không kéo dài được phiên); tệp tạm bị xóa |
| Server khởi động lại | gói của phiên lạ nhận RESET. Client đang tải về mà thấy im lặng thì nhắc lại ACK mỗi giây, nên biết ngay |
| Sai kích thước | gói ghi kích thước tệp hoặc có độ dài khối không khớp thì bị bỏ qua |

## 4. Mô hình server: một luồng, một socket non-blocking, `poll()`

1. UDP không có kết nối nên không cần mỗi khách một socket hay một luồng: gói đến được đưa về phiên theo {IP, cổng, số hiệu}. `poll()` ngủ tới khi có gói, tới hạn gửi lại gần nhất, hoặc server game trả lời.
2. **Chia đều**: mỗi vòng gửi tối đa 32 gói, mỗi phiên 8 gói, vòng sau bắt đầu từ phiên kế tiếp, và chỉ gửi khi `POLLOUT`. Người tải tệp lớn không chặn được người khác.
3. **Cookie** (ý tưởng của SYN cookie trong TCP) = băm có khóa SipHash của {IP, cổng, phiên, thời gian}. Địa chỉ nguồn UDP giả mạo được, nên trước khi thấy cookie quay lại, server không cấp bộ nhớ và chỉ đáp 22 byte, ngắn hơn yêu cầu: không thể lợi dụng nó để dội gói vào máy khác.
4. **Vé**: client xin `TICKET` qua kết nối game đã đăng nhập; ARCHIVE hỏi lại bằng `TICKET_CHECK` qua TCP non-blocking ngay trong vòng `poll()` đó. Vé có hạn 5 phút và hết tác dụng khi phi công đăng xuất. Tên phi công chỉ lấy từ câu trả lời của game.
5. **Lưu**: ghi vào `data/shared/upload-<ngẫu nhiên>`, đúng CRC32 mới đổi tên. Gửi lại cùng tên là thay tệp cũ; ai đang tải bản cũ vẫn nhận trọn bản cũ. Tệp dở của lần chạy trước được dọn khi khởi động, trừ khi một ARCHIVE khác đang dùng thư mục này (`data/shared/.lock`).
6. **Tên từ mạng không bao giờ thành đường dẫn trực tiếp**: báo cáo chỉ là 1–9 chữ số + `.log`; tên tệp chỉ gồm `[A-Za-z0-9._-]`, không có chấm ở hai đầu, không phải tên thiết bị (`con`, `nul`, `com1`…). Tên tệp lưu bằng chữ thường, thư mục của phi công là `u_` + mã %: `Ann` → `u_%41nn`, vì Windows không phân biệt hoa thường. Liên kết (symlink, junction) coi như không tồn tại.

**Giới hạn**: 5 MB mỗi tệp; 20 tệp và tổng 5 MB mỗi phi công, tính cả tệp đang gửi (không có lệnh xóa: khi nhận `507`, hãy gửi đè lên một tệp cũ của mình); 64 phiên, tối đa 32 từ một địa chỉ IP; từ chối tải lên khi ổ đĩa còn dưới 200 MB; danh sách đọc lại nhiều nhất mỗi giây một lần. Nội dung không được mã hóa trên đường truyền: kế hoạch mật phải qua VAULT. RTT trên 1 giây vẫn truyền đúng nhưng mỗi khối bị gửi hai lần.

## 5. Thử bằng tay

```
./server 5500                                   # ARCHIVE ở cổng UDP 5505
./client --service ARCHIVE 127.0.0.1 5505       # xem danh sách, tải về; không cần đăng nhập
./client 127.0.0.1 5500                         # đăng nhập rồi mở ARCHIVE từ menu game: gửi tệp, gửi kế hoạch mã hóa
python3 tests/test_archive.py lost_20           # chạy riêng một phần kiểm thử (Windows: python)
```

## 6. Kiểm thử chứng minh điều gì (`tests/test_archive.py`)

Giao thức được viết lại độc lập bằng Python (`tests/archive_tools.py`) theo tài liệu này, nên hai bản cài đặt kiểm tra lẫn nhau.
- `engine`: bên gửi và bên nhận chạy trong thời gian ảo trên 500 mạng ngẫu nhiên (mất tới 40 %, lặp, hỏng, đảo thứ tự, đường chậm): mọi bản sao giống hệt; và trên 9 đường truyền mẫu: đường 256 kbit/s được dùng hết mà không gửi thừa khối nào.
- `lost_1`, `lost_5`, `lost_20`: client thật qua một proxy làm mất 1–20 % số gói, tệp 0, 1, 1199, 1200, 1201 byte, 1 MB, 5 MB, cả hai chiều.
- `rules`, `fuzz`, `names`, `limits`: từng quy tắc ở trên; 8000 gói ngẫu nhiên không làm tăng bộ nhớ hay số tệp mở; 55 tên và đường dẫn tấn công; hạn mức.
- `tickets`, `crowd`, `vanished`, `restart`, `hostile_service`, `menu`, `plans`: game treo không làm chậm người khác; 60 khách cùng lúc; khách biến mất; server khởi động lại; server nói dối; toàn bộ menu với trận đấu thật.
