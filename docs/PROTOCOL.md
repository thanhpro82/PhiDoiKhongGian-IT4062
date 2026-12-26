# ĐẶC TẢ GIAO THỨC TẦNG ỨNG DỤNG – PHI ĐỘI KHÔNG GIAN

Giao thức chạy trên **TCP**, định dạng dòng văn bản kết thúc bằng `\n` (`LF`), các tham số phân cách bởi khoảng trắng (hoặc `|` đối với nội dung câu hỏi).

## 1. Quy ước mã phản hồi từ Server

| Mã | Ý nghĩa |
|---|---|
| `200` | Thành công (kèm thông báo / dữ liệu) |
| `201` | Tạo mới thành công (đăng ký, tạo đội) |
| `210` | Thông báo đẩy (Push notification: lời mời, thách đấu, kết quả bắn) |
| `220` | Lời chào khi kết nối |
| `221` | Ngắt kết nối thành công |
| `400` | Sai cú pháp lệnh hoặc tham số không hợp lệ |
| `401` | Chưa đăng nhập hoặc sai mật khẩu |
| `403` | Không đủ quyền (không phải đội trưởng) hoặc không đủ tài nguyên/coin |
| `404` | Không tìm thấy tài khoản / đội / mục tiêu / rương |
| `409` | Xung đột trạng thái (tài khoản đã tồn tại, đã có đội, đội đã đầy, đang chiến đấu) |
| `500` | Không lưu được dữ liệu. Server hoàn tác thay đổi của giao dịch. |

---

## 2. Danh sách lệnh Client → Server

### 2.1. Xác thực (Auth)
- `REGISTER <username> <password>` — Đăng ký tài khoản mới
- `LOGIN <username> <password>` — Đăng nhập
- `LOGOUT` — Đăng xuất
- `STATUS` — Xem thông tin tàu (HP, Armor, Coin, vũ khí, đội hiện tại)
- `QUIT` — Thoát kết nối

### 2.2. Quản lý đội chơi (Team)
- `TEAM_CREATE <team_name>` — Tạo đội mới (người tạo thành đội trưởng)
- `TEAM_LIST` — Liệt kê tất cả các đội hiện có
- `TEAM_LIST UI` — Dạng rút gọn cho giao diện. Sau `200 TEAMS` là các nhóm 7 trường cách nhau bằng khoảng trắng, theo thứ tự `name leader member_count in_battle invited requested challenged`. Bốn trường cuối là cờ 0/1 cho biết đội đang đấu, đã mời người xem, đã nhận yêu cầu gia nhập của người xem, hoặc đã nhận thách đấu từ đội của người xem. Không có nhóm nào nếu danh sách trống.
- `TEAM_INFO` — Xem danh sách thành viên, lời mời & yêu cầu vào đội của mình
- `TEAM_INVITE <username>` — *(Đội trưởng)* Gửi lời mời vào đội cho người chơi khác
- `TEAM_ACCEPT_INVITE <team_name>` — Chấp nhận lời mời vào đội
- `TEAM_REQUEST <team_name>` — Gửi đề nghị xin gia nhập đội
- `TEAM_APPROVE <username>` — *(Đội trưởng)* Phê duyệt đề nghị gia nhập của `<username>`
- `TEAM_KICK <username>` — *(Đội trưởng)* Xóa `<username>` khỏi đội
- `TEAM_LEAVE` — Rời khỏi đội hiện tại

### 2.3. Rương kho báu & Câu hỏi (Chest / Quiz)
- `CHEST_OPEN <BRONZE|SILVER|GOLD>` — Mở rương tương ứng, Server trả về câu hỏi:
  `200 QUESTION|<tier>|<reward>|<question_text>`
- `CHEST_ANSWER <answer>` — Trả lời câu hỏi đang mở để nhận coin (`100` / `500` / `2000`)

### 2.4. Cửa hàng & Sửa chữa (Shop)
- `SHOP_BUY <item>` — Mua trang bị cho phi thuyền:
  - `AMMO30` — 100 coin / thùng 50 viên đạn 30mm
  - `LASER` — 1000 coin / 1 khẩu pháo laze (tính vào giới hạn 4 pháo)
  - `POWER` — 100 coin / 1 bộ nguồn laze (10 lần bắn)
  - `MISSILE` — 2000 coin / 1 quả tên lửa (tối đa 4 tên lửa)
  - `ARMOR_BASIC` — 1000 coin / giáp cơ bản (+500 Armor, tối đa 2 lớp giáp)
  - `ARMOR_REINFORCED` — 2000 coin / giáp tăng cường (+1500 Armor, tối đa 2 lớp giáp)
- `SHIP_REPAIR <hp_amount>` — Sửa chữa tàu (1 coin / 1 HP, không vượt quá 1000 HP)

### 2.5. Thách đấu & Chiến đấu (Challenge & Battle)
- `CHALLENGE_SEND <target_team>` — *(Đội trưởng)* Gửi lời mời thách đấu tới `<target_team>`
- `CHALLENGE_ACCEPT <from_team>` — *(Đội trưởng)* Chấp nhận lời mời thách đấu, bắt đầu trận đấu
- `CHALLENGE_DECLINE <from_team>` — *(Đội trưởng)* Từ chối lời mời thách đấu
- `BATTLE_STATUS` — Xem trạng thái trận đấu hiện tại (HP/Armor của 2 đội)
- `ATTACK <target_username> <CANNON30|LASER|MISSILE>` — Tấn công phi thuyền đối phương

Mỗi đội chỉ nhận một thách đấu chờ xử lý tại một thời điểm. Khi bắt đầu trận, mỗi bên phải có ít nhất một tàu còn HP. Server xóa các thách đấu khác liên quan đến hai đội. Khi giáp về 0, tàu được giải phóng các ô giáp. Tàu hết HP phải đợi kết thúc trận mới có thể sửa.

Phản hồi `200 BATTLE_STATUS` gồm hai nhóm liên tiếp. Mỗi nhóm gồm tên đội, số thành viên và một bộ `username hp armor` cho mỗi thành viên. Ví dụ khi đội Blue có một tàu và đội Red có hai tàu

```text
200 BATTLE_STATUS Blue 1 pilot1 1000 500 Red 2 pilot2 800 0 pilot3 0 0
```

Các thông báo có thể đến trước phản hồi của lệnh đang chờ. Client đọc tiếp sau mỗi dòng `210`.

| Thông báo | Người nhận |
|---|---|
| `210 CHALLENGE <team> challenges your squad!` | Đội trưởng bên nhận |
| `210 BATTLE_START <team1> vs <team2>` | Cả hai đội |
| `210 HIT <source> <target> <weapon> <hp_lost> <armor_lost> HP <hp> Armor <armor>` | Cả hai đội |
| `210 BATTLE_END <winner> defeated <loser>` | Cả hai đội |
