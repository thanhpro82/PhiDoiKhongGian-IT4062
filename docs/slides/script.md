# Kịch bản thuyết trình

Lời nói cho từng trang của [PhiDoiKhongGian.pptx](PhiDoiKhongGian.pptx) (máy không có PowerPoint thì chiếu [bản PDF](PhiDoiKhongGian.pdf)). Nói vừa phải, khoảng 160 tiếng một phút, thì hết **khoảng 15 phút**, chưa tính hỏi đáp.

- Chữ *(nghiêng trong ngoặc)* là việc cần làm, không đọc lên.
- Đoạn có dấu ◇ bỏ được khi thiếu giờ. Bỏ hết các đoạn đó thì còn **khoảng 13 phút**.
- Demo trực tiếp (mục 3) thay cho trang 13 và 14 thì hết **khoảng 17,5 phút**.
- Lời nói này cũng nằm trong phần ghi chú của từng trang slide. Nhấn `Alt` + `F5` trong PowerPoint để vừa chiếu vừa nhìn ghi chú.

## 1. Chia phần

| Người nói | Trang | Thời gian | Nên đọc lại trước |
|---|---|---|---|
| **Thành** | 1 – 3, 6 – 9, 17 | khoảng 6,5 phút | [main.c](../../src/server/main.c), [net.c](../../src/server/net.c), [auth.c](../../src/server/auth.c), [PROTOCOL.md](../PROTOCOL.md) |
| **Khải** | 4 – 5, 12 – 14 | khoảng 4 phút | [stp.c](../../common/stp.c), [ARCHIVE.md](../services/ARCHIVE.md), [HOMEWORK.md](../HOMEWORK.md), [DEMO.md](../DEMO.md) |
| **Khánh** | 10 – 11, 15 – 16 | khoảng 4,5 phút | [portal.c](../../src/services/portal.c), [vault_threads.c](../../src/services/vault_threads.c), [observer.c](../../src/services/observer.c), [beacon.c](../../src/services/beacon.c), [báo cáo, mục 8](../BAO_CAO.md#8-kiểm-thử) |

Đây là cách chia gợi ý. Năm dịch vụ của HW5 – HW8 chưa gắn với issue nào, nên trước buổi bảo vệ nhóm cần chốt ai nói và ai trả lời câu hỏi về phần nào.

## 2. Lời nói từng trang

### Trang 1. Bìa

**Thành**

*(Để trang này trong lúc nối máy chiếu, chưa nói gì.)*

### Trang 2. Tên đề tài

**Thành** · 0:20

Em chào thầy cô và các bạn. Em là Nguyễn Tuấn Thành, cùng nhóm với em có Đặng Xuân Khải và Nguyễn Đức Nam Khánh. Hôm nay nhóm em xin trình bày đề tài 18 của môn Lập trình mạng: xây dựng ứng dụng trò chơi “Phi đội không gian”.

### Trang 3. Nội dung trình bày & Phân công

**Thành** · 0:45

Bài trình bày có sáu phần. Nhóm em giới thiệu trò chơi trước, rồi đến các kỹ thuật lập trình mạng đã dùng, kiến trúc và giao thức. Trọng tâm là phần bốn: từng kỹ thuật của HW5 đến HW8 được cài đặt thế nào, kèm mã thật của nhóm. Cuối cùng là demo, kiểm thử và kết luận.

*(Chỉ bảng bên phải.)* Đây là phần việc chính của mỗi người. Em phụ trách hạ tầng mạng, tài khoản, đội chơi và khôi phục phiên. Khải làm rương câu hỏi, cửa hàng và giao diện web. Khánh làm trận đấu, thống kê, lịch sử, client dòng lệnh và tích hợp.

Mời Khải giới thiệu trò chơi.

### Trang 4. Giới thiệu đề tài & Luật chơi

**Khải** · 1:00

“Phi đội không gian” là trò chơi bắn tàu theo lượt cho nhiều người. Mỗi người có một phi thuyền và một ví coin. Người chơi lập đội tối đa ba người, mở rương và trả lời câu hỏi về lập trình mạng để kiếm coin, mua trang bị, rồi thách đấu đội khác.

*(Chỉ cột phải.)* Mọi luật đều nằm ở server, vì client chạy trên máy của người chơi nên không thể tin được. Mỗi lượt có 12 giây cho một hành động. Hết giờ thì server tự chuyển lượt. Đội đi trước được chọn ngẫu nhiên, đấu lại thì đổi bên.

Về lập trình mạng, trò chơi này đặt ra ba bài toán. Một là phục vụ nhiều người cùng lúc mà không ai làm chậm ai. Hai là server phải giữ luật và đồng hồ. Ba là người chơi có thể mất mạng giữa trận mà trận đấu vẫn phải công bằng.

### Trang 5. Kỹ thuật Lập trình mạng áp dụng (HW5 – HW8)

**Khải** · 0:55

Bảng này đối chiếu tám bài tập của HW5 đến HW8 với dự án. Nguyên tắc của nhóm là mỗi kỹ thuật phải làm một việc thật trong trò chơi, không phải chương trình rời đặt bên cạnh.

Server game dùng poll() và socket non-blocking. Đi kèm là năm dịch vụ nhỏ, mỗi dịch vụ một mô hình: PORTAL dùng fork(), OBSERVER dùng select(), VAULT dùng đa luồng hoặc poll(), BEACON dùng tín hiệu SIGIO, còn ARCHIVE truyền tệp trên UDP.

◇ Nhóm em cố ý làm khác đề ở vài chỗ, đáng nói nhất là hai chỗ. Tài khoản bị khóa 60 giây chứ không khóa vĩnh viễn, để không ai phá được tài khoản của người khác bằng cách cố tình gõ sai. Và mật khẩu được băm, không lưu nguyên văn.

Mời Thành trình bày kiến trúc.

### Trang 6. Kiến trúc tổng quan Client–Server

**Thành** · 1:05

*(Chỉ khối bên trái.)* Có hai loại client. Trình duyệt không mở được socket TCP thuần, nên đi qua một cổng web viết bằng Node.js là play.mjs. Client dòng lệnh viết bằng C thì nối thẳng. Cả hai dùng chung một giao thức văn bản tới cổng 5500, nên server không cần phân biệt.

*(Chỉ khối bên phải.)* Ở phía server, net.c lo đọc ghi socket và vòng đệm. main.c là vòng lặp poll(), tách từng lệnh rồi gọi đúng module: tài khoản, đội, rương, cửa hàng, trận đấu, lịch sử. Riêng việc băm mật khẩu rất nặng nên giao cho bốn luồng phụ.

Hàng dưới là năm dịch vụ, ở các cổng từ 5501 đến 5505. Trên Linux, mỗi dịch vụ là một tiến trình riêng, nên một dịch vụ hỏng thì trận đấu vẫn chạy. Chỉ server game được ghi tệp tài khoản. Dịch vụ nào cần dữ liệu thì hỏi server qua TCP như một client bình thường, nhờ vậy không phải khóa tệp giữa các tiến trình.

### Trang 7. Máy trạng thái (FSM) & Đặc tả giao thức

**Thành** · 1:10

*(Chỉ hình bên trái.)* Đây là các trạng thái của một phi công, nhìn từ phía server. Đăng nhập xong thì rảnh. Đội trưởng gửi lời thách đấu, bên kia có 60 giây để trả lời. Nhận lời thì cả hai đội vào trận, hết trận lại trở về rảnh.

Đáng chú ý nhất là ô màu đỏ: mất mạng. Server giữ chỗ 30 giây. Trong thời gian đó, client gửi lệnh RESUME kèm vé phiên, tức là mã bí mật server cấp sau khi đăng nhập, thì trở lại đúng đội, đúng trận. Quá hạn thì phải đăng nhập lại, và nếu cả đội cùng vắng thì bị xử thua.

*(Chỉ bảng bên phải.)* Giao thức là văn bản. Mỗi lệnh là một dòng và có đúng một dòng trả lời, bắt đầu bằng mã ba chữ số giống như HTTP. Riêng mã 210 là thông báo đẩy, server tự gửi, ví dụ báo tới lượt ai.

◇ Lệnh bắn có kèm số lượt. Nếu mạng chậm, lệnh tới nơi khi lượt đã đổi, thì server từ chối bằng mã 409 chứ không bắn nhầm sang lượt sau.

### Trang 8. Vòng lặp poll() & Luồng byte TCP – HW7.1, HW8.1

**Thành** · 1:20

*(Chỉ cột trái.)* Đây là trái tim của server: một luồng, một vòng lặp. poll() ngủ cho tới khi có dữ liệu, hoặc tới đúng mốc hẹn gần nhất, ví dụ lúc hết lượt, và không ngủ quá một giây. Tỉnh dậy thì xử lý việc tới hạn, nhận kết quả băm mật khẩu, đọc và chạy lệnh, nhận kết nối mới, rồi gửi dữ liệu đi. Vì chỉ một luồng chạm vào đội và trận nên không cần khóa. Đổi lại, không bước nào trong vòng lặp được phép chờ một client.

*(Chỉ cột phải.)* TCP bảo đảm đủ byte và đúng thứ tự, nhưng không giữ ranh giới từng lệnh. Một lần đọc có thể ra hai lệnh dính nhau, hoặc chỉ nửa lệnh. Vì vậy mỗi client có vòng đệm riêng, và server chỉ chạy lệnh khi đã thấy dấu xuống dòng. Dữ liệu trong vòng đệm có thể nằm ở hai đoạn, nên readv() và writev() xử lý cả hai trong một lần gọi.

Khi gửi mà gặp EAGAIN, phần còn lại nằm chờ trong vòng đệm tới khi poll() báo ghi được. Client nào không nhận thêm dữ liệu suốt 10 giây thì bị ngắt, không ai khác phải chờ.

### Trang 9. Đăng nhập, khóa tài khoản & Khôi phục phiên – HW5.1

**Thành** · 1:25

*(Chỉ cột trái.)* Đây là HW5 bài 1: đăng nhập, và khóa tài khoản khi sai quá ba lần liên tiếp. Số lần sai gắn với tài khoản chứ không gắn với kết nối, nên ngắt ra nối lại cũng không xóa được. Mật khẩu được băm bằng PBKDF2, 600 nghìn vòng, mất khoảng 0,3 đến 0,4 giây. Nếu tính ngay trong vòng poll() thì cả server đứng lại, nên việc này giao cho luồng phụ.

*(Chỉ cột phải.)* Phần khó nhất là mất mạng giữa trận. Khi rút cáp, TCP không báo gì cả, chỉ có sự im lặng. Vì vậy client gửi PING đều đặn, và im lặng 10 giây thì server coi là mất mạng. Nhưng mất mạng không có nghĩa là rời trận: server giữ chỗ 30 giây. Trận vẫn chạy tiếp, tới lượt người vắng mà hết 12 giây thì server chuyển lượt, nên đối phương không bị treo.

Đăng nhập xong, client xin server một vé phiên, gồm 24 byte ngẫu nhiên. Khi mất mạng, client tự nối lại, gửi RESUME kèm vé đó, và nhận một vé mới.

◇ Vé cũ chỉ hết hiệu lực khi phiên mới đã gửi được lệnh đầu tiên, vì chính câu trả lời của RESUME cũng có thể mất giữa đường.

Mời Khánh trình bày các dịch vụ.

### Trang 10. Đa tiến trình fork() & Đa luồng – HW6

**Khánh** · 1:10

*(Chỉ cột trái.)* PORTAL cho xem hồ sơ phi công, bảng xếp hạng và lịch sử trận. Các khách gần như không chia sẻ gì với nhau, chỉ chung một bảng nhỏ để đếm cửa sổ đang mở, nên mỗi khách một tiến trình là cách đơn giản nhất. Tiến trình con được phép chờ thoải mái, và một con hỏng không kéo theo ai. Tiến trình cha chỉ nhận khách, gọi fork(), rồi dọn các con đã xong bằng waitpid() để không còn tiến trình zombie.

*(Chỉ cột phải.)* VAULT mã hóa tệp, ví dụ kế hoạch tác chiến, trước khi đội trưởng gửi cho đồng đội. Dịch vụ này dùng mật mã Caesar và khung Opcode, Length, Payload của đề. Mỗi khách một luồng. Semaphore giới hạn số luồng, còn mutex bảo vệ bảng khách dùng chung.

◇ VAULT còn có bản thứ hai viết bằng poll(), đúng đề HW7 bài 1. Cùng mã hóa tệp 16 MB, trên Windows hai bản nhanh ngang nhau. Trên Linux, bản poll() nhanh hơn: 0,22 giây so với 0,36 giây.

### Trang 11. Ghép kênh select() & Tín hiệu SIGIO – HW7.2, HW8.2

**Khánh** · 1:05

*(Chỉ cột trái.)* OBSERVER là khán đài để xem trực tiếp các trận đấu. Một nguồn tin phát cho tối đa 100 người xem, mỗi người cần rất ít việc, nên một vòng select() là đủ. Dù có bao nhiêu khán giả, server game chỉ phải gửi diễn biến cho đúng một kết nối. Ai đọc chậm thì chỉ làm đầy vòng đệm của chính mình rồi bị ngắt.

*(Chỉ cột phải.)* BEACON trả lời hai loại câu hỏi qua UDP: tra tên miền, và hỏi xem có server game nào trong mạng LAN không. Tra tên miền có thể phải chờ DNS cả giây. Trong lúc đó, kernel vẫn báo tín hiệu SIGIO khi có gói tới, và hàm xử lý tín hiệu trả lời ngay loại câu hỏi thứ hai.

◇ Chỗ dễ sai là tín hiệu không xếp hàng. Nhiều gói tới gần nhau có thể chỉ sinh một SIGIO, nên mỗi lần phải đọc cho tới khi gặp EAGAIN.

Mời Khải trình bày phần truyền tệp.

### Trang 12. Truyền tệp tin cậy trên UDP – HW5.2

**Khải** · 1:10

ARCHIVE dùng để tải báo cáo trận và gửi tệp cho đồng đội. Đề yêu cầu dùng UDP, mà UDP có thể làm mất, lặp hoặc đảo thứ tự gói. Vì vậy nhóm em thiết kế một giao thức tên là STP để tự lo những việc đó.

*(Chỉ hình bên trái.)* Đây là lúc một gói bị mất. Bên gửi được gửi trước cả một cửa sổ, không phải chờ từng gói. Gói 1 mất, nhưng các gói 2, 3, 4 vẫn tới. Bên nhận báo lại: còn thiếu 1, đã có 2, 3, 4. Nhờ vậy bên gửi chỉ gửi lại đúng gói 1.

*(Chỉ bên phải.)* Mỗi gói có mã kiểm tra CRC32, nhận xong thì kiểm tra lại cả tệp. Đo trên cùng một máy, tệp 5 MB gửi xong trong 0,2 giây khi không mất gói nào, và 0,9 giây khi đường truyền giả lập làm mất 5 phần trăm số gói.

◇ Cookie là ý tưởng mượn của SYN cookie. Địa chỉ nguồn của UDP giả được, nên server chỉ cấp bộ nhớ khi khách đã chứng minh mình ở đúng địa chỉ đó.

### Trang 13. Demo thực tế: Mua trang bị & Trận đấu

**Khải** · 0:35

*(Nếu chạy trực tiếp thì chuyển sang mục 3 của kịch bản, bỏ trang này và trang sau.)*

Đây là giao diện web, chụp từ chương trình thật. Bên trái là cửa hàng. Giá và sức mạnh do server gửi xuống. Dù có sửa mã trong trình duyệt cũng không mua rẻ hơn được, vì server tính lại mọi thứ.

Bên phải là trận ba đấu ba, đang tới lượt pilot1, còn 8 giây. pilot4 đang bật khiên chặn được 400 sát thương. Đồng hồ trên trang chỉ để xem, hết lượt hay chưa là do server quyết định.

### Trang 14. Demo thực tế: Rớt mạng & Khán đài OBSERVER

**Khải** · 0:35

*(Chỉ ảnh bên trái.)* Đây là lúc rớt mạng giữa trận. Trang web cho biết chỗ còn được giữ bao lâu, và tự thử nối lại mỗi giây. Có mạng lại thì về đúng trận, đúng HP, không phải đăng nhập lại.

*(Chỉ bên phải.)* Còn đây là khán đài OBSERVER, xem một trận khác, hai đấu hai, bằng client dòng lệnh viết bằng C. Lần này pilot6 ngồi ngoài, nhưng thấy ngay phát tên lửa của pilot1: giáp chặn 500, HP mất 450.

Mời Khánh trình bày phần kiểm thử.

### Trang 15. Kiểm thử & Số đo

**Khánh** · 1:10

Mỗi bộ kiểm thử khởi động server thật, rồi nói chuyện qua socket thật như một người chơi. Nhóm em cố ý gây sự cố: chia nhỏ lệnh, làm mất 20 phần trăm số gói, rút cáp trong một mạng LAN ảo, và tắt server bằng kill -9 đúng lúc đang ghi tệp.

◇ Luật chơi còn được viết lại độc lập bằng Python. Một chương trình chơi ngẫu nhiên khoảng 74 nghìn lệnh, còn bản viết lại đó tính lại từng lượt, từng phát bắn, kết quả và số coin để so với server.

*(Chỉ bảng bên phải.)* Lần chạy cuối không có lỗi nào trên cả Windows và Ubuntu. Mỗi bên bỏ qua một bộ vì máy thiếu điều kiện chạy. Đáng chú ý nhất là dòng màu đỏ: khi 30 người cùng đăng ký, tức là 30 lần băm mật khẩu, người khác vẫn được trả lời trong chưa đầy 5 mili giây.

Nhóm em xin nói rõ là chưa thử được trên hai máy tính vật lý. Lần thử qua Tailscale dùng hai nút mạng trên cùng một máy.

### Trang 16. Kết luận & Hướng phát triển

**Khánh** · 0:55

Tóm lại, nhóm em đã hoàn thành trò chơi với server viết bằng C, client dòng lệnh và giao diện web, và dùng đủ tám bài tập của HW5 đến HW8.

Quay lại ba bài toán ban đầu. Không ai làm chậm ai, nhờ vòng poll() với socket non-blocking, còn việc nặng giao cho luồng phụ. Server giữ luật và đồng hồ. Và mất mạng giữa trận thì vẫn trở lại được đúng chỗ.

Hạn chế lớn nhất là đường truyền chưa mã hóa, nên hiện chỉ nên chơi trong mạng tin cậy hoặc qua VPN.

◇ Trận đang đấu chỉ nằm trong RAM. Server tắt thì trận đó mất, còn tài khoản, coin và lịch sử thì không. Hướng phát triển là thêm TLS, lưu trận ra tệp, và chuyển sang SQLite khi có nhiều người chơi hơn.

### Trang 17. THANK YOU !

**Thành** · 0:15

Phần trình bày của nhóm em đến đây là hết. Nhóm em cảm ơn thầy cô và các bạn đã lắng nghe, và sẵn sàng trả lời câu hỏi ạ.

## 3. Demo trực tiếp (khoảng 4 phút, thay trang 13 và 14)

Trình tự dưới đây đã chạy thử trọn vẹn bằng hai cửa sổ Chrome và client OBSERVER trên Windows 11.

### Chuẩn bị trước khi vào phòng

Mở ba cửa sổ lệnh tại thư mục dự án:

```bash
cp data/accounts.txt accounts.bak                            # để trả lại dữ liệu sau buổi demo
make -j4                                                     # Windows: mingw32-make -j4

./server 5500 --first-turn challenger --turn-seconds 60      # cửa sổ lệnh 1; mỗi lượt 60 giây cho kịp nói
node play.mjs 127.0.0.1 5500 8080                            # cửa sổ lệnh 2
./client --service OBSERVER 127.0.0.1 5502                   # cửa sổ lệnh 3: pilot6, 123456, rồi chọn 3
```

Mở <http://127.0.0.1:8080> ở hai cửa sổ trình duyệt đặt cạnh nhau, gọi là W1 và W2:

1. *Register*: W1 là `web1`, W2 là `web2`, mật khẩu `123456`.
2. W1 nhấn phím `3`, mở rương Gold và trả lời đúng để có 2000 coin (đáp án ở cột cuối của [questions.txt](../../data/questions.txt)). Sau đó nhấn `Esc`: hộp thoại còn mở thì các phím tắt không chạy.
3. W1, W2 nhấn phím `2`, lập đội `Stars` và `Comets`.

### Khi trình bày

| Bước | Làm | Phải thấy | Nói |
|---|---|---|---|
| 1 | W1: phím `4`, mua Missile | Coin từ 2,000 còn 1,200 | Giá do server gửi xuống, tiền cũng do server trừ. |
| 2 | W1, W2: phím `5`, *Ready up*. W1: *1v1 challenge*. W2: *Accept* | `TURN 1`, hai đồng hồ cùng chạy | Hai trình duyệt, một trận đấu. Lượt và đồng hồ đều do server giữ. |
| 3 | W1: phím `E` | W2 mất 950 HP; cửa sổ OBSERVER in ra phát bắn | Khán đài là một dịch vụ khác, dùng `select()`, và thấy phát bắn ngay lập tức. |
| 4 | W2: phím `D`. W1: phím `Q` | `400 shield`, rồi `200 blocked` | Khiên chặn được 400 sát thương, nên phát đạn 200 không làm mất HP. |
| 5 | Cửa sổ lệnh 2: Ctrl+C, đợi vài giây, nhấn `↑` rồi Enter để chạy lại | Hai trang hiện `Reconnecting…`, rồi trở lại trận | Cả hai người chơi vừa mất kết nối. Server giữ chỗ 30 giây, hai trang tự nối lại bằng vé phiên và về đúng trận, đúng HP. |
| 6 | W2: phím `P`. W1: phím `Q` | `Victory!` ở W1, `Defeat` ở W2 | Kết quả và tiền thưởng được lưu xong rồi mới báo. |

- Bước 5 phải xong trong 30 giây, quá hạn thì cả hai mất chỗ.
- Có gì trục trặc thì quay lại trang 13 và 14, nói tiếp theo ảnh chụp.
- Xong buổi: tắt server rồi `cp accounts.bak data/accounts.txt`.
- Muốn demo đủ mọi chức năng thì theo [DEMO.md](../DEMO.md). Muốn thử riêng từng dịch vụ thì theo [HOMEWORK.md, mục 3](../HOMEWORK.md#3-thử-nhanh-từng-phần).

## 4. Câu hỏi dự kiến

**Vì sao server game chỉ dùng một luồng?** (Thành)<br>
Mọi người chơi dùng chung đội, trận và lượt. Một luồng thì không cần khóa, và các lệnh có thứ tự rõ ràng. Việc nặng nhất là băm mật khẩu đã giao cho luồng phụ. Đo với 100 client gửi dồn trên Windows, server trả lời khoảng 479.000 lệnh `PING` mỗi giây.

**Sao không dùng `epoll`?** (Thành)<br>
Server nhận tối đa 128 kết nối nên `poll()` là đủ. `poll()` còn chạy được trên Windows qua `WSAPoll`, trong khi `epoll` chỉ có trên Linux.

**TCP đã tin cậy, sao còn cần `PING`?** (Thành)<br>
Khi rút cáp, không có gói FIN hay RST nào tới, nên server không biết client đã mất. Keepalive mặc định của TCP chờ tới hai giờ mới dò. Vì vậy client gửi `PING` đều đặn, im lặng 10 giây thì server coi là mất mạng. `PING` còn phát hiện được client bị treo, điều mà keepalive không thấy. Client nào không gửi `PING` thì server vẫn dò bằng keepalive, đã rút ngắn còn 5 giây.

**Người khác lấy được vé phiên thì sao?** (Thành)<br>
Phiên đang hoạt động thì không ai giành được, kể cả khi có vé, và vé đổi sau mỗi lần dùng. Nhưng đường truyền chưa mã hóa, nên người nghe lén trong cùng mạng vẫn đọc được vé và mật khẩu. Vì vậy chỉ nên chơi trong mạng tin cậy hoặc qua VPN.

**Vì sao chỉ khóa tài khoản 60 giây?** (Thành)<br>
Nếu khóa vĩnh viễn, ai cũng làm mất được tài khoản của người khác bằng cách cố tình gõ sai bốn lần. Người quản lý server vẫn khóa hẳn được trong tệp tài khoản.

**Đề HW5 cho một tài khoản mở nhiều cửa sổ, nhóm có làm không?** (Thành)<br>
Có, ở PORTAL và OBSERVER. Trong game thì mỗi tài khoản chỉ một phiên, vì hai cửa sổ cùng điều khiển một con tàu thì không công bằng.

**HW8.1 yêu cầu tách chữ số và chữ cái, phần đó ở đâu?** (Thành)<br>
Ở lệnh `DECODE`: `1ab23c` cho ra `123` và `abc`, gửi đi bằng một lần `writev()`. Lệnh bắn nhanh `FIRE` dùng lại phép tách này, ví dụ `M2` là bắn tên lửa vào tàu thứ hai. Thử trong client dòng lệnh ở mục `37` và mục `30`.

**Năm dịch vụ của HW5 – HW8 do ai làm?**<br>
*(Nhóm chốt câu trả lời trước buổi bảo vệ, theo đúng việc mỗi người đã làm, rồi có thể ghi thêm vào bảng ở trang 3.)*

**`select()` khác `poll()` ở chỗ nào?** (Khánh)<br>
`select()` dùng các tập có kích thước cố định `FD_SETSIZE` và phải dựng lại trước mỗi lần gọi. `poll()` dùng một mảng, không có giới hạn đó. OBSERVER nhận tối đa 100 người xem nên `select()` vừa đủ.

**Vì sao phải gọi `waitpid()`?** (Khánh)<br>
Tiến trình con đã xong mà cha không nhận kết quả thì thành zombie, vẫn chiếm chỗ trong bảng tiến trình. Cha được báo bằng `SIGCHLD`, rồi gọi `waitpid()` với `WNOHANG` để dọn mà không phải chờ.

**Sao không tra DNS ngay trong hàm xử lý tín hiệu?** (Khánh)<br>
Hàm tra DNS có thể chờ nhiều giây, lại dùng `malloc()` và khóa bên trong, nên gọi ở đó có thể làm treo cả tiến trình. Hàm xử lý `SIGIO` chỉ gọi các hàm an toàn với tín hiệu như `recvfrom()` và `sendto()`. Việc tra tên miền để cho vòng lặp chính.

**Mật mã Caesar thì bảo vệ được gì?** (Khánh)<br>
Gần như không, vì chỉ có 26 khóa. Đề HW6 yêu cầu Caesar; trọng tâm của bài là nhận tệp, xử lý rồi trả lại cho nhiều khách cùng lúc.

**Windows không có `fork()` và `SIGIO`, vậy chạy thế nào?** (Khánh)<br>
Bản Linux dùng đúng `fork()` và `SIGIO`. Bản Windows thay bằng luồng: PORTAL mỗi khách một luồng, BEACON có một luồng chờ trong `recvfrom()`. Phần xử lý phía sau dùng chung.

**Server tắt đột ngột giữa trận thì mất gì?** (Khánh)<br>
Trận đang đấu nằm trong RAM nên mất, đạn và HP đã dùng không được hoàn lại. Tài khoản, coin và lịch sử thì không mất: server ghi ra tệp tạm rồi mới đổi tên, và tiền thưởng được ghi cùng một lần với kết quả trận. Nhóm đã thử bằng `kill -9`, chưa thử rút điện máy thật.

**Đội đi trước có lợi thế không?** (Khánh)<br>
Có. Mô phỏng cho thấy đội đi trước thắng 60 đến 73 phần trăm khi hai đội mua đồ ngẫu nhiên, và luôn thắng nếu không ai mua gì. Vì vậy server chọn ngẫu nhiên đội đi trước, và đấu lại thì đổi bên. Xem [BALANCE.md](../BALANCE.md).

**Đã thử trên nhiều máy thật chưa?** (Khánh)<br>
Chưa. Nhóm đã thử trong một mạng LAN ảo của Linux và qua Tailscale, nhưng tất cả đều nằm trên một máy tính. *(Nếu nhóm kịp làm [DEMO.md, mục 8](../DEMO.md#8-trên-nhiều-máy-lan-hoặc-vpn) trước buổi bảo vệ thì sửa câu này, và sửa trang 15, 16.)*

**Truyền tệp sao không dùng TCP?** (Khải)<br>
Đề HW5 yêu cầu dùng UDP và tự thiết kế phần tin cậy. STP có số thứ tự, CRC32, ACK chọn lọc, cửa sổ trượt và hẹn giờ gửi lại. Đã thử với đường truyền mất 20 phần trăm số gói, tệp vẫn nguyên vẹn.

**Sửa mã trang web thì có gian lận được không?** (Khải)<br>
Không. Client chỉ gửi ý định. Giá, sát thương, lượt, đồng hồ và đáp án câu hỏi đều do server giữ và kiểm tra lại.
