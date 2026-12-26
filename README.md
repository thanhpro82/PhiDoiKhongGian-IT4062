# PROJECT IT4062 – PHI ĐỘI KHÔNG GIAN (SPACE SQUADRON)

**Đề tài số 18:** Xây dựng ứng dụng trò chơi **"Phi đội không gian"**  
**Sinh viên:** Nguyễn Tuấn Thành – MSSV: 20235833  
**Môn học:** IT4062 – Lập trình mạng (Đại học Bách khoa Hà Nội – HUST)  
**Kiến trúc:** Client – Server thuần C sử dụng TCP Socket + I/O Multiplexing (`poll()`), lưu trữ bằng file văn bản.

---

## Chơi bằng giao diện đồ họa

Cần Node.js 20 trở lên và GCC (trên Windows có thể dùng MSYS2 UCRT64). Tại thư mục gốc của dự án, chạy

```bash
node play.mjs
```

Mở [Space Squadron](http://127.0.0.1:8080) trong trình duyệt. Lệnh trên tự biên dịch server khi cần, chạy TCP server trên cổng 5500 và mở cổng 8080 cho giao diện trên máy này. Không cần cài gói npm. Giữ terminal mở khi chơi, nhấn Ctrl+C để dừng.

1. Chọn **Register** để tạo tài khoản hoặc **Sign in** để đăng nhập. Dùng mật khẩu riêng cho trò chơi vì server hiện lưu mật khẩu dạng văn bản trong `data/accounts.txt`. Tên và mật khẩu không chứa khoảng trắng, tối đa 31 byte mỗi trường.
2. Trong **Chests**, trả lời câu hỏi để kiếm coin. **Shop** bán trang bị và sửa tàu. **Hangar** hiển thị chỉ số hiện tại.
3. Để thử nhiều người trên một máy, mở thêm tab và đăng nhập bằng tài khoản khác. Trong **Squads**, mỗi người có thể tạo đội riêng hoặc tham gia đội qua lời mời, yêu cầu và phê duyệt. Mỗi đội có tối đa ba người.
4. Trong **Battle**, đội trưởng thách đấu đội khác. Đội trưởng bên kia nhận hoặc từ chối. Khi trận đấu bắt đầu, chọn tàu đối phương và nhấn nút tấn công. Có thể quay lại cửa hàng để mua thêm đạn. Tàu hết HP chỉ sửa được khi trận đấu kết thúc.

Nút chuông mở thông báo. Nút thoát cho phép đăng xuất hoặc ngắt kết nối. Mỗi tab có một phiên TCP riêng. Đăng nhập lại sau khi tải lại trang. Coin và chỉ số tàu được lưu trên đĩa. Đội và trận đấu chỉ tồn tại trong thời gian server chạy.

Nếu đã chạy bản TCP server hiện tại trên máy này hoặc một máy khác, dùng `node play.mjs 127.0.0.1 5500 8080` và thay địa chỉ IP, cổng TCP, cổng web theo nhu cầu. Mỗi máy người chơi mở giao diện trên địa chỉ cục bộ của mình. Nếu thử đủ 6 người trên cùng một máy, chia tab giữa hai trình duyệt để tránh giới hạn kết nối HTTP của trình duyệt. Giao thức TCP của dự án dùng văn bản thuần, chỉ nên chạy trên mạng thực hành tin cậy.

## 1. Cấu trúc thư mục dự án

```
Project_PhiDoiKhongGian/
├── play.mjs                    # Khởi chạy server và kết nối trình duyệt với TCP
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
│   │   ├── team.h / team.c     # Tạo đội, mời, xin vào đội, phê duyệt, kick, rời đội
│   │   ├── chest.h / chest.c   # Mở rương Đồng/Bạc/Vàng, nạp câu hỏi & chấm đáp án
│   │   ├── shop.h / shop.c     # Trang bị vũ khí, giáp, nguồn laze & sửa chữa tàu
│   │   └── battle.h / battle.c # Thách đấu đội, chấp nhận thách đấu & chiến đấu
│   └── client/
│       ├── web/                # Giao diện HTML, CSS, JavaScript và đồ họa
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
