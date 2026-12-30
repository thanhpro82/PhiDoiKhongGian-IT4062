# OBSERVER – khán đài xem trực tiếp mọi trận đấu (TCP, một vòng `select()`)

OBSERVER là khán đài của trò chơi: ai có tài khoản cũng đăng nhập được vào cổng riêng này (cổng game + 2) để xem các trận đang diễn ra và theo dõi từng phát bắn, không cần ở trong đội nào. Dù có bao nhiêu khán giả, server game cũng chỉ phải gửi diễn biến cho một kết nối.

| Khán đài cần | OBSERVER làm thế nào | Nằm ở đâu |
|---|---|---|
| Đông người xem mà trận đấu không chậm đi | Một luồng, một vòng `select()` phát lại cho mọi khán giả | `src/services/observer.c` |
| Xem ở nhiều cửa sổ bằng một tài khoản; sai mật khẩu **quá** 3 lần thì khóa | Server game phán xét qua lệnh `AUTH`, OBSERVER chuyển lại nguyên câu trả lời | `src/services/observer.c`, `src/server/auth.c` |
| Khán giả mạng chậm không làm người khác chờ | Socket non-blocking, vòng đệm riêng, `readv()` / `writev()` | dùng lại `src/server/net.c` và `common/link.c` |

## 1. Giao thức

Mỗi lệnh một dòng, mỗi lệnh có đúng một dòng trả lời. Dòng bắt đầu bằng `210` là dòng đẩy, đến lúc nào cũng được khi đang xem.

| Lệnh | Trả lời |
|---|---|
| `LOGIN <tên> <mật khẩu>` | `200`; `400` thiếu tham số; `401` sai; `409` cửa sổ này đã đăng nhập; `429` tài khoản bị khóa; `503` không hỏi được server game |
| `LOGOUT`, `UNWATCH`, `QUIT` | `200 Da dang xuat.` (thôi xem luôn), `200 UNWATCH`, `221 Tam biet phi cong!` |
| `WHO` | `200 WHO <số tài khoản> \| <tên> <số cửa sổ> \| …` |
| `MATCHES` | `200 MATCHES <số trận> \| <id> <trạng thái> \| …` |
| `WATCH <id>` hoặc `WATCH ALL` | `200 WATCH <id hoặc ALL> <n>`, rồi n dòng `STATE`, rồi mọi sự kiện cho tới `RESULT`; lệnh `WATCH` sau thay cho lệnh trước; `404` nếu không có trận đó |

`<trạng thái>` giống hệt `BATTLE_STATUS UI` của server game: `<đội A> <n> (<phi công> <hp> <giáp>)×n <đội B> <n> (…)×n TURN <lượt> <phi công> <ms còn lại> MATCH <id> <ms mỗi lượt> SHIELDS <k> (<phi công> <điểm>)×k`.

Một phiên thật (`C` là client gửi, `S` là OBSERVER trả lời):

```
C: WHO              S: 200 WHO 2 | vic 1 | wes 2
C: MATCHES          S: 200 MATCHES 1 | 1 Red 1 ann 1000 500 Blue 1 bob 1000 500 TURN 1 ann 10343 MATCH 1 12000 SHIELDS 0
C: WATCH 1          S: 200 WATCH 1 1
                    S: 210 FEED 1 STATE Red 1 ann 1000 500 Blue 1 bob 1000 500 TURN 1 ann 10031 MATCH 1 12000 SHIELDS 0
(ann bắn)           S: 210 FEED 1 LOG 1 2125 HIT ann bob CANNON30 200 0 200 0 1000 300
                    S: 210 FEED 1 TURN 2 bob 12000
(bob phòng thủ)     S: 210 FEED 1 LOG 2 2297 DEFEND bob 400
                    S: 210 FEED 1 TURN 3 ann 12000
(ann bắn tên lửa)   S: 210 FEED 1 LOG 3 2454 HIT ann bob MISSILE 950 400 300 250 750 0
                    S: 210 FEED 1 TURN 4 bob 12000
(bob đầu hàng)      S: 210 FEED 1 RESULT 1 1798556715 2610 1v1 SURRENDER Red Red Blue A 4 A:ann:750:1000 B:bob:0:750
```

Phần sau `LOG` là một sự kiện của `BATTLE_LOG`, phần sau `RESULT` là một dòng lịch sử (xem `docs/PROTOCOL.md`). Người xem còn có thể nhận `210 GAME OFFLINE` / `210 GAME ONLINE` (OBSERVER mất rồi nối lại được với server game) và `210 FEED <id> GONE` (trận đã biến mất trong lúc đó).

## 2. Mô hình server: một luồng, một vòng `select()`, không hàm nào được phép chờ

```
server game ──(1 kết nối WATCH 1)──► bảng trận đấu ──► vòng đệm ra của từng khách ──► tối đa 100 khách
     ▲                                    vòng select()
     └──(mỗi lần đăng nhập 1 kết nối AUTH ngắn, tối đa 32 cùng lúc)◄── LOGIN của khách
```

Mỗi vòng: dựng lại ba tập fd, `select()`, đọc hết tin của server game, xử lý **một** lệnh cho mỗi khách có việc, nhận một khách mới, rồi gom mọi thứ cần gửi cho mỗi khách vào một lần `writev()`. Các quyết định đáng chú ý:

- **Đăng nhập không chặn ai.** So khớp mật khẩu mất 0,4 giây hoặc hơn, nên mỗi lần `LOGIN` là một máy trạng thái trên kết nối riêng: xếp hàng → `connect()` non-blocking → nhận lời chào `220` → gửi `AUTH` → nhận kết quả. Trong lúc đó lệnh gửi tiếp nằm yên trong vòng đệm vào và được trả lời sau, đúng thứ tự. Khách chỉ đóng chiều gửi (như `nc -N`) vẫn nhận được kết quả, nhưng khi hết chỗ thì nhường trước và câu hỏi dở bị hủy. Tối đa 32 lần cùng lúc vì server game chỉ có 128 chỗ, phải chừa cho người chơi.
- **Đóng kết nối AUTH bằng RST** (`SO_LINGER` 0). Đóng bình thường để lại một cổng `TIME_WAIT`; một khách gửi `LOGIN` dồn dập (đo được khoảng 900 lần mỗi giây) sẽ dùng hết 16384 cổng tạm của Windows trong chưa đầy nửa phút.
- **Trạng thái trước, sự kiện sau.** OBSERVER áp dụng từng dòng lên bảng trận đấu rồi mới chuyển nguyên văn cho người xem. Vì mọi việc chạy trên một luồng, `WATCH` chụp `STATE` ở giữa hai sự kiện: không thiếu, không lặp. Client dùng chung mã phân tích `common/live_match.c` nên hai bên không thể hiểu khác nhau.
- **Mất server game thì bảng vẫn còn**, nối lại mỗi giây. Server game gửi lại `STATE` của từng trận; trận nào không được nhắc tới, hoặc cùng số hiệu nhưng khác phi công (số hiệu trận dở dang được cấp lại sau khi khởi động lại), được báo `GONE`.
- **Khách không chịu đọc chỉ hại chính mình.** Mỗi khách có vòng đệm ra 64 KB. Quá nửa thì OBSERVER ngừng nhận lệnh của khách đó; đầy, hoặc 10 giây không gửi thêm được byte nào, thì ngắt.
- **Kết nối im lặng không chiếm chỗ.** Đủ 100 khách thì khách chưa đăng nhập vào lâu nhất phải nhường; chỉ khi cả 100 đều đã đăng nhập, người thứ 101 mới nhận `503`.
- **Một máy không giữ hết chỗ.** Mỗi địa chỉ IP được tối đa 32 khách, cũng bằng số lần đăng nhập cùng lúc: một máy mở thật nhiều cửa sổ không lấy được cả 100 chỗ và không bắt người khác phải xếp hàng lâu mới đăng nhập được.

Những điều riêng của `select()`:

- Linux lưu `fd_set` là mảng 1024 bit: `FD_SET()` với số hiệu từ 1024 trở lên ghi ra ngoài mảng, nên socket như vậy bị từ chối. Windows lưu danh sách socket, mặc định 64 phần tử, nên `FD_SETSIZE` được đặt thành 256 trước mọi `#include`.
- Khi `connect()` bị từ chối, Linux báo ở tập đọc còn Windows báo ở tập thứ ba, vì vậy các kết nối tới server game được đặt vào cả hai tập.
- `select()` thức dậy ít nhất mỗi giây một lần để kiểm tra các hạn giờ (chào 5 giây, đăng nhập 30 giây, khách không đọc 10 giây); bị tín hiệu ngắt (`EINTR`) thì làm lại vòng mới.
- So với `poll()` của server game: `select()` phải chép ba tập fd mỗi vòng và bị giới hạn bởi `FD_SETSIZE`; đổi lại nó có sẵn trên mọi hệ điều hành và đủ dùng cho 100 khách.

Khi một đội đã bỏ cuộc hẳn còn đội kia đang mất mạng, không còn ai để tính giờ lượt: server game gửi lại dòng `STATE` với hạn giữ chỗ, nên đồng hồ của người xem đếm tới đúng lúc trận được phân định.

## 3. Thử bằng tay

```
make && ./server 5500                              # Windows: server.exe; OBSERVER chạy kèm ở cổng 5502
./client --service OBSERVER 127.0.0.1 5502         # menu; khi xem, nhấn Enter để dừng
nc 127.0.0.1 5502                                  # hoặc tự gõ lệnh
./server --service OBSERVER 6000 --game-port 5500  # chạy riêng, thử tắt / bật lại server game
```

Màn hình xem trực tiếp của client in một câu cho mỗi sự kiện và vẽ lại hai đội đầu mỗi lượt:

```
[#1 00:00] ada ban bob bang MISSILE: sat thuong 950 (khien chan 400, giap chan 300, HP -250) -> con HP 750, giap 0
Tran #1: Red vs Blue (2v2) | Luot 4: ben, con 12 giay
  Red            ann          [####################] HP 1000 | giap 500
                 ada          [####################] HP 1000 | giap 500
  Blue           bob          [###############.....] HP  750 | giap 0
               > ben          [####################] HP 1000 | giap 500
```

## 4. Bộ kiểm thử (`python tests/run_all.py test_observer`) chứng minh điều gì

- Hai trận 1v1 và 2v2 cùng lúc, năm người xem: các dòng nhận được bằng đúng dòng của server game, bằng `BATTLE_LOG`; sau mỗi hành động `MATCHES` bằng `BATTLE_STATUS UI`; người vào muộn bắt đầu từ đúng trạng thái đó.
- 20 người đăng nhập cùng lúc (khoảng 2,5 giây) trong khi một người khác vẫn nhận sự kiện, chậm nhất vài ms khi máy rảnh; người không chịu đọc bị ngắt còn năm người khác nhận đủ, đúng lúc; người thứ 101; socket vượt `FD_SETSIZE` (Linux).
- Lệnh dính liền, từng byte một, quá dài, ký tự NUL, dữ liệu ngẫu nhiên; server game bị tắt đột ngột rồi bật lại; menu của client.
