# PROJECT IT4062 – PHI ĐỘI KHÔNG GIAN (SPACE SQUADRON)

**Đề tài số 18:** Xây dựng ứng dụng trò chơi **"Phi đội không gian"**  
**Sinh viên:** Nguyễn Tuấn Thành – MSSV: 20235833  
**Môn học:** IT4062 – Lập trình mạng (Đại học Bách khoa Hà Nội – HUST)  
**Kiến trúc:** Client – Server thuần C sử dụng TCP Socket + I/O Multiplexing (`poll()`), lưu trữ bằng file văn bản.

---

## 1. Cấu trúc thư mục dự án

```
Project_PhiDoiKhongGian/
├── Makefile                    # Biên dịch toàn bộ project -> server, client
├── README.md                   # Tổng quan kiến trúc, luật chơi, hướng dẫn chạy
├── docs/
│   ├── PROTOCOL.md             # Đặc tả giao thức tầng ứng dụng (Client <-> Server)
│   └── TASK_SPLIT.md           # Phân công công việc cho nhóm 3 thành viên
├── data/
│   ├── accounts.txt            # Cơ sở dữ liệu tài khoản người chơi & chỉ số tàu
│   └── questions.txt           # Ngân hàng câu hỏi cho Rương Đồng / Bạc / Vàng
├── common/
│   ├── compat.h                # Lớp tương thích Socket & poll() cho Linux / Windows
│   ├── protocol.h              # Hằng số giao thức, mã phản hồi và thông số game
│   └── models.h                # Cấu trúc dữ liệu: Ship, User, Team, Question, Match
├── src/
│   ├── server/
│   │   ├── main.c              # TCP Server event loop dùng poll() & bộ định tuyến lệnh
│   │   ├── auth.h / auth.c     # Đăng ký, đăng nhập, đăng xuất, lưu/nạp accounts.txt
│   │   ├── team.h / team.c     # [TODO - TV1] Tạo đội, mời, xin vào đội, phê duyệt, kick, rời đội
│   │   ├── chest.h / chest.c   # [TODO - TV2] Mở rương Đồng/Bạc/Vàng, nạp câu hỏi & chấm đáp án
│   │   ├── shop.h / shop.c     # [TODO - TV2] Trang bị vũ khí, giáp, nguồn laze & sửa chữa tàu
│   │   └── battle.h / battle.c # [TODO - TV3] Thách đấu đội, chấp nhận thách đấu & chiến đấu
│   └── client/
│       └── main.c              # Client CLI tương tác theo menu đầy đủ các chức năng
```

---

## 2. Tóm tắt luật chơi & Thông số kỹ thuật

- **Đội chơi:** Tối đa **3 người chơi / đội**. Người tạo đội là **Đội trưởng** (có quyền mời, phê duyệt yêu cầu vào đội, đuổi thành viên, gửi/chấp nhận thách đấu).
- **Phi thuyền khởi đầu:**
  - `HP = 1000` (tối đa `1000`), `Armor = 0`
  - `1` khẩu pháo tự động 30mm với `50` viên đạn (`Dam = 10` / viên)
  - Giới hạn trang bị: tối đa **4 khẩu pháo** (tổng pháo 30mm + pháo laze), **4 tên lửa**, **2 lớp giáp**.
- **Rương kho báu (Quiz):**
  - Rương Đồng (`BRONZE`): `+100 coin`
  - Rương Bạc (`SILVER`): `+500 coin`
  - Rương Vàng (`GOLD`): `+2000 coin`
- **Cửa hàng & Sửa chữa:**
  - Đạn pháo tự động 30mm: `100 coin / thùng 50 viên`
  - Pháo laze (`Dam = 100`): `1000 coin / khẩu`
  - Bộ nguồn pháo laze (`10` lần bắn): `100 coin / bộ`
  - Tên lửa (`Dam = 800`): `2000 coin / quả`
  - Giáp cơ bản (`Armor = 500`): `1000 coin`
  - Giáp tăng cường (`Armor = 1500`): `2000 coin`
  - Sửa chữa tàu: `1 coin / 1 HP`
- **Chiến đấu:** 1 điểm `Armor` giảm 1 điểm `Dam` khi bị bắn (sát thương dư trừ vào `HP`). Đội nào bị hạ toàn bộ phi thuyền (`HP == 0`) trước sẽ thua cuộc.

---

## 3. Hướng dẫn biên dịch & chạy thử

```bash
# Biên dịch server và client
make

# Terminal 1: Khởi động Server
./server 5500

# Terminal 2, 3, ...: Khởi động các Client
./client 127.0.0.1 5500
```

Dọn dẹp file biên dịch:
```bash
make clean
```
