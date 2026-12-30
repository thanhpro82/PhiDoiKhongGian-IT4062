# TRẬN ĐẤU KHÔNG ĐƯỢC ĐỨNG LẠI: CÁC BÀI TOÁN MẠNG CỦA TRÒ CHƠI

Mỗi lượt chơi chỉ có 12 giây, và mọi người chơi chung một server. Nếu server dừng lại chờ một người thì cả phòng cùng đứng hình. Mọi lựa chọn về mạng trong dự án đi ra từ một nguyên tắc:

> **Vòng lặp của trận đấu không bao giờ chờ ai. Việc nào phải chờ hoặc phải tính lâu thì đưa ra ngoài.**

Đưa ra ngoài thành luồng, thành tiến trình hay thành một vòng lặp khác thì tùy tính chất của việc đó. Tài liệu này đi qua từng tình huống, giải thích vì sao chọn cách ấy, và chỉ cách **tự thử trong một phút**.

## 1. Điều gì có thể làm trận đấu đứng lại

| Tình huống trong game | Nếu làm theo cách đơn giản nhất | Cách giải | Mã nguồn | Kiểm thử |
|---|---|---|---|---|
| Mạng của một người chậm, lệnh tới từng mẩu hoặc dính liền nhau | Server chờ người đó, cả phòng chờ theo | Một vòng `poll()`, socket non-blocking. Mỗi người có vòng đệm riêng, đọc bằng `readv()`, gửi bằng `writev()`; đủ một dòng mới chạy lệnh | [main.c](../src/server/main.c), [net.c](../src/server/net.c) | `test_e2e.py`, `test_combat.py` |
| Có người đăng nhập, mà băm một mật khẩu mất 0,3 – 0,4 giây | Game đứng hình đúng ngần ấy thời gian | Bốn luồng phụ lo việc băm, xong thì đánh thức vòng lặp. Sai quá 3 lần liên tiếp thì khóa 60 giây | [workers.c](../src/server/workers.c), [auth.c](../src/server/auth.c) | `test_sessions.py` |
| Rút cáp giữa trận | TCP không báo gì, trận treo hàng phút | Im lặng 10 giây là mất mạng; server giữ chỗ 30 giây, người chơi trở lại bằng vé phiên | [main.c](../src/server/main.c), [auth.c](../src/server/auth.c) | `test_recovery.py`, `test_lan.py` |
| Lượt chỉ có 12 giây, gõ `ATTACK bob MISSILE` thì lâu | Hết giờ khi còn đang gõ | Bắn nhanh: gõ `M2`, server tách chữ (vũ khí) khỏi số (tàu thứ mấy) | [decoder.c](../src/server/decoder.c) | `test_combat.py`, `test_client.py` |
| Đang đấu vẫn muốn mở hồ sơ, bảng xếp hạng ở cửa sổ khác | Mỗi cửa sổ lại là một người mà server game phải chờ | **PORTAL**: mỗi cửa sổ một tiến trình `fork()`, muốn chờ bao lâu cũng được | [portal.c](../src/services/portal.c) | `test_portal.py` |
| Mã hóa kế hoạch tác chiến trước khi trao cho đồng đội, tệp tới 16 MB | Vài trăm mili giây tính toán và ghi đĩa nằm giữa hai lượt bắn | **VAULT**: mỗi khách một luồng, hoặc một vòng `poll()` chia việc thành đoạn nhỏ | [vault_threads.c](../src/services/vault_threads.c), [vault_poll.c](../src/services/vault_poll.c) | `test_vault.py` |
| 100 khán giả cùng xem một trận | Mỗi phát bắn phải gửi thêm 100 lần | **OBSERVER**: server game chỉ gửi cho một kết nối, khán đài phát lại cho mọi người bằng một vòng `select()` | [observer.c](../src/services/observer.c) | `test_observer.py` |
| Vào phòng máy mà không biết địa chỉ server; tra một tên miền có khi chờ cả giây | Người tìm server phải chờ người đang tra tên | **BEACON**: hỏi bằng gói UDP quảng bá; tín hiệu `SIGIO` chen ngang để trả lời ngay | [beacon.c](../src/services/beacon.c) | `test_beacon.py` |
| Tải báo cáo trận, gửi tệp tới 5 MB, trên mạng làm mất gói | Tệp lớn chen vào đường đi của lệnh bắn | **ARCHIVE**: đường UDP riêng với giao thức STP tự thiết kế, chỉ gửi lại đúng gói bị mất | [stp.c](../common/stp.c), [archive.c](../src/services/archive.c) | `test_archive.py` |

Số đo cho thấy nguyên tắc này giữ được: khi 30 người cùng đăng ký một lúc, người khác vẫn được trả lời trong chưa đầy 5 ms ([báo cáo, mục 8.3](BAO_CAO.md#83-số-đo)).

## 2. Vì sao mỗi việc một cách phục vụ

| Việc | Tính chất | Vì vậy chọn |
|---|---|---|
| Trận đấu | Mọi người dùng chung đội, trận, lượt | Một luồng, một vòng `poll()`: chỉ một chủ sở hữu nên không cần khóa, và mọi lệnh có thứ tự rõ ràng |
| Băm mật khẩu | Tính toán nặng, không đụng tới trạng thái game | Nhóm luồng cố định: nhận bản sao, trả kết quả |
| Cửa sổ hồ sơ (PORTAL) | Khách chỉ đọc, gần như không chung gì với nhau, hay phải chờ | Mỗi khách một tiến trình: chờ thoải mái, một tiến trình hỏng không kéo theo ai |
| Khán đài (OBSERVER) | Một nguồn tin, nhiều người nhận, mỗi người rất ít việc | Một vòng `select()` là đủ |
| Mã hóa tệp (VAULT) | Vừa chờ mạng vừa tính toán, khách không chung dữ liệu | Mỗi khách một luồng; có thêm động cơ `poll()` (`--vault-engine`) để so sánh hai mô hình trên đúng một công việc |
| Tìm server, tra tên (BEACON) | Câu hỏi đến bất cứ lúc nào, kể cả lúc đang chờ DNS | I/O điều khiển bằng tín hiệu: kernel báo khi có gói, hàm xử lý trả lời ngay |
| Truyền tệp (ARCHIVE) | Dữ liệu lớn, không được chen vào đường của lệnh | UDP, một socket cho mọi khách; phần tin cậy (đánh số, xác nhận, gửi lại, CRC32) tự làm ở tầng ứng dụng |

## 3. Tự thử từng phần

Mở server trước, chờ nó in `Dang lang nghe tai cong: 5500`, rồi làm từng mục ở cửa sổ khác. Trên Windows thay `./server`, `./client` bằng `.\server.exe`, `.\client.exe`.

```bash
make -j4
./server 5500        # để chạy suốt; năm dịch vụ nằm ở cổng 5501 – 5505
```

Trên Linux, một lệnh cho thấy những gì đã được đưa ra ngoài vòng lặp chính: năm dịch vụ và bốn luồng băm mật khẩu.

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

### 3.1. Hồ sơ ở nhiều cửa sổ, mỗi cửa sổ một tiến trình (PORTAL)

```bash
./client --service PORTAL 127.0.0.1 5501     # mở hai cửa sổ; ở mỗi cửa sổ: 1, pilot1, 123456
```

- Chọn `6` ở cửa sổ nào cũng thấy `Tai khoan pilot1 dang mo 2 cua so PORTAL.` Trên Linux, chạy lại `pstree`: PORTAL có thêm một tiến trình con cho mỗi cửa sổ.
- Gõ sai mật khẩu của `pilot2` bốn lần. Lần thứ năm nhận `429 Tai khoan dang bi khoa`, kể cả khi gõ đúng, và trong `data/accounts.txt` cột áp chót của `pilot2` là `0`. Sau 60 giây tài khoản tự mở.
- Tệp tài khoản viết tay chỉ có ba cột `UserID Password Status` cũng dùng được: tắt server, thêm dòng `teo 123 1` vào `data/accounts.txt`, mở lại rồi đăng nhập `teo`.

### 3.2. Khán đài: một vòng `select()` cho mọi người xem (OBSERVER)

```bash
./client --service OBSERVER 127.0.0.1 5502   # đăng nhập, chọn 3 để xem mọi trận
```

Cho hai người khác đấu với nhau: từng phát bắn hiện ra ngay ở mọi cửa sổ đang xem.

### 3.3. Mã hóa kế hoạch: đa luồng hoặc `poll()` (VAULT)

```bash
echo "Tan cong luc nua dem" > plan.txt
./client --service VAULT 127.0.0.1 5503      # 1, khóa 3, plan.txt, Enter
cat plan.txt.enc                             # Wdq frqj oxf qxd ghp
./server --service VAULT 5603 --engine poll  # cùng dịch vụ, động cơ poll(); dùng client với cổng 5603
```

### 3.4. Bắn nhanh và giải mã tín hiệu: non-blocking, `writev()`, `readv()`

Trong trận, mục `30` của client nhận một mã ngắn: `M2` hay `2m` là tên lửa vào tàu thứ hai. Server tách phần chữ và phần số của mã rồi mới bắn.

Mục `37` cho thử riêng phép tách đó: `1ab23c` → `123` và `abc`; `123` → `123`; `123abc#` → `Error`. Hai phần kết quả được gửi đi bằng một lần `writev()`.

### 3.5. Tìm server và tra tên miền: I/O điều khiển bằng tín hiệu (BEACON)

```bash
./client --find                              # tìm server game trong mạng LAN
./client --service BEACON 127.0.0.1 5504     # google.com, 8.8.8.8, aznsc.test.com, 259.12.34.12, dòng trống để thoát
grep SigCgt /proc/$(pgrep -x BEACON)/status  # Linux: 0000000010000000, tức là chỉ đón SIGIO (tín hiệu số 29)
```

### 3.6. Báo cáo trận và tệp của đồng đội: truyền tin cậy trên UDP (ARCHIVE)

Đấu xong một trận, vào menu game mục `39`: `1` để xem các báo cáo trận, `3` để tải về. Mục `5` và `6` nối hai dịch vụ lại với nhau: kế hoạch tác chiến được VAULT mã hóa rồi ARCHIVE trao cho đồng đội.

```bash
python3 tests/test_archive.py                # gồm cả truyền qua đường mạng làm mất, đảo, nhân đôi và hỏng gói
```

## 4. Những lựa chọn đáng bàn

- **Trong game, mỗi tài khoản chỉ có một phiên** (issue #16), vì hai cửa sổ cùng điều khiển một con tàu thì trận đấu không còn công bằng. Muốn mở nhiều cửa sổ thì dùng PORTAL và OBSERVER, nơi việc đó có ích.
- **Khóa tài khoản 60 giây chứ không khóa hẳn.** Nếu khóa hẳn, ai cũng có thể làm mất tài khoản của người khác chỉ bằng cách gõ sai bốn lần. Người quản lý server vẫn khóa hẳn được bằng cách đặt hai cột cuối là `0 0`.
- **Mật khẩu được băm, không lưu nguyên văn** (issue #16). Băm chậm là cố ý, để việc dò mật khẩu trở nên tốn kém; cái giá phải trả là cần luồng phụ.
- **Truyền tệp trên UDP thay vì TCP.** TCP cũng làm được và đơn giản hơn. Tự làm phần tin cậy thì thấy rõ và điều chỉnh được từng bước (đánh số, xác nhận, gửi lại, giảm tốc khi nghẽn), một socket phục vụ mọi khách, và server không giữ gì cho khách chưa chứng minh được địa chỉ của mình.
- **VAULT dùng mã Caesar** vì phần đáng nói là nhận tệp, xử lý rồi trả lại cho nhiều khách cùng lúc. Caesar chỉ có 26 khóa: nó giữ kế hoạch khỏi con mắt tình cờ, không chống được người cố ý giải.
