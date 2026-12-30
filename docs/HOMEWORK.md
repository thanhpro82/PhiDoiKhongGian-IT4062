# ĐỐI CHIẾU KIẾN THỨC HW5 – HW8 VỚI DỰ ÁN

Mỗi kỹ thuật trong bốn bài tập được dùng cho một việc thật trong game, không phải chương trình rời đặt cạnh. Bảng dưới cho biết kỹ thuật nằm ở đâu và **thử thế nào trong một phút**. Các lệnh thử giả định server đang chạy bằng `./server 5500`.

## 1. Bảng đối chiếu

| Bài | Yêu cầu của đề | Ở đâu trong dự án | Kiểm thử tự động |
|---|---|---|---|
| **HW5.1** TCP, đăng nhập / đăng xuất | `./server Port`, `./client IP Port`; mỗi cửa sổ một tài khoản; một tài khoản mở nhiều cửa sổ; sai quá 3 lần thì khóa; tệp `UserID Password Status` | Lệnh `LOGIN` / `LOGOUT` của game ([auth.c](../src/server/auth.c)); nhiều cửa sổ ở PORTAL và OBSERVER; cột `status` trong `data/accounts.txt`, tệp 3 cột đúng như đề cũng đọc được | `test_sessions.py`, `test_portal.py` |
| **HW5.2** Truyền tệp tin cậy trên UDP | Thiết kế giao thức upload / download | ARCHIVE và giao thức STP ([ARCHIVE.md](services/ARCHIVE.md), [stp.c](../common/stp.c)) | `test_archive.py` |
| **HW6.1** TCP đa luồng, mã hóa Caesar | `Opcode \| Length \| Payload`, tệp tạm, thư mục chung | VAULT, động cơ `threads` ([VAULT.md](services/VAULT.md)); nhóm luồng băm mật khẩu ([workers.c](../src/server/workers.c)) | `test_vault.py` |
| **HW6.2** TCP với `fork()` | Đăng nhập / đăng xuất, mỗi khách một tiến trình | PORTAL ([portal.c](../src/services/portal.c)) | `test_portal.py` |
| **HW7.1** `poll()` | Như HW6.1 | Vòng lặp server game ([main.c](../src/server/main.c)); VAULT, động cơ `poll` | `test_vault.py`, `test_e2e.py` |
| **HW7.2** `select()` | Như HW5.1 | OBSERVER ([observer.c](../src/services/observer.c)) | `test_observer.py` |
| **HW8.1** Non-blocking, `writev()` / `readv()` | Tách chữ số và chữ cái, gửi hai xâu bằng một `writev()`, nhận bằng một `readv()` | Mọi socket của server game ([net.c](../src/server/net.c)); lệnh `DECODE`, và `FIRE` dùng nó để bắn nhanh ([decoder.c](../src/server/decoder.c)) | `test_combat.py`, `test_client.py` |
| **HW8.2** UDP, I/O điều khiển bằng tín hiệu | Phân giải tên miền hai chiều | BEACON ([beacon.c](../src/services/beacon.c)), kiêm tìm server trong LAN | `test_beacon.py` |

## 2. Vì sao mỗi việc hợp với một mô hình

| Mô hình | Dùng cho | Lý do |
|---|---|---|
| `poll()`, một luồng, non-blocking | Server game | Mọi người chơi chung một trạng thái (đội, trận, lượt). Một luồng sở hữu trạng thái thì không cần khóa và mọi lệnh có thứ tự rõ ràng |
| Nhóm luồng cố định | Băm mật khẩu | Việc tính toán nặng, độc lập, không được làm đứng vòng `poll()` |
| Mỗi khách một tiến trình (`fork`) | PORTAL | Khách chỉ đọc hồ sơ, không chia sẻ gì với nhau. Mỗi khách được chờ thoải mái, và một tiến trình hỏng không kéo theo ai |
| `select()` | OBSERVER | Một nguồn tin phát cho nhiều người xem, mỗi người chỉ cần rất ít việc |
| Mỗi kết nối một luồng, hoặc `poll()` | VAULT | Cùng giao thức và cùng hàm mã hóa, đổi động cơ bằng `--vault-engine`, để so sánh hai mô hình trên đúng một bài toán |
| `SIGIO` | BEACON | Câu hỏi "có server nào ở đây không" cần được trả lời ngay cả khi vòng lặp chính đang chờ DNS |
| UDP với giao thức tin cậy riêng | ARCHIVE | Đề yêu cầu UDP; tầng ứng dụng phải tự lo mất gói, trùng gói, sai thứ tự, hỏng dữ liệu |

## 3. Thử nhanh từng phần

Mở server trước, chờ nó in `Dang lang nghe tai cong: 5500`, rồi làm từng mục ở cửa sổ khác. Trên Windows thay `./server`, `./client` bằng `.\server.exe`, `.\client.exe`.

```bash
make -j4
./server 5500        # để chạy suốt; năm dịch vụ nằm ở cổng 5501 – 5505
```

Trên Linux, một lệnh cho thấy cả năm dịch vụ và bốn luồng băm mật khẩu của server:

```text
$ pstree -p $(pgrep -of 'server 5500')
server(74335)-+-ARCHIVE(74342)
              |-BEACON(74341)
              |-OBSERVER(74338)
              |-PORTAL(74337)
              |-VAULT(74340)
              |-{server}(74344)
              |-{server}(74345)
              |-{server}(74346)
              `-{server}(74347)
```

### 3.1. Đăng nhập nhiều cửa sổ, mỗi khách một tiến trình (HW5.1, HW6.2: PORTAL)

```bash
./client --service PORTAL 127.0.0.1 5501     # mở hai cửa sổ; ở mỗi cửa sổ: 1, pilot1, 123456
```

- Chọn `6` ở cửa sổ nào cũng thấy `Tai khoan pilot1 dang mo 2 cua so PORTAL.` Trên Linux, chạy lại `pstree`: PORTAL có thêm một tiến trình con cho mỗi cửa sổ.
- Gõ sai mật khẩu của `pilot2` bốn lần. Lần thứ năm nhận `429 Tai khoan dang bi khoa`, kể cả khi gõ đúng, và trong `data/accounts.txt` cột áp chót của `pilot2` là `0`. Sau 60 giây tài khoản tự mở.
- Tệp ba cột đúng như đề (`UserID Password Status`) cũng dùng được: tắt server, thêm dòng `teo 123 1` vào `data/accounts.txt`, mở lại rồi đăng nhập `teo`.

### 3.2. Một vòng `select()` cho mọi người xem (HW7.2: OBSERVER)

```bash
./client --service OBSERVER 127.0.0.1 5502   # đăng nhập, chọn 3 để xem mọi trận
```

Cho hai người khác đấu với nhau: từng phát bắn hiện ra ngay ở mọi cửa sổ đang xem.

### 3.3. Mã hóa tệp: đa luồng và `poll()` (HW6.1, HW7.1: VAULT)

```bash
echo "Tan cong luc nua dem" > plan.txt
./client --service VAULT 127.0.0.1 5503      # 1, khóa 3, plan.txt, Enter
cat plan.txt.enc                             # Wdq frqj oxf qxd ghp
./server --service VAULT 5603 --engine poll  # cùng dịch vụ, động cơ poll(); dùng client với cổng 5603
```

### 3.4. Non-blocking, `writev()` và `readv()` (HW8.1: bộ giải mã tín hiệu)

`./client 127.0.0.1 5500`, mục `37`, rồi thử đúng các ví dụ của đề: `1ab23c` → `123` và `abc`; `123` → `123`; `123abc#` → `Error`. Trong trận, mục `30` dùng chính phép tách này để bắn nhanh: `M2` hay `2m` là tên lửa vào tàu thứ hai.

### 3.5. Phân giải tên miền, I/O điều khiển bằng tín hiệu (HW8.2: BEACON)

```bash
./client --service BEACON 127.0.0.1 5504     # google.com, 8.8.8.8, aznsc.test.com, 259.12.34.12, dòng trống để thoát
./client --find                              # tìm server game trong mạng LAN
grep SigCgt /proc/$(pgrep -x BEACON)/status  # Linux: 0000000010000000, tức là chỉ đón SIGIO (tín hiệu số 29)
```

### 3.6. Truyền tệp tin cậy trên UDP (HW5.2: ARCHIVE)

Đấu xong một trận, vào menu game mục `39`: `1` để xem các báo cáo trận, `3` để tải về. Mục `5` và `6` kết hợp hai bài: kế hoạch tác chiến được VAULT mã hóa rồi ARCHIVE gửi cho đồng đội.

```bash
python3 tests/test_archive.py                # gồm cả truyền qua đường mạng làm mất, đảo, nhân đôi và hỏng gói
```

## 4. Khác với đề bài ở đâu

- **Phiên trong game chỉ có một cho mỗi tài khoản** (issue #16), vì hai cửa sổ cùng điều khiển một con tàu thì trận đấu không còn công bằng. Yêu cầu "một tài khoản trên nhiều cửa sổ" của HW5 / HW6 / HW7 vì vậy được đáp ứng ở PORTAL và OBSERVER, nơi việc đó có ích.
- **Khóa 60 giây thay vì khóa vĩnh viễn.** Nếu khóa hẳn, ai cũng có thể làm mất tài khoản của người khác chỉ bằng cách gõ sai bốn lần. Người quản lý server vẫn khóa hẳn được bằng cách đặt hai cột cuối là `0 0`.
- **Tệp tài khoản** là `data/accounts.txt` với 13 cột, vì mỗi tài khoản còn có tiền và phi thuyền; `UserID`, `Password`, `Status` của đề là cột 1, 2 và 12. Mật khẩu được băm thay vì lưu nguyên văn (issue #16).
