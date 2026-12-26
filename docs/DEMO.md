# HƯỚNG DẪN DEMO – PHI ĐỘI KHÔNG GIAN

Kịch bản demo đầy đủ cho buổi bảo vệ: **2 đội × 2–3 phi công**, đi qua toàn bộ chức năng
(đăng ký → đăng nhập → lập đội → mở rương → mua trang bị → thách đấu → chiến đấu → sửa tàu),
kèm kịch bản **mất kết nối giữa trận**.

> Mẹo: chạy `make test` trước buổi demo để chắc chắn mọi thứ hoạt động.
> Kết quả được lưu ở `docs/test-logs/`.

---

## 0. Chuẩn bị

```bash
make                 # Linux: tạo ./server và ./client  (Windows + MinGW: mingw32-make)
./server 5500        # Terminal S
```

Mở thêm 6 terminal và chạy client ở mỗi terminal:

```bash
./client 127.0.0.1 5500
```

| Terminal | Phi công | Mật khẩu | Đội |
|---|---|---|---|
| T1 | `pilot1` | `123456` | **Alpha** (đội trưởng) |
| T2 | `pilot2` | `123456` | Alpha |
| T3 | `pilot3` | `123456` | Alpha |
| T4 | `pilot4` | `123456` | **Bravo** (đội trưởng) |
| T5 | `pilot5` | `123456` | Bravo |
| T6 | `pilot6` | `123456` | Bravo |

Các tài khoản `pilot1`…`pilot6` có sẵn trong `data/accounts.txt` (500 coin, tàu mặc định).
Muốn demo đăng ký, dùng menu **1** với một tên mới (ví dụ `demo1 / 123`).

> Trên Linux, thông báo đẩy (`210`) hiện **ngay lập tức** khi client đang chờ chọn menu.
> Trên Windows, thông báo hiện ở lần thao tác kế tiếp hoặc khi chọn **23. Kiểm tra thông báo**.

---

## 1. Đăng ký & đăng nhập (menu 1, 2, 4)

| Bước | Terminal | Thao tác | Kết quả mong đợi |
|---|---|---|---|
| 1.1 | T1 | `1` → `demo1` / `123` | `201 Dang ky tai khoan 'demo1' thanh cong!` |
| 1.2 | T1 | `1` → `demo1` / `123` | `409 Tai khoan da ton tai!` |
| 1.3 | T1…T6 | `2` → `pilotN` / `123456` | `200 Dang nhap thanh cong! ...` |
| 1.4 | T7 (client thứ 7, chưa đăng nhập) | `2` → `pilot1` / `123456` | `409 Tai khoan nay dang hoat dong o phien khac!` |
| 1.5 | T1 | `4` (STATUS) | HP 1000/1000, Armor 0, 1 pháo 30mm (50 viên), 500 coin |

## 2. Lập đội (menu 5–13)

| Bước | Terminal | Thao tác | Kết quả mong đợi |
|---|---|---|---|
| 2.1 | T1 | `5` → `Alpha` | `201 Tao doi 'Alpha' thanh cong! Ban la Doi truong` |
| 2.2 | T1 | `8` → `pilot2` | T2 nhận `[THONG BAO] 210 Doi 'Alpha' ... moi ban gia nhap doi` |
| 2.3 | T2 | `9` → `Alpha` | Vào đội (2/3); T1 nhận thông báo |
| 2.4 | T3 | `10` → `Alpha` (xin vào đội) | T1 nhận `210 ... xin gia nhap doi 'Alpha'! Dung lenh: TEAM_APPROVE pilot3` |
| 2.5 | T1 | `11` → `pilot3` | Đội đủ 3/3 |
| 2.6 | T4 | `5` → `Bravo`, rồi `8` → `pilot1` | `409 Nguoi choi 'pilot1' da thuoc mot doi khac!` |
| 2.7 | T4 | Mời `pilot5`, `pilot6` (giống 2.2–2.3) | Đội Bravo 3/3; mời thêm ai nữa → `409 Doi da du 3/3 thanh vien!` |
| 2.8 | T2 | `8` → `pilot4` | `403 Chi Doi truong moi co quyen moi thanh vien!` |
| 2.9 | T1 | `6`, `7` | Danh sách đội & thông tin đội (hiển thị nhiều dòng) |

## 3. Rương kho báu (menu 14)

| Bước | Terminal | Thao tác | Kết quả mong đợi |
|---|---|---|---|
| 3.1 | T1 | `14` → `GOLD` → nhập đáp án đúng | `200 Tra loi dung! +2000 coin` |
| 3.2 | T2 | `14` → `SILVER` → đáp án sai | `200 Tra loi sai. Ban khong nhan duoc coin.` |
| 3.3 | Mọi người | Mở thêm rương để đủ coin mua trang bị | Coin tăng: Đồng +100, Bạc +500, Vàng +2000 |
| 3.4 | T3 | Gửi thô `CHEST_OPEN GOLD` 2 lần liên tiếp (vd. qua `nc`) | Lần 2: `409 Ban dang co 1 ruong chua tra loi!` (không được đổi câu hỏi) |

Đáp án nằm trong `data/questions.txt` (cột cuối, không phân biệt hoa thường).

## 4. Cửa hàng & sửa chữa (menu 15, 16)

| Bước | Terminal | Thao tác | Kết quả mong đợi |
|---|---|---|---|
| 4.1 | T1 | `15` → `ARMOR_BASIC` | `-1000c`, Armor 500 (1/2 lớp) |
| 4.2 | T1 | `15` → `LASER`, rồi `POWER` | Có 1 pháo laze, 10 lần bắn |
| 4.3 | T1 | `15` → `MISSILE` | 1 tên lửa (tối đa 4) |
| 4.4 | T2 | `15` → `POWER` khi chưa có pháo laze | `409 Can co phao laze truoc khi mua bo nguon.` |
| 4.5 | T3 | `15` → `MISSILE` khi chỉ có 500 coin | `403 Khong du coin.` |
| 4.6 | T1 | `16` → `100` khi HP đầy | `409 Tau da day HP.` |

## 5. Thách đấu & chiến đấu (menu 17–22)

| Bước | Terminal | Thao tác | Kết quả mong đợi |
|---|---|---|---|
| 5.1 | T2 | `17` → `Bravo` | `403 Chi Doi truong moi co quyen gui loi moi thach dau!` |
| 5.2 | T1 | `17` → `Bravo` | T4, T5, T6 nhận `210 CHALLENGE \| Doi 'Alpha' ... thach dau doi 'Bravo'!` |
| 5.2a | Cả 6 người | Chọn `25` để sẵn sàng, `26` để hủy. Kiểm tra bằng `7` | Nếu còn người chưa sẵn sàng, chấp nhận trả `409`. Mời lại nếu quá 60 giây |
| 5.3 | T4 | `18` → `Alpha` (hoặc `19` để từ chối) | `200 Da chap nhan thach dau! Tran #0` – mọi người nhận `210 BATTLE_START` |
| 5.4 | T5 | `20` | Bảng HP/Armor của 6 phi thuyền + vũ khí của mình |
| 5.5 | T1 | `21` → `pilot4` → `MISSILE` | 950 Dam: giáp hấp thụ trước (nếu pilot4 có 500 Armor → giáp về 0, HP −450), phần dư trừ HP – cả 2 đội nhận `210 BATTLE_HIT` |
| 5.6 | T1 | `21` → `pilot2` → `CANNON30` | `409 Wait for your turn.` |
| 5.7 | T5 | `16` → `100` (sửa tàu giữa trận) | `409 Khong the sua chua tau khi dang trong tran dau!` |
| 5.8 | T2 | `13` (rời đội giữa trận) | `409 Khong the roi doi khi doi dang trong tran dau!` |
| 5.9 | Hai đội | Bắn qua lại bằng `CANNON30` / `LASER` / `MISSILE` theo `BATTLE_TURN` (12s; menu `24` de pass) | Tàu về HP 0 → `DA BI HA`, không thể bắn / bị bắn |
| 5.10 | — | Hạ tàu cuối cùng của một đội | Mọi người nhận `210 BATTLE_END \| ... CHIEN THANG! ... +1000 coin`; người bắn thấy `Thuong +1000 coin (So du: ...)`; `TEAM_LIST` trở lại `SAN SANG` |
| 5.11 | Đội thắng | `4` (STATUS) | Coin của **mọi** thành viên đội thắng tăng 1000 |
| 5.12 | Đội thua | `16` → `1000` | Sửa tàu (1 coin / 1 HP) sau trận |
| 5.13 | T1, T4 | Vào trận mới, T5 chọn `22` | `403 Chi Doi truong moi co quyen dau hang!` |
| 5.14 | T4 | `22` → `YES` | `200 Doi ban da dau hang`; mọi người nhận `210 BATTLE_END \| ... dau hang. Doi 'Alpha' CHIEN THANG! (... khong duoc thuong coin.)` |

Mẹo bắn nhanh trong demo: tên lửa (950 Dam) + laze (400 Dam) hạ một tàu 1000 HP không giáp chỉ trong 2 phát.

## 6. Mất kết nối giữa trận (tính ổn định)

| Bước | Thao tác | Kết quả mong đợi |
|---|---|---|
| 6.1 | Hai đội vào trận mới (bước 5.2–5.3) | `BATTLE_START` |
| 6.2 | Đóng hẳn terminal của một phi công (Ctrl+C / tắt cửa sổ) | Các client còn lại nhận `210 BATTLE \| Phi cong '...' da roi mang trong tran #N`; `BATTLE_STATUS` hiển thị `offline`, trận vẫn tiếp tục, tàu offline vẫn có thể bị bắn |
| 6.3 | Đóng nốt các phi công còn lại của đội đó | Đội đó bị xử **bỏ cuộc**: `210 BATTLE_END \| ... bo cuoc ... CHIEN THANG!`, cả 2 đội được mở khóa |
| 6.4 | Mở lại client, đăng nhập | Đội, coin, trạng thái tàu được giữ nguyên. Nếu Đội trưởng đang ngoại tuyến, người đăng nhập trước trở thành Đội trưởng (thông báo `210`) và có thể thách đấu lại |

Server không bị ảnh hưởng (xem log `[-] Ngat ket noi` và `[BATTLE] Tran #N ket thuc.` ở Terminal S).

---

## 7. Kiểm thử tự động

```bash
make test            # build + chạy 7 bộ test, lưu log vào docs/test-logs/
```

| Bộ test | Nội dung |
|---|---|
| `tests/test_team.py` | 9 lệnh quản lý đội, thông báo 210, giới hạn 3 người, chuyển quyền / giải tán |
| `tests/test_economy.py` | 3 loại rương, đúng/sai/chưa mở rương, chống đổi câu hỏi, 6 vật phẩm, giới hạn slot, thiếu coin, sửa tàu |
| `tests/test_battle.py` | Thách đấu / chấp nhận / từ chối, công thức Armor–HP, 3 vũ khí, thắng/thua, thưởng chiến thắng, đầu hàng, bỏ cuộc khi mất kết nối |
| `tests/test_client.py` | Điều khiển **client thật** qua menu (đăng nhập, thông báo, rương, kiểm tra đầu vào, thoát) |
| `tests/test_e2e.py` | Kịch bản #4 đầy đủ 3 vs 3, mất kết nối giữa trận, dữ liệu phân mảnh, 60 kết nối đồng thời |

Mọi bộ test đều chạy server trên **bản sao tạm** của thư mục `data/` và cổng ngẫu nhiên, nên không làm thay đổi `data/accounts.txt` của repo.

### Thử khôi phục trên hai máy LAN/VPN

1. Máy A chạy `node play.mjs --lan`. Hai máy mở URL LAN được in ra và dùng hai tài khoản riêng.
2. Mỗi máy lập một đội. Chọn **Ready up**, thách đấu và chấp nhận. Ghi lại HP, giáp, đạn và lượt sau một phát bắn.
3. Tắt mạng máy B vài giây rồi bật lại, giữ nguyên tab. Máy A tiếp tục chơi. Xác nhận B tự trở lại đội và thấy trạng thái mới nhất trên cả hai máy. Kiểm tra không trừ đạn hai lần.
4. Ngắt B lần nữa, đợi hơn 30 giây từ lúc A nhận thông báo mất kết nối. Nếu tàu B chưa bị hạ, xác nhận A thắng do bỏ cuộc và không được cộng coin.
