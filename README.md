# PROJECT IT4062 – PHI ĐỘI KHÔNG GIAN (SPACE SQUADRON)

**Đề tài số 18:** Xây dựng ứng dụng trò chơi **"Phi đội không gian"**  
**Nhóm thực hiện:** Nguyễn Tuấn Thành (Trưởng nhóm – MSSV: 20235833), Khải ([@DXKhai235749](https://github.com/DXKhai235749)), Khánh ([@NamKhanh2128](https://github.com/NamKhanh2128))  
**Môn học:** IT4062 – Lập trình mạng (Đại học Bách khoa Hà Nội – HUST)  
**Kiến trúc:** Client – Server thuần C sử dụng TCP Socket + I/O Multiplexing (`poll()`), lưu trữ bằng file văn bản.

---

## Chơi bằng giao diện đồ họa

Cần Node.js 20 trở lên và GCC (trên Windows có thể dùng MSYS2 UCRT64). Linux cần OpenSSL và thư viện phát triển (Ubuntu/Debian dùng `libssl-dev`). Windows dùng CNG có sẵn. Tại thư mục gốc của dự án, chạy

```bash
node play.mjs
```

Mở [Space Squadron](http://127.0.0.1:8080) trong trình duyệt. Lệnh trên tự biên dịch server khi cần, chạy TCP server trên cổng 5500 và mở cổng 8080 cho giao diện trên máy này. Không cần cài gói npm. Giữ terminal mở khi chơi, nhấn Ctrl+C để dừng.

1. Chọn **Register** để tạo tài khoản hoặc **Sign in** để đăng nhập. Server tự chuyển mật khẩu cũ sang PBKDF2-HMAC-SHA256 với salt ngẫu nhiên, giữ nguyên coin và chỉ số tàu. Dùng mật khẩu riêng cho trò chơi vì đường truyền chưa mã hóa. Tên đăng nhập gồm chữ, số, dấu gạch dưới, gạch nối hoặc dấu chấm. Mật khẩu dùng ký tự ASCII in được, không có khoảng trắng. Mỗi trường có tối đa 31 ký tự.
2. Trong **Chests**, trả lời câu hỏi để kiếm coin. **Shop** bán trang bị và sửa tàu. **Hangar** hiển thị chỉ số hiện tại.
3. Để thử nhiều người trên một máy, mở thêm tab và đăng nhập bằng tài khoản khác. Trong **Squads**, mỗi người có thể tạo đội riêng hoặc tham gia đội qua lời mời, yêu cầu và phê duyệt. Mỗi đội có tối đa ba người.
4. Trong **Battle**, đội trưởng thách đấu đội khác. Mỗi phi công chọn **Ready up** ở **Squads** hoặc **Battle**. Đội trưởng bên kia có 60 giây để nhận hoặc từ chối. Khi trận đấu bắt đầu, chọn tàu đối phương và nhấn nút tấn công. Có thể quay lại cửa hàng để mua thêm đạn. Chỉ có thể sửa tàu và mua giáp sau khi trận đấu kết thúc.

Nút chuông mở thông báo. Nút thoát cho phép đăng xuất hoặc ngắt kết nối. Mỗi tab có một phiên TCP riêng. Khi mất kết nối, giữ nguyên tab để tự vào lại trong 30 giây. Tải lại trang sẽ cần đăng nhập lại. Coin và chỉ số tàu được lưu trên đĩa. Đội và trận đấu chỉ tồn tại trong thời gian server chạy.

Nếu đã chạy bản TCP server hiện tại trên máy này hoặc một máy khác, dùng `node play.mjs 127.0.0.1 5500 8080` và thay địa chỉ IP, cổng TCP, cổng web theo nhu cầu. Mỗi máy người chơi mở giao diện trên địa chỉ cục bộ của mình. Nếu thử đủ 6 người trên cùng một máy, chia tab giữa hai trình duyệt để tránh giới hạn kết nối HTTP của trình duyệt. Giao thức TCP của dự án dùng văn bản thuần, chỉ nên chạy trên mạng thực hành tin cậy.

### Multiplayer on multiple computers

On the host computer, run:

```bash
node play.mjs --lan
```

The terminal prints the available LAN URLs (for example `http://192.168.1.12:8080`). Players on other computers connected to the same network can open that URL in a browser and sign in with separate accounts. Only the host needs Node.js and the game files. Allow TCP port 8080 on the host's private-network firewall if prompted. Keep the host terminal running. For computers on different networks, use an existing trusted private VPN with routing to the host and open its VPN address. Do not expose the HTTP or TCP ports to the public internet: this project uses plaintext transport and credentials.

To connect the shared web gateway to an existing TCP server: `node play.mjs --lan SERVER_IP 5500 8080`.

## 1. Cấu trúc thư mục dự án

```
PhiDoiKhongGian-IT4062/
├── play.mjs                    # Khởi chạy server và kết nối trình duyệt với TCP
├── Makefile                    # make -> ./server, ./client ; make test -> chạy toàn bộ kiểm thử
├── README.md                   # Tổng quan kiến trúc, luật chơi, hướng dẫn chạy
├── docs/
│   ├── PROTOCOL.md             # Đặc tả giao thức tầng ứng dụng (Client <-> Server)
│   ├── DEMO.md                 # Kịch bản demo từng bước (2 đội x 3 phi công, mất kết nối giữa trận)
│   ├── TASK_SPLIT.md           # Phân công công việc & trạng thái các issue
│   └── test-logs/              # Log kết quả chạy kiểm thử trên Linux / Windows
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
│   │   ├── team.h / team.c     # Tạo đội, mời, xin vào đội, phê duyệt, kick, rời đội   (Thành – #5, #6)
│   │   ├── chest.h / chest.c   # Rương Đồng/Bạc/Vàng, nạp câu hỏi & chấm đáp án      (Khải – #7)
│   │   ├── shop.h / shop.c     # Vũ khí, giáp, nguồn laze & sửa chữa tàu              (Khải – #8)
│   │   └── battle.h / battle.c # Thách đấu, quản lý trận, chiến đấu & thắng/thua       (Khánh – #9, #10)
│   └── client/
│       ├── web/                # Giao diện HTML, CSS, JavaScript và đồ họa
│       └── main.c              # Client CLI theo menu, hiển thị thông báo đẩy realtime
└── tests/
    ├── run_all.py              # Chạy mọi bộ test & ghi log vào docs/test-logs/
    ├── test_team.py            # Module đội chơi
    ├── test_economy.py         # Rương & cửa hàng
    ├── test_battle.py          # Thách đấu & chiến đấu
    ├── test_client.py          # Điều khiển client thật qua menu
    ├── test_ui.py              # Kiểm thử cổng kết nối giao diện web
    └── test_e2e.py             # Kịch bản tích hợp end-to-end (issue #4)
```

---

## 2. Tóm tắt luật chơi & Thông số kỹ thuật

- **Đội chơi:** Tối đa **3 người chơi / đội**, mỗi người chỉ thuộc 1 đội. Người tạo đội là **Đội trưởng** (có quyền mời, phê duyệt yêu cầu vào đội, đuổi thành viên, gửi/chấp nhận/từ chối thách đấu). Đội trưởng rời đội → quyền chuyển cho thành viên kế tiếp; đội không còn ai → giải tán.
- **Phi thuyền khởi đầu:**
  - `HP = 1000` (tối đa `1000`), `Armor = 0`
  - `1` khẩu pháo tự động 30mm với `50` viên đạn (`Dam = 200` / viên)
  - Giới hạn trang bị: tối đa **4 khẩu pháo** (tổng pháo 30mm + pháo laze), **4 tên lửa**, **2 lớp giáp**.
- **Rương kho báu (Quiz):** trả lời đúng câu hỏi (không phân biệt hoa thường) để nhận thưởng
  - Rương Đồng (`BRONZE`): `+100 coin`
  - Rương Bạc (`SILVER`): `+500 coin`
  - Rương Vàng (`GOLD`): `+2000 coin`
  - Mỗi lúc chỉ có 1 câu hỏi đang mở: phải trả lời trước khi mở rương khác (chống đổi câu hỏi). Trả lời sai thì mất rương.
- **Cửa hàng & Sửa chữa:**
  - Đạn pháo tự động 30mm: `100 coin / thùng 50 viên`
  - Pháo laze (`Dam = 400`): `1000 coin / khẩu`
  - Bộ nguồn pháo laze (`10` lần bắn, cần có pháo laze): `100 coin / bộ`
  - Tên lửa (`Dam = 950`): `2000 coin / quả`
  - Giáp cơ bản (`Armor = 500`): `1000 coin`
  - Giáp tăng cường (`Armor = 1500`): `2000 coin`
  - Sửa chữa tàu: `1 coin / 1 HP`
- **Chiến đấu:**
  - Đội trưởng gửi lời thách đấu, đội trưởng đối phương chấp nhận hoặc từ chối. Cả 2 đội bị khóa thành viên trong suốt trận.
  - Chỉ hỗ trợ **1v1, 2v2, 3v3**. Hai đội phải có cùng số thành viên khi thách đấu và khi chấp nhận. Tất cả phi công phải trực tuyến, đã sẵn sàng và có HP lớn hơn 0 khi bắt đầu trận. Nếu thay đổi đội hình trước khi chấp nhận, phải cân bằng lại số thành viên hoặc từ chối lời mời.
  - Mỗi lệnh `ATTACK` bắn 1 phát: `CANNON30` tốn 1 viên đạn, `LASER` tốn 1 lần bắn nguồn laze, `MISSILE` tốn 1 quả tên lửa.
  - Turn-based PvP: the challenging team acts first. Teams alternate, rotating through living online pilots. The active pilot has 12 seconds to fire once or use `BATTLE_PASS`; timeout automatically advances the turn. Out-of-turn attacks and passes are rejected. Disconnected ships remain valid targets.
  - 1 điểm `Armor` hấp thụ (và bị tiêu hao) 1 điểm `Dam`; sát thương dư trừ vào `HP` (không âm).
  - Phi thuyền `HP == 0` bị hạ: không thể bắn và không bị nhắm bắn. Đội nào bị hạ toàn bộ phi thuyền trước sẽ **thua cuộc**.
  - **Thưởng chiến thắng:** hạ toàn bộ đối phương → **mỗi thành viên** đội thắng nhận **+1000 coin**. Thắng do đối phương bỏ cuộc / đầu hàng không có thưởng.
  - Đội trưởng có thể **đầu hàng** (`BATTLE_SURRENDER`) để kết thúc trận sớm.
  - Trong trận không được sửa tàu hoặc lắp giáp (vẫn được mua đạn / vũ khí để tiếp tế).
  - Khi đội không còn tàu sống trực tuyến, server xử bỏ cuộc nếu không còn phiên nào được khôi phục. Phiên web có 30 giây sau khi server phát hiện mất kết nối. Đăng xuất chủ động hủy quyền khôi phục.
  - Kết quả mỗi phát bắn được thông báo realtime (`210`) cho cả 2 đội và lưu vào `data/accounts.txt`.

Chi tiết lệnh, mã phản hồi và mẫu thông báo: xem [docs/PROTOCOL.md](docs/PROTOCOL.md).

---

## 3. Hướng dẫn biên dịch & chạy thử

### Linux / macOS
```bash
make                          # Biên dịch -> ./server và ./client (gcc -Wall -Wextra -O2)
./server 5500                 # Terminal 1: Khởi động Server
./client 127.0.0.1 5500       # Terminal 2, 3, ...: Khởi động các Client
make test                     # Build + chạy toàn bộ kiểm thử (cần python3)
make clean                    # Dọn dẹp file biên dịch
```

### Windows (MinGW-w64)
```bash
mingw32-make                  # -> server.exe, client.exe
server.exe 5500
client.exe 127.0.0.1 5500
mingw32-make test
```

Nếu MinGW cũ báo `readdir: Invalid argument` khi đường dẫn có dấu tiếng Việt, dùng đường dẫn ngắn trong PowerShell.

```powershell
$short = (New-Object -ComObject Scripting.FileSystemObject).GetFolder($PWD.Path).ShortPath
make -C $short
```

Tài khoản mẫu: `pilot1` … `pilot6`, mật khẩu `123456` (500 coin mỗi tài khoản).

> Lưu ý: tài khoản & phi thuyền được lưu bền vững trong `data/accounts.txt`; đội chơi và trận đấu chỉ tồn tại trong bộ nhớ khi server đang chạy.

---

## 4. Demo & Kiểm thử

- **Báo cáo chi tiết đồ án:** [docs/BAO_CAO.md](docs/BAO_CAO.md) – kiến trúc, giao thức, luật chơi chốt, cài đặt, kiểm thử.
- **Kịch bản demo từng bước:** [docs/DEMO.md](docs/DEMO.md) – 2 đội × 3 phi công, toàn bộ chức năng và tình huống mất kết nối giữa trận.
- **Kiểm thử tự động:** `make test` chạy 7 bộ test qua TCP thật (mỗi bộ khởi động server trên bản sao tạm của `data/` và cổng ngẫu nhiên, không làm thay đổi dữ liệu repo):

| Bộ test | Phạm vi |
|---|---|
| `test_team.py` | 9 lệnh quản lý đội, thông báo `210`, các trường hợp biên |
| `test_economy.py` | 3 loại rương, 6 vật phẩm, giới hạn slot, thiếu coin, sửa tàu, lỗi ghi file |
| `test_battle.py` | Thách đấu, công thức Armor/HP, 3 loại vũ khí, thắng/thua, thưởng chiến thắng, đầu hàng, bỏ cuộc khi mất kết nối |
| `test_client.py` | Điều khiển client CLI thật qua stdin/stdout |
| `test_sessions.py` | Chuyển dữ liệu, giới hạn đăng nhập, phòng chờ và nối lại trận |
| `test_ui.py` | Cổng web, chế độ LAN và thời gian mỗi lượt |
| `test_e2e.py` | Kịch bản tích hợp 3 vs 3 đầy đủ, mất kết nối giữa trận, dữ liệu phân mảnh, 60 kết nối đồng thời |

- Kiểm tra riêng thời hạn bằng `python tests/test_expiry.py` (khoảng 1 phút). Chạy `python tests/browser_recovery.py` với Python Playwright và Chromium để thử tắt rồi mở cổng web giữa trận.
- **Log kết quả cũ:** [docs/test-logs/](docs/test-logs/) (Linux – gcc 13, Windows – MinGW gcc 15). Toàn bộ test cũng được chạy với server biên dịch bằng `-fsanitize=address,undefined` trên Linux, không phát hiện lỗi bộ nhớ (server không cấp phát động).
