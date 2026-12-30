# KỊCH BẢN DEMO

Kịch bản khoảng 15 phút cho buổi bảo vệ: hai đội ba phi công đi qua toàn bộ chức năng của game, có mất mạng giữa trận, thống kê và đấu lại. Năm dịch vụ đi kèm có kịch bản riêng ở [NETWORKING.md, mục 3](NETWORKING.md#3-tự-thử-từng-phần).

Các bảng từ mục 1 đến mục 6 được `tests/test_demo.py` gõ lại từng bước bằng client thật mỗi lần chạy `make test`, nên làm đúng thứ tự thì kết quả sẽ đúng như bảng.

## 0. Chuẩn bị

```bash
cp data/accounts.txt accounts.bak         # server ghi lại tệp này trong lúc chơi
rm -rf data/history.txt data/battles      # để trận đầu tiên của buổi demo là trận số 1
make -j4                                  # Windows: mingw32-make -j4
./server 5500 --first-turn challenger --turn-seconds 60
```

Hai tùy chọn chỉ để tiện trình bày: đội thách đấu luôn đi trước, và mỗi lượt dài 60 giây thay vì 12. Bỏ chúng đi thì đội đi trước là ngẫu nhiên. Muốn diễn lại từ đầu: tắt server, `cp accounts.bak data/accounts.txt`, xóa lịch sử như trên rồi chạy lại server.

Mở bảy cửa sổ, mỗi cửa sổ chạy `./client 127.0.0.1 5500`. T1, T2, T3 là đội Alpha; T4, T5, T6 là đội Bravo; T7 là khán giả. Một người có thể giữ hai, ba cửa sổ. Trong bảng, mỗi ô `như thế này` là một lần gõ rồi nhấn Enter; số đầu tiên là mục trong menu.

## 1. Tài khoản

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 1.1 | T1 – T6 | `2` `pilotN` `123456` | `Dang nhap thanh cong! Xin chao phi cong 'pilotN'` |
| 1.2 | T7 | `2` `pilot1` `123456` | `409 Tai khoan nay dang hoat dong o phien khac!` |
| 1.3 | T7 | `1` `khach` `123` | `201 Dang ky tai khoan 'khach' thanh cong!` |
| 1.4 | T7 | `1` `khach` `123` | `409 Tai khoan da ton tai!` |
| 1.5 | T7 | `1` `quen` `dung` | `201 Dang ky tai khoan 'quen' thanh cong!` |
| 1.6 | T7 | `2` `quen` `sai1` `2` `quen` `sai2` `2` `quen` `sai3` `2` `quen` `sai4` | `401 Sai ten dang nhap hoac mat khau!` |
| 1.7 | T7 | `2` `quen` `dung` | `429 Tai khoan dang bi khoa vi sai mat khau qua 3 lan` |
| 1.8 | T7 | `2` `khach` `123` | `Dang nhap thanh cong!` |

Tài khoản bị khóa tự mở sau 60 giây. Trong `data/accounts.txt`, mật khẩu là chuỗi băm PBKDF2 và cột áp chót của `quen` là `0`.

## 2. Lập đội

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 2.1 | T1 | `5` `Alpha` | `201 Tao doi 'Alpha' thanh cong! Ban la Doi truong` |
| 2.2 | T1 | `8` `pilot2` | T2: `Doi 'Alpha' (Doi truong: pilot1) moi ban gia nhap doi!` |
| 2.3 | T2 | `9` `Alpha` | `Ban da gia nhap doi 'Alpha' thanh cong (2/3 thanh vien)!` T1: `'pilot2' da chap nhan loi moi` |
| 2.4 | T3 | `10` `Alpha` | T1: `'pilot3' xin gia nhap doi 'Alpha'!` |
| 2.5 | T1 | `11` `pilot3` | T3: `da duoc Doi truong 'pilot1' phe duyet (3/3)!` |
| 2.6 | T4 | `5` `Bravo` | `201 Tao doi 'Bravo' thanh cong!` |
| 2.7 | T4 | `8` `pilot1` | `409 Nguoi choi 'pilot1' da thuoc mot doi khac!` |
| 2.8 | T4 | `8` `pilot5` `8` `pilot6` | T5: `moi ban gia nhap doi!` T6: `moi ban gia nhap doi!` |
| 2.9 | T5 | `9` `Bravo` | `Ban da gia nhap doi 'Bravo' thanh cong (2/3 thanh vien)!` |
| 2.10 | T6 | `9` `Bravo` | `Ban da gia nhap doi 'Bravo' thanh cong (3/3 thanh vien)!` |
| 2.11 | T5 | `8` `khach` | `403 Chi Doi truong moi co quyen moi thanh vien!` |

Thứ tự vào đội cũng là thứ tự đi trong trận, nên T5 phải vào trước T6.

## 3. Kiếm coin và mua trang bị

Câu hỏi trong rương là phép cộng, trừ. Đáp án có sẵn ở cột cuối của `data/questions.txt`; câu có A – D thì gõ chữ cái.

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 3.1 | T1 | `14` `GOLD` `<đáp án đúng>` | `Tra loi dung! +2000 coin` |
| 3.2 | T4 | `14` `GOLD` `<đáp án đúng>` | `Tra loi dung! +2000 coin` |
| 3.3 | T2 | `14` `SILVER` `khong biet` | `Tra loi sai` |
| 3.4 | T1 | `15` `POWER` | `409 Can co phao laze truoc khi mua bo nguon.` |
| 3.5 | T1 | `15` `LASER` `15` `POWER` `15` `MISSILE` | `Da mua LASER voi gia 900 coin (So du: 1600)` `Da mua POWER` `Da mua MISSILE` |
| 3.6 | T4 | `15` `ARMOR_BASIC` | `Da mua ARMOR_BASIC voi gia 1000 coin (So du: 1500)` |
| 3.7 | T3 | `15` `MISSILE` | `403 Khong du coin.` |
| 3.8 | T1 | `4` | `Coins: 700` `PhaoLaze: 1 (10 lan ban)` `TenLua: 1/4` |

## 4. Thách đấu

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 4.1 | T2 | `17` `Bravo` | `403 Chi Doi truong moi co quyen gui loi moi thach dau!` |
| 4.2 | T1 | `17` `Bravo` | `Con cho: pilot1 (chua san sang)` T4: `thach dau doi 'Bravo'!` |
| 4.3 | T4 | `18` `Alpha` | `409 Moi phi cong cua hai doi phai san sang.` |
| 4.4 | T1 – T6 | `25` | `200 Ban da san sang.` |
| 4.5 | T7 | `35` `123` `1` | `Hien khong co tran nao dang dien ra.` |
| 4.6 | T4 | `18` `Alpha` | `Tran #1: 'Alpha' vs 'Bravo' bat dau.` T1: `[LUOT 1] DEN LUOT BAN` T5: `[LUOT 1] pilot1 (doi Alpha)` |
| 4.7 | T7 | `3` | `Tran #1: Alpha vs Bravo (3v3)` |

T7 đang ở OBSERVER, một dịch vụ riêng dùng `select()`: từ đây mỗi phát bắn hiện ngay ở đó.

## 5. Trận đấu theo lượt

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 5.1 | T4 | `21` `pilot1` `CANNON30` | `409 Chua toi luot cua ban.` |
| 5.2 | T1 | `21` `pilot4` `MISSILE` | `giap hap thu 500, HP -450` T6: `Dam 950` T7: `pilot1 ban pilot4 bang MISSILE` T4: `[LUOT 2] DEN LUOT BAN` |
| 5.3 | T4 | `27` | `Khien 400 diem da bat` T7: `pilot4 phong thu (khien 400)` T2: `[LUOT 3] DEN LUOT BAN` |
| 5.4 | T2 | `21` `pilot4` `CANNON30` | `HP -0` `Khien chan 200` T5: `[LUOT 4] DEN LUOT BAN` |
| 5.5 | T5 | `24` | `200 Da bo qua luot.` T7: `pilot5 bo qua luot` T3: `[LUOT 5] DEN LUOT BAN` |
| 5.6 | T3 | `30` `1c` | `Khien chan 200` T6: `[LUOT 6] DEN LUOT BAN` |
| 5.7 | T6 | `16` `100` | `409` |
| 5.8 | T6 | `13` | `409 Khong the roi doi khi doi dang trong tran dau!` |
| 5.9 | T6 | `21` `pilot3` `CANNON30` | `HP -200 -> HP 800/1000` T1: `[LUOT 7] DEN LUOT BAN` |
| 5.10 | T1 | `21` `pilot4` `LASER` | `HP -400 -> HP 150/1000` T4: `[LUOT 8] DEN LUOT BAN` |
| 5.11 | T4 | `27` | `409 Khong the phong thu hai luot lien tiep!` |
| 5.12 | T4 | `21` `pilot1` `CANNON30` | `HP -200 -> HP 800/1000` |
| 5.13 | T1 | `28` | `NHAT KY TRAN #1` `phong thu` `bo qua` |

Bước 5.6 là "bắn nhanh", cho kịp lượt 12 giây: server tách mã `1c` thành số `1` (tàu thứ nhất của đối phương) và chữ `c` (pháo 30mm).

## 6. Mất mạng, kết quả, đấu lại

| Bước | Cửa sổ | Gõ | Phải thấy |
|---|---|---|---|
| 6.1 | T2 | *đóng hẳn cửa sổ* | T4: `Phi cong 'pilot2' (Doi 'Alpha') da roi mang trong tran #1` |
| 6.2 | T5 | `22` `YES` | `403 Chi Doi truong moi co quyen dau hang!` |
| 6.3 | T4 | `22` `YES` | `200 Doi ban da dau hang.` T1: `Doi 'Alpha' CHIEN THANG!` T7: `[KET QUA] Tran #1` |
| 6.4 | T1 | `31` *Enter* | `THONG KE CUA pilot1` `100.0%` |
| 6.5 | T1 | `32` `DAMAGE` | `BANG XEP HANG THEO DAMAGE` `pilot1` |
| 6.6 | T1 | `33` *Enter* | `LICH SU: 1 TRAN GAN NHAT` `Alpha thang Bravo (dau hang)` |
| 6.7 | T4 | `16` `1000` | `200 Da sua 850 HP` |
| 6.8 | T2 | *mở lại cửa sổ* `2` `pilot2` `123456` | `Dang nhap thanh cong!` |
| 6.9 | T1 – T6 | `25` | `200 Ban da san sang.` |
| 6.10 | T4 | `29` | T1: `thach dau lai doi 'Alpha'!` |
| 6.11 | T1 | `29` | `Tran #2: 'Bravo' vs 'Alpha' bat dau.` T4: `[LUOT 1] DEN LUOT BAN` |

- Đầu hàng khi đối phương đã gây 1350 sát thương: mỗi người của đội Alpha được 450 coin, không phải 1000.
- Trận 1 không dừng lại khi `pilot2` rớt mạng, còn ở trận 2 thì Bravo đi trước.
- **Tự nối lại** (Linux, một máy): trong trận, giả làm mạng bị đứt bằng `kill -STOP <pid của một client>`. Khoảng 10 giây sau các cửa sổ khác thấy phi công đó `da roi mang`. Gõ `kill -CONT <pid>` trong vòng 30 giây: client tự nối lại, về đúng đội, đúng trận, đúng HP.

## 7. Trên trình duyệt

```bash
node play.mjs                              # tự chạy server riêng; hoặc nối vào server ở mục 0:
node play.mjs 127.0.0.1 5500 8080
```

Mở <http://127.0.0.1:8080> ở hai cửa sổ trình duyệt đặt cạnh nhau, W1 và W2. Server chạy với tùy chọn ở mục 0 nên đội thách đấu đi trước.

| Bước | Cửa sổ | Làm | Phải thấy |
|---|---|---|---|
| 7.1 | W1, W2 | *Register*: `web1` và `web2`, mật khẩu `123456`, *Create pilot* | Vào thẳng Hangar, phía dưới có `Server online` |
| 7.2 | W1 | Phím `3`, mở rương Gold, trả lời đúng, rồi `Esc` | `You earned 2,000` |
| 7.3 | W1 | Phím `4`, mua Missile | Hộp thoại so sánh trước và sau: `Missiles 0 → 1`, `Coins 2,000 → 1,200` |
| 7.4 | W1, W2 | Phím `2`, lập đội `Stars` và `Comets` | Tên đội hiện cạnh tên phi công |
| 7.5 | W1, W2 | Phím `5`, *Ready up*; W1 *1v1 challenge*, W2 *Accept* | Cả hai vào trận: `TURN 1`, đồng hồ cùng đếm ngược |
| 7.6 | W1 | `E` | Tàu `web2` rung lên, `-950 HP`, nhật ký giống nhau ở hai cửa sổ |
| 7.7 | W2 | `D` | `400 shield` hiện trên tàu |
| 7.8 | W1 | `Q` | `200 blocked`; nút Defend của W2 ghi `Not twice in a row` |
| 7.9 | W2 | Tải lại trang (`F5`) | Trở lại đúng trận, đúng lượt, nhật ký còn nguyên |
| 7.10 | W2 | `P` | `web2 passed.` |
| 7.11 | Cửa sổ lệnh | Ctrl+C rồi chạy lại `node play.mjs 127.0.0.1 5500 8080` | Hai trang hiện `Reconnecting…` rồi tự vào lại trận |
| 7.12 | W1 | `Q` | Phát bắn cuối hiện ra trước (`The battle is over.`), hơn một giây sau tới kết quả: W1 `Victory!`, W2 `Defeat`, thời gian, số lượt, sát thương, HP còn lại, `1,000 earned` |
| 7.13 | W1 | *Rematch* | `Rematch requested`, kèm tên người chưa sẵn sàng hoặc cần sửa tàu |
| 7.14 | W1 | `R` | Thống kê, bảng xếp hạng, lịch sử có trận vừa rồi |
| 7.15 | W1 | Thu hẹp cửa sổ còn cỡ điện thoại | Không có gì chồng lên nhau hay phải cuộn ngang |

## 8. Trên nhiều máy (LAN hoặc VPN)

Đây là mục kiểm tra cuối cùng của issue #15 và cần hai máy thật, nên kiểm thử tự động không làm thay được. Bốn bước dưới đây đã đạt trong một mạng LAN ảo của Linux (`tests/test_lan.py`) và qua một mạng Tailscale thật ([báo cáo, mục 8.4](BAO_CAO.md#84-điều-chưa-kiểm-thử-được)).

1. Máy A chạy `./server 5500` và `node play.mjs --lan 127.0.0.1 5500 8080`. Máy B mở địa chỉ mà A in ra, hoặc chạy `./client --find`.
2. Mỗi máy một đội một người. Cả hai sẵn sàng, thách đấu, bắn vài phát rồi ghi lại HP, giáp, đạn và số lượt.
3. Tắt Wi-Fi của máy B khoảng 15 giây rồi bật lại, không đụng vào cửa sổ game. A vẫn chơi tiếp được. B phải tự trở lại trận với đúng các số server đang giữ, và không bị trừ đạn hai lần.
4. Tắt Wi-Fi của B lần nữa và để quá 30 giây. A thắng do đối phương bỏ cuộc.

| Ngày | Máy A | Máy B | Kết nối | Bước 2 | Bước 3 | Bước 4 |
|---|---|---|---|---|---|---|
| | | | | | | |
