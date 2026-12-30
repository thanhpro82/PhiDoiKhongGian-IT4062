# PORTAL – cổng thông tin phi công (TCP, mỗi khách một tiến trình)

Trong game, một tài khoản chỉ có **một** phiên chơi. PORTAL cho người chơi dùng chính tài khoản đó để xem hồ sơ, bảng xếp hạng và lịch sử trận đấu ở **nhiều cửa sổ cùng lúc**, kể cả khi đang đánh trận. PORTAL chạy kèm server game, ở cổng game + 1. Nó không giữ số liệu nào: mọi câu hỏi được chuyển cho server game. Mã nguồn: `src/services/portal.c` (server), `src/client/portal_menu.c` (menu của client).

| Người chơi cần | PORTAL làm thế nào |
|---|---|
| Mở hồ sơ ở nhiều cửa sổ, kể cả lúc đang đánh trận | Mỗi cửa sổ một tiến trình con `fork()`: cửa sổ nào chờ lâu thì chỉ cửa sổ đó chờ |
| Mỗi cửa sổ một tài khoản, một tài khoản ở nhiều cửa sổ | `LOGIN`, `LOGOUT`, `WHOAMI`; bảng cửa sổ dùng chung cho biết tài khoản đang mở mấy cửa sổ |
| Không ai dò được mật khẩu qua cổng phụ | Server game đếm lần sai và khóa, nên lần sai ở PORTAL và trong game được cộng chung. Sai quá 3 lần thì `Status` trong tệp tài khoản thành 0 và khóa 60 giây; đặt `ACCOUNT_LOCK_SECONDS` = 0 trong `common/protocol.h` thì khóa hẳn |

## 1. Giao thức

Mỗi lệnh và mỗi phản hồi là một dòng văn bản kết thúc bằng `\n` (chấp nhận `\r\n`). Tên lệnh không phân biệt chữ hoa, chữ thường.

| Lệnh | Ý nghĩa | Phản hồi |
|---|---|---|
| `LOGIN <tên> <mật khẩu>` | Mở cửa sổ này cho một tài khoản | `200`; `401` sai; `429` đang bị khóa; `409` cửa sổ đã có tài khoản |
| `LOGOUT` | Trả lại cửa sổ, kết nối vẫn mở | `200` |
| `WHOAMI` | Tài khoản của cửa sổ này và số cửa sổ nó đang mở | `200` |
| `PROFILE [tên]` | Hồ sơ của mình hoặc của phi công khác | `200`; `404` không có phi công này |
| `LEADERBOARD [WINS\|RATE\|DAMAGE\|1V1\|2V2\|3V3] [1-50]` | Bảng xếp hạng | `200` |
| `HISTORY [1-16] [tên\|*]` | Các trận gần nhất (mặc định 10 trận của mình) | `200`; `404` |
| `QUIT` | Kết thúc | `221` |

Ngoài ra: `400` sai cú pháp, `401` chưa đăng nhập, `503` hết chỗ hoặc server game không trả lời. Sau bốn lần sai mật khẩu liên tiếp, mật khẩu đúng cũng chỉ nhận `429 Tai khoan dang bi khoa vi sai mat khau qua 3 lan. Thu lai sau 60 giay.` Một phiên thật (dòng có `>` do khách gõ):

```
220 PORTAL PHI DOI KHONG GIAN. Cac lenh: LOGIN, LOGOUT, WHOAMI, PROFILE, LEADERBOARD, HISTORY, QUIT
> LOGIN pilot1 123456
200 AUTH pilot1
> LOGIN pilot2 123456
409 Cua so nay dang dung tai khoan 'pilot1'. Hay LOGOUT truoc!
> WHOAMI
200 WHOAMI pilot1 1
> PROFILE
200 STATS | User: pilot1 | Matches: 1 | Wins: 1 | Losses: 0 | WinRate: 100.0% | 1v1: 1 | 2v2: 0 | 3v3: 0 | Damage: 1000 | Rank: 1/2
> HISTORY 1
200 HISTORY 1 | 1 1790000000 61000 1v1 VICTORY Red Red Blue A 9 A:pilot1:1000:800 B:pilot2:200:0
```

## 2. Mô hình server

```
server game ─fork─> PORTAL (cha): accept() -> fork() -> dọn con đã kết thúc
                      ├─fork─> con 1 <─TCP─> cửa sổ 1 (pilot1)
                      ├─fork─> con 2 <─TCP─> cửa sổ 2 (pilot1)      con hỏi server game qua 127.0.0.1
                      └─fork─> con 3 <─TCP─> cửa sổ 3 (pilot2)
bảng 64 cửa sổ trong bộ nhớ dùng chung: [pilot1] [pilot1] [pilot2] [ ] [ ] ...
```

- **Con được phép chờ.** So khớp một mật khẩu mất vài trăm mili giây, nhiều người đăng nhập cùng lúc thì phải xếp hàng vài giây. Con phục vụ một khách, xong từng lệnh một, nên chỉ khách đó phải chờ. Trong vòng `poll()` của server game, một lần chờ như vậy sẽ dừng mọi người chơi, nên ở đó việc này phải giao cho luồng phụ. Cha không đọc byte nào của khách, nên không khách nào làm nó dừng được.
- **Bảng cửa sổ nằm trong bộ nhớ dùng chung** (`mmap`, `MAP_SHARED`). Sau `fork()` mỗi tiến trình có bộ nhớ riêng, mà `WHOAMI` phải đếm cửa sổ của mọi tiến trình. Bảng không dùng khóa, vì tiến trình đang giữ khóa có thể bị `kill -9` và làm treo tất cả. Thay vào đó mỗi chỗ luôn chỉ có một người ghi: con khi nó còn sống, cha khi con đã chết. Con ghi tên xong mới bật cờ `atomic`, nên không ai đọc phải một tên viết dở.
- **Số cửa sổ luôn đúng.** Khi `LOGOUT`, `QUIT` hoặc hết giờ, con xóa cửa sổ rồi mới trả lời; khi khách đóng kết nối, con thấy ngay, trừ lúc đang chờ server game kiểm tra mật khẩu: có câu trả lời (chậm nhất 30 giây) nó mới đọc tiếp từ khách. Con bị `kill -9` không tự xóa được, nên cha xóa thay khi nhận `SIGCHLD` (đo được khoảng 1 ms).
- **`SIGCHLD` không xếp hàng:** nhiều con kết thúc cùng lúc có thể chỉ sinh một tín hiệu. Vì vậy bộ xử lý lặp `waitpid(-1, NULL, WNOHANG)` tới khi không còn zombie. Con cũng có thể chết trước khi cha kịp ghi pid của nó, nên cha chặn `SIGCHLD` từ trước `fork()` tới khi ghi xong. `accept()` bị tín hiệu ngắt (`EINTR`) thì gọi lại.
- **Mỗi bên đóng socket không phải của mình.** Nếu con giữ socket nghe, cổng chưa được trả lại khi cha đã tắt. Nếu cha giữ socket của khách, khách không bao giờ thấy kết nối kết thúc và cha sẽ hết descriptor.
- **Cha chết thì con chết theo,** kể cả khi cha bị `kill -9`: việc đầu tiên của con là `prctl(PR_SET_PDEATHSIG, SIGKILL)`. Server khởi động lại ngay thì lấy được đúng cổng cũ.
- **Windows không có `fork()`:** mỗi khách một luồng, chạy cùng hàm `serve_visitor()`. Bảng cửa sổ lúc đó được bảo vệ bằng mutex.

## 3. Giới hạn

| Giới hạn | Khi vượt quá |
|---|---|
| 64 khách cùng lúc (mỗi con tốn khoảng 150 KB), tối đa 32 từ một địa chỉ IP để một máy không giữ hết chỗ | `503 PORTAL dang het cho (64 cua so, moi may toi da 32). Hay thu lai sau.` rồi bị đóng. `fork()` thất bại cũng trả lời như vậy |
| 10 phút không gửi trọn một lệnh | `221 Ban khong gui lenh nao qua lau nen PORTAL dong cua so nay.` |
| Dòng lệnh 2046 byte, tham số 63 ký tự in được | `400`. Quá 16 KB mà chưa xuống dòng thì bị ngắt |
| 10 giây không chịu nhận phản hồi, hoặc mất mạng đột ngột (rút cáp) | Bị ngắt. Rút cáp được keepalive phát hiện sau khoảng 11 giây trên Linux |
| 30 giây server game không trả lời | `503 Server game khong tra loi. Hay thu lai sau.` Cửa sổ vẫn mở |

Còn một điểm yếu: mật khẩu đi trên mạng không mã hóa, giống giao thức của game.

## 4. Thử bằng tay

```bash
# Windows: server.exe và client.exe với cùng tham số, nhưng không có tiến trình con để xem
./server 5500                                     # PORTAL ở cổng 5501
./client --service PORTAL 127.0.0.1 5501          # ở hai terminal: đăng nhập pilot1 / 123456, chọn mục 6, thấy 2 cửa sổ
pstree -p $(pgrep -o -x server)                   # PORTAL là tiến trình có các con của riêng nó
kill -9 <pid của một con>                         # cửa sổ đó mất kết nối; cửa sổ kia chọn mục 6, thấy còn 1
nc 127.0.0.1 5501                                 # gõ lệnh trực tiếp
./server --service PORTAL 6001 --game-port 5500   # chạy riêng dịch vụ này cạnh một server game
```

## 5. Kiểm thử chứng minh điều gì

Sau `make all server_fast`, chạy `python3 tests/test_portal.py` (Windows: `mingw32-make` và `python`), khoảng 10 giây. Thêm tên phần để chạy riêng, ví dụ `python3 tests/test_portal.py lock`.

- `accounts`, `lock`: bốn cửa sổ của một tài khoản và số đếm sau mỗi kiểu kết thúc; lần sai ở game và ở PORTAL cộng chung, hai bên cùng thấy khóa, `Status` 0 rồi 1; cửa sổ đang mở vẫn dùng được.
- `data`: mọi số liệu giống hệt câu trả lời của server game; tham số sai bị từ chối; lệnh dính liền, gửi từng byte, quá dài hoặc đóng nửa chiều đều được xử lý theo từng dòng.
- `places`, `limits`, `alone`: khách thứ 65, và khách thứ 33 từ cùng một máy, bị từ chối; sau khi 64 khách cùng rời đi, hoặc con chết lúc cha còn trong `fork()`, mọi chỗ vẫn dùng lại được và không còn zombie; khách im lặng, nhỏ giọt hoặc không chịu đọc bị ngắt mà không ai khác phải chờ; không có server game thì nhận `503`.
- `processes`, `crash` (chỉ Linux): `kill -9` một con; `fork()` thất bại; hết descriptor; `kill -9` cả server rồi khởi động lại ngay trên cùng cổng.
- `menu`: mọi mục của menu, hết đầu vào ở từng câu hỏi, PORTAL biến mất giữa chừng.
