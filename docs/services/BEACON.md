# BEACON: tìm server trong mạng LAN và phân giải tên miền

Người chơi vào phòng máy và muốn biết ngay server nào đang mở, kể cả khi BEACON đang bận chờ DNS cho người khác. Vì vậy dịch vụ này dùng UDP với vào/ra điều khiển bằng tín hiệu (SIGIO): kernel báo khi có gói tới, câu hỏi gấp được trả lời ngay.
Mã nguồn: `src/services/beacon.c` (dịch vụ), `src/client/beacon_menu.c` (client), `common/beacon.h` (giao thức).

## 1. Việc của BEACON trong game

- **Đèn hiệu:** người chơi không cần biết địa chỉ server. Client phát quảng bá `DISCOVER` ra mạng LAN, mỗi server đáp lại cổng game, số phi công và số trận đang đấu.
- **Danh bạ mạng:** gửi một tên miền hoặc một địa chỉ IP, nhận kết quả phân giải theo chiều ngược lại.

Cổng UDP mặc định là cổng game + 4 (5504). Trên Linux, BEACON là một tiến trình con của server game; trên Windows là một luồng.

## 2. Giao thức

Mỗi câu hỏi và mỗi câu trả lời là một datagram văn bản. Các ví dụ là kết quả chạy thật (⏎ là xuống dòng).

| Gửi | Nhận |
|---|---|
| `google.com` | `Official IP: 142.250.199.206` ⏎ `Alias IP:` |
| `8.8.8.8` | `Official name: dns.google` ⏎ `Alias name:` |
| `10.1.1.5` (máy có dòng `10.1.1.5 ship.test bridge.test engine.test` trong `/etc/hosts`) | `Official name: ship.test` ⏎ `Alias name:` ⏎ `bridge.test` ⏎ `engine.test` |
| `no-such.invalid` | `Not found information` |
| `259.12.34.12`, `1.2.3` | `IP Address is invalid` |
| `DISCOVER` | `SPACE-SQUADRON 5500 0 0` (cổng game, số phi công, số trận) |
| `DISCOVER`, khi BEACON chưa hỏi được game | `SPACE-SQUADRON 5500 - -` |
| `#7 localhost` | `#7 Official IP: 127.0.0.1` ⏎ `Alias IP:` |
| `hello world`, datagram rỗng | không trả lời |

- **Địa chỉ hay tên?** Chuỗi chỉ gồm chữ số và dấu chấm là địa chỉ, phải có đúng bốn nhóm thập phân từ 0 đến 255. Mọi chuỗi khác là tên miền.
- **`#<số>` ở đầu** là tùy chọn, được chép nguyên văn vào câu trả lời. Client của nhóm dùng nó để không nhận nhầm câu trả lời đến muộn của câu hỏi trước. Không có nó thì câu hỏi chỉ là cái tên hoặc địa chỉ, nên client lạ như `nc -u` dùng được ngay, có hay không có ký tự xuống dòng ở cuối.

## 3. Mô hình server

```text
  datagram                                 hai hàng đợi vòng, 256 ô mỗi hàng
     │                                    ┌─ g_finders: DISCOVER ─────┐
   SIGIO ─► on_sigio(): recvfrom() ───────┤                           ├─► vòng lặp chính:
            lặp lại tới khi EAGAIN        └─ g_names: tên, địa chỉ ───┘    trả lời mọi DISCOVER,
               │                                                           tra cứu một tên,
               └─ DISCOVER trong lúc vòng lặp chính tra cứu:               hết việc thì sigsuspend()
                  gửi ngay câu trả lời đã soạn sẵn
```

1. **Không tra cứu trong hàm xử lý tín hiệu.** `gethostbyname()` có thể mất nhiều giây, lại dùng `malloc` và khóa nội bộ: gọi ở đó có thể làm treo tiến trình. `on_sigio()` chỉ gọi hàm an toàn với tín hiệu (`recvfrom`, `sendto`, `clock_gettime`, hàm chuỗi) và trả lại `errno` như cũ.
2. **Đọc tới `EAGAIN`** (`receive_all()`). Tín hiệu thường không xếp hàng: nhiều datagram đến gần nhau có thể chỉ sinh một SIGIO.
3. **Không cần khóa.** SIGIO luôn bị chặn, trừ lúc ngủ và lúc tra cứu. Hàm xử lý tín hiệu chỉ ghi `head`, vòng lặp chính chỉ ghi `tail`, cả hai là `volatile sig_atomic_t`; câu hỏi đang tra cứu còn nằm trong hàng đợi nên không thể bị ghi đè.
4. **`sigsuspend()` chứ không phải `pause()`** (`wait_for_datagram()`). Nếu bỏ chặn rồi mới gọi `pause()`, SIGIO có thể đến đúng giữa hai lệnh và tiến trình ngủ quên dù có câu hỏi. `sigsuspend()` bỏ chặn và ngủ trong một bước.
5. **Thứ tự khởi động** (`start_receiving()`): `sigaction` → chặn SIGIO → `F_SETOWN` → `O_ASYNC | O_NONBLOCK` → đọc socket một lần. Bật `O_ASYNC` khi chưa có hàm xử lý thì SIGIO giết tiến trình; datagram đến trước khi bật thì không sinh tín hiệu nào.
6. **DNS chậm không làm chậm `DISCOVER`.** Đang tra cứu thì hàm xử lý tín hiệu tự trả lời bằng câu soạn sẵn. Lúc rảnh, vòng lặp chính hỏi game bằng lệnh `SERVICES` rồi mới trả lời, nên người đầu tiên cũng nhận số đúng. Game bị hỏi nhiều nhất mỗi giây một lần, và chỉ khi có người cần.
7. **Windows không có SIGIO.** Một luồng chờ trong `recvfrom()` làm thay hàm xử lý tín hiệu, mutex thay việc chặn tín hiệu, semaphore thay `sigsuspend()`; phần còn lại dùng chung mã. Lỗi `WSAECONNRESET` (một người hỏi trước đó đã đóng cổng) được bỏ qua.

## 4. Client

- **Menu** hỏi tới khi nhập dòng trống. UDP không báo mất gói, nên client chờ (bằng `poll()` có hạn giờ) lần lượt 1, 2, 3, 4 giây và gửi lại cùng câu hỏi; sau 4 lần thì báo lỗi rõ ràng. Vào / ra hướng tín hiệu nằm ở server, nơi câu hỏi đến bất cứ lúc nào; client luôn biết mình đang chờ đúng một câu trả lời. Nhờ `connect()` trên socket UDP, cổng dịch vụ đang đóng được báo ngay.
- **`beacon_find()`** gửi `DISCOVER` hai lần, cách nhau 0,5 giây, tới 127.0.0.1, 255.255.255.255 và địa chỉ quảng bá của từng card mạng (gói tới 255.255.255.255 thường chỉ đi ra một card). Có một server thì chọn luôn, có nhiều thì hỏi người chơi.

## 5. Giới hạn và an toàn

- Câu hỏi là một từ gồm `A-Z a-z 0-9 . - _`, tối đa 255 ký tự; mọi datagram khác bị bỏ qua. Câu trả lời nào cũng có dấu cách, nên không bao giờ là một câu hỏi: kẻ giả mạo địa chỉ nguồn không thể làm hai server trả lời nhau mãi.
- Câu trả lời dài tối đa 512 byte để ít khuếch đại khi địa chỉ nguồn bị giả mạo. Danh sách quá dài bị cắt và kết thúc bằng dòng `...`.
- Mỗi địa chỉ IP có tối đa 32 câu hỏi chờ cùng lúc, nên một máy hỏi dồn dập không bắt máy khác phải chờ lâu. Hết chỗ thì datagram bị bỏ, giống như mất gói. Câu hỏi chờ quá 10 giây bị quên vì client đã bỏ cuộc. Client gửi lại một câu hỏi có số trong lúc câu cũ còn chờ thì nó không bị tra cứu lần nữa.
- Tên được tra cứu lần lượt. Một lần tra cứu không ai trả lời mất khoảng 1 giây cho mỗi máy chủ DNS trên Linux (`RES_OPTIONS`), tới gần 5 giây trên Windows.
- Chỉ có IPv4. Tên phụ là những gì `gethostbyaddr()` cho biết: glibc 2.39 chỉ lấy bản ghi PTR đầu tiên, nên trên thực tế tên phụ đến từ `/etc/hosts`.
- `DISCOVER` không có xác thực: máy nào trong LAN cũng có thể tự nhận là server.

## 6. Chạy thử

```bash
./server 5500                                     # game và các dịch vụ; BEACON ở UDP 5504
printf 'localhost' | nc -u -w1 127.0.0.1 5504     # client lạ
./client --service BEACON 127.0.0.1 5504          # menu, dòng trống để thoát
./client --find                                   # tìm server trong LAN (--find 6004: BEACON ở cổng 6004)
./server --service BEACON 5504 --game-port 5500   # chỉ chạy BEACON
```

Muốn tìm thấy server từ máy khác, tường lửa của máy chủ phải mở UDP 5504 và TCP 5500. Trên Linux có thể thấy tận mắt cơ chế tín hiệu của tiến trình BEACON: `/proc/PID/status` có `SigCgt: 0000000010000000` (bit của SIGIO), `/proc/PID/fdinfo/<socket>` có `flags: 024002` (`O_ASYNC | O_NONBLOCK`), và `voluntary_ctxt_switches` đứng yên khi không ai hỏi.

## 7. Kiểm thử chứng minh điều gì

`python tests/test_beacon.py` không cần Internet. Trên Linux, nó tự dựng máy chủ DNS và mạng LAN giả lập trong namespace riêng.

- Câu trả lời đúng từng ký tự; câu hỏi hỏng và câu trả lời của chính dịch vụ đều bị bỏ qua.
- 200 câu hỏi cùng lúc đều nhận đúng câu trả lời của mình; 1000 câu nối tiếp không lỡ lần đánh thức nào; lúc rảnh tiến trình không thức dậy lần nào.
- `DISCOVER` thường được trả lời trong chưa đầy 1 ms khi vòng lặp chính đang chờ một DNS im lặng (bài kiểm thử cho phép 50 ms); lần tra cứu bị tín hiệu ngắt nhiều lần vẫn ra kết quả đúng.
- Số phi công và số trận đi theo một game thật, kể cả khi game treo, tắt rồi bật lại.
- Client qua một đường truyền làm mất và nhân bản gói tin; tìm server trong hai mạng, mỗi mạng một server thật.
- Các khẳng định chính đã được thử ngược: làm hỏng mã theo 19 cách (ví dụ chỉ đọc một datagram mỗi SIGIO, hoặc dùng `pause()` thay `sigsuspend()`), cách nào cũng bị bài kiểm thử phát hiện.
