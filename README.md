# Phi đội không gian (Space Squadron)

**IT4062 – Lập trình mạng, Đại học Bách khoa Hà Nội · Đề tài 18**  
**Nhóm:** Nguyễn Tuấn Thành (20235833) · Đặng Xuân Khải (20235749) · Nguyễn Đức Nam Khánh (20235755)

Trò chơi chiến thuật theo lượt cho nhiều người: lập đội tối đa ba phi công, trả lời câu hỏi lập trình mạng để kiếm coin, mua trang bị, rồi thách đấu đội khác. Server viết bằng C trên TCP socket. Chơi bằng trình duyệt hoặc bằng client dòng lệnh.

Mỗi lượt chỉ có 12 giây và mọi người chơi chung một server, nên **trận đấu không được đứng lại vì bất cứ ai**. Vòng lặp chính không bao giờ chờ ai; việc nào phải chờ thì đưa ra ngoài: băm mật khẩu ở luồng phụ, còn hồ sơ, khán đài, mã hóa kế hoạch, tìm server và kho báo cáo là năm dịch vụ chạy kèm. Cách giải cho từng tình huống: [docs/NETWORKING.md](docs/NETWORKING.md).

## 1. Chạy thử

| Hệ điều hành | Cần cài |
|---|---|
| Ubuntu / Debian | `sudo apt install build-essential libssl-dev python3` |
| Windows | [MSYS2](https://www.msys2.org), trong cửa sổ UCRT64 chạy `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-make`, rồi thêm `C:\msys64\ucrt64\bin` vào `PATH`. Python 3.10 trở lên nếu muốn chạy kiểm thử |
| Cả hai, để chơi bằng trình duyệt | Node.js 18.14 trở lên, không cần gói npm nào |

**Bằng trình duyệt.** Tại thư mục gốc của dự án:

```bash
node play.mjs
```

rồi mở <http://127.0.0.1:8080>. Lệnh này tự biên dịch server khi cần và chạy nó ở cổng 5500. Mỗi tab là một người chơi. Nhấn Ctrl+C để dừng.

**Bằng client dòng lệnh.**

```bash
make -j4                      # Windows: mingw32-make -j4
./server 5500                 # Windows: .\server.exe 5500
./client 127.0.0.1 5500       # Windows: .\client.exe 127.0.0.1 5500; mỗi cửa sổ là một người chơi
```

Có sẵn sáu tài khoản `pilot1` … `pilot6`, mật khẩu `123456`, mỗi tài khoản 500 coin; các tài khoản khác trong `data/accounts.txt` là của nhóm lúc chơi thử. Muốn thử trọn một trận 3 đấu 3 thì đi theo [docs/DEMO.md](docs/DEMO.md).

## 2. Chơi trên nhiều máy

| Cách | Máy chủ | Các máy khác |
|---|---|---|
| Trình duyệt | `node play.mjs --lan` | mở địa chỉ `http://…:8080` mà máy chủ in ra, không cần cài gì |
| Dòng lệnh | `./server 5500` | `./client --find` để tự tìm server trong mạng LAN, hoặc `./client <địa chỉ IP> 5500` |
| Cả hai cùng lúc | `./server 5500` và `node play.mjs --lan 127.0.0.1 5500 8080` | chọn một trong hai cách trên |

**Chơi qua Internet** thì dùng VPN, ví dụ [Tailscale](https://tailscale.com/download): mọi máy đăng nhập vào cùng một mạng Tailscale, rồi mở địa chỉ `http://100.…:8080` mà máy chủ in ra, hoặc chạy `./client 100.… 5500`. `--find` chỉ tìm trong mạng LAN, không đi qua VPN.

Nếu tường lửa hỏi, cho phép TCP 8080 (web), TCP 5500 – 5503 và UDP 5504 – 5505 (dòng lệnh) trong mạng riêng. Đường truyền chưa mã hóa, kể cả mật khẩu: chỉ chơi trong mạng tin cậy hoặc qua VPN, và dùng mật khẩu riêng cho trò chơi.

## 3. Luật chơi

- **Đội** tối đa 3 người. Đội trưởng mời, duyệt, loại thành viên và thách đấu. Hai đội phải bằng quân số: 1v1, 2v2 hoặc 3v3.
- **Phi thuyền** có 1000 HP, một pháo 30mm với 50 viên. Tối đa 4 khẩu pháo, 4 tên lửa, 2 lớp giáp.
- **Trận đấu theo lượt**: hai đội thay nhau, mỗi lượt một phi công, 12 giây để bắn, phòng thủ hoặc bỏ qua. Đội đi trước do server chọn ngẫu nhiên, đấu lại thì đổi bên.
- **Sát thương** trừ vào khiên, rồi giáp, rồi HP. Tàu hết HP không bắn được nữa; đội mất hết tàu thì thua.
- **Phòng thủ** (`DEFEND`) dựng khiên 400 điểm tới lượt kế tiếp của mình, không dùng hai lượt liên tiếp.
- **Thưởng** cho mỗi người thắng là sát thương trung bình của đội (giáp và HP đối phương đã mất), tối đa 1000 coin. Hạ hết một đội đầy HP luôn được đủ 1000; đối phương đầu hàng hoặc bỏ cuộc cũng tính như vậy.
- **Rớt mạng** giữa trận: client tự nối lại, server giữ chỗ 30 giây.

| Cửa hàng | Giá | Tác dụng |
|---|---|---|
| Đạn 30mm | 100 | 50 viên, 200 sát thương mỗi viên |
| Pháo laser | 900 | 400 sát thương, mỗi khẩu thêm +100 |
| Bộ nguồn laser | 100 | 10 lần bắn |
| Tên lửa | 800 | 950 sát thương, dùng một lần |
| Giáp cơ bản / tăng cường | 1000 / 2500 | +500 / +1500 giáp |
| Sửa tàu | 1 mỗi HP | chỉ ngoài trận |

Rương Đồng, Bạc, Vàng thưởng 150, 500, 2000 coin cho một câu trả lời đúng. Vì sao chọn những con số này: [docs/BALANCE.md](docs/BALANCE.md).

## 4. Điều khiển

**Trình duyệt.** Mọi việc đều có nút bấm, và làm được chỉ bằng bàn phím:

| Phím | Tác dụng |
|---|---|
| `1` – `5`, `R` | mở trang Hangar, Squads, Chests, Shop, Battle, Records |
| `Q` `W` `E` | trong trận: bắn pháo 30mm, laser, tên lửa vào mục tiêu đang chọn |
| `D` hoặc `6`, `P` | phòng thủ, bỏ lượt |
| `Tab`, `Enter`, `Esc` | đi qua các nút, bấm nút, đóng hộp thoại |

Tải lại trang hoặc mất mạng dưới 30 giây không làm mất chỗ trong trận. Một trình duyệt mở được tối đa năm tab cho một địa chỉ; cần người thứ sáu trên cùng máy thì mở cửa sổ ẩn danh hoặc `http://localhost:8080`.

**Dòng lệnh.** Gõ số để chọn chức năng, nhấn `Enter` để xem lại menu:

| Số | Nhóm |
|---|---|
| 1 – 4, 23 | tài khoản, trạng thái tàu, thông báo |
| 5 – 13 | đội |
| 14 – 16 | mở rương, cửa hàng, sửa tàu |
| 17 – 19, 25, 26, 29 | thách đấu, sẵn sàng, đấu lại |
| 20 – 22, 24, 27, 30 | trong trận: xem, tấn công, đầu hàng, bỏ lượt, phòng thủ, bắn nhanh |
| 28, 31 – 33 | nhật ký trận, thống kê, xếp hạng, lịch sử |
| 34 – 39 | năm dịch vụ và bộ giải mã tín hiệu |

Bắn nhanh (30) nhận một mã: `L1` là bắn laser (`C` pháo 30mm, `L` laser, `M` tên lửa) vào tàu thứ nhất của đối phương. Mất mạng thì client tự nối lại và lấy lại chỗ trong trận. Trên Windows, hãy gõ tên đội và tên tệp không dấu: console dùng bảng mã riêng nên chữ có dấu tới nơi sẽ sai.

## 5. Năm dịch vụ đi kèm

`./server 5500` chạy luôn cả năm. Client dòng lệnh mở chúng từ menu; phần lớn cũng nói chuyện được bằng `nc`.

| Dịch vụ | Cổng | Dùng để | Mô hình server |
|---|---|---|---|
| [PORTAL](docs/services/PORTAL.md) | TCP 5501 | Xem hồ sơ, bảng xếp hạng, lịch sử; một tài khoản mở nhiều cửa sổ | mỗi khách một tiến trình `fork()` |
| [OBSERVER](docs/services/OBSERVER.md) | TCP 5502 | Xem trực tiếp các trận đang diễn ra | một vòng `select()` |
| [VAULT](docs/services/VAULT.md) | TCP 5503 | Mã hóa, giải mã tệp bằng Caesar, ví dụ kế hoạch tác chiến | đa luồng hoặc `poll()` |
| [BEACON](docs/services/BEACON.md) | UDP 5504 | Tìm server trong LAN, phân giải tên miền | tín hiệu `SIGIO` |
| [ARCHIVE](docs/services/ARCHIVE.md) | UDP 5505 | Tải báo cáo trận, chia sẻ tệp với đồng đội | giao thức tin cậy tự thiết kế trên UDP |

Tùy chọn của server:

```
./server <cổng> [--local] [--services fixed|random|off] [--vault-engine threads|poll]
                [--first-turn random|challenger|defender] [--turn-seconds 5-300]
./server --service <TÊN> <cổng> [--game-port P] [--engine threads|poll] [--local]
```

## 6. Kiểm thử

```bash
make test                               # Windows: mingw32-make test
python3 tests/run_all.py test_battle    # chỉ chạy một bộ
```

Các bộ kiểm thử chạy server và client thật, song song, trên bản sao tạm của `data/` nên không đụng tới tài khoản của bạn. Log của bản nộp trên hai hệ điều hành ở [docs/test-logs/](docs/test-logs/), cách kiểm thử và kết quả ở [mục 8 của báo cáo](docs/BAO_CAO.md#8-kiểm-thử).

## 7. Thư mục

```
common/         dùng chung: socket Windows / Linux, hằng số game, kết nối dòng văn bản, giao thức VAULT và ARCHIVE
src/server/     server game: vòng lặp poll(), tài khoản, đội, rương, cửa hàng, trận đấu, thống kê
src/services/   năm dịch vụ và phần khởi động, dừng chúng
src/client/     client dòng lệnh
src/client/web/ giao diện web
play.mjs        cổng nối trình duyệt với server TCP
data/           tài khoản, câu hỏi; khi chạy sinh thêm lịch sử, báo cáo trận, tệp chia sẻ
tests/, tools/  kiểm thử; mô phỏng cân bằng và đo tốc độ
docs/           tài liệu
```

`data/accounts.txt` bị server ghi lại ngay lần chạy đầu tiên (mật khẩu chữ thường được băm) và mỗi khi có người mua đồ hoặc bắn nhau, nên đừng commit nó sau khi chơi thử.

## 8. Tài liệu

| Tài liệu | Nội dung |
|---|---|
| [BAO_CAO.md](docs/BAO_CAO.md) | Báo cáo đồ án: kiến trúc, thiết kế, kiểm thử, hạn chế |
| [Slide thuyết trình](docs/slides/PhiDoiKhongGian.pptx) | 17 trang PowerPoint, lời nói nằm trong phần ghi chú; có [bản PDF](docs/slides/PhiDoiKhongGian.pdf) |
| [Kịch bản thuyết trình](docs/slides/script.md) | Ai nói trang nào, lời nói từng trang, demo trực tiếp 4 phút, câu hỏi dự kiến |
| [PROTOCOL.md](docs/PROTOCOL.md) | Đặc tả giao thức của server game |
| [NETWORKING.md](docs/NETWORKING.md) | Điều gì có thể làm trận đấu đứng lại, cách giải từng tình huống và cách tự thử |
| [docs/services/](docs/services/) | Giao thức và thiết kế của từng dịch vụ |
| [BALANCE.md](docs/BALANCE.md) | Số liệu mô phỏng đằng sau giá và sát thương |
| [DEMO.md](docs/DEMO.md) | Kịch bản demo từng bước |
| [TASK_SPLIT.md](docs/TASK_SPLIT.md) | Phân công và trạng thái các issue |
