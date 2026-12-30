# Kịch bản thuyết trình

Lời nói cho từng trang của [PhiDoiKhongGian.pptx](PhiDoiKhongGian.pptx) (máy không có PowerPoint thì chiếu [bản PDF](PhiDoiKhongGian.pdf)). Nói vừa phải, khoảng 160 tiếng một phút, thì hết **khoảng 16 phút**, chưa tính hỏi đáp.

- Chữ *(nghiêng trong ngoặc)* là việc cần làm, không đọc lên.
- Đoạn có dấu ◇ bỏ được khi thiếu giờ. Bỏ hết các đoạn đó thì còn **khoảng 14,5 phút**.
- Demo trực tiếp (mục 3) thay cho trang 13 và 14 thì hết **khoảng 18,5 phút**.
- Lời nói này cũng nằm trong phần ghi chú của từng trang slide. Nhấn `Alt` + `F5` trong PowerPoint để vừa chiếu vừa nhìn ghi chú.

## 1. Chia phần

| Người nói | Trang | Thời gian | Nên đọc lại trước |
|---|---|---|---|
| **Thành** | 1 – 3, 6 – 9, 17 | khoảng 7 phút | [main.c](../../src/server/main.c), [net.c](../../src/server/net.c), [auth.c](../../src/server/auth.c), [PROTOCOL.md](../PROTOCOL.md) |
| **Khải** | 4 – 5, 12 – 14 | khoảng 4,5 phút | [stp.c](../../common/stp.c), [ARCHIVE.md](../services/ARCHIVE.md), [NETWORKING.md](../NETWORKING.md), [DEMO.md](../DEMO.md) |
| **Khánh** | 10 – 11, 15 – 16 | khoảng 5 phút | [portal.c](../../src/services/portal.c), [vault_threads.c](../../src/services/vault_threads.c), [observer.c](../../src/services/observer.c), [beacon.c](../../src/services/beacon.c), [báo cáo, mục 8](../BAO_CAO.md#8-kiểm-thử) |

Đây là cách chia gợi ý. Năm dịch vụ đi kèm chưa gắn với issue nào, nên trước buổi bảo vệ nhóm cần chốt ai nói và ai trả lời câu hỏi về phần nào.

## 2. Lời nói từng trang

Cả bài đi theo một câu hỏi: **điều gì có thể làm trận đấu đứng lại?** Trang 5 đặt câu hỏi, trang 6 đến 12 giải từng tình huống, trang 15 trả lời bằng số đo. Khi nói, luôn kể tình huống trong game trước, rồi mới nói tới kỹ thuật.

### Trang 1. Bìa

**Thành**

*(Để trang này trong lúc nối máy chiếu, chưa nói gì.)*

### Trang 2. Tên đề tài

**Thành** · 0:20

Em chào thầy cô và các bạn. Em là Nguyễn Tuấn Thành, cùng nhóm với em có Đặng Xuân Khải và Nguyễn Đức Nam Khánh. Hôm nay nhóm em xin trình bày đề tài 18 của môn Lập trình mạng: xây dựng ứng dụng trò chơi “Phi đội không gian”.

### Trang 3. Nội dung trình bày & Phân công

**Thành** · 0:45

Bài trình bày có sáu phần. Nhóm em giới thiệu trò chơi trước, rồi đặt ra một câu hỏi: điều gì có thể làm trận đấu đứng lại? Kiến trúc, giao thức và mã nguồn ở các phần sau đều để trả lời câu hỏi đó. Cuối cùng là demo, và kiểm chứng bằng số đo.

*(Chỉ bảng bên phải.)* Đây là phần việc chính của mỗi người. Em phụ trách hạ tầng mạng, tài khoản, đội chơi và khôi phục phiên. Khải làm rương câu hỏi, cửa hàng và giao diện web. Khánh làm trận đấu, thống kê, lịch sử, client dòng lệnh và tích hợp.

Mời Khải giới thiệu trò chơi.

### Trang 4. Giới thiệu đề tài & Luật chơi

**Khải** · 0:50

“Phi đội không gian” là trò chơi bắn tàu theo lượt cho nhiều người. Mỗi người có một phi thuyền và một ví coin. Người chơi lập đội tối đa ba người, mở rương và trả lời câu hỏi về lập trình mạng để kiếm coin, mua trang bị, rồi thách đấu đội khác.

*(Chỉ cột phải.)* Mọi luật đều nằm ở server, vì client chạy trên máy của người chơi nên không thể tin được. Đội đi trước được chọn ngẫu nhiên, đấu lại thì đổi bên. Mỗi lượt có 12 giây cho một hành động, hết giờ thì server tự chuyển lượt.

Xin thầy cô để ý con số 12 giây này, vì nó quyết định gần như mọi lựa chọn về mạng của nhóm em.

### Trang 5. Điều gì có thể làm trận đấu đứng lại?

**Khải** · 0:55

Lượt nào cũng có đồng hồ, và mọi người chơi chung một server. Nếu server dừng lại chờ một người, cả phòng cùng đứng hình. Vì vậy câu hỏi xuyên suốt của nhóm em là: điều gì có thể làm trận đấu đứng lại?

*(Chỉ cột bên trái.)* Đây đều là chuyện xảy ra thật khi chơi. Có người mạng chậm, có người đang đăng nhập, có người rút cáp giữa trận. Rồi khán giả vào xem, người khác mở hồ sơ, tải báo cáo.

*(Chỉ cột bên phải, rồi dòng dưới cùng.)* Cách giải khác nhau, nhưng chung một nguyên tắc: vòng lặp của trận đấu không bao giờ chờ ai, việc nào phải chờ thì đưa ra ngoài. Đưa ra thành luồng, thành tiến trình hay thành một vòng lặp khác là tùy tính chất của việc đó.

Mời Thành trình bày kiến trúc.

### Trang 6. Kiến trúc: trận đấu ở giữa, việc phải chờ ở ngoài

**Thành** · 1:10

*(Chỉ khối bên trái.)* Có hai loại client. Trình duyệt không mở được socket TCP thuần, nên đi qua một cổng web viết bằng Node.js là play.mjs. Client dòng lệnh viết bằng C thì nối thẳng. Cả hai dùng chung một giao thức văn bản tới cổng 5500, nên server không cần phân biệt.

*(Chỉ khối bên phải.)* Ở giữa là trận đấu. net.c lo đọc ghi socket và vòng đệm. main.c là vòng lặp chính, tách từng lệnh rồi gọi đúng module: tài khoản, đội, rương, cửa hàng, trận đấu, lịch sử. Riêng việc băm mật khẩu rất nặng nên giao cho bốn luồng phụ.

*(Chỉ hàng dưới.)* Những việc phải chờ nằm ở ngoài, trong năm dịch vụ: hồ sơ, khán đài, mã hóa kế hoạch, tìm server và kho báo cáo. Trên Linux, mỗi dịch vụ là một tiến trình riêng, nên một dịch vụ hỏng thì trận đấu vẫn chạy. Chỉ server game được ghi tệp tài khoản. Dịch vụ nào cần dữ liệu thì hỏi server qua TCP như một client bình thường, nhờ vậy không phải khóa tệp giữa các tiến trình.

### Trang 7. Máy trạng thái (FSM) & Đặc tả giao thức

**Thành** · 1:20

*(Chỉ hình bên trái.)* Đây là các trạng thái của một phi công, nhìn từ phía server. Đăng nhập xong thì rảnh. Đội trưởng gửi lời thách đấu, bên kia có 60 giây để trả lời. Nhận lời thì cả hai đội vào trận, hết trận lại trở về rảnh.

Đáng chú ý nhất là ô màu đỏ: mất mạng. Server giữ chỗ 30 giây. Trong thời gian đó, client gửi lệnh RESUME kèm vé phiên, tức là mã bí mật server cấp sau khi đăng nhập, thì trở lại đúng đội, đúng trận. Quá hạn thì phải đăng nhập lại, và nếu cả đội cùng vắng thì bị xử thua.

*(Chỉ bảng bên phải.)* Giao thức là văn bản. Mỗi lệnh là một dòng và có đúng một dòng trả lời, bắt đầu bằng mã ba chữ số giống như HTTP. Riêng mã 210 là thông báo đẩy, server tự gửi, ví dụ báo tới lượt ai.

Vì chỉ có 12 giây, người chơi dòng lệnh có cách bắn nhanh: gõ M2 là tên lửa vào tàu thứ hai. Server tự tách chữ và số.

◇ Lệnh bắn có kèm số lượt. Nếu mạng chậm, lệnh tới nơi khi lượt đã đổi, thì server từ chối bằng mã 409 chứ không bắn nhầm sang lượt sau.

### Trang 8. Nhiều người chơi cùng lúc, không ai phải chờ ai

**Thành** · 1:25

Tình huống đầu tiên: trong phòng có một người mạng rất chậm. Nếu server đọc lần lượt từng người và chờ người đó, tất cả những người khác phải chờ theo.

*(Chỉ cột trái.)* Vì vậy trái tim của server là một luồng, một vòng lặp. poll() theo dõi mọi người cùng lúc, và ngủ cho tới khi có dữ liệu, hoặc tới đúng mốc hẹn gần nhất, ví dụ lúc hết lượt. Tỉnh dậy thì xử lý việc tới hạn, đọc và chạy lệnh, nhận kết nối mới, rồi gửi dữ liệu đi. Vì chỉ một luồng chạm vào đội và trận nên không cần khóa.

*(Chỉ cột phải.)* Mạng chậm còn gây chuyện khác: lệnh bắn tới nơi mới được một nửa, hoặc hai lệnh dính liền nhau. TCP bảo đảm đủ byte và đúng thứ tự, nhưng không giữ ranh giới từng lệnh. Vì vậy mỗi client có vòng đệm riêng, và server chỉ chạy lệnh khi đã thấy dấu xuống dòng. Dữ liệu trong vòng đệm có thể nằm ở hai đoạn, nên readv() và writev() xử lý cả hai trong một lần gọi.

Khi gửi mà gặp EAGAIN, phần còn lại nằm chờ trong vòng đệm tới khi poll() báo ghi được. Client nào không nhận thêm dữ liệu suốt 10 giây thì bị ngắt, những người khác không hề bị ảnh hưởng.

### Trang 9. Có người đăng nhập, có người rớt mạng, trận vẫn chạy

**Thành** · 1:35

*(Chỉ cột trái.)* Tình huống thứ hai: trận đang căng thì có người đăng nhập. Mật khẩu được băm bằng PBKDF2, 600 nghìn vòng, mất khoảng 0,3 đến 0,4 giây, chậm như vậy là cố ý để khó dò. Nhưng nếu tính ngay trong vòng lặp thì cả phòng đứng hình ngần ấy thời gian. Vì vậy server giao việc này cho luồng phụ, băm xong mới quay lại vòng lặp. Sai quá ba lần liên tiếp thì khóa. Số lần sai gắn với tài khoản chứ không gắn với kết nối, nên ngắt ra nối lại cũng không xóa được.

*(Chỉ cột phải.)* Tình huống khó nhất là rút cáp giữa trận. TCP không báo gì cả, chỉ có sự im lặng. Vì vậy client gửi PING đều đặn, và im lặng 10 giây thì server coi là mất mạng. Nhưng mất mạng không có nghĩa là rời trận: server giữ chỗ 30 giây. Trận vẫn chạy tiếp, tới lượt người vắng mà hết 12 giây thì server chuyển lượt, nên đối phương không bị treo.

Đăng nhập xong, client xin server một vé phiên, gồm 24 byte ngẫu nhiên. Khi mất mạng, client tự nối lại, gửi RESUME kèm vé đó, và nhận một vé mới.

◇ Vé cũ chỉ hết hiệu lực khi phiên mới đã gửi được lệnh đầu tiên, vì chính câu trả lời của RESUME cũng có thể mất giữa đường.

Mời Khánh trình bày những việc được đưa ra ngoài.

### Trang 10. Việc phải chờ lâu thì có chỗ riêng để chờ

**Khánh** · 1:25

Có những việc vốn phải chờ. Nhóm em không bỏ chúng, mà cho chúng một chỗ riêng, để chờ bao lâu cũng không ảnh hưởng tới trận đấu.

*(Chỉ cột trái.)* Đang đấu, người chơi vẫn có thể mở hồ sơ hay bảng xếp hạng ở cửa sổ khác. PORTAL cho mỗi cửa sổ một tiến trình. Các cửa sổ gần như không chia sẻ gì với nhau, chỉ chung một bảng nhỏ để đếm cửa sổ đang mở, nên đây là cách đơn giản nhất: tiến trình con được phép chờ, và một con hỏng không kéo theo ai. Tiến trình cha chỉ nhận khách, gọi fork(), rồi dọn các con đã xong bằng waitpid() để không còn tiến trình zombie.

*(Chỉ cột phải.)* Trước trận, đội trưởng mã hóa kế hoạch tác chiến rồi mới gửi cho đồng đội. Tệp có thể nặng tới 16 MB, vừa phải chờ mạng vừa phải tính, nên VAULT cho mỗi khách một luồng. Semaphore giới hạn số luồng, còn mutex bảo vệ bảng khách dùng chung.

◇ VAULT còn có bản thứ hai viết bằng poll(), để so sánh hai cách trên đúng một công việc. Cùng mã hóa tệp 16 MB, trên Windows hai bản nhanh ngang nhau. Trên Linux, bản poll() nhanh hơn: 0,22 giây so với 0,36 giây.

### Trang 11. Khán đài cho 100 người & Tìm server trong phòng máy

**Khánh** · 1:15

*(Chỉ cột trái.)* Trận hay thì có người xem. Nếu server game tự gửi từng phát bắn cho 100 khán giả, nó sẽ bận vì khán giả hơn là vì người chơi. Vì vậy server game chỉ gửi cho đúng một kết nối, là khán đài OBSERVER, rồi khán đài phát lại cho mọi người. Khán giả đông, nhưng mỗi người cần rất ít việc, nên một vòng select() là đủ. Ai đọc chậm thì chỉ làm đầy vòng đệm của chính mình rồi bị ngắt.

*(Chỉ cột phải.)* Còn người mới vào phòng máy thì chưa biết địa chỉ server. Client hỏi cả mạng LAN bằng gói UDP quảng bá, và BEACON phải trả lời ngay. Khó ở chỗ BEACON còn lo tra tên miền, có khi phải chờ DNS cả giây. Trong lúc đó, kernel vẫn báo tín hiệu SIGIO khi có gói tới, và hàm xử lý tín hiệu chen ngang để trả lời người đang tìm server.

◇ Chỗ dễ sai là tín hiệu không xếp hàng. Nhiều gói tới gần nhau có thể chỉ sinh một SIGIO, nên mỗi lần phải đọc cho tới khi gặp EAGAIN.

Mời Khải kể chuyện sau trận đấu.

### Trang 12. Báo cáo trận về đủ từng byte, dù mạng làm mất gói

**Khải** · 1:20

Trận xong, ai cũng muốn tải báo cáo về xem lại, hoặc gửi tệp cho đồng đội. Tệp có thể tới 5 MB, nên không được chen vào đường đi của lệnh bắn. Nhóm em cho nó một đường riêng trên UDP. Nhưng UDP có thể làm mất, lặp hoặc đảo thứ tự gói, nên nhóm em thiết kế một giao thức tên là STP để tự lo những việc đó.

*(Chỉ hình bên trái.)* Đây là lúc một gói bị mất. Bên gửi được gửi trước cả một cửa sổ, không phải chờ từng gói. Gói 1 mất, nhưng các gói 2, 3, 4 vẫn tới. Bên nhận báo lại: còn thiếu 1, đã có 2, 3, 4. Nhờ vậy bên gửi chỉ gửi lại đúng gói 1.

*(Chỉ bên phải.)* Mỗi gói có mã kiểm tra CRC32, nhận xong thì kiểm tra lại cả tệp. Đo trên cùng một máy, tệp 5 MB gửi xong trong 0,2 giây khi không mất gói nào, và 0,9 giây khi đường truyền giả lập làm mất 5 phần trăm số gói.

◇ Cookie là ý tưởng mượn của SYN cookie. Địa chỉ nguồn của UDP giả được, nên server chỉ cấp bộ nhớ khi khách đã chứng minh mình ở đúng địa chỉ đó.

### Trang 13. Demo thực tế: Mua trang bị & Trận đấu

**Khải** · 0:40

*(Nếu chạy trực tiếp thì chuyển sang mục 3 của kịch bản, bỏ trang này và trang sau.)*

Đây là giao diện web, chụp từ chương trình thật. Bên trái là cửa hàng. Giá và sức mạnh do server gửi xuống. Dù có sửa mã trong trình duyệt cũng không mua rẻ hơn được, vì server tính lại mọi thứ.

Bên phải là trận ba đấu ba, đang tới lượt pilot1, còn 8 giây. pilot4 đang bật khiên chặn được 400 sát thương. Đồng hồ trên trang chỉ để xem. Đồng hồ thật nằm trong vòng lặp của server, đủ 12 giây là nó tự tỉnh dậy và chuyển lượt.

### Trang 14. Demo thực tế: Rớt mạng & Khán đài

**Khải** · 0:40

*(Chỉ ảnh bên trái.)* Đây là lúc rớt mạng giữa trận. Trang web cho biết chỗ còn được giữ bao lâu, và mỗi giây tự nối lại một lần bằng vé phiên. Có mạng lại thì về đúng trận, đúng HP, không phải đăng nhập lại.

*(Chỉ bên phải.)* Còn đây là khán đài, đang xem một trận khác, hai đấu hai, bằng client dòng lệnh viết bằng C. Lần này pilot6 ngồi ngoài, nhưng thấy ngay phát tên lửa của pilot1: giáp chặn 500, HP mất 450.

Mời Khánh trả lời câu hỏi ở đầu bài bằng số đo.

### Trang 15. Kiểm chứng: trận đấu có đứng lại không?

**Khánh** · 1:15

Để trả lời câu hỏi đó, mỗi bộ kiểm thử khởi động server thật, rồi nói chuyện qua socket thật như một người chơi. Nhóm em cố ý gây sự cố: chia nhỏ lệnh, làm mất 20 phần trăm số gói, rút cáp trong một mạng LAN ảo, và tắt server bằng kill -9 đúng lúc đang ghi tệp.

◇ Luật chơi còn được viết lại độc lập bằng Python. Một chương trình chơi ngẫu nhiên khoảng 99 nghìn lệnh, còn bản viết lại đó tính lại từng lượt, từng phát bắn, kết quả và số coin để so với server.

*(Chỉ dòng màu đỏ.)* Và đây là câu trả lời. Khi 30 người cùng đăng ký, tức là 30 lần băm mật khẩu, người khác vẫn được trả lời trong chưa đầy 5 mili giây. Trận đấu không đứng lại.

Lần chạy cuối không có lỗi nào trên cả Windows và Ubuntu. Mỗi bên bỏ qua một bộ vì máy thiếu điều kiện chạy. Nhóm em xin nói rõ là chưa thử được trên hai máy tính vật lý. Lần thử qua Tailscale dùng hai nút mạng trên cùng một máy.

### Trang 16. Kết luận & Hướng phát triển

**Khánh** · 1:00

Tóm lại, nhóm em đã hoàn thành trò chơi với server viết bằng C, client dòng lệnh và giao diện web.

Điều nhóm em rút ra là không có một cách phục vụ đúng cho mọi việc. Trận đấu có dữ liệu chung thì nằm trong một vòng lặp. Việc tính nặng thì giao cho luồng phụ. Việc phải chờ thì có tiến trình, luồng hoặc dịch vụ riêng. Nhờ vậy trận đấu không phải chờ ai, và người rớt mạng vẫn trở lại được đúng chỗ.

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
| 3 | W1: phím `E` | W2 mất 950 HP; cửa sổ OBSERVER in ra phát bắn | Khán đài là một dịch vụ riêng: thêm khán giả thì server game cũng không phải gửi thêm phát bắn nào, mà ai cũng thấy ngay. |
| 4 | W2: phím `D`. W1: phím `Q` | `400 shield`, rồi `200 blocked` | Khiên chặn được 400 sát thương, nên phát đạn 200 không làm mất HP. |
| 5 | Cửa sổ lệnh 2: Ctrl+C, đợi vài giây, nhấn `↑` rồi Enter để chạy lại | Hai trang hiện `Reconnecting…`, rồi trở lại trận | Cả hai người chơi vừa mất kết nối, nhưng trận đấu thì không mất. Server giữ chỗ 30 giây, hai trang tự nối lại bằng vé phiên và về đúng trận, đúng HP. |
| 6 | W2: phím `P`. W1: phím `Q` | `Victory!` ở W1, `Defeat` ở W2 | Kết quả và tiền thưởng được lưu xong rồi mới báo. |

- Bước 5 phải xong trong 30 giây, quá hạn thì cả hai mất chỗ.
- Có gì trục trặc thì quay lại trang 13 và 14, nói tiếp theo ảnh chụp.
- Xong buổi: tắt server rồi `cp accounts.bak data/accounts.txt`.
- Muốn demo đủ mọi chức năng thì theo [DEMO.md](../DEMO.md). Muốn thử riêng từng dịch vụ thì theo [NETWORKING.md, mục 3](../NETWORKING.md#3-tự-thử-từng-phần).

## 4. Câu hỏi dự kiến

**Vì sao server game chỉ dùng một luồng?** (Thành)<br>
Mọi người chơi dùng chung đội, trận và lượt. Một luồng thì không cần khóa, và các lệnh có thứ tự rõ ràng. Việc nặng nhất là băm mật khẩu đã giao cho luồng phụ. Đo với 100 client gửi dồn trên Windows, server trả lời khoảng 479.000 lệnh `PING` mỗi giây.

**Sao không dùng một cách phục vụ cho mọi việc?** (Khánh)<br>
Vì tính chất của từng việc khác nhau. Trận đấu có dữ liệu chung, nên một luồng giữ hết là an toàn nhất. Cửa sổ hồ sơ gần như không chung gì mà lại hay phải chờ, nên mỗi cửa sổ một tiến trình. Khán giả thì đông mà mỗi người rất ít việc, nên một vòng lặp là đủ. Nếu mỗi người chơi là một tiến trình thì phải chia sẻ và khóa cả trận đấu. Còn nếu mọi hồ sơ chung một vòng lặp thì mỗi chỗ chờ phải viết thành một máy trạng thái, phức tạp hơn nhiều.

**Sao không dùng `epoll`?** (Thành)<br>
Server nhận tối đa 128 kết nối nên `poll()` là đủ. `poll()` còn chạy được trên Windows qua `WSAPoll`, trong khi `epoll` chỉ có trên Linux.

**TCP đã tin cậy, sao còn cần `PING`?** (Thành)<br>
Khi rút cáp, không có gói FIN hay RST nào tới, nên server không biết client đã mất. Keepalive mặc định của TCP chờ tới hai giờ mới dò. Vì vậy client gửi `PING` đều đặn, im lặng 10 giây thì server coi là mất mạng. `PING` còn phát hiện được client bị treo, điều mà keepalive không thấy. Client nào không gửi `PING` thì server vẫn dò bằng keepalive, đã rút ngắn còn 5 giây.

**Người khác lấy được vé phiên thì sao?** (Thành)<br>
Phiên đang hoạt động thì không ai giành được, kể cả khi có vé, và vé đổi sau mỗi lần dùng. Nhưng đường truyền chưa mã hóa, nên người nghe lén trong cùng mạng vẫn đọc được vé và mật khẩu. Vì vậy chỉ nên chơi trong mạng tin cậy hoặc qua VPN.

**Vì sao chỉ khóa tài khoản 60 giây?** (Thành)<br>
Nếu khóa vĩnh viễn, ai cũng làm mất được tài khoản của người khác bằng cách cố tình gõ sai bốn lần. Người quản lý server vẫn khóa hẳn được trong tệp tài khoản.

**Một tài khoản mở nhiều cửa sổ được không?** (Thành)<br>
Được, ở cổng hồ sơ PORTAL và khán đài OBSERVER. Trong game thì mỗi tài khoản chỉ một phiên, vì hai cửa sổ cùng điều khiển một con tàu thì không công bằng.

**Mã bắn nhanh `M2` được hiểu thế nào?** (Thành)<br>
Server tách mã thành phần chữ và phần số: `M` là tên lửa, `2` là tàu thứ hai, gõ `2m` cũng được. Phép tách này còn có lệnh riêng là `DECODE`: `1ab23c` cho ra `123` và `abc`, gửi đi bằng một lần `writev()`. Thử trong client dòng lệnh ở mục `30` và mục `37`.

**Năm dịch vụ đi kèm do ai làm?**<br>
*(Nhóm chốt câu trả lời trước buổi bảo vệ, theo đúng việc mỗi người đã làm, rồi có thể ghi thêm vào bảng ở trang 3.)*

**`select()` khác `poll()` ở chỗ nào?** (Khánh)<br>
`select()` dùng các tập có kích thước cố định `FD_SETSIZE` và phải dựng lại trước mỗi lần gọi. `poll()` dùng một mảng, không có giới hạn đó. OBSERVER nhận tối đa 100 người xem nên `select()` vừa đủ.

**Vì sao phải gọi `waitpid()`?** (Khánh)<br>
Tiến trình con đã xong mà cha không nhận kết quả thì thành zombie, vẫn chiếm chỗ trong bảng tiến trình. Cha được báo bằng `SIGCHLD`, rồi gọi `waitpid()` với `WNOHANG` để dọn mà không phải chờ.

**Sao không tra DNS ngay trong hàm xử lý tín hiệu?** (Khánh)<br>
Hàm tra DNS có thể chờ nhiều giây, lại dùng `malloc()` và khóa bên trong, nên gọi ở đó có thể làm treo cả tiến trình. Hàm xử lý `SIGIO` chỉ gọi các hàm an toàn với tín hiệu như `recvfrom()` và `sendto()`. Việc tra tên miền để cho vòng lặp chính.

**Mật mã Caesar thì bảo vệ được gì?** (Khánh)<br>
Gần như không, vì chỉ có 26 khóa: nó giữ kế hoạch khỏi con mắt tình cờ thôi. Phần đáng nói ở đây là nhận tệp, xử lý rồi trả lại cho nhiều khách cùng lúc. Muốn giữ bí mật thật thì thay hàm mã hóa bằng AES, còn cách phục vụ khách giữ nguyên.

**Windows không có `fork()` và `SIGIO`, vậy chạy thế nào?** (Khánh)<br>
Bản Linux dùng đúng `fork()` và `SIGIO`. Bản Windows thay bằng luồng: PORTAL mỗi khách một luồng, BEACON có một luồng chờ trong `recvfrom()`. Phần xử lý phía sau dùng chung.

**Server tắt đột ngột giữa trận thì mất gì?** (Khánh)<br>
Trận đang đấu nằm trong RAM nên mất, đạn và HP đã dùng không được hoàn lại. Tài khoản, coin và lịch sử thì không mất: server ghi ra tệp tạm rồi mới đổi tên, và tiền thưởng được ghi cùng một lần với kết quả trận. Nhóm đã thử bằng `kill -9`, chưa thử rút điện máy thật.

**Đội đi trước có lợi thế không?** (Khánh)<br>
Có. Mô phỏng cho thấy đội đi trước thắng 60 đến 73 phần trăm khi hai đội mua đồ ngẫu nhiên, và luôn thắng nếu không ai mua gì. Vì vậy server chọn ngẫu nhiên đội đi trước, và đấu lại thì đổi bên. Xem [BALANCE.md](../BALANCE.md).

**Đã thử trên nhiều máy thật chưa?** (Khánh)<br>
Chưa. Nhóm đã thử trong một mạng LAN ảo của Linux và qua Tailscale, nhưng tất cả đều nằm trên một máy tính. *(Nếu nhóm kịp làm [DEMO.md, mục 8](../DEMO.md#8-trên-nhiều-máy-lan-hoặc-vpn) trước buổi bảo vệ thì sửa câu này, và sửa trang 15, 16.)*

**Truyền tệp sao không dùng TCP?** (Khải)<br>
TCP cũng làm được, và đơn giản hơn. Nhóm em chọn UDP để tự làm những việc TCP vẫn làm ngầm: đánh số, xác nhận, gửi lại, giảm tốc khi nghẽn. Đổi lại, một socket phục vụ được mọi khách, và server không giữ gì cho khách chưa chứng minh được địa chỉ của mình. Đã thử với đường truyền mất 20 phần trăm số gói, tệp vẫn nguyên vẹn.

**Sửa mã trang web thì có gian lận được không?** (Khải)<br>
Không. Client chỉ gửi ý định. Giá, sát thương, lượt, đồng hồ và đáp án câu hỏi đều do server giữ và kiểm tra lại.
