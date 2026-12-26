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

### Quy tắc khung dòng & kết nối
- Mỗi lệnh là 1 dòng kết thúc bằng `\n` (chấp nhận `\r\n`), tối đa **2046 byte** (không tính `\r\n`). Dòng dài hơn bị bỏ qua **toàn bộ** và Server trả `400 Dong lenh qua dai!`; dòng chứa byte `NUL` bị trả `400`.
- Một dòng phản hồi của Server dài tối đa **8192 byte** (`MAX_RESPONSE_LEN`), các trường cách nhau bởi ` | `.
- Client không đọc dữ liệu (hoặc đọc quá chậm: Server phải chờ gửi quá 500 ms trong một vòng `poll()`) sẽ bị Server ngắt kết nối để không ảnh hưởng người chơi khác. Server bật TCP keepalive để phát hiện kết nối chết.

---

## 2. Danh sách lệnh Client → Server

### 2.1. Xác thực (Auth)
- `REGISTER <username> <password>` — Đăng ký tài khoản mới (username 1–31 ký tự gồm chữ, số, `_`, `-`, `.`; password 1–31 ký tự không có khoảng trắng — sai quy tắc → `400`)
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

> Khi Đội trưởng rời đội, quyền được chuyển cho thành viên **đang trực tuyến** đầu tiên (nếu không ai trực tuyến: thành viên đầu tiên). Khi Đội trưởng mất kết nối / đăng xuất mà còn thành viên trực tuyến, quyền cũng được chuyển và cả đội nhận thông báo `210`. Khi một thành viên đăng nhập lại mà Đội trưởng đang ngoại tuyến, người vừa đăng nhập trở thành Đội trưởng.

### 2.3. Rương kho báu & Câu hỏi (Chest / Quiz)
- `CHEST_OPEN <BRONZE|SILVER|GOLD>` — Mở rương tương ứng, Server trả về câu hỏi:
  `200 QUESTION|<tier>|<reward>|<question_text>`
- `CHEST_ANSWER <answer>` — Trả lời câu hỏi đang mở để nhận coin (`100` / `500` / `2000`)

> Mỗi phiên chỉ có **1 câu hỏi đang mở**: phải `CHEST_ANSWER` trước khi mở rương khác (`409` nếu mở tiếp — chống "đổi câu hỏi" để chọn câu dễ). Trả lời sai thì mất rương (không bị trừ coin); đăng xuất cũng hủy câu hỏi đang mở. Đáp án không phân biệt hoa/thường và bỏ khoảng trắng hai đầu. Được phép mở rương cả trong trận đấu để kiếm coin tiếp tế.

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
- `BATTLE_STATUS UI` — Trả về `200 BATTLE_STATUS` và hai nhóm liên tiếp, cách nhau bằng khoảng trắng. Mỗi nhóm gồm tên đội, số thành viên, rồi một bộ `username hp armor` cho mỗi thành viên.
- Cuối phản hồi có `ARENA <id> <seq>`. Lệnh này đồng thời đăng ký nhận `210 FRAME` cho đến hết trận hoặc ngắt kết nối.
- `INPUT <id> <seq> <dx> <dy> <aimX> <aimY> <weapon> <fire>` — Mỗi trục chuyển động nhận −1, 0 hoặc 1. Điểm ngắm nằm trong bản đồ 1200 × 640. Vũ khí 1/2/3 tương ứng pháo 30 mm, laze, tên lửa. Giữ bắn bằng 1, nhả bằng 0. Trả `200 INPUT` khi nhận điều khiển, `400` nếu sai định dạng, `409` nếu sai trận hoặc số thứ tự không tăng, `403` nếu bị hạ. Máy chủ dừng chuyển động và bắn sau 300 ms thiếu tín hiệu.
- `210 FRAME id tick pilot... | shot...` — Thứ tự tàu như `BATTLE_STATUS UI`. Mỗi tàu có `x,y,dx,dy,aimX,aimY,hp,armor,ammo,power,missiles,seq,readyTick`. Mỗi viên đạn có `ownerIndex,weapon,x,y,10vx,10vy`, chỉ số bắt đầu từ 0, vận tốc tính bằng pixel mỗi bước nhân 10. Bước âm là đếm ngược.
- `ATTACK <target_username> <CANNON30|LASER|MISSILE>` — CLI nhắm đến vị trí hiện tại của mục tiêu. `200 ATTACK queued.` xác nhận xếp lệnh bắn, mục tiêu có thể né.
- `BATTLE_SURRENDER` — *(Đội trưởng)* Đầu hàng: trận kết thúc ngay, đội đối phương thắng (`409` nếu không trong trận, `403` nếu không phải Đội trưởng)

#### Luật thách đấu & chiến đấu
- Chỉ hỗ trợ **1v1, 2v2, 3v3**. `CHALLENGE_SEND` và `CHALLENGE_ACCEPT` trả `409` nếu số thành viên hai đội khác nhau. Khi chấp nhận, mọi thành viên của cả hai đội phải trực tuyến và còn HP; nếu không trả `409`, lời mời vẫn chờ xử lý. Trận đã bắt đầu vẫn áp dụng luật mất kết nối và bị hạ như trước.
- Chỉ **Đội trưởng** được gửi / chấp nhận / từ chối thách đấu (`403` nếu không phải). Cả hai đội phải đang rảnh (`409` nếu đang trong trận) và còn ít nhất 1 phi thuyền có `HP > 0` khi gửi lời mời.
- Mỗi đội chỉ giữ **1 lời mời thách đấu chờ duyệt** (hiển thị trong `TEAM_INFO`). Lời mời bị hủy tự động khi trận đấu bắt đầu hoặc khi đội gửi giải tán.
- Vũ khí: `CANNON30` (cần pháo 30mm, tốn 1 viên `ammo30`, `Dam = 10`), `LASER` (cần pháo laze, tốn 1 lần bắn `laser_charges`, `Dam = 100`), `MISSILE` (tốn 1 quả tên lửa, `Dam = 800`). Thiếu vũ khí/đạn → `403`.
- Một bước mô phỏng dài 20 ms. Tàu bay tối đa 300 px/s trong nửa bản đồ của đội. Pháo 30 mm hồi sau 120 ms, laze sau 440/360/280 ms với 1/2/3 khẩu, tên lửa sau 1100 ms. Đổi vũ khí vẫn phải chờ hồi. Đạn trượt cũng tiêu hao.
- Khi mọi tàu còn sống và trực tuyến đều hết đạn khả dụng, máy chủ chờ hết đạn trên bản đồ rồi so tổng HP, bỏ qua giáp. Điểm bằng nhau hoặc cùng bị hạ trong một bước thì hòa. Đội còn tàu nhưng không còn phi công sống trực tuyến bị xử bỏ cuộc.
- Sát thương: mỗi điểm `Armor` hấp thụ (và bị tiêu hao) 1 điểm `Dam`, phần dư trừ vào `HP` (không âm). Khi `Armor` về 0, số lớp giáp được reset để có thể mua lại giáp.
- Phi thuyền `HP == 0` là **đã bị hạ**: không thể bắn (`403`) và không thể bị nhắm bắn (`409`). Chỉ được bắn phi thuyền thuộc đội đối phương trong cùng trận (`400` nếu cùng đội, `404` nếu không thuộc trận).
- Trong trận: **không được** `SHIP_REPAIR` hay mua giáp (`409`); vẫn được mua đạn, pháo laze, bộ nguồn và tên lửa để tiếp tế. Không được rời đội / kick / mời / duyệt thành viên.
- Trạng thái tàu được lưu vào `data/accounts.txt` sau mỗi phát bắn.
- Đội bị hạ toàn bộ phi thuyền thua; trận kết thúc, cả 2 đội được mở khóa (`match_id = -1`).
- **Thưởng chiến thắng:** khi hạ toàn bộ phi thuyền đối phương, **mỗi thành viên** đội thắng (kể cả tàu đã bị hạ hoặc đang ngoại tuyến) nhận **+1000 coin** (`REWARD_BATTLE_WIN`), lưu cùng lần ghi file của phát bắn cuối. Thắng do đối phương bỏ cuộc / đầu hàng **không có thưởng** (chống dựng đội ảo để "cày" coin).
- Nếu **toàn bộ phi công** của một đội ngắt kết nối hoặc `LOGOUT` giữa trận, đội đó bị xử **bỏ cuộc** và đối phương thắng. Nếu cả hai đội đều không còn ai trực tuyến, trận bị hủy.
- Đội trưởng có thể `BATTLE_SURRENDER` để kết thúc trận sớm (ví dụ khi đội hết đạn và không đủ coin tiếp tế).

#### Thông báo đẩy (`210`) của module chiến đấu

Các thông báo có thể đến trước phản hồi của lệnh đang chờ. Client đọc tiếp sau mỗi dòng `210`.
| Sự kiện | Người nhận | Mẫu |
|---|---|---|
| Cập nhật bản đồ | Phiên đã đăng ký | `210 FRAME id tick ...` mỗi 40 ms |
| Lời mời thách đấu | Toàn bộ đội bị thách đấu | `210 CHALLENGE \| Doi 'A' (Doi truong: x) thach dau doi 'B'! ...` |
| Từ chối / hủy lời mời | Đội trưởng liên quan | `210 CHALLENGE \| Doi 'B' da tu choi loi moi thach dau cua doi 'A'.` |
| Bắt đầu trận | Cả 2 đội (trừ người chấp nhận) | `210 BATTLE_START \| Tran #N: Doi 'A' vs Doi 'B' bat dau! ...` |
| Trúng đích | Cả 2 đội | `210 BATTLE_HIT \| shooter victim weapon armorLost hpLost hpRemaining` |
| Phi công rời mạng | Cả 2 đội | `210 BATTLE \| Phi cong 'x' (Doi 'A') da roi mang trong tran #N.` |
| Hạ toàn bộ | Cả 2 đội | `210 BATTLE_END \| Tran #0 ELIMINATION HP 500-0 \| Doi 'A' CHIEN THANG! +1000 coin` |
| Hết đạn | Cả 2 đội | `210 BATTLE_END \| Tran #0 AMMO HP 800-800 \| DRAW` |
| Kết thúc trận (bỏ cuộc) | Cả 2 đội | `210 BATTLE_END \| Tran #N ket thuc: Doi 'B' bo cuoc (tat ca phi cong roi mang). Doi 'A' CHIEN THANG!` |
| Kết thúc trận (đầu hàng) | Cả 2 đội | `210 BATTLE_END \| Tran #N ket thuc: Doi 'B' dau hang. Doi 'A' CHIEN THANG! (Thang do doi phuong dau hang khong duoc thuong coin.)` |
