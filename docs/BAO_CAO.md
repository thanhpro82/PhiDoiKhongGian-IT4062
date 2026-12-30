# BÁO CÁO ĐỒ ÁN – ĐỀ TÀI 18: TRÒ CHƠI "PHI ĐỘI KHÔNG GIAN"

**Học phần:** IT4062 – Lập trình mạng  
**Nhóm thực hiện:**

| Thành viên | MSSV | Phụ trách chính | Issue |
|---|---|---|---|
| Nguyễn Tuấn Thành (TV1) | 20235833 | Hạ tầng mạng, xác thực, đội chơi, khôi phục phiên | #5, #6, #15, #16, #17 |
| Đặng Xuân Khải (TV2) | 20235749 | Kinh tế, câu hỏi, giao diện web | #7, #8, #12, #13, #14 |
| Nguyễn Đức Nam Khánh (TV3) | 20235755 | Trận đấu, thống kê, lịch sử, client, tích hợp | #4 (chủ trì), #9, #10, #18, #19, #20 |

**Mã nguồn:** C (gnu11), chạy trên Linux (gcc) và Windows (MinGW-w64). Thư viện ngoài duy nhất là OpenSSL trên Linux để băm mật khẩu; Windows dùng CNG có sẵn. Giao diện web là JavaScript thuần, cần Node.js nhưng không cần gói npm nào.

---

## Mục lục

1. [Giới thiệu đề tài](#1-giới-thiệu-đề-tài)
2. [Phân công & tiến độ](#2-phân-công--tiến-độ)
3. [Kiến trúc hệ thống](#3-kiến-trúc-hệ-thống)
4. [Giao thức tầng ứng dụng](#4-giao-thức-tầng-ứng-dụng)
5. [Luật chơi và lý do thiết kế](#5-luật-chơi-và-lý-do-thiết-kế)
6. [Chi tiết cài đặt từng module](#6-chi-tiết-cài-đặt-từng-module)
7. [Độ bền vững & xử lý tình huống bất thường](#7-độ-bền-vững--xử-lý-tình-huống-bất-thường)
8. [Kiểm thử](#8-kiểm-thử)
9. [Biên dịch, chạy & demo](#9-biên-dịch-chạy--demo)
10. [Hạn chế & hướng phát triển](#10-hạn-chế--hướng-phát-triển)

---

## 1. Giới thiệu đề tài

"Phi đội không gian" là trò chơi chiến thuật nhiều người chơi theo mô hình **client – server**:

- Mỗi tài khoản sở hữu **một phi thuyền** (HP, giáp, pháo, đạn, tên lửa) và một ví **coin**.
- Người chơi lập **đội tối đa 3 người**; đội trưởng mời, duyệt, loại thành viên.
- Coin kiếm được bằng cách mở **rương kho báu** và làm đúng phép cộng, trừ bên trong; dùng để **mua trang bị** và **sửa tàu**.
- Đội trưởng **thách đấu** đội khác. Hai đội bằng quân số đấu **theo lượt**: bắn, phòng thủ hoặc bỏ qua. Đội mất hết tàu trước thì thua.
- Kết quả đi vào **lịch sử, thống kê và bảng xếp hạng**; hai đội có thể **đấu lại** ngay.

Mục tiêu kỹ thuật:

1. Thiết kế **giao thức tầng ứng dụng** rõ ràng, có mã trạng thái và thông báo đẩy.
2. **Trận đấu không được đứng lại vì bất cứ ai**: người chơi mạng chậm, người đang đăng nhập, người rút cáp, khán giả, người tải tệp. Vòng lặp chính không bao giờ chờ ai; việc nào phải chờ hoặc phải tính lâu thì đưa ra luồng, tiến trình hoặc dịch vụ riêng, chọn theo tính chất của từng việc. Từng tình huống và lý do lựa chọn: [NETWORKING.md](NETWORKING.md).
3. **Server giữ quyền quyết định**: lượt, đồng hồ, sát thương, tiền đều tính ở server; client chỉ hiển thị.
4. Chịu được **mạng thật**: dữ liệu phân mảnh, client chậm, rút cáp, đổi địa chỉ IP, mất điện giữa lúc ghi file.

---

## 2. Phân công & tiến độ

| Issue | Nội dung | Phụ trách | Trạng thái |
|---|---|---|---|
| #4 | Tích hợp, client, kiểm thử end-to-end, demo | Cả nhóm (Khánh chủ trì) | ✅ |
| #5, #6 | Vòng đời đội chơi, tuyển quân, quyền đội trưởng | Thành | ✅ |
| #7, #8 | Rương & câu hỏi, cửa hàng & sửa tàu | Khải | ✅ |
| #9, #10 | Thách đấu, vũ khí – giáp – HP, thắng thua | Khánh | ✅ |
| #12, #13, #14 | Giao diện trận đấu; kinh tế & câu hỏi; responsive & trợ năng | Khải | ✅ |
| #15 | Tự kết nối lại và khôi phục phiên | Thành | ✅, riêng mục "thử trên nhiều máy thật" xem mục 8.4 |
| #16, #17 | Băm mật khẩu & giới hạn đăng nhập; phòng chờ & sẵn sàng | Thành | ✅ |
| #18, #19, #20 | Cân bằng & phòng thủ; thống kê & xếp hạng; lịch sử & đấu lại | Khánh | ✅ |

Chi tiết từng việc: [TASK_SPLIT.md](TASK_SPLIT.md).

**Quy mô mã nguồn** (đếm cả dòng trống và chú thích): khoảng 12.600 dòng C, gồm server game 5.200, năm dịch vụ 2.800, phần dùng chung 1.800 và client 2.800; 2.200 dòng JavaScript, HTML, CSS cho giao diện và cổng web; 10.300 dòng kiểm thử.

---

## 3. Kiến trúc hệ thống

### 3.1. Tổng quan

```mermaid
flowchart LR
    subgraph Clients
        CLI["Client dòng lệnh<br/>src/client"]
        WEB["Trình duyệt"]
        GW["play.mjs<br/>cổng nối web"]
        NC["nc hoặc client khác"]
    end
    subgraph Host["Máy chủ: ./server 5500"]
        GAME["SERVER GAME · TCP 5500<br/>poll(), non-blocking<br/>4 luồng băm mật khẩu"]
        PORTAL["PORTAL · TCP 5501<br/>fork() mỗi khách"]
        OBS["OBSERVER · TCP 5502<br/>select()"]
        VAULT["VAULT · TCP 5503<br/>đa luồng hoặc poll()"]
        BEACON["BEACON · UDP 5504<br/>SIGIO"]
        ARCHIVE["ARCHIVE · UDP 5505<br/>truyền tệp tin cậy"]
        DATA[("data/<br/>accounts, history,<br/>battles, shared")]
    end
    CLI <--> GAME
    WEB <-- "HTTP, SSE" --> GW <-- TCP --> GAME
    CLI & NC <--> PORTAL & OBS & VAULT & BEACON & ARCHIVE
    PORTAL & OBS & BEACON & ARCHIVE -- "TCP qua 127.0.0.1" --> GAME
    GAME <--> DATA
    ARCHIVE -- "chỉ battles/, shared/" --> DATA
```

- **Server game** là tiến trình duy nhất đọc, ghi tài khoản và lịch sử, và là nơi duy nhất phán quyết mật khẩu. Nhờ vậy không cần khóa tệp hay bộ nhớ dùng chung giữa các tiến trình.
- **Năm dịch vụ** lo những việc phải chờ hoặc phải tính lâu; mỗi cái là một tiến trình con (trên Windows là một luồng). Khi cần dữ liệu, chúng hỏi server game qua TCP như một client bình thường. Một dịch vụ hỏng không làm hỏng trận đấu, nhưng chỉ chạy lại khi khởi động lại server; server tắt thì các dịch vụ tắt theo, kể cả khi bị `kill -9`.
- **Không cấp phát động trong server game**: mọi bảng là mảng tĩnh có giới hạn trong [common/protocol.h](../common/protocol.h), nên không thể rò rỉ bộ nhớ khi chạy lâu.

### 3.2. Vòng lặp sự kiện của server game

```mermaid
flowchart TD
    T["Tính thời gian chờ: tới hạn lượt chơi,<br/>hạn giữ chỗ gần nhất, tối đa 1 giây"] --> P["poll(): socket nghe, socket đánh thức<br/>của các luồng băm, mọi client"]
    P --> B["Việc tới hạn: hết lượt, hết hạn giữ chỗ,<br/>hết hạn lời mời"]
    B --> W["Nhận kết quả băm mật khẩu"]
    W --> R["Mỗi client có sự kiện: writev() phần còn nợ,<br/>readv() vào vòng đệm, tách dòng, thực hiện lệnh"]
    R --> A["accept() tới khi hết"]
    A --> F["writev() một lần cho mỗi client"]
    F --> D["Ngắt các phiên đã đánh dấu closing"]
    D --> T
```

- Vòng lặp **không bao giờ chờ một client nào**: socket non-blocking, dữ liệu chưa gửi hết nằm trong vòng đệm 64 KB của riêng client đó.
- `poll()` ngủ đúng tới mốc thời gian gần nhất nên lượt chơi kết thúc đúng hạn mà server không quay vòng vô ích.
- Khi lỗi, phiên chỉ bị **đánh dấu** `closing`; việc ngắt thật được làm ở cuối vòng, vì ngắt một người có thể gửi thông báo và làm phiên khác bị đánh dấu theo.

### 3.3. Luồng băm mật khẩu

PBKDF2 với 600.000 vòng mất khoảng 0,3 – 0,4 giây mỗi lần. Nếu tính ngay trong vòng `poll()`, mỗi lần có người đăng nhập là cả game đứng hình. Vì vậy vòng lặp chính chỉ xếp việc vào hàng đợi (mutex + semaphore), bốn luồng phụ tính, rồi đánh thức `poll()` bằng một byte gửi qua một cặp socket. Luồng phụ nhận bản sao dữ liệu và không chạm vào trạng thái game, nên trạng thái game vẫn chỉ có một luồng sở hữu.

### 3.4. Mô hình dữ liệu

| Cấu trúc ([models.h](../common/models.h)) | Nội dung chính | Lưu bền |
|---|---|---|
| `User`, `Ship` | mật khẩu đã băm, coin, trang bị, trạng thái khóa, vé phiên | trừ vé phiên và đội |
| `Team` | đội trưởng, tối đa 3 thành viên, lời mời, sẵn sàng, đối thủ gần nhất | không |
| `Match` | hai đội, lượt hiện tại và hạn chót, khiên, sát thương từng người, vòng 512 sự kiện | kết quả và báo cáo |
| `MatchRecord` ([records.h](../src/server/records.h)) | một trận đã kết thúc | `history.txt` |
| `ClientSession` | socket, vòng đệm vào / ra, lần cuối nghe thấy, cờ `closing`, `eof`, `busy` | không |

Giới hạn: 128 kết nối, 256 tài khoản, 64 đội, 32 trận đồng thời, 128 câu hỏi.

---

## 4. Giao thức tầng ứng dụng

Đặc tả đầy đủ: [PROTOCOL.md](PROTOCOL.md). Tóm tắt: mỗi lệnh một dòng, mỗi lệnh đúng một dòng phản hồi có mã ba chữ số, thông báo đẩy có mã `210` và có thể chen vào bất cứ lúc nào.

| Nhóm | Lệnh |
|---|---|
| Tài khoản, phiên | `REGISTER`, `LOGIN`, `LOGOUT`, `STATUS`, `SESSION`, `RESUME`, `PING`, `QUIT` |
| Đội | `TEAM_CREATE`, `TEAM_LIST`, `TEAM_INFO`, `TEAM_INVITE`, `TEAM_ACCEPT_INVITE`, `TEAM_REQUEST`, `TEAM_APPROVE`, `TEAM_KICK`, `TEAM_LEAVE`, `TEAM_READY` |
| Rương, cửa hàng | `CHEST_OPEN`, `CHEST_ANSWER`, `SHOP_LIST`, `SHOP_BUY`, `SHIP_REPAIR` |
| Trận đấu | `CHALLENGE_SEND`, `CHALLENGE_ACCEPT`, `CHALLENGE_DECLINE`, `REMATCH`, `ATTACK`, `FIRE`, `DEFEND`, `BATTLE_PASS`, `BATTLE_SURRENDER`, `BATTLE_STATUS`, `BATTLE_LOG` |
| Thống kê, xem | `STATS`, `LEADERBOARD`, `HISTORY`, `WATCH` |
| Dịch vụ | `SERVICES`, `TICKET`, `AUTH`, `TICKET_CHECK`, `DECODE` |

### 4.1. Một lượt chơi

```mermaid
sequenceDiagram
    autonumber
    participant A as ann (đội Red)
    participant S as Server
    participant B as bob (đội Blue)

    S--)A: 210 BATTLE_TURN 1 Red ann 12000
    S--)B: 210 BATTLE_TURN 1 Red ann 12000
    A->>S: ATTACK bob LASER 1
    Note over S: đúng người, đúng lượt, còn đạn?<br/>khiên → giáp → HP, lưu xuống đĩa
    S-->>A: 200 ATTACK | Ban ban 'bob' bang LASER ...
    S--)B: 210 BATTLE_HIT | Tran #1: 'ann' ban 'bob' ...
    S--)A: 210 BATTLE_TURN 2 Blue bob 12000
    S--)B: 210 BATTLE_TURN 2 Blue bob 12000
    A->>S: ATTACK bob LASER 1
    S-->>A: 409 Chua toi luot cua ban.
```

### 4.2. Vòng đời trận đấu

```mermaid
stateDiagram-v2
    [*] --> Ranh: TEAM_CREATE
    Ranh --> ChoDuyet: CHALLENGE_SEND hoặc REMATCH
    ChoDuyet --> Ranh: từ chối, hết hạn 60 giây, đội giải tán
    ChoDuyet --> TrongTran: CHALLENGE_ACCEPT (bằng quân số, mọi người trực tuyến, sẵn sàng, còn HP)
    TrongTran --> Ranh: VICTORY, hạ toàn bộ tàu
    TrongTran --> Ranh: SURRENDER, đội trưởng đầu hàng
    TrongTran --> Ranh: FORFEIT, cả đội vắng quá 30 giây
    TrongTran --> Ranh: CANCELLED, cả hai đội cùng vắng
```

Trong trận, đội bị khóa: không đổi thành viên, không sửa tàu, không lắp giáp, không nhận lời thách đấu khác.

---

## 5. Luật chơi và lý do thiết kế

Các con số (giá, sát thương, thưởng) và cách chọn chúng bằng mô phỏng: [BALANCE.md](BALANCE.md).

| # | Luật | Lý do |
|---|---|---|
| L1 | **Khiên → giáp → HP**, giáp tiêu hao 1:1. Giáp về 0 thì ô giáp được giải phóng để mua lại | Giáp là "HP mua bằng coin", có giá trị rõ ràng và dùng được trong trận kế tiếp |
| L2 | Tàu HP = 0 không hành động, không bị nhắm bắn | Trạng thái thắng thua rõ ràng, không bắn phí |
| L3 | Trong trận không sửa tàu, không lắp giáp; vẫn mua được đạn và vũ khí | Hồi máu giữa trận thì trận không bao giờ kết thúc; tiếp tế đạn thì tránh được bế tắc |
| L4 | **Mỗi lượt một hành động, 12 giây, server giữ đồng hồ.** Lệnh kèm số lượt | Không ai được lợi vì bấm nhanh hay mạng nhanh; lệnh tới trễ không bị tính nhầm sang lượt sau |
| L5 | **Đội đi trước do server chọn ngẫu nhiên**, đấu lại thì đổi bên (trừ khi trận vừa rồi chưa có phát bắn nào trúng) | Mô phỏng cho thấy đi trước thắng 60 – 73 % khi hai bên mua đồ ngẫu nhiên; mọi cách "đền bù" thử qua đều làm lệch ở chế độ khác |
| L6 | **`DEFEND`**: khiên 400 điểm tới lượt kế tiếp của mình, không hai lượt liên tiếp | Có thêm lựa chọn chiến thuật mà không cho phép câu giờ vô hạn |
| L7 | Một câu hỏi mở tại một thời điểm; mỗi loại rương hỏi hết câu rồi mới lặp | Biết đáp án của vài câu không đủ: phải trả lời được cả 14 câu của mức đó |
| L8 | **Thưởng theo sát thương**: mỗi người thắng được (giáp + HP cả đội đã lấy đi ÷ số người) coin, tối đa 1000 | Khép kín vòng kinh tế: rương → trang bị → trận đấu → thưởng. Hạ hết một đội đầy HP luôn được đủ 1000 |
| L9 | Đối phương **đầu hàng hoặc bỏ cuộc cũng trả theo cách đó** | Không thưởng gì thì đối thủ có thể "bùng" tiền thưởng bằng cách đầu hàng trước phát bắn cuối; thưởng cố định thì hai tài khoản tự đầu hàng nhau, hoặc bắn con tàu chỉ còn 1 HP, để in tiền. Theo sát thương thì tiền sửa tàu của bên thua không bao giờ ít hơn tiền thưởng |
| L10 | Phi công mất mạng được **giữ chỗ 30 giây**, lượt của họ vẫn chạy đủ 12 giây; đồng đội **không đi thay** | Rớt mạng vài giây không biến thành loạt đạn miễn phí cho đối phương, và đối phương cũng không bị treo. Nếu được đi thay, phi công yếu chỉ cần cố tình rớt mạng để người mạnh nhất bắn mọi lượt của đội |
| L11 | **Cả đội** vắng quá 30 giây thì bị xử thua; cả hai đội vắng thì hủy trận. Chỉ một người vắng thì trận đi tiếp, người đó đăng nhập lại là vào được trận | Không để trận treo mãi, cũng không phạt cả đội vì một người rớt mạng |
| L12 | Đội trưởng rời đội, hoặc mất mạng quá 30 giây, thì quyền chuyển cho người đang trực tuyến | Đội không bị tê liệt; rớt mạng vài giây không mất quyền |
| L13 | Bắt đầu trận cần mọi người trực tuyến, **đã sẵn sàng**, còn HP, và hai đội bằng quân số; `REMATCH` đi qua đúng các kiểm tra này | Không ai bị kéo vào trận ngoài ý muốn; đấu lại không phải đường tắt |
| L14 | Trận chưa có phát bắn nào trúng, hoặc bị hủy, không tính vào thống kê | Chống tạo thành tích ảo bằng cách thách đấu rồi đầu hàng liên tục |

**Ví dụ tính sát thương.** Tàu có HP 1000, giáp 500, vừa bật khiên 400:

| Phát | Vũ khí | Sát thương | Khiên đỡ | Giáp mất | HP mất | Còn lại |
|---|---|---|---|---|---|---|
| 1 | Tên lửa | 950 | 400 | 500 | 50 | HP 950, giáp 0 |
| 2 | Laser | 400 | 0 | 0 | 400 | HP 550 |
| 3 | Tên lửa | 950 | 0 | 0 | 550 | HP 0, bị hạ |

---

## 6. Chi tiết cài đặt từng module

### 6.1. Mạng: `net.c`, `main.c`

- **Vòng đệm nhận 4 KB** được `readv()` làm đầy cả hai đoạn trong một lần gọi. Dòng được tách bằng `memchr`, nên lệnh bị chia nhỏ hay dính nhau đều xử lý đúng. Dòng quá dài hoặc có byte `NUL` bị bỏ trọn và nhận `400`, phần đuôi không bao giờ bị hiểu nhầm thành lệnh mới.
- **Vòng đệm gửi 64 KB**: mọi thông báo sinh ra trong một vòng lặp được gộp lại và gửi bằng một lần `writev()`. Client không đọc 10 giây hoặc làm đầy vòng đệm thì bị ngắt.
- **Đọc theo nhịp phản hồi**: khi vòng đệm gửi của một client gần đầy, server tạm ngừng thực hiện lệnh của client đó, nên không ai dùng một loạt lệnh để chiếm bộ nhớ.
- **Phát hiện đường truyền chết**: `PING` của client, `TCP_USER_TIMEOUT` cho dữ liệu đã gửi mà không được xác nhận, và keepalive khi hai bên im lặng.
- **Bảng kết nối đầy** (128) thì ngắt kết nối chưa đăng nhập lâu nhất, để kết nối bỏ không của người lạ không chặn phi công vừa rớt mạng quay lại.
- **Tắt có trật tự**: Ctrl+C hoặc `SIGTERM` đóng socket, dừng các dịch vụ, ghi nốt lịch sử.

### 6.2. Tài khoản và phiên: `auth.c`, `credentials.c`, `workers.c`

- Mật khẩu: PBKDF2-HMAC-SHA256, 600.000 vòng, salt 16 byte. Tệp cũ có mật khẩu dạng chữ thường được băm lại khi khởi động (song song trên các luồng), giữ nguyên chỉ số tàu.
- Sai quá 3 lần liên tiếp thì `Status = 0` trong 60 giây. Mỗi tài khoản chỉ được kiểm tra một mật khẩu tại một thời điểm nên gửi song song hàng trăm lần đoán cũng không vượt được giới hạn. Người đoán ngắt kết nối thì việc băm đang xếp hàng của họ bị hủy (riêng ở PORTAL, tiến trình con chờ xong câu trả lời rồi mới thấy khách đã đi).
- Vé phiên là 24 byte ngẫu nhiên, đổi mới sau mỗi lần dùng, chỉ nằm trong bộ nhớ.
- Lưu tệp nguyên tử: ghi tệp tạm, ép xuống đĩa rồi mới đổi tên (trên Linux chỉ ép khi có kết quả trận đi kèm, vì ext4 tự ghi nội dung trước khi đổi tên). Mọi lệnh thay đổi dữ liệu làm trên bản sao, lưu được mới áp dụng, không lưu được thì trả `500`.

### 6.3. Đội: `team.c`

Hai đường tuyển quân (đội trưởng mời, hoặc người chơi xin), phòng chờ có trạng thái sẵn sàng, chọn người kế nhiệm đang trực tuyến, khóa thay đổi khi đang trong trận. Lời mời, đơn xin và thách đấu hết hạn sau 60 giây; hết hạn hay mất hiệu lực sớm hơn thì người đang chờ đều được báo.

### 6.4. Rương và cửa hàng: `chest.c`, `shop.c`

Ngân hàng câu hỏi có 42 phép cộng, trừ, mỗi mức 14 câu: Bronze trong phạm vi 20, Silver trong phạm vi 100, Gold tới ba chữ số hoặc ba số hạng. Mỗi tài khoản được hỏi hết một lượt rồi mới lặp và không bao giờ gặp lại câu vừa rồi. Cửa hàng công bố giá và sức mạnh qua `SHOP_LIST` để mọi giao diện hiển thị đúng con số server đang áp dụng.

### 6.5. Trận đấu: `battle.c`, `battle_log.c`

Thứ tự xử lý một phát bắn: kiểm tra đăng nhập, cú pháp, đội, trận, **đúng lượt**, mục tiêu; tính trên bản sao của hai con tàu; nếu là phát cuối thì cộng thưởng và lập kết quả trận; **lưu một lần** gồm cả tàu, tiền và kết quả; cuối cùng mới thông báo và chuyển lượt. Cả bốn cách kết thúc đều đi qua `match_finish()`, nơi duy nhất ghi lịch sử, báo cáo và phát `BATTLE_RESULT`.

### 6.6. Thống kê và lịch sử: `records.c`, `stats.c`

`data/history.txt` là nguồn dữ liệu duy nhất, mỗi trận một dòng, chỉ ghi nối thêm. Trong bộ nhớ, mỗi phi công có danh sách 16 trận gần nhất của riêng mình, nên người khác đấu liên tục cũng không đẩy trận của ai ra khỏi `HISTORY`. Bảng thống kê được tính lại từ tệp này khi khởi động và cập nhật bằng chính hàm đó khi có trận mới, nên không thể lệch nhau.

Thưởng nằm ở `accounts.txt` còn kết quả nằm ở `history.txt`. Để mất điện giữa hai lần ghi không làm mất hoặc nhân đôi một trận, dòng kết quả được ghi **cùng lúc** với tiền thưởng vào `accounts.txt` (dòng `#match`) và ép xuống đĩa, rồi mới chuyển sang lịch sử; khi khởi động, server chép nốt dòng còn thiếu và bỏ qua dòng đã có.

### 6.7. Các dịch vụ

| Dịch vụ | Điểm đáng chú ý | Tài liệu |
|---|---|---|
| PORTAL | Mỗi khách một tiến trình; một khách làm hỏng tiến trình của mình không ảnh hưởng ai. `SIGCHLD` dọn tiến trình và trả chỗ | [PORTAL.md](services/PORTAL.md) |
| OBSERVER | Một vòng `select()` phục vụ tới 100 người xem; người xem chậm bị ngắt chứ không làm chậm người khác | [OBSERVER.md](services/OBSERVER.md) |
| VAULT | Cùng một giao thức nhị phân, hai động cơ thay thế được cho nhau: đa luồng và `poll()`; tệp tạm không tên | [VAULT.md](services/VAULT.md) |
| BEACON | Trả lời `DISCOVER` ngay trong trình xử lý `SIGIO`, còn việc phân giải tên miền chậm thì để vòng lặp chính làm | [BEACON.md](services/BEACON.md) |
| ARCHIVE | Giao thức truyền tệp tin cậy trên UDP do nhóm thiết kế: cửa sổ trượt, xác nhận chọn lọc, đo RTT, CRC32 | [ARCHIVE.md](services/ARCHIVE.md) |

### 6.8. Client dòng lệnh và giao diện web

- **CLI**: một luồng riêng đọc bàn phím nên thông báo hiện ngay cả trên Windows và khi người chơi đang gõ dở; tự nối lại khi mất mạng; tìm server trong LAN; menu cho cả năm dịch vụ.
- **Web**: `play.mjs` giữ một kết nối TCP cho mỗi tab, chuyển thông báo đẩy thành Server-Sent Events. Trình duyệt không tự quyết định gì: giá, sát thương, lượt, đồng hồ đều lấy từ server.

---

## 7. Độ bền vững & xử lý tình huống bất thường

| Tình huống | Nếu không xử lý | Cách xử lý |
|---|---|---|
| Client không đọc dữ liệu | Server treo hoặc hết bộ nhớ | Vòng đệm riêng có giới hạn, quá 10 giây thì ngắt |
| Lệnh dính nhau, chia nhỏ, quá dài, có byte `NUL` | Thực hiện nhầm lệnh | Tách dòng trên vòng đệm, bỏ trọn dòng lỗi |
| Rút cáp mạng (không có FIN/RST) | "Phiên ma" giữ tài khoản và trận hàng phút | `PING`, `TCP_USER_TIMEOUT`, keepalive |
| Người chơi quay lại trước khi server biết kết nối cũ đã chết | Bị từ chối dù có vé hợp lệ | Kết nối cũ có dấu hiệu chết thì người có vé được tiếp quản; client thử lại đủ 30 giây |
| Phản hồi của `RESUME` bị mất giữa đường | Mất cả vé cũ lẫn vé mới | Vé cũ còn hiệu lực tới khi phiên mới gửi lệnh đầu tiên |
| Đoán mật khẩu hàng loạt, song song | Lộ mật khẩu; tắc hàng đợi băm | Đếm chung mọi cửa vào, mỗi tài khoản một lần kiểm tra, hủy việc của người đã ngắt |
| Mời, thách đấu, ra vào trận lặp lại không ngừng | Thông báo làm đầy vòng đệm của người nhận, họ bị ngắt giữa trận | Mỗi tài khoản 20 lần liền một mạch, rồi nửa giây một lần, quá thì `429` |
| Một đội lạ thách đấu liên tục để chiếm chỗ, hai đội muốn đấu với nhau không mời được nhau | Không ai vào được trận | Mỗi đội nhận lời thách đấu của nhiều đội cùng lúc; đội bị từ chối phải chờ hết 60 giây |
| Một người mua đồ liên tục, mỗi lần ghi lại cả tệp | Mọi người khác phải chờ | Sau một lệnh có ghi tệp, server phục vụ người khác trước |
| Một máy mở hàng trăm kết nối tới một dịch vụ hoặc cổng web | Người khác không còn chỗ | Mỗi địa chỉ IP được tối đa nửa số chỗ (OBSERVER: một phần ba) |
| Cố tình sai mật khẩu của người khác | Khóa họ khỏi trận đang đấu | Khóa chỉ chặn đăng nhập mới, phiên đang mở và `RESUME` không bị ảnh hưởng |
| Mất điện hoặc `kill -9` giữa lúc ghi tệp | Hỏng dữ liệu, thưởng mà không có lịch sử | Ghi tệp tạm, ép xuống đĩa rồi đổi tên; tiền và kết quả trong cùng một lần ghi |
| Đĩa đầy hoặc tệp bị khóa | RAM và đĩa lệch nhau | Hoàn tác trong RAM, trả `500`; thưởng và lịch sử của trận vừa xong thì thử ghi lại mỗi giây |
| Hai server cùng thư mục `data/` | Ghi đè lẫn nhau | Khóa tệp, server thứ hai không khởi động |
| Server chết đột ngột | Dịch vụ mồ côi giữ cổng | Tiến trình con tự tắt theo cha (`PR_SET_PDEATHSIG`) |

---

## 8. Kiểm thử

### 8.1. Cách làm

`make test` biên dịch rồi chạy 23 bộ kiểm thử **song song** (riêng bộ dùng trình duyệt chạy một mình, sau cùng). Mỗi bộ khởi động server thật trên thư mục dữ liệu tạm và cổng ngẫu nhiên, nói chuyện qua socket thật, và không đụng tới `data/` của dự án. Các mốc thời gian dài (30 giây giữ chỗ, 60 giây khóa...) được kiểm bằng `server_fast`: cùng mã nguồn, chỉ biên dịch với các hằng số thời gian ngắn hơn. Log của lần chạy trên bản nộp: [test-logs/](test-logs/), ghi bằng `python3 tests/run_all.py --save-logs`.

| Nhóm | Bộ kiểm thử | Kiểm tra điều gì |
|---|---|---|
| Luật chơi và dữ liệu | `test_team`, `test_battle`, `test_combat`, `test_records`, `test_economy` | Từng lệnh và từng lý do từ chối; bốn cách kết thúc trận; thưởng, thống kê, đấu lại; tệp dữ liệu sau khi `kill -9` giữa lúc ghi |
| Phiên và độ bền | `test_sessions`, `test_recovery`, `test_expiry`, `test_e2e`, `test_lan` | Khóa tài khoản, khôi phục phiên, lệnh bị chia nhỏ hoặc dính nhau, client không đọc, rút cáp trong một mạng LAN ảo |
| Giao diện | `test_client`, `test_demo`, `test_ui`, `test_browser` | Client thật được gõ phím qua đường ống, kể cả toàn bộ [DEMO.md](DEMO.md); cổng web; Chrome thật với cửa sổ rộng từ 320 đến 1280 px |
| Năm dịch vụ | `test_services`, `test_portal`, `test_observer`, `test_vault`, `test_beacon`, `test_archive`, `test_plan` | Đúng giao thức, đúng mô hình tiến trình, luồng và tín hiệu; đường truyền mất, lặp, đảo, hỏng gói; dịch vụ chết hoặc bị phá |
| Kiểm chéo | `test_monkey`, `test_docs` | Chơi ngẫu nhiên và so từng bước với một mô hình luật chơi viết độc lập bằng Python; lệnh, giá, liên kết trong tài liệu khớp với chương trình |

`test_lan` chỉ chạy trên Linux, `test_browser` cần Node.js 22 và Chrome hoặc Edge; thiếu thì được ghi là bỏ qua chứ không tính là đạt.

### 8.2. Kết quả

Lần chạy trên đúng bản mã này, ngày 30/12/2026, trên một máy tính (AMD Ryzen 7 7730U, 16 luồng, Windows 11; Ubuntu 24.04 chạy trong WSL 2 trên cùng máy):

| Hệ điều hành | Đạt | Lỗi | Bỏ qua | Thời gian |
|---|---|---|---|---|
| Windows 11 | 22 | 0 | 1: `test_lan`, cần mạng ảo của Linux | 92 giây |
| Ubuntu 24.04 | 22 | 0 | 1: `test_browser`, máy này chỉ có Node.js 18 | 52 giây |

- Trong lần chạy đó, `test_monkey` gửi khoảng 102.000 lệnh và chơi 118 trận ngẫu nhiên; mọi câu trả lời đều có mã hợp lệ, còn từng lượt, từng phát bắn, kết quả, thống kê và số coin đều khớp với mô hình viết độc lập.

### 8.3. Số đo

Đo bằng `python3 tools/measure.py` trên máy tính ở mục 8.2, lúc máy rảnh. Client và server cùng nằm trên một máy, nên đây là số đo của chương trình, không tính độ trễ của đường truyền.

| Đo gì | Windows 11 | Ubuntu 24.04 (WSL 2) |
|---|---|---|
| Đăng nhập khi server rảnh (PBKDF2, 600 000 vòng) | 314 ms | 421 ms |
| 30 người đăng ký cùng một lúc: người cuối cùng xong sau | 2,8 giây | 4,3 giây |
| Trong lúc đó, `PING` của một người khác chậm nhất | 4,3 ms | 2,3 ms |
| Một lệnh `STATUS`, gửi đi và nhận về: thường gặp / 99 % không quá | 0,10 / 0,28 ms | 0,31 / 0,57 ms |
| Một lần mua hàng, ghi lại cả tệp 256 tài khoản | 4,2 ms | 1,1 ms |
| 100 client cùng gửi dồn 200 000 lệnh `PING`: số lệnh mỗi giây | 478.758 | 319.500 |
| Một phát bắn tới đủ 50 người xem qua OBSERVER sau | 4,3 ms | 2,5 ms |
| VAULT mã hóa một tệp 16 MB, gửi đi và nhận về: đa luồng / `poll()` | 0,21 / 0,20 giây | 0,36 / 0,22 giây |
| ARCHIVE truyền một tệp 5 MB: gửi / nhận | 0,2 / 0,2 giây | 0,2 / 0,2 giây |
| ARCHIVE truyền một tệp 5 MB, đường truyền mất 1 % số gói: gửi / nhận | 0,5 / 0,3 giây | 0,5 / 0,5 giây |
| ARCHIVE truyền một tệp 5 MB, đường truyền mất 5 % số gói: gửi / nhận | 0,9 / 0,8 giây | 0,9 / 0,7 giây |
| Dung lượng trang web phải tải: lần đầu / mở lại | 208 / 3 KB | 208 / 3 KB |

Đăng nhập chậm là cố ý: băm 600 000 vòng làm việc dò mật khẩu tốn kém, còn vòng lặp chính vẫn trả lời người khác trong vài mili giây. Mua hàng chậm hơn `STATUS` nhiều lần vì mỗi lần mua ghi lại cả tệp tài khoản.

### 8.4. Điều chưa kiểm thử được

**Hai máy tính vật lý.** Mục cuối của issue #15 cần ít nhất hai máy thật và nhóm chưa làm; các bước và chỗ ghi kết quả ở [DEMO.md, mục 8](DEMO.md#8-trên-nhiều-máy-lan-hoặc-vpn). Những gì đã thử thay thế đều nằm trên một máy tính (30/12/2026):

| Môi trường | Đã chơi | Cắt mạng 12 – 15 giây | Cắt hẳn |
|---|---|---|---|
| Một mạng LAN ảo của Linux, mỗi máy là một network namespace (`test_lan.py`, chạy lại mỗi lần `make test` trên Linux) | 2v2 từ năm máy | tự trở lại đúng trận, đúng lượt | xử thua sau 40 giây |
| Hai nút của một mạng Tailscale thật, nối trực tiếp | 2v2 bằng client, 1v1 bằng Chrome, PORTAL và VAULT | trở lại 1 – 2 giây sau khi có mạng | xử thua sau 40 giây |
| Hai nút Tailscale đi vòng qua trạm chuyển tiếp ở Singapore, đo được khoảng 14 KB/s | 2v2 bằng client, 1v1 qua cổng web, mỗi lệnh 0,26 giây | chưa thử | chưa thử |

Trên đường đi vòng, trang web lúc đó không mở nổi vì ảnh nền nặng 2 MB. Sau khi giảm lần tải đầu còn 0,2 MB, Chrome chơi được trọn trận, kể cả bị cắt mạng 15 giây, trên một đường truyền mô phỏng cùng tốc độ.

**Những điều khác:**

- Tường lửa thật và gói quảng bá UDP của `--find` trên Windows: chỉ thử trong một máy.
- Điện thoại thật, Firefox, Safari và trình đọc màn hình: giao diện web chỉ được thử bằng Chrome, thu cửa sổ hẹp tới 320 điểm ảnh.
- Các giới hạn dài (60 giây im lặng của VAULT, 10 phút của PORTAL) chỉ thử với mốc thời gian rút ngắn, không chờ đủ thời gian thật.
- Đĩa đầy: thử trên Linux, chưa thử trên Windows.
- Tên miền có nhiều bản ghi ngược: `gethostbyaddr()` của glibc chỉ trả về tên đầu tiên, nên BEACON cũng chỉ hiện một tên.

---

## 9. Biên dịch, chạy & demo

```bash
# Linux (Ubuntu/Debian cần: sudo apt install build-essential libssl-dev)
make -j4                         # tạo ./server và ./client
./server 5500                    # game ở cổng 5500, năm dịch vụ ở 5501 – 5505
./client 127.0.0.1 5500          # hoặc ./client --find để tìm server trong LAN
make test

# Windows (MinGW-w64)
mingw32-make -j4
.\server.exe 5500
.\client.exe 127.0.0.1 5500

# Giao diện web (cần Node.js)
node play.mjs                    # tự biên dịch và chạy server, mở http://127.0.0.1:8080
node play.mjs --lan              # cho các máy khác trong mạng cùng chơi
```

Kịch bản demo từng bước: [DEMO.md](DEMO.md). Menu client và phím tắt: [README](../README.md).

---

## 10. Hạn chế & hướng phát triển

| Hạn chế hiện tại | Hướng phát triển |
|---|---|
| Đường truyền chưa mã hóa: chỉ nên chơi trong mạng tin cậy hoặc qua VPN | TLS cho TCP, DTLS hoặc QUIC cho ARCHIVE |
| Đội và trận đang diễn ra chỉ nằm trong RAM, server khởi động lại thì mất | Lưu đội ra tệp; trận dở dang có thể hủy và hoàn trang bị |
| Mỗi thay đổi ghi lại toàn bộ `accounts.txt`, nên hàng trăm người mua đồ cùng một giây sẽ làm mọi người chậm lại | Đủ cho 256 tài khoản; lớn hơn thì dùng SQLite |
| Cân bằng dựa trên mô phỏng với chiến thuật đơn giản | Thu thập nhật ký trận thật rồi chạy lại phân tích |
| Ai cũng đăng ký được, nên một người có thể tạo hết 256 tài khoản | Xác nhận qua email, hoặc giới hạn số lần đăng ký của mỗi địa chỉ |
| Hai tài khoản của một người đấu với nhau vẫn làm đẹp được bảng xếp hạng, và mỗi tài khoản mới (có sẵn 1000 HP) cho người thắng 1000 coin đúng một lần | Chỉ tính vài trận mỗi ngày giữa cùng hai đội, hoặc xếp hạng theo Elo |
| Phép tính dễ mà rương không có thời gian hồi, nên kiếm coin rất nhanh | Thêm thời gian hồi theo cấp rương, sinh phép tính ngẫu nhiên |
| Năm dịch vụ chỉ có menu trong client dòng lệnh | Đưa phần xem trực tiếp và tải báo cáo lên web |

---

*Tài liệu liên quan:* [README](../README.md) · [Đặc tả giao thức](PROTOCOL.md) · [Các bài toán mạng của trò chơi](NETWORKING.md) · [Cân bằng](BALANCE.md) · [Kịch bản demo](DEMO.md) · [Phân công](TASK_SPLIT.md)
