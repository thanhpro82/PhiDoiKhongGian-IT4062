# BÁO CÁO ĐỒ ÁN – ĐỀ TÀI 18: TRÒ CHƠI "PHI ĐỘI KHÔNG GIAN"

**Học phần:** IT4062 – Lập trình mạng  
**Nhóm thực hiện:**

| Thành viên | Vai trò | Phụ trách chính |
|---|---|---|
| Nguyễn Tuấn Thành (TV1, trưởng nhóm) | Hạ tầng mạng, xác thực, đội chơi | `src/server/main.c`, `auth.c`, `team.c` |
| Khải (TV2) | Hệ thống kinh tế | `src/server/chest.c`, `shop.c`, `data/questions.txt` |
| Khánh (TV3) | Thách đấu & chiến đấu, client, tích hợp | `src/server/battle.c`, `src/client/main.c`, `tests/` |

**Mã nguồn:** ngôn ngữ C (C99), không dùng thư viện ngoài; chạy trên Linux (gcc) và Windows (MinGW-w64).

---

## Mục lục

1. [Giới thiệu đề tài](#1-giới-thiệu-đề-tài)
2. [Phân công & tiến độ](#2-phân-công--tiến-độ)
3. [Kiến trúc hệ thống](#3-kiến-trúc-hệ-thống)
4. [Giao thức tầng ứng dụng](#4-giao-thức-tầng-ứng-dụng)
5. [Luật chơi (bản chốt) và lý do thiết kế](#5-luật-chơi-bản-chốt-và-lý-do-thiết-kế)
6. [Chi tiết cài đặt từng module](#6-chi-tiết-cài-đặt-từng-module)
7. [Độ bền vững & xử lý tình huống bất thường](#7-độ-bền-vững--xử-lý-tình-huống-bất-thường)
8. [Kiểm thử](#8-kiểm-thử)
9. [Hướng dẫn biên dịch, chạy & demo](#9-hướng-dẫn-biên-dịch-chạy--demo)
10. [Hạn chế & hướng phát triển](#10-hạn-chế--hướng-phát-triển)

---

## 1. Giới thiệu đề tài

"Phi đội không gian" là trò chơi chiến thuật nhiều người chơi theo mô hình **client – server qua TCP**:

- Người chơi đăng ký tài khoản, mỗi tài khoản sở hữu **một phi thuyền** (HP, giáp, pháo, đạn, tên lửa) và một ví **coin**.
- Người chơi lập **đội tối đa 3 người**; Đội trưởng mời / duyệt / loại thành viên.
- Coin kiếm được bằng cách mở **rương kho báu** và trả lời đúng câu hỏi; coin dùng để **mua trang bị** và **sửa tàu**.
- Đội trưởng **thách đấu** đội khác; khi được chấp nhận, hai đội vào **trận đấu**, các phi công bắn nhau bằng 3 loại vũ khí. Đội bị hạ toàn bộ phi thuyền thua; đội thắng được thưởng coin.

Mục tiêu kỹ thuật của đồ án:

1. Thiết kế **giao thức tầng ứng dụng** dạng dòng văn bản, có mã trạng thái và thông báo đẩy (server → client).
2. Xây dựng **server đơn tiến trình, đơn luồng phục vụ nhiều client đồng thời** bằng kỹ thuật **I/O multiplexing (`poll()`)**.
3. Xử lý đúng **khung dòng trên luồng TCP** (dữ liệu phân mảnh, nhiều lệnh dính nhau, dòng quá dài), **mất kết nối đột ngột** và **client chậm / không đọc**.
4. Lưu trữ bền vững dữ liệu người chơi và đảm bảo **tính nhất quán** khi ghi file lỗi.

---

## 2. Phân công & tiến độ

Dự án được chia thành các issue trên GitHub; mỗi thành viên làm trên file `.c` riêng, dùng chung đặc tả [`docs/PROTOCOL.md`](PROTOCOL.md) nên gần như không có xung đột khi gộp nhánh.

| Issue | Nội dung | Phụ trách | Nhánh / commit gộp | Trạng thái |
|---|---|---|---|---|
| — | Khung dự án: `Makefile`, `common/`, vòng lặp `poll()`, `auth.c` | Thành | `5ed0bc3`, `8c08028` | ✅ |
| #5 | Vòng đời đội chơi (tạo, liệt kê, xem, rời, giải tán) | Thành | PR #11 (`358d93f`) | ✅ Đóng |
| #6 | Tuyển quân & quyền Đội trưởng (mời, xin vào, duyệt, kick) | Thành | PR #11 (`358d93f`) | ✅ Đóng |
| #7 | Rương kho báu & ngân hàng câu hỏi | Khải | `2e5b443` | ✅ Đóng |
| #8 | Cửa hàng trang bị & sửa chữa tàu | Khải | `2e5b443` | ✅ Đóng |
| #9 | Thách đấu đội & quản lý trận đấu | Khánh | `feat/battle` (`b7f5643`) | ✅ Đóng |
| #10 | Cơ chế vũ khí – giáp – HP & phân định thắng thua | Khánh | `feat/battle` (`b7f5643`) | ✅ Đóng |
| #4 | Tích hợp, gia cố, client hoàn chỉnh, kiểm thử end-to-end, demo | Cả nhóm (Khánh chủ trì) | `feat/integration` (`305e1d1`) | ✅ Đóng |
| — | Chốt luật chơi (thưởng thắng, đầu hàng, chống đổi câu hỏi) & báo cáo | Khánh | `feat/final-rules-report` | ✅ |

Quy mô mã nguồn (dòng, gồm chú thích):

| Thành phần | File | Số dòng |
|---|---|---|
| Server – vòng lặp mạng & điều phối lệnh | `src/server/main.c` | ~450 |
| Server – xác thực & lưu trữ | `src/server/auth.c` | ~210 |
| Server – đội chơi | `src/server/team.c` | ~790 |
| Server – rương & cửa hàng | `src/server/chest.c`, `shop.c` | ~300 |
| Server – thách đấu & chiến đấu | `src/server/battle.c` | ~780 |
| Client CLI | `src/client/main.c` | ~560 |
| Dùng chung | `common/compat.h`, `protocol.h`, `models.h` | ~250 |
| Kiểm thử tự động | `tests/*.py` | ~1 400 |

---

## 3. Kiến trúc hệ thống

### 3.1. Tổng quan

```mermaid
flowchart LR
    subgraph Clients["Client CLI (nhiều tiến trình)"]
        C1["client #1<br/>menu 0–23"]
        C2["client #2"]
        C3["client #N"]
    end
    subgraph Server["Server (1 tiến trình, 1 luồng)"]
        L["main.c<br/>vòng lặp poll()<br/>tách dòng & điều phối lệnh"]
        A["auth.c<br/>REGISTER/LOGIN/STATUS<br/>lưu accounts.txt"]
        T["team.c<br/>đội chơi, quyền Đội trưởng"]
        CH["chest.c<br/>rương & câu hỏi"]
        S["shop.c<br/>mua trang bị, sửa tàu"]
        B["battle.c<br/>thách đấu, trận đấu, ATTACK"]
        G[("GameServer<br/>trạng thái trong RAM")]
    end
    F1[("data/accounts.txt")]
    F2[("data/questions.txt")]

    C1 <-- "TCP, dòng văn bản" --> L
    C2 <-- TCP --> L
    C3 <-- TCP --> L
    L --> A & T & CH & S & B
    A & T & CH & S & B <--> G
    A -- "ghi nguyên tử (tmp + rename)" --> F1
    CH -- "nạp khi khởi động" --> F2
```

- **Server** là một tiến trình duy nhất, một luồng duy nhất. Toàn bộ trạng thái nằm trong một biến toàn cục `GameServer`, nên **không cần khóa (mutex)** và không có điều kiện tranh chấp giữa các luồng.
- **Không cấp phát động**: mọi bảng (người dùng, đội, trận, phiên kết nối, câu hỏi) là mảng tĩnh với giới hạn trong `common/protocol.h`. Vì vậy server không thể rò rỉ bộ nhớ hay phân mảnh heap khi chạy lâu.
- **Client** là chương trình dòng lệnh theo menu, chuyển lựa chọn thành lệnh giao thức, hiển thị phản hồi và thông báo đẩy.
- **Đa nền tảng**: `common/compat.h` gom khác biệt Winsock/POSIX (`WSAPoll` ↔ `poll`, `closesocket` ↔ `close`, non-blocking, keepalive…), nên cùng một mã nguồn biên dịch được trên cả Linux và Windows.

### 3.2. Vòng lặp sự kiện `poll()`

```mermaid
flowchart TD
    P["poll(fds, 1 + số client, -1)"] --> R["Cấp lại ngân sách chờ gửi<br/>send_wait_ms = 0 cho mọi client"]
    R --> ACC{"fds[0] có POLLIN?"}
    ACC -- có --> AC["accept() lặp tới khi hết<br/>non-blocking + TCP keepalive<br/>gửi '220 WELCOME'"]
    ACC -- không --> RD
    AC --> RD["Với mỗi client có sự kiện:<br/>POLLIN → recv + tách dòng + dispatch<br/>POLLERR/POLLHUP → đánh dấu closing"]
    RD --> SW["Quét & ngắt các phiên closing<br/>(drop_client: báo module Đội & Trận,<br/>thu gọn mảng) – lặp tới khi hết"]
    SW --> P
```

Các điểm then chốt:

- **Không ngắt kết nối giữa lúc đang duyệt mảng**: khi phát hiện lỗi, phiên chỉ được đánh dấu `closing`; sau vòng duyệt mới thực sự đóng socket và thu gọn mảng `clients[]`/`fds[]`. Việc ngắt một phiên có thể gửi thông báo khiến phiên khác bị đánh dấu (client không đọc dữ liệu), nên bước quét được lặp tới khi không còn phiên nào cần ngắt.
- **Socket non-blocking** cho cả socket lắng nghe và socket client.

### 3.3. Mô hình dữ liệu

| Cấu trúc | Nội dung chính | Lưu bền? |
|---|---|---|
| `Ship` | `hp`, `armor`, `cannon30_cnt`, `ammo30`, `laser_cnt`, `laser_charges`, `missiles`, `armor_layers` | ✅ |
| `User` | `username`, `password`, `coins`, `Ship ship`, `team_id` | ✅ (trừ `team_id`) |
| `Team` | tên, Đội trưởng, tối đa 3 thành viên, danh sách lời mời / xin vào, `pending_challenger` (1 lời thách đấu chờ duyệt), `match_id` | ❌ (RAM) |
| `Match` | `active`, `team_a_id` (đội thách đấu), `team_b_id` (đội chấp nhận) | ❌ (RAM) |
| `ClientSession` | socket, IP/cổng, `user_idx`, `active_question_idx`, bộ đệm nhận 2048 byte, cờ `discarding`, `closing`, `send_wait_ms` | ❌ |
| `GameServer` | các mảng trên + bộ đếm | — |

Định dạng `data/accounts.txt` (mỗi dòng một tài khoản):

```
username password coins hp armor cannon30_cnt ammo30 laser_cnt laser_charges missiles armor_layers
pilot1   123456   500   1000 0   1            50     0         0             0        0
```

Giới hạn hệ thống: 128 kết nối đồng thời, 256 tài khoản, 64 đội, 32 trận đồng thời, 128 câu hỏi; dòng lệnh tối đa 2046 byte, dòng phản hồi tối đa 8192 byte.

---

## 4. Giao thức tầng ứng dụng

Đặc tả đầy đủ: [`docs/PROTOCOL.md`](PROTOCOL.md). Tóm tắt:

### 4.1. Khung thông điệp

- Mỗi lệnh / phản hồi là **một dòng văn bản ASCII kết thúc bằng `\n`** (chấp nhận `\r\n`). Tham số cách nhau bằng khoảng trắng; các trường của phản hồi dài cách nhau bằng ` | `.
- Mỗi phản hồi bắt đầu bằng **mã trạng thái 3 chữ số**:

| Mã | Ý nghĩa | Mã | Ý nghĩa |
|---|---|---|---|
| `200` | Thành công | `400` | Sai cú pháp / tham số |
| `201` | Tạo mới thành công | `401` | Chưa đăng nhập / sai mật khẩu |
| `210` | **Thông báo đẩy** (server chủ động gửi) | `403` | Không đủ quyền / thiếu tài nguyên |
| `220` | Chào khi kết nối | `404` | Không tìm thấy |
| `221` | Tạm biệt khi `QUIT` | `409` | Xung đột trạng thái |
|  |  | `500` | Lỗi server (ghi file thất bại) |

- Mỗi lệnh nhận **đúng một** dòng phản hồi (khác `210`). Dòng `210` có thể đến bất kỳ lúc nào, xen giữa; client phân biệt bằng tiền tố `210 `.

### 4.2. Danh sách lệnh

| Nhóm | Lệnh |
|---|---|
| Tài khoản | `REGISTER u p`, `LOGIN u p`, `LOGOUT`, `STATUS`, `QUIT` |
| Đội chơi | `TEAM_CREATE`, `TEAM_LIST`, `TEAM_INFO`, `TEAM_INVITE`, `TEAM_ACCEPT_INVITE`, `TEAM_REQUEST`, `TEAM_APPROVE`, `TEAM_KICK`, `TEAM_LEAVE` |
| Rương | `CHEST_OPEN <BRONZE\|SILVER\|GOLD>` → `200 QUESTION\|tier\|reward\|câu hỏi`; `CHEST_ANSWER <đáp án>` |
| Cửa hàng | `SHOP_BUY <AMMO30\|LASER\|POWER\|MISSILE\|ARMOR_BASIC\|ARMOR_REINFORCED>`, `SHIP_REPAIR <hp>` |
| Chiến đấu | `CHALLENGE_SEND`, `CHALLENGE_ACCEPT`, `CHALLENGE_DECLINE`, `BATTLE_STATUS`, `ATTACK <user> <CANNON30\|LASER\|MISSILE>`, `BATTLE_SURRENDER` |

### 4.3. Luồng thách đấu – chiến đấu

```mermaid
sequenceDiagram
    autonumber
    participant LA as Đội trưởng A
    participant S as Server
    participant LB as Đội trưởng B
    participant MB as Thành viên B

    LA->>S: CHALLENGE_SEND Bravo
    S-->>LA: 200 Da gui loi moi thach dau...
    S--)LB: 210 CHALLENGE | Doi 'Alpha' ... thach dau doi 'Bravo'!
    S--)MB: 210 CHALLENGE | ...
    LB->>S: CHALLENGE_ACCEPT Alpha
    S-->>LB: 200 Da chap nhan thach dau! Tran #0 ...
    S--)LA: 210 BATTLE_START | Tran #0: Doi 'Alpha' vs Doi 'Bravo'
    S--)MB: 210 BATTLE_START | ...
    loop Đến khi một đội bị hạ toàn bộ / bỏ cuộc / đầu hàng
        LA->>S: ATTACK pilot4 MISSILE
        S-->>LA: 200 ATTACK | ... giap hap thu a, HP -h -> HP x/1000 ...
        S--)LB: 210 BATTLE_HIT | Tran #0: 'pilot1' ban 'pilot4' ...
        S--)MB: 210 BATTLE_HIT | ...
    end
    S-->>LA: 200 ATTACK | ... TRAN DAU KET THUC: Doi ban CHIEN THANG! Thuong +1000 coin
    S--)LA: 210 BATTLE_END | ... Doi 'Alpha' CHIEN THANG! ... +1000 coin.
    S--)LB: 210 BATTLE_END | ...
    S--)MB: 210 BATTLE_END | ...
```

### 4.4. Vòng đời trận đấu

```mermaid
stateDiagram-v2
    [*] --> RanhRoi: tạo đội
    RanhRoi --> ChoDuyet: CHALLENGE_SEND (đội kia nhận lời mời)
    ChoDuyet --> RanhRoi: CHALLENGE_DECLINE / đội gửi giải tán / đội gửi vào trận khác
    ChoDuyet --> TrongTran: CHALLENGE_ACCEPT (cả 2 còn tàu sống, đội gửi còn người online)
    TrongTran --> RanhRoi: hạ toàn bộ tàu đối phương (thưởng +1000/người)
    TrongTran --> RanhRoi: cả đội rời mạng → bỏ cuộc
    TrongTran --> RanhRoi: BATTLE_SURRENDER (đầu hàng)
    TrongTran --> RanhRoi: cả 2 đội đều rời mạng → hủy trận
```

Trong trạng thái **Trong trận**, đội bị khóa: không được rời đội, kick, mời, duyệt thành viên, không gửi/nhận thách đấu khác, không sửa tàu, không lắp giáp.

---

## 5. Luật chơi (bản chốt) và lý do thiết kế

Đề tài cho trước các thông số cơ bản (HP 1000, giá vật phẩm, sát thương, giới hạn slot). Nhóm chốt thêm các luật còn bỏ ngỏ sao cho trò chơi **công bằng, không bị kẹt, khó gian lận** và **vòng kinh tế khép kín**.

### 5.1. Thông số gốc

| Hạng mục | Giá trị |
|---|---|
| Phi thuyền khởi đầu | HP 1000/1000, Armor 0, 1 pháo 30mm + 50 viên |
| Giới hạn | ≤ 4 khẩu pháo (30mm + laze), ≤ 4 tên lửa, ≤ 2 lớp giáp |
| Sát thương | `CANNON30` = 10, `LASER` = 100, `MISSILE` = 800 |
| Cửa hàng | Đạn 30mm 100c/50 viên · Pháo laze 1000c · Nguồn laze 100c/10 lần bắn · Tên lửa 2000c · Giáp cơ bản 1000c (+500) · Giáp tăng cường 2000c (+1500) · Sửa tàu 1c/HP |
| Rương | Đồng +100c · Bạc +500c · Vàng +2000c |

### 5.2. Các luật nhóm chốt

| # | Luật | Lý do |
|---|---|---|
| L1 | **Giáp tiêu hao 1:1**: mỗi điểm Armor chặn 1 điểm sát thương và mất đi; phần dư trừ HP (không âm). Khi Armor về 0, số lớp giáp reset để mua lại. | Giáp là "HP mua bằng coin" có giá trị rõ ràng: 1000c → 500 Armor (2 coin/điểm) đắt hơn sửa tàu (1 coin/HP) nhưng **dùng được trong trận**, tạo lựa chọn chiến thuật. Reset lớp giáp để giáp không bị "khóa slot" vĩnh viễn. |
| L2 | Tàu **HP = 0 bị hạ**: không bắn được, không bị nhắm bắn. | Tránh bắn lãng phí vào tàu đã chết; trạng thái rõ ràng để xác định thắng thua. |
| L3 | **Cấm sửa tàu & lắp giáp trong trận**; vẫn được mua đạn, pháo, nguồn laze, tên lửa. | Nếu cho hồi máu, đội giàu có thể "bất tử" và trận không bao giờ kết thúc; trạng thái "đã bị hạ" mất ý nghĩa. Cho tiếp tế vũ khí để đội hết đạn không bị kẹt. |
| L4 | Được **mở rương trong trận**. | Nguồn coin để tiếp tế đạn; thưởng cho người chơi trả lời giỏi, tăng nhịp độ. |
| L5 | **Một câu hỏi mở tại một thời điểm**: phải `CHEST_ANSWER` trước khi mở rương khác (`409`). Trả lời sai mất rương. | Chống "đổi câu hỏi" liên tục để chọn câu dễ; mỗi rương là một lần thử. |
| L6 | **Thưởng chiến thắng +1000 coin cho mỗi thành viên** đội thắng khi **hạ toàn bộ** tàu đối phương. | Tạo động lực thách đấu và khép kín vòng kinh tế *rương → trang bị → chiến đấu → thưởng → trang bị*. 1000c bù được khoảng một lần sửa tàu đầy, nên thắng là có lời nhưng thua vẫn có thể gỡ lại. Thưởng cho cả đội (kể cả tàu đã bị hạ) để khuyến khích chơi đồng đội. |
| L7 | **Thắng do đối phương bỏ cuộc / đầu hàng không có thưởng.** | Chống "cày coin" bằng đội ảo: nếu đầu hàng cũng được thưởng, một người dùng 2 tài khoản có thể thách đấu rồi đầu hàng liên tục để in tiền. Với L7, muốn nhận thưởng phải thực sự bắn hạ đối phương (tốn đạn), còn bên bị hạ phải sửa tàu (≈1000c) mới đấu tiếp được, nên tổng tài sản của hai tài khoản thông đồng **giảm** sau mỗi vòng. |
| L8 | **Đầu hàng (`BATTLE_SURRENDER`)**, chỉ Đội trưởng. | Lối thoát khi trận vô vọng hoặc **cả hai đội cùng hết đạn và hết coin** (nếu không, trận bị kẹt vĩnh viễn). Chỉ Đội trưởng để một thành viên không thể tự ý làm cả đội thua. |
| L9 | **Bỏ cuộc khi cả đội rời mạng**; nếu cả 2 đội đều rời mạng thì hủy trận. | Không để trận "treo" khiến đội còn lại bị khóa mãi. Một vài thành viên rời mạng thì trận vẫn tiếp tục (tàu offline vẫn có thể bị bắn), tránh lạm dụng việc ngắt mạng để né đòn. |
| L10 | **Chuyển quyền Đội trưởng** cho thành viên đang online khi Đội trưởng rời đội / rời mạng; người đăng nhập lại sẽ nhận quyền nếu Đội trưởng đang offline. | Đội không bị "tê liệt" (không ai có quyền thách đấu, đầu hàng) chỉ vì Đội trưởng mất mạng. |
| L11 | Mỗi đội chỉ có **1 lời thách đấu chờ duyệt**; lời mời tự hủy khi đội gửi vào trận khác hoặc giải tán (kể cả khi có đội mới trùng tên). | Đơn giản, dễ hiểu; tránh "chiếm" lời mời của đội đã giải tán bằng cách tạo đội trùng tên. |
| L12 | Thách đấu yêu cầu **cả hai đội còn ít nhất 1 tàu HP > 0** và đội gửi còn **ít nhất 1 người online** lúc chấp nhận. | Không bắt đầu trận đã có kết quả sẵn hoặc trận với đội vắng mặt. |

### 5.3. Ví dụ tính sát thương

Tàu `b1` có HP 1000, Armor 500:

| Phát | Vũ khí | Dam | Giáp hấp thụ | HP mất | Sau phát bắn |
|---|---|---|---|---|---|
| 1 | `CANNON30` | 10 | 10 | 0 | HP 1000, Armor 490 |
| 2 | `MISSILE` | 800 | 490 | 310 | HP 690, Armor 0 (lớp giáp reset) |
| 3 | `MISSILE` | 800 | 0 | 690 | HP 0 → **ĐÃ BỊ HẠ** (HP không âm) |

(Đây đúng là chuỗi được kiểm chứng trong `tests/test_battle.py`, bước 9–12.)

---

## 6. Chi tiết cài đặt từng module

### 6.1. `main.c` – mạng & điều phối

- **Tách dòng trên luồng TCP** (`handle_client_read`): dữ liệu nhận được nối vào `recv_buf` (2048 byte) của phiên, sau đó tìm `\n` bằng `memchr` và xử lý **từng dòng hoàn chỉnh**. Nhờ vậy:
  - lệnh bị chia thành nhiều gói TCP vẫn được ghép đúng;
  - nhiều lệnh đến trong cùng một gói (pipelining) được xử lý lần lượt, mỗi lệnh một phản hồi.
- **Dòng quá dài**: nếu bộ đệm đầy mà chưa gặp `\n`, server trả `400 Dong lenh qua dai!` **một lần** và chuyển sang chế độ `discarding`, bỏ toàn bộ phần còn lại cho đến `\n`. Nhờ vậy phần đuôi của dòng dài không bị hiểu nhầm thành một lệnh mới (lỗi kinh điển "command injection by truncation").
- **Byte `NUL`** trong dòng → `400`, tránh việc hàm chuỗi C cắt ngắn lệnh một cách âm thầm.
- **Điều phối**: `sscanf("%31s %63s %63s")` tách tên lệnh và tối đa 2 tham số, sau đó so sánh không phân biệt hoa/thường và gọi hàm `cmd_*` của module tương ứng. Riêng `CHEST_ANSWER` lấy toàn bộ phần sau lệnh (đáp án có thể chứa khoảng trắng).
- **Gửi có giới hạn thời gian** (`send_to_client`): socket non-blocking; nếu bộ đệm gửi của kernel đầy, server chờ `POLLOUT` nhưng **tổng thời gian chờ cho một client trong một vòng `poll()` không quá 500 ms**. Quá ngân sách → phiên bị đánh dấu `closing` và ngắt. Vì vậy một client cố tình không đọc không thể làm treo server hay làm chậm người chơi khác quá 500 ms mỗi vòng.
- **TCP keepalive** (30 s nhàn rỗi, thăm dò mỗi 5 s) để phát hiện kết nối "chết" khi mất mạng mà không có gói FIN/RST.
- **`drop_client`**: đóng socket, gỡ đăng nhập, gọi `team_on_player_offline` (chuyển quyền Đội trưởng) và `battle_on_player_offline` (xử bỏ cuộc nếu cả đội đã rời mạng), rồi thu gọn mảng.

### 6.2. `auth.c` – tài khoản & lưu trữ

- `REGISTER` kiểm tra username `[A-Za-z0-9_.-]{1,31}` và mật khẩu in được, không khoảng trắng, 1–31 ký tự. Nếu cho phép khoảng trắng hay ký tự điều khiển, file `accounts.txt` (phân cách bằng khoảng trắng) sẽ bị hỏng định dạng.
- `LOGIN` từ chối đăng nhập khi phiên đã đăng nhập, hoặc khi tài khoản đang hoạt động ở phiên khác (`409`).
- **Ghi file nguyên tử**: `auth_save_accounts` ghi toàn bộ vào `accounts.txt.tmp` rồi `rename` đè file cũ, nên file không bao giờ ở trạng thái ghi dở. Mọi lệnh thay đổi dữ liệu (`CHEST_ANSWER`, `SHOP_BUY`, `SHIP_REPAIR`, `ATTACK`) **áp thay đổi → lưu → nếu lưu lỗi thì hoàn tác trong RAM và trả `500`**, nên RAM và file luôn khớp nhau.

### 6.3. `team.c` – đội chơi

- Tạo đội (người tạo là Đội trưởng), giới hạn 3 thành viên, mỗi người thuộc tối đa 1 đội.
- Hai luồng tuyển quân: **Đội trưởng mời → người chơi chấp nhận** và **người chơi xin vào → Đội trưởng duyệt**. Khi một người vào đội, mọi lời mời / yêu cầu còn treo của người đó ở các đội khác bị dọn sạch.
- **Chọn người kế nhiệm** (`team_pick_successor`): ưu tiên thành viên đang online. Đội không còn ai thì giải tán; trước khi giải tán, `battle_on_team_disband` hủy các lời thách đấu mà đội này đã gửi.
- Mọi thay đổi thành viên bị chặn khi đội đang trong trận (`409`).
- Thông báo `210` cho người được mời, Đội trưởng khi có người xin vào, cả đội khi có người vào / rời / bị kick / đổi Đội trưởng.

### 6.4. `chest.c` – rương kho báu

- Nạp ngân hàng câu hỏi từ `data/questions.txt` (định dạng `TIER|câu hỏi|đáp án`, hiện có 25 câu), bỏ qua dòng chú thích / sai định dạng / quá dài.
- `CHEST_OPEN` chọn ngẫu nhiên một câu cùng cấp, lưu chỉ số vào `active_question_idx` của phiên; **từ chối mở rương mới khi còn câu hỏi chưa trả lời** (L5).
- `CHEST_ANSWER` so khớp không phân biệt hoa/thường, bỏ khoảng trắng hai đầu; đúng thì cộng coin (chống tràn `INT_MAX`) và lưu file, sai thì mất rương.

### 6.5. `shop.c` – cửa hàng & sửa chữa

- Kiểm tra đủ coin (`403`), giới hạn slot (`409`: tối đa 4 pháo, 4 tên lửa, 2 lớp giáp), điều kiện phụ thuộc (mua nguồn laze cần có pháo laze).
- `SHIP_REPAIR n`: sửa `min(n, 1000 − HP)` điểm với giá 1 coin/HP; HP đầy → `409`. Tham số được kiểm tra chặt (`strtol`, không nhận số âm, số 0, chuỗi lẫn chữ, số tràn).
- Trong trận: `SHIP_REPAIR` và mua giáp → `409` (L3).

### 6.6. `battle.c` – thách đấu & chiến đấu

**Thách đấu.** `CHALLENGE_SEND` lưu tên đội gửi vào `pending_challenger` của đội nhận (mỗi đội tối đa 1 lời mời), sau đó đẩy `210 CHALLENGE` tới cả đội nhận. `CHALLENGE_ACCEPT` kiểm tra lại toàn bộ điều kiện (đội gửi còn tồn tại, rảnh, còn tàu sống, còn người online), cấp một slot `Match`, gán `match_id` cho cả hai đội, xóa mọi lời mời liên quan và đẩy `210 BATTLE_START`. Lời mời "cũ" (đội gửi đã vào trận khác hoặc giải tán) được tự động dọn khi gặp (`challenge_drop_if_stale`).

**Xử lý một phát bắn (`cmd_attack`)**, theo thứ tự kiểm tra:

1. Đã đăng nhập (`401`); cú pháp và tên vũ khí hợp lệ (`400`).
2. Có đội (`404`), đội đang trong trận (`409`), tàu mình còn HP (`403`).
3. Mục tiêu tồn tại (`404`), không cùng đội (`400`), thuộc đội đối phương trong cùng trận (`404`), còn HP (`409`).
4. Tính toán trên **bản sao** của hai con tàu: trừ đạn (`weapon_consume`, thiếu đạn / pháo → `403`), áp sát thương (`apply_damage`):

   ```c
   a = min(dam, armor);  armor -= a;  if (armor == 0) armor_layers = 0;
   h = min(dam - a, hp); hp    -= h;
   ```

5. Ghi bản sao vào trạng thái thật. Nếu đây là phát hạ tàu cuối cùng của đối phương, cộng ngay `+REWARD_BATTLE_WIN` cho mọi thành viên đội thắng (chống tràn). Sau đó **lưu file một lần**; lỗi thì hoàn tác cả tàu lẫn coin và trả `500`.
6. Phản hồi `200 ATTACK | ...` cho người bắn và `210 BATTLE_HIT` cho mọi người còn lại của hai đội.
7. Nếu đối phương không còn tàu sống: `210 BATTLE_END` cho cả hai đội và `match_finish` giải phóng trận (`match_id = -1`).

**Kết thúc trận** có 4 đường: hạ toàn bộ (có thưởng), cả đội rời mạng (bỏ cuộc), `BATTLE_SURRENDER` (đầu hàng), cả hai đội rời mạng (hủy). Cả 4 đều đi qua một hàm duy nhất `match_finish`, nên việc giải phóng tài nguyên nhất quán.

### 6.7. `src/client/main.c` – client CLI

- Menu 0–23 theo nhóm: tài khoản, đội, rương, cửa hàng, chiến đấu (17 thách đấu, 18 nhận, 19 từ chối, 20 xem trận, 21 tấn công, 22 đầu hàng có xác nhận `YES`), 23 kiểm tra thông báo.
- Kiểm tra đầu vào tại chỗ: không để trống, không chứa khoảng trắng; nhập sai menu 3 lần liên tiếp thì thoát.
- Hiển thị phản hồi dài thành nhiều dòng (tách theo ` | `), tô màu (tắt khi đặt `NO_COLOR` hoặc khi đầu ra không phải terminal).
- **Thông báo đẩy thời gian thực**: trên Linux/macOS, khi chờ người dùng chọn menu, client `poll()` đồng thời stdin và socket nên thông báo `210` hiện ngay lập tức. Trên Windows (console không `poll` được), thông báo được hiển thị trước mỗi lần in menu, sau mỗi lệnh, hoặc khi chọn 23.
- Luồng rương tự động: nhận `200 QUESTION|...`, hiển thị câu hỏi, hỏi đáp án và gửi `CHEST_ANSWER`.

---

## 7. Độ bền vững & xử lý tình huống bất thường

Sau khi các module hoàn thành, nhóm chạy các đợt rà soát chéo (review code + viết test tấn công) và sửa các vấn đề sau:

| # | Vấn đề phát hiện | Hậu quả nếu không sửa | Cách khắc phục |
|---|---|---|---|
| 1 | Client không đọc dữ liệu làm `send()` bị chặn | Toàn bộ server treo vì chạy đơn luồng | Socket non-blocking + ngân sách chờ 500 ms/vòng, quá hạn thì ngắt client đó |
| 2 | Dòng lệnh > bộ đệm bị cắt, phần đuôi thành lệnh mới | Thực thi lệnh ngoài ý muốn | Chế độ `discarding`: bỏ cả dòng, báo `400` một lần |
| 3 | Byte `NUL` giữa dòng | Lệnh bị cắt âm thầm | Từ chối với `400` |
| 4 | Mất mạng không có FIN/RST | Phiên "ma" giữ tài khoản, giữ trận | TCP keepalive |
| 5 | Ngắt client ngay trong lúc duyệt mảng `fds` | Bỏ sót / xử lý nhầm sự kiện của client khác | Đánh dấu `closing`, quét ngắt sau vòng duyệt |
| 6 | Cả đội rời mạng giữa trận | Trận treo vĩnh viễn, đội kia bị khóa | Xử bỏ cuộc (L9) |
| 7 | Đội trưởng rời mạng | Đội không thể thách đấu / đầu hàng | Chuyển quyền cho người online, nhận lại khi đăng nhập (L10) |
| 8 | Sửa tàu giữa trận | Trận không bao giờ kết thúc | Chặn sửa tàu & lắp giáp trong trận (L3) |
| 9 | Đội giải tán, đội mới trùng tên "thừa kế" lời thách đấu | Bị kéo vào trận ngoài ý muốn | `battle_on_team_disband` hủy lời mời và báo cho đội nhận |
| 10 | Username / mật khẩu chứa khoảng trắng | Hỏng file `accounts.txt` | Kiểm tra định dạng khi `REGISTER` |
| 11 | `TEAM_LIST` với nhiều đội vượt bộ đệm | Danh sách bị cắt | Bộ đệm phản hồi 8192 byte (`MAX_RESPONSE_LEN`), test với 50 đội |
| 12 | Ghi file lỗi giữa chừng | RAM và file lệch nhau, mất coin | Ghi nguyên tử tmp + rename; hoàn tác trong RAM và trả `500` |
| 13 | Mở rương liên tục để đổi câu hỏi | Chọn được câu dễ | Một câu hỏi mở mỗi lúc (L5) |
| 14 | Thắng do đầu hàng / bỏ cuộc được thưởng | Cày coin bằng tài khoản phụ | Chỉ thưởng khi hạ toàn bộ (L7) |
| 15 | Test ghi đè `data/accounts.txt` của repo, dùng cổng cố định | Test làm bẩn dữ liệu, chạy song song bị xung đột | Mọi bộ test chạy trên bản sao tạm của `data/` và cổng ngẫu nhiên |

---

## 8. Kiểm thử

### 8.1. Phương pháp

Tất cả các bộ test là script Python dùng **socket TCP thật**: mỗi bộ khởi động một server mới trên **bản sao tạm** của thư mục `data/` và **cổng ngẫu nhiên**, đóng vai nhiều client cùng lúc, rồi kiểm tra từng mã phản hồi, nội dung, thông báo `210` nhận được và dữ liệu đã lưu trong `accounts.txt`. `tests/run_all.py` chạy cả 5 bộ và lưu log vào [`docs/test-logs/`](test-logs/).

| Bộ test | Số bước kiểm tra | Nội dung chính |
|---|---|---|
| `test_team.py` | 9 nhóm | 9 lệnh quản lý đội, thông báo `210`, quyền Đội trưởng (`403`), giới hạn 3/3, dọn lời mời chéo đội, chuyển quyền & giải tán |
| `test_economy.py` | 1 kịch bản dài | 3 loại rương (đúng / sai / chưa mở / **chống đổi câu hỏi**), 6 vật phẩm, giới hạn slot, thiếu coin, tham số sửa tàu sai, **lỗi ghi file → `500` và hoàn tác**, dữ liệu còn nguyên sau khi kết nối lại |
| `test_battle.py` | 22 bước | Thách đấu / từ chối / chấp nhận, khóa đội, công thức Armor–HP, 3 vũ khí, hết đạn, tàu bị hạ, cấm sửa tàu trong trận, **thưởng thắng +1000 cho mọi thành viên**, **không thưởng khi đối phương bỏ cuộc**, **đầu hàng** (quyền Đội trưởng, `409` ngoài trận), bỏ cuộc khi rớt mạng / `LOGOUT`, lời mời của đội đã giải tán |
| `test_client.py` | 8 bước | Điều khiển **client thật** qua stdin/stdout: đăng nhập, hiển thị thông báo, định dạng nhiều dòng, luồng rương, kiểm tra đầu vào, **xác nhận đầu hàng**, thoát sạch |
| `test_e2e.py` | 18 bước | (A) kịch bản 3 vs 3 đầy đủ từ đăng ký đến hết trận; (B) mất kết nối giữa trận, đăng nhập lại; (C) dữ liệu phân mảnh từng byte, nhiều lệnh dính nhau, 60 kết nối đồng thời với một nửa ngắt đột ngột; (D) kiểm tra đầu vào độc hại, dòng quá dài bị bỏ trọn, dòng đúng 2046 byte (LF / CRLF) vẫn được nhận, `NUL`, chuyển quyền, 50 đội, **client đọc chậm và client không đọc** (410 KB thông báo đẩy) |

### 8.2. Kết quả

| Nền tảng | Trình biên dịch | Kết quả |
|---|---|---|
| Windows 11 | MinGW-w64 gcc 15.2, `-Wall -Wextra` | 5/5 bộ test **PASSED**, biên dịch không cảnh báo |
| Ubuntu 24.04 (WSL) | gcc 13.3, `-Wall -Wextra -O2` | 5/5 bộ test **PASSED**, biên dịch không cảnh báo |
| Ubuntu 24.04 (WSL) | gcc 13.3, `-fsanitize=address,undefined` | 5/5 bộ test **PASSED**, **0 báo cáo** AddressSanitizer / UBSan |

Log chi tiết: `docs/test-logs/<bộ test>.windows.log` và `docs/test-logs/<bộ test>.linux.log`. Dòng `Khong the luu file accounts.txt: Permission denied` trong log của `test_economy` là **có chủ đích**: bộ test cố tình chặn file tạm để kiểm tra nhánh lỗi `500` và việc hoàn tác.

Một số số liệu đáng chú ý từ test:

- Client đọc chậm (D5a): độ trễ lớn nhất mà người chơi khác phải chịu là **0 ms**.
- Client không đọc (D5b): server đẩy ~410 KB thông báo, sau đó ngắt client đó và **vẫn phản hồi bình thường** với người chơi khác.
- 60 kết nối đồng thời, 30 kết nối bị ngắt đột ngột (C2): server vẫn sống và trạng thái nhất quán.

---

## 9. Hướng dẫn biên dịch, chạy & demo

```bash
# Linux / macOS
make                       # -> ./server, ./client
./server 5500              # Terminal 1
./client 127.0.0.1 5500    # Terminal 2, 3, ...
make test                  # build + chạy toàn bộ kiểm thử, ghi log vào docs/test-logs/

# Windows (MinGW-w64)
mingw32-make
server.exe 5500
client.exe 127.0.0.1 5500
mingw32-make test
```

Tài khoản mẫu: `pilot1` … `pilot6`, mật khẩu `123456` (500 coin mỗi tài khoản).

Kịch bản demo từng bước (2 đội × 3 phi công, mọi chức năng, mất kết nối giữa trận, thưởng thắng, đầu hàng): [`docs/DEMO.md`](DEMO.md).

Bảng menu client:

| Số | Chức năng | Số | Chức năng |
|---|---|---|---|
| 1 | Đăng ký | 13 | Rời đội |
| 2 | Đăng nhập | 14 | Mở rương & trả lời |
| 3 | Đăng xuất | 15 | Mua trang bị |
| 4 | Trạng thái tàu | 16 | Sửa tàu |
| 5 | Tạo đội | 17 | Thách đấu |
| 6 | Danh sách đội | 18 | Nhận thách đấu |
| 7 | Thông tin đội | 19 | Từ chối thách đấu |
| 8 | Mời vào đội | 20 | Xem trận đấu |
| 9 | Nhận lời mời | 21 | Tấn công |
| 10 | Xin vào đội | 22 | Đầu hàng (xác nhận `YES`) |
| 11 | Duyệt vào đội | 23 | Kiểm tra thông báo |
| 12 | Kick thành viên | 0 | Thoát |

---

## 10. Hạn chế & hướng phát triển

| Hạn chế hiện tại | Hướng phát triển |
|---|---|
| Mật khẩu lưu **dạng rõ** trong `accounts.txt`, truyền không mã hóa | Băm mật khẩu có muối (vd. SHA-256 + salt / bcrypt); dùng TLS cho kết nối |
| Đội & trận chỉ nằm trong RAM: server khởi động lại thì mất | Lưu đội vào file riêng; trận đang diễn ra có thể hủy an toàn khi khởi động |
| Mỗi thay đổi ghi lại **toàn bộ** `accounts.txt` (O(số tài khoản)) | Phù hợp quy mô 256 tài khoản; quy mô lớn hơn nên dùng CSDL nhúng (SQLite) |
| Rương không có thời gian hồi; ngân hàng chỉ 25 câu nên người chơi có thể học thuộc | Thêm thời gian hồi theo cấp rương, giới hạn số rương / giờ, mở rộng ngân hàng câu hỏi |
| Trận đấu tự do bắn (không theo lượt) nên ai thao tác nhanh có lợi | Có thể thêm chế độ theo lượt hoặc giới hạn tốc độ bắn (cooldown theo vũ khí) |
| Trên Windows, thông báo đẩy chỉ hiện khi người chơi thao tác (console không `poll` được) | Dùng luồng riêng đọc socket hoặc `WaitForMultipleObjects` trên console handle |
| Client chỉ có giao diện dòng lệnh | Giao diện đồ họa / web dùng lại nguyên giao thức hiện tại |

---

*Tài liệu liên quan:* [README](../README.md) · [Đặc tả giao thức](PROTOCOL.md) · [Kịch bản demo](DEMO.md) · [Phân công](TASK_SPLIT.md) · [Log kiểm thử](test-logs/)
