# ĐẶC TẢ GIAO THỨC TẦNG ỨNG DỤNG – PHI ĐỘI KHÔNG GIAN

Tài liệu này mô tả giao thức của **server game** (TCP, dòng văn bản). Năm dịch vụ đi kèm có giao thức riêng, xem [mục 7](#7-các-dịch-vụ-đi-kèm).

## 1. Quy ước chung

Client gửi mỗi lệnh trên một dòng kết thúc bằng `\n` (chấp nhận `\r\n`), tham số cách nhau bằng khoảng trắng, tên lệnh không phân biệt hoa thường. Server trả lời mỗi lệnh đúng **một dòng**, theo đúng thứ tự lệnh. Các thông báo đẩy bắt đầu bằng `210` có thể chen vào bất cứ lúc nào, kể cả giữa lệnh và phản hồi của nó; client đọc tiếp cho tới dòng không phải `210`.

```
Client: ATTACK bob LASER 1
Server: 210 BATTLE_TURN 1 Red ann 12000
Server: 200 ATTACK | Ban ban 'bob' bang LASER (Dam 400): giap hap thu 400, HP -0 -> HP 1000/1000, Armor 100 | LASER con lai: 9
```

| Mã | Ý nghĩa |
|---|---|
| `200` / `201` | Thành công / đã tạo mới (tài khoản, đội) |
| `210` | Thông báo đẩy, không phải phản hồi của lệnh nào |
| `220` / `221` | Lời chào khi kết nối / tạm biệt sau `QUIT` |
| `400` | Sai cú pháp hoặc tham số không hợp lệ |
| `401` | Chưa đăng nhập, sai mật khẩu, hoặc vé phiên không dùng được |
| `403` | Không đủ quyền (không phải đội trưởng, lệnh nội bộ) hoặc không đủ coin / đạn |
| `404` | Không tìm thấy tài khoản, đội, mục tiêu, trận đấu |
| `409` | Trạng thái hiện tại không cho phép (đang trong trận, chưa tới lượt, đã có đội...) |
| `429` | Tài khoản đang bị khóa vì sai mật khẩu quá nhiều lần, hoặc đang gửi quá nhiều lời mời |
| `500` / `503` | Không lưu được dữ liệu (thay đổi đã được hoàn tác) / server đang quá tải, thử lại sau |

**Khung dòng và kết nối**
- Một lệnh dài tối đa 2047 byte, tính cả `\r` nếu có. Dòng dài hơn bị bỏ **toàn bộ** và nhận `400 Dong lenh qua dai!`; dòng có byte `NUL` cũng nhận `400`. Một dòng phản hồi dài tối đa 8192 byte.
- Socket phía server ở chế độ non-blocking: dữ liệu nhận vào bộ đệm vòng bằng `readv()`, phản hồi xếp hàng rồi gửi bằng `writev()`. Client không đọc dữ liệu suốt 10 giây, hoặc để hàng đợi vượt 64 KB, bị ngắt mà không ảnh hưởng người khác.
- `PING` → `200 PONG`. Từ lần `PING` đầu tiên, server coi kết nối là đã mất nếu im lặng 10 giây. Client nên gửi `PING` ngay sau lời chào `220`, rồi mỗi 2 giây khi không có gì để gửi: rút cáp mạng thì TCP không báo gì, chỉ có sự im lặng. Kết nối không gửi `PING` vẫn được kiểm tra bằng TCP keepalive.
- Tối đa 128 kết nối. Khi đầy, kết nối lâu nhất chưa đăng nhập bị ngắt để nhường chỗ, trừ các kết nối từ chính máy chạy server (năm dịch vụ và cổng web).

## 2. Tài khoản và phiên

| Lệnh | Phản hồi thành công | Ghi chú |
|---|---|---|
| `REGISTER <tên> <mật khẩu>` | `201 …` | Tên 1–31 ký tự gồm chữ, số, `_`, `-`, `.`; mật khẩu 1–31 ký tự không dấu, không có khoảng trắng |
| `LOGIN <tên> <mật khẩu>` | `200 Dang nhap thanh cong! …` | Mỗi tài khoản chỉ có một phiên trong game (`409`). Muốn mở cùng tài khoản ở nhiều cửa sổ thì dùng PORTAL hoặc OBSERVER |
| `STATUS` | `200 STATUS \| User: … \| Team: … \| Coins: … \| HP: … \| Armor: … \| …` | Phi thuyền, coin và đội của mình |
| `LOGOUT` / `QUIT` | `200 …` / `221 …` | Chủ động rời đi: server không giữ chỗ |
| `SESSION` | `200 SESSION <48 ký tự hex>` | Xin vé khôi phục phiên. Server chỉ giữ chỗ cho phiên đã xin vé. Vé phải giữ bí mật như mật khẩu |
| `RESUME <vé>` | `200 SESSION <vé mới>` | Lấy lại phiên trên kết nối mới, xem dưới đây |

**Khóa tài khoản.** Sai mật khẩu **quá 3 lần** liên tiếp (lần thứ tư) thì tài khoản bị khóa 60 giây: cột `Status` trong tệp tài khoản thành `0`, và mọi lần đăng nhập nhận `429 … Thu lai sau N giay.` kể cả khi đúng mật khẩu. Phiên đang mở và `RESUME` không bị ảnh hưởng, nên người khác không thể dùng cách này để đẩy một phi công ra khỏi trận. Các lần sai qua PORTAL và OBSERVER được đếm chung.

**Mật khẩu** lưu bằng PBKDF2-HMAC-SHA256, 600.000 vòng, salt 16 byte riêng cho từng tài khoản. Phép băm chạy trên các luồng riêng nên không làm chậm trận đấu của người khác; mỗi tài khoản chỉ được kiểm tra một mật khẩu tại một thời điểm.

**Khôi phục phiên.** Khi một phiên đã xin vé bị mất mạng, server giữ chỗ của phi công trong đội và trong trận **30 giây**. Trận vẫn chạy tiếp trong lúc đó: tới lượt người vắng mà hết giờ thì mất lượt. Client nối lại rồi gửi `RESUME <vé>`. Phiên chưa từng gửi `SESSION` mà mất mạng thì coi như đăng xuất.
- Mỗi lần dùng, vé được đổi. Vé cũ hết hiệu lực khi phiên mới gửi lệnh đầu tiên (tức là client chắc chắn đã nhận vé mới).
- `401 Ve khong hop le hoac da het han`: chỗ đã mất, client mời người chơi đăng nhập lại.
- `409 Phien nay van dang hoat dong …`: phiên đang hoạt động bình thường thì không ai lấy được, kể cả khi có vé. Nhưng cũng có thể server chỉ chưa biết kết nối cũ đã chết, nên client thử lại mỗi giây cho đủ 30 giây rồi mới bỏ cuộc.
- `429 Ban ra vao qua nhieu lan`: mỗi lần rời đi và quay lại đều báo cho cả hai đội, nên bị giới hạn chung với lời mời (mục 3).
- Trận kết thúc đúng lúc mất mạng: ai có kết nối mới mà chưa gửi lệnh nào (không kể `PING`) từ khi trận xong thì được gửi lại `210 BATTLE_RESULT …`.
- Sau khi khôi phục, client đọc lại `STATUS`, `TEAM_INFO`, `BATTLE_STATUS UI`. **Không gửi lại** lệnh đang dở khi mất mạng, vì có thể server đã thực hiện nó.
- Đường truyền chưa mã hóa: chỉ chơi trong mạng tin cậy hoặc qua VPN.

## 3. Đội chơi

| Lệnh | Ai dùng | Tác dụng |
|---|---|---|
| `TEAM_CREATE <đội>` | chưa có đội | Tạo đội, người tạo là đội trưởng. Tên đội tối đa 31 byte UTF-8, không có khoảng trắng, dấu `\|`, dấu `'` hay ký tự điều khiển, và không phải chỉ là `-`. Khi đủ 64 đội, đội không còn ai trực tuyến nhường chỗ |
| `TEAM_LIST` / `TEAM_LIST UI` | mọi phi công đã đăng nhập | Danh sách đội; dạng `UI`: `200 TEAMS` rồi mỗi đội 7 trường `name leader members in_battle invited requested challenged` |
| `TEAM_INFO` | thành viên | Thành viên, lời mời, thách đấu đang chờ, `Mode: 2v2 \| Lobby: ann=Online/Ready, bob=Offline` |
| `TEAM_INVITE <tên>` / `TEAM_ACCEPT_INVITE <đội>` | đội trưởng / người được mời | Mời và nhận lời |
| `TEAM_REQUEST <đội>` / `TEAM_APPROVE <tên>` | người xin / đội trưởng | Xin vào đội và phê duyệt |
| `TEAM_KICK <tên>` / `TEAM_LEAVE` | đội trưởng / thành viên | Loại thành viên / rời đội |
| `TEAM_READY <1\|0>` | thành viên | Xác nhận (tàu phải còn HP) hoặc hủy sẵn sàng; đồng đội nhận `210 LOBBY …` |

- Đội có tối đa 3 người. Lời mời, đơn xin và thách đấu hết hạn sau 60 giây; khi đó cả người gửi lẫn người nhận được báo bằng một dòng `210 … da het han.`
- Chúng cũng mất hiệu lực khi đội giải tán, phi công vào đội khác, hoặc một trong hai đội vào trận. Bên còn đang chờ nhận `210 … da bi huy: <lý do>.`
- Trạng thái sẵn sàng của cả đội bị đặt lại khi thành viên thay đổi hoặc khi trận bắt đầu.
- Đội trưởng rời đội, đăng xuất, hoặc mất mạng quá 30 giây: quyền chuyển cho người vào đội sớm nhất trong số đang trực tuyến.
- Mỗi tài khoản được gửi 20 lời mời, đơn xin, lời thách đấu, lần hủy sẵn sàng và lần `RESUME` liền một mạch, sau đó cứ nửa giây thêm một lần; nhanh hơn thì nhận `429`. Nhờ vậy không ai làm ngập màn hình của người khác được.

## 4. Kiếm coin và trang bị

- `CHEST_OPEN <BRONZE|SILVER|GOLD>` → `200 QUESTION|<loại>|<thưởng>|<câu hỏi>`; `CHEST_ANSWER <đáp án>` → đúng thì `200 Tra loi dung! +N coin …`, sai thì `200 Tra loi sai. …`; trả lời xong thì rương đóng lại, sai cũng không mất coin. Mỗi lần chỉ có một câu hỏi đang mở (`409` nếu mở tiếp). Trong một loại rương, mọi câu được hỏi hết một lượt trước khi lặp lại. Đáp án không phân biệt hoa thường.
- `SHOP_LIST` → giá và sức mạnh đang áp dụng, mỗi mục là `<tên> <giá> <số lượng> <sát thương>`. Giao diện lấy số liệu ở đây, không tự ghi giá:

  ```
  200 SHOP_LIST | AMMO30 100 50 200 | LASER 900 1 400 | POWER 100 10 400 | MISSILE 800 1 950 | ARMOR_BASIC 1000 500 0 | ARMOR_REINFORCED 2500 1500 0 | REPAIR 1 1 0 | LASER_EXTRA 0 0 100 | DEFEND 0 400 0 | CANNON_SLOTS 0 4 0 | REWARD_WIN 1000 | REWARD_BRONZE 150 | REWARD_SILVER 500 | REWARD_GOLD 2000
  ```
- `SHOP_BUY <AMMO30|LASER|POWER|MISSILE|ARMOR_BASIC|ARMOR_REINFORCED>`: mua một món. Tối đa 4 khẩu pháo (tính cả pháo 30mm có sẵn), 4 tên lửa, 2 lớp giáp. `POWER` cần có pháo laser. Từ khẩu laser thứ hai, mỗi khẩu làm mọi phát laser mạnh thêm 100.
- `SHIP_REPAIR <số HP>`: 1 coin cho 1 HP, chỉ sửa tới khi đầy.
- Giao dịch được lưu xuống đĩa trước khi báo thành công; không lưu được thì hoàn tác và trả `500`.
- Trong trận vẫn mua được đạn, pháo, nguồn laser và tên lửa, nhưng không sửa tàu và không mua giáp.

Lý do của từng con số: [BALANCE.md](BALANCE.md).

## 5. Thách đấu và trận đấu theo lượt

### 5.1. Lệnh

| Lệnh | Tác dụng |
|---|---|
| `CHALLENGE_SEND <đội>` | *(đội trưởng)* Thách đấu. Nếu có người chưa sẵn sàng, câu trả lời nêu tên: `… Con cho: ann (chua san sang), bob (can sua tau).` |
| `CHALLENGE_ACCEPT <đội>` / `CHALLENGE_DECLINE <đội>` | *(đội trưởng)* Nhận lời và bắt đầu trận / từ chối. Nhiều đội có thể cùng thách đấu một đội. Đội vừa bị từ chối phải chờ hết 60 giây của lời thách đấu đó mới được gửi lại (`409 … Thu lai sau N giay.`) |
| `REMATCH` | *(đội trưởng)* Mời đối thủ của trận vừa xong đấu lại, hoặc nhận lời nếu họ đã mời. Mọi điều kiện như một lời thách đấu bình thường |
| `ATTACK <phi công> <CANNON30\|LASER\|MISSILE> [lượt]` | Bắn |
| `FIRE <mã> [lượt]` | Bắn nhanh: chữ `C`/`L`/`M` là vũ khí, số `1`–`3` là vị trí tàu địch, thứ tự tùy ý (`L2`, `2L`) |
| `DEFEND [lượt]` | Bật khiên 400 điểm tới lượt kế tiếp của chính mình |
| `BATTLE_PASS [lượt]` | Bỏ qua lượt |
| `BATTLE_SURRENDER` | *(đội trưởng)* Đầu hàng, làm được bất cứ lúc nào |
| `BATTLE_STATUS` / `BATTLE_STATUS UI` | Trạng thái trận, dạng cho người / dạng cho chương trình |
| `BATTLE_LOG [n ≤ 50]` | Nhật ký của trận đang đấu hoặc trận vừa xong. Server nhớ 32 trận; trận cũ hơn trả `404`, báo cáo của nó vẫn tải được qua ARCHIVE |

`[lượt]` là số lượt mà người chơi đang nhìn thấy. Nên luôn gửi kèm: nếu lệnh tới trễ, server trả `409 Luot da thay doi: dang la luot N.` thay vì thực hiện nó trong một lượt khác.

```
200 BATTLE_STATUS Red 1 ann 1000 0 Blue 1 bob 1000 100 TURN 3 ann 12000 MATCH 1 12000 SHIELDS 1 bob 400 DEFEND 0
    <đội A> <số người> (<tên> <HP> <giáp>)…  <đội B> …  TURN <lượt> <tên> <ms còn lại>
    MATCH <số trận> <ms mỗi lượt>  SHIELDS <số khiên> (<tên> <điểm>)…  DEFEND <1 nếu mình được phép bật khiên>

200 BATTLE_LOG 1 4 | 1 0 HIT ann bob LASER 400 0 400 0 1000 100 | 2 0 DEFEND bob 400 | 3 0 HIT ann bob MISSILE 950 400 100 450 550 0 | 4 0 PASS bob
    <số trận> <tổng số sự kiện> | <lượt> <ms từ đầu trận> <loại> <phi công> …
    HIT thêm: <mục tiêu> <vũ khí> <sát thương> <khiên đỡ> <giáp mất> <HP mất> <HP còn> <giáp còn>
    loại khác: DEFEND <điểm khiên>, PASS, TIMEOUT, SKIP, OFFLINE, ONLINE
```

### 5.2. Luật

1. Chỉ có **1v1, 2v2, 3v3**, hai đội phải bằng quân số. Khi trận bắt đầu, mọi thành viên phải trực tuyến, đã `TEAM_READY 1` và còn HP.
2. Đội đi trước do server chọn **ngẫu nhiên**; trận đấu lại thì đội vừa đi sau được đi trước. Trận chưa có phát bắn nào trúng thì không đổi thứ tự: nếu đổi, đội đi sau chỉ cần đầu hàng ngay là được đi trước trong trận thật.
3. Hai đội thay phiên, trong mỗi đội các phi công còn sống xoay vòng theo thứ tự vào đội, và không ai đi thay ai (mục 5.3). Mỗi lượt đúng **một** hành động (bắn, phòng thủ, bỏ qua) trong **12 giây** (`--turn-seconds` đổi được), đồng hồ do server giữ. Hết giờ thì lượt bị bỏ. Lệnh sai hoặc sai lượt không làm mất lượt.
4. Sát thương: pháo 30mm 200, laser 400 (+100 cho mỗi khẩu laser từ khẩu thứ hai), tên lửa 950. Khiên đỡ trước, rồi tới giáp (1 điểm giáp đỡ 1 điểm sát thương và mất đi), cuối cùng là HP.
5. `DEFEND` không dùng được hai lượt liên tiếp của mình (`409`), nếu không trận đấu có thể không bao giờ kết thúc.
6. Tàu có HP bằng 0 không hành động được và không bị nhắm bắn nữa. Đội mất hết tàu trước thì thua. Trạng thái tàu được lưu sau mỗi phát bắn, HP không tự hồi sau trận.
7. Thưởng: **mỗi** thành viên đội thắng được (tổng giáp và HP mà cả đội đã lấy đi ÷ số người) coin, tối đa 1000, dù đối phương bị hạ hết, đầu hàng hay bỏ cuộc. Hạ hết một đội đầy HP vì vậy luôn được đủ 1000, còn thắng khi chưa bắn trúng ai thì không có gì.

### 5.3. Mất mạng trong trận

- Phi công mất mạng được giữ chỗ 30 giây (phiên đã xin vé, xem mục 2). Trong lúc đó lượt của họ vẫn chạy đủ 12 giây như với người không bấm nút: đối phương không bị treo và cũng không được bắn miễn phí liên tục.
- Người đã đăng xuất hoặc hết hạn giữ chỗ thì mất lượt ngay (`BATTLE_SKIP`). Đồng đội không được đi thay: nếu được, phi công yếu chỉ cần cố tình rớt mạng là người mạnh nhất bắn mọi lượt của đội.
- Hết 30 giây mà đội không còn phi công sống nào trực tuyến thì đội đó bị xử **bỏ cuộc**. Cả hai đội đều vắng thì trận bị hủy và không tính thống kê.
- Đồng đội còn đánh thì trận đi tiếp; người vắng quá 30 giây đăng nhập lại bằng mật khẩu là trở lại đúng trận.
- Người đăng xuất hoặc gửi `QUIT` không được giữ chỗ.

## 6. Kết quả, thống kê, xem trực tiếp

Mỗi trận đã kết thúc là một dòng, dùng chung cho `BATTLE_RESULT`, `HISTORY`, OBSERVER và tệp `data/history.txt`:

```
1 1798555150 15 1v1 SURRENDER Red Red Blue A 7 A:ann:1350:800 B:bob:200:150
<số trận> <thời điểm kết thúc, epoch giây> <thời lượng ms> <chế độ> <VICTORY|SURRENDER|FORFEIT|CANCELLED> <đội thắng|->
<đội A> <đội B> <A|B đi trước> <số lượt> rồi mỗi phi công: <A|B>:<tên>:<sát thương>:<HP còn lại>
```

| Lệnh | Phản hồi |
|---|---|
| `STATS [tên]` | `200 STATS \| User: ann \| Matches: 1 \| Wins: 1 \| Losses: 0 \| WinRate: 100.0% \| 1v1: 1 \| 2v2: 0 \| 3v3: 0 \| Damage: 1350 \| Rank: 1/2` |
| `LEADERBOARD [WINS\|RATE\|DAMAGE\|1V1\|2V2\|3V3] [n ≤ 50]` | `200 LEADERBOARD WINS 2 \| 1 ann 1 0 1000 1350 1 0 0 \| …`, mỗi mục: `<hạng> <tên> <thắng> <thua> <tỉ lệ thắng phần nghìn> <sát thương> <thắng 1v1> <2v2> <3v3>` |
| `HISTORY [n ≤ 16] [tên\|*]` | `200 HISTORY <số dòng> \| <dòng kết quả> \| …`, trận mới nhất trước. Mặc định là các trận của mình; `*` là của mọi người. Mỗi phi công có danh sách 16 trận riêng, người khác đấu nhiều tới đâu cũng không đẩy chúng ra |
| `WATCH <1\|0>` | `200 WATCH <1\|0> <số trận đang diễn ra>`, sau đó là luồng `210 FEED` |

- Bảng xếp hạng luôn xác định: cùng điểm thì xét tiếp số trận thắng, tỉ lệ, sát thương rồi tên. Bảng `RATE` xếp người chưa đủ 3 trận ở sau.
- Đầu hàng và bỏ cuộc được tính thắng / thua như bình thường. Trận chưa có phát bắn nào trúng và trận bị hủy vẫn có trong lịch sử nhưng không tính vào thống kê.
- Thống kê luôn được tính lại từ `data/history.txt`, nên không thể lệch với lịch sử và mỗi trận chỉ được tính đúng một lần.

**Luồng `FEED`** cho người xem:

```
210 FEED 1 TURN 1 ann 12000                     lượt mới: <số trận> TURN <lượt> <phi công> <ms>
210 FEED 1 STATE Red 1 ann 1000 0 Blue 1 …      toàn cảnh, giống BATTLE_STATUS UI nhưng không có DEFEND
210 FEED 1 LOG 1 0 HIT ann bob LASER 400 …      một sự kiện, giống BATTLE_LOG
210 FEED 1 RESULT 1 1798555150 15 1v1 …         dòng kết quả
```

**Thông báo đẩy** cho người trong trận:

| Mẫu | Khi nào |
|---|---|
| `210 CHALLENGE \| …` | Có lời thách đấu, đấu lại, từ chối, lời thách đấu bị hủy hoặc hết hạn |
| `210 LOBBY \| ann <Ready\|Not ready\|offline\|online>` | Đồng đội sẵn sàng, hủy sẵn sàng, rời mạng, quay lại |
| `210 Doi 'Red' … moi ban gia nhap doi! …` | Lời mời và đơn xin (mới, hết hạn hoặc bị hủy), người vào / rời đội, đổi đội trưởng (câu thông báo cho người đọc) |
| `210 BATTLE_START \| Tran #1: Doi 'Red' vs Doi 'Blue' bat dau! …` | Trận bắt đầu |
| `210 BATTLE_TURN <lượt> <đội> <phi công> <ms>` | Lượt mới |
| `210 BATTLE_HIT \| Tran #1: 'ann' (Doi 'Red') ban 'bob' (Doi 'Blue') bang MISSILE: Dam 950, giap hap thu 100, HP -450 -> HP 550/1000, Armor 0 \| Khien chan 400` | Một phát bắn (người bắn nhận `200 ATTACK` thay cho dòng này); ` \| DA BI HA!` nếu tàu bị hạ |
| `210 BATTLE_DEFEND <lượt> <phi công> <điểm khiên>` | Có người bật khiên |
| `210 BATTLE_PASS` / `BATTLE_TIMEOUT` / `BATTLE_SKIP <lượt> <phi công>` | Bỏ qua / hết giờ / phi công không còn trực tuyến |
| `210 BATTLE \| Phi cong 'bob' (Doi 'Blue') da roi mang trong tran #1.` | Mất mạng, và `da ket noi lai` khi quay lại |
| `210 BATTLE_END \| …` rồi `210 BATTLE_RESULT <dòng kết quả>` | Trận kết thúc. Ai mất mạng lúc đó nhận `BATTLE_RESULT` khi quay lại |

## 7. Các dịch vụ đi kèm

`./server 5500` mở thêm năm dịch vụ ở các cổng kế tiếp. Lệnh `SERVICES` (không cần đăng nhập) cho biết cổng thật:

```
200 SERVICES PORTAL 5501 OBSERVER 5502 VAULT 5503 BEACON 5504 ARCHIVE 5505 PLAYERS 2 MATCHES 1
```

| Dịch vụ | Giao thức | Việc trong game | Mô hình server | Đặc tả |
|---|---|---|---|---|
| PORTAL | TCP, dòng văn bản | Hồ sơ, xếp hạng, lịch sử; một tài khoản mở được nhiều cửa sổ | mỗi khách một tiến trình (`fork`) | [PORTAL.md](services/PORTAL.md) |
| OBSERVER | TCP, dòng văn bản | Xem trực tiếp mọi trận | `select` | [OBSERVER.md](services/OBSERVER.md) |
| VAULT | TCP, `Opcode \| Length \| Payload` | Mã hóa / giải mã tệp kế hoạch tác chiến | đa luồng hoặc `poll` | [VAULT.md](services/VAULT.md) |
| BEACON | UDP | Phân giải tên miền, tìm server trong LAN | I/O điều khiển bằng tín hiệu (`SIGIO`) | [BEACON.md](services/BEACON.md) |
| ARCHIVE | UDP, giao thức truyền tệp tin cậy tự thiết kế | Tải báo cáo trận, chia sẻ tệp trong đội | một vòng lặp non-blocking | [ARCHIVE.md](services/ARCHIVE.md) |

Dịch vụ nào đã dừng thì không còn trong `SERVICES`; server game không tự mở lại nó, phải khởi động lại cả server.

Các dịch vụ không đọc tệp dữ liệu của game mà hỏi server game qua `127.0.0.1`. Hai lệnh sau vì thế chỉ được chấp nhận từ chính máy chủ (`403` nếu từ máy khác):

| Lệnh | Phản hồi |
|---|---|
| `AUTH <tên> <mật khẩu>` | `200 AUTH <tên>`, `401` hoặc `429`; không mở phiên game |
| `TICKET_CHECK <vé>` | `200 TICKET_CHECK <tên>` hoặc `404` |

Từ chính máy chủ, `STATS <tên>`, `LEADERBOARD`, `HISTORY <n> <tên|*>` và `WATCH` cũng không cần đăng nhập. `TICKET` (đã đăng nhập) → `200 TICKET <48 ký tự hex>`: vé dùng để gửi tệp lên ARCHIVE, có hiệu lực 5 phút.

`DECODE <chuỗi>` tách chữ số và chữ cái: `DECODE 1ab23c` → `200 DECODE 3 3 123abc` (số lượng chữ số, số lượng chữ cái, rồi hai chuỗi liền nhau, gửi bằng một lần `writev()`); có ký tự khác thì `400 Error`. Sau `DECODE` là đúng một khoảng trắng; khoảng trắng thừa thuộc về chuỗi nên cũng nhận `400 Error`. `FIRE` dùng chung bộ tách này.

## 8. Dữ liệu trên đĩa

| Tệp | Nội dung |
|---|---|
| `data/accounts.txt` | Mỗi dòng 13 cột: `username password coins hp armor cannon30 ammo30 laser charges missiles armor_layers status locked_until`. `status` 0 là bị khóa, 1 là hoạt động; `locked_until` là epoch giây, `0 0` là khóa cho tới khi có người sửa tệp |
| `data/history.txt` | Mỗi trận một dòng như ở mục 6, chỉ ghi nối thêm |
| `data/battles/<số trận>.log` | Báo cáo trận để người đọc, tải được qua ARCHIVE. Giữ 500 trận gần nhất và mọi trận còn trong `HISTORY` của ai đó |
| `data/questions.txt` | `<loại>\|<câu hỏi>\|<đáp án>` |
| `data/shared/`, `data/vault/` | Tệp các đội chia sẻ qua ARCHIVE; tệp tạm của VAULT |
| `data/.lock` | Khóa giữ chỗ của server đang chạy |

- Khi khởi động, server cũng nhận tệp tài khoản cũ 11 cột và dạng 3 cột `UserID Password Status`; mật khẩu dạng chữ thường được băm ngay và tệp được viết lại đủ 13 cột. Bản server cũ không đọc được tệp 13 cột: muốn quay lại phải xóa hai cột cuối.
- Mỗi lần lưu là ghi trọn một tệp tạm rồi đổi tên, nên dù server bị `kill -9` hay máy mất điện, `accounts.txt` vẫn là một bản nguyên vẹn. Tiền thưởng và kết quả trận được ghi trong cùng một lần thay tệp (dòng `#match`) và được ép xuống đĩa ngay, nên không bao giờ có thưởng mà thiếu lịch sử hoặc ngược lại. Các lần lưu khác cũng ép xuống đĩa trên Windows; trên Linux thì không, nên mất điện có thể làm mất vài giây mua sắm cuối cùng.
- Mỗi thư mục `data/` chỉ dành cho một server đang chạy.
