# PHÂN CÔNG CÔNG VIỆC NHÓM (3 THÀNH VIÊN)

Project đã được khởi tạo sẵn phần **hạ tầng dùng chung** (`Makefile`, `common/`, `docs/PROTOCOL.md`, `src/server/main.c`, `src/client/main.c` và module mẫu `src/server/auth.c`) để cả 3 thành viên có thể biên dịch, chạy server/client, đăng nhập và phát triển song song trên các file riêng biệt mà **không bị xung đột code (merge conflict)**.

## Trạng thái hoàn thành

| Issue | Nội dung | Phụ trách | File chính | Trạng thái |
|---|---|---|---|---|
| #5 | Vòng đời đội chơi (tạo, tra cứu, rời đội) | Thành (TV1) | `src/server/team.c` | ✅ Hoàn thành (PR #11) |
| #6 | Tuyển quân & quyền Đội trưởng | Thành (TV1) | `src/server/team.c` | ✅ Hoàn thành (PR #11) |
| #7 | Rương kho báu & ngân hàng câu hỏi | Khải (TV2) | `src/server/chest.c`, `data/questions.txt` | ✅ Hoàn thành |
| #8 | Cửa hàng trang bị & sửa chữa tàu | Khải (TV2) | `src/server/shop.c` | ✅ Hoàn thành |
| #9 | Thách đấu đội & quản lý trận đấu | Khánh (TV3) | `src/server/battle.c` | ✅ Hoàn thành |
| #10 | Cơ chế chiến đấu & phân định thắng/thua | Khánh (TV3) | `src/server/battle.c` | ✅ Hoàn thành |
| #4 | Tích hợp, kiểm thử end-to-end & demo | Cả nhóm | `src/client/main.c`, `tests/`, `docs/DEMO.md` | ✅ Hoàn thành |

| — | Chốt luật chơi (thưởng thắng, đầu hàng, chống đổi câu hỏi) & báo cáo | Khánh (TV3) | `battle.c`, `chest.c`, `docs/BAO_CAO.md` | ✅ Hoàn thành |

Chạy `make test` để kiểm chứng toàn bộ (log ở `docs/test-logs/`). Báo cáo tổng hợp: [docs/BAO_CAO.md](BAO_CAO.md).

---

## Thành viên 1 — Hạ tầng mạng, Xác thực & Quản lý Đội chơi
- **File đã khởi tạo làm nền tảng:** `common/*`, `src/server/main.c`, `src/server/auth.c`
- **File cần hoàn thiện (`TODO`):**
  - `src/server/team.c`:
    - `cmd_team_create` — Tạo đội (người tạo là Đội trưởng, tối đa 3 thành viên)
    - `cmd_team_list`, `cmd_team_info` — Xem danh sách đội & thông tin đội
    - `cmd_team_invite`, `cmd_team_accept_invite` — Mời & chấp nhận lời mời vào đội
    - `cmd_team_request`, `cmd_team_approve` — Xin vào đội & Đội trưởng phê duyệt
    - `cmd_team_kick`, `cmd_team_leave` — Kick thành viên & rời đội (chuyển quyền đội trưởng / giải tán đội)
- **Kiểm thử:** Đăng ký 4 tài khoản, tạo đội, mời/xin vào đội, kiểm tra giới hạn 3 người/đội, kick & rời đội.

---

## Thành viên 2 — Hệ thống Kinh tế: Rương kho báu (Quiz) & Cửa hàng / Sửa chữa
- **File cần hoàn thiện (`TODO`):**
  - `src/server/chest.c`:
    - `chest_load_questions` — Đọc ngân hàng câu hỏi từ `data/questions.txt`
    - `cmd_chest_open` — Mở rương Đồng (100c) / Bạc (500c) / Vàng (2000c), trả về câu hỏi
    - `cmd_chest_answer` — Kiểm tra đáp án, cộng coin & lưu vào `data/accounts.txt`
  - `src/server/shop.c`:
    - `cmd_shop_buy` — Mua đạn 30mm (`100c/50v`), pháo laze (`1000c`), bộ nguồn laze (`100c/10 bắn`), tên lửa (`2000c`), giáp cơ bản (`1000c/+500`), giáp tăng cường (`2000c/+1500`); kiểm tra giới hạn tối đa **4 pháo, 4 tên lửa, 2 lớp giáp**
    - `cmd_ship_repair` — Sửa chữa tàu (`1 coin / 1 HP`, tối đa `1000 HP`)
- **Kiểm thử:** Mở đủ 3 loại rương, kiểm tra cộng coin, mua vượt giới hạn slot, mua thiếu coin, sửa tàu.

---

## Thành viên 3 — Thách đấu, Chiến đấu theo đội & Hoàn thiện Client
- **File cần hoàn thiện (`TODO`):**
  - `src/server/battle.c`:
    - `cmd_challenge_send`, `cmd_challenge_accept`, `cmd_challenge_decline` — Gửi, chấp nhận & từ chối lời mời thách đấu giữa 2 đội trưởng
    - `cmd_battle_status` — Xem HP & Armor của tất cả phi thuyền 2 đội
    - `cmd_attack` — Xử lý tấn công (`CANNON30` Dam=10, `LASER` Dam=100, `MISSILE` Dam=800), tính giảm sát thương theo giáp (1 Armor giảm 1 Dam), phát thông báo `210` cho cả 2 đội và kết thúc trận khi toàn bộ phi thuyền một đội có `HP == 0`
  - `src/client/main.c` *(tùy chọn nâng cao)*: Cải thiện giao diện hiển thị bảng trạng thái chiến đấu & thông báo realtime.
- **Kiểm thử:** 2 đội (mỗi đội 2–3 người) thách đấu, bắn đủ 3 loại vũ khí, kiểm tra hấp thụ giáp và kết thúc trận đấu.

---

## Quy trình làm việc Git gợi ý
```bash
# Mỗi thành viên tạo branch riêng từ main:
git checkout -b feat/team      # TV1
git checkout -b feat/economy   # TV2
git checkout -b feat/battle    # TV3
```
Vì mỗi thành viên code trên các file `.c` độc lập và dùng chung đặc tả trong `docs/PROTOCOL.md`, khi merge vào `main` sẽ gần như không có xung đột.
