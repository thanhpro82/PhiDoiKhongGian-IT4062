# Cân bằng trận đấu theo lượt (issue #18)

Tài liệu này trả lời ba câu hỏi bằng số liệu: đội đi trước lợi bao nhiêu, lệnh phòng thủ `DEFEND` có đáng một lượt không, và có cách mua trang bị nào luôn thắng không. Từ đó chốt các hằng số trong [common/protocol.h](../common/protocol.h).

Số liệu lấy từ mô phỏng [tools/balance_sim.py](../tools/balance_sim.py), không phải từ người chơi thật: chương trình đọc thẳng hằng số trong `protocol.h`, chơi đúng luật của `battle.c` và cho hai bên cùng một chiến thuật ("hạ được thì hạ, sắp chết mà khiên cứu được thì bật khiên, còn lại bắn mục tiêu yếu nhất"). Vì hai bên chơi như nhau, chênh lệch là do luật chứ không do tay nghề. Chạy lại (khoảng 30 giây):

```sh
python3 tools/balance_sim.py          # 1000 trận mỗi ô, hạt giống cố định nên kết quả lặp lại được
```

Trong các bảng, "ngân sách" là số coin mỗi phi công dùng để mua đồ trước trận.

## 1. Đội đi trước

Tỉ lệ thắng (%) của đội đi trước khi hai đội mua đồ ngẫu nhiên:

| Luật | 1v1: 0 / 1500 / 3000 / 6000 | 2v2: 0 / 1500 / 3000 / 6000 | 3v3: 0 / 1500 / 3000 / 6000 |
|---|---|---|---|
| Hiện tại | 100 / 67 / 69 / 66 | 100 / 70 / 63 / 65 | 100 / 73 / 61 / 60 |
| Phát mở màn chỉ 50 % sát thương | 0 / 36 / 35 / 40 | 100 / 47 / 47 / 50 | 0 / 50 / 49 / 48 |
| Đội đi sau có sẵn khiên | 0 / 10 / 37 / 46 | 100 / 31 / 45 / 46 | 0 / 29 / 46 / 48 |

Lợi thế đi trước là có thật và lớn nhất khi không ai mua gì (hai tàu giống hệt nhau, ai bắn trước hạ trước). Hai cách "đền bù" đều không xoá được nó: ở ô 0 coin chúng chỉ chuyển phần thắng chắc chắn sang đội đi sau, ở 1v1 thì đền quá tay.

**Quyết định:** không đội nào được chọn. Server tung đồng xu cho lượt đầu; trận tái đấu (`REMATCH`) thì đổi bên đi trước, nên hai trận liên tiếp giữa cùng hai đội luôn công bằng. Đội nào đi trước được ghi trong kết quả trận để kiểm tra lại được.

## 2. DEFEND: khiên 400 điểm, không dùng hai lượt liên tiếp

Khiên hấp thụ sát thương trước giáp và hết hiệu lực khi tới lượt kế tiếp của người bật.

| Khiên | Đội biết dùng `DEFEND` thắng đội không dùng (nhỏ nhất – lớn nhất trong 11 ô có mua đồ hoặc 1v1, 2v2) | Chỉ bật khiên để câu giờ: được bật liên tiếp | Không được bật liên tiếp |
|---|---|---|---|
| 200 | 44 – 50 % | không bao giờ kết thúc | thua ở lượt 17 |
| 300 | 48 – 51 % | không bao giờ kết thúc | thua ở lượt 17 |
| **400** | **49 – 52 %** | không bao giờ kết thúc | thua ở lượt 17 |
| 500 | 48 – 53 % | không bao giờ kết thúc | thua ở lượt 17 |

- 400 điểm chặn trọn một phát laser hoặc hai phát 30mm, nhưng chỉ đỡ được một phần tên lửa. Bật khiên đúng lúc có lãi nhẹ, bật bừa thì phí lượt: đó là một lựa chọn chiến thuật thật.
- Nếu cho bật liên tiếp, một phi công chỉ có pháo 30mm không bao giờ xuyên được khiên và trận không kết thúc. Vì vậy server từ chối lần thứ hai liên tiếp (`409`).
- Ô 3v3 không mua gì là ngoại lệ: từ 300 điểm trở lên, đội dùng khiên thắng 100 %, vì mọi phát bắn đều là 200 điểm và trận đấu hoàn toàn tất định. Chỉ cần một bên mua trang bị là hiện tượng này mất.

## 3. Giá trang bị

"Cách trang bị áp đảo" là cách thắng từ 55 % trở lên trước **mọi** cách khác mua được bằng cùng số coin. Khi nó tồn tại thì cửa hàng không còn là lựa chọn nữa.

| Giá | Số ô có cách áp đảo (3 chế độ × ngân sách 2000, 3000, 4000, 6000) | Ví dụ |
|---|---|---|
| Trước đây: tên lửa 1500, giáp tăng cường 2000 | 12 / 12 | 3000 coin: "1 laser + giáp 1500" thắng gần 100 % mọi cách khác ở cả ba chế độ |
| **Hiện tại: tên lửa 800, giáp tăng cường 2500** | 4 / 12 | 1v1 với 3000 hoặc 4000 coin: "2 tên lửa + giáp"; 3v3 với 3000: "2 tên lửa + giáp 500"; 3v3 với 4000: "1 laser + giáp 1500" |

Hai giá này được chọn bằng cách sửa hằng số rồi chạy lại mô phỏng với giáp 2000 / 2500 / 3000 và tên lửa từ 700 tới 1200 coin, giữ lại thay đổi nhỏ nhất làm số ô áp đảo giảm rõ. Bây giờ cách tốt nhất phụ thuộc chế độ và đối thủ: tên lửa phá giáp nhanh trong trận ngắn, laser có lợi khi trận kéo dài vì mua một lần dùng mãi.

## 4. Từng con số, giữ hay đổi, và lý do

| Hằng số | Trước | Bây giờ | Lý do |
|---|---|---|---|
| Pháo 30mm | 200 sát thương, 100 coin / 50 viên | giữ | 5 phát hạ một tàu đủ HP; tàu nào cũng có sẵn nên không ai bị kẹt vì hết tiền |
| Laser | 400, 1000 coin | 400, **900 coin** | 3 phát một tàu; giá giảm trong issue #13 để là món đồ đầu tiên mua được sau một trận thắng |
| Laser thứ 2, 3 | không thêm tác dụng | **+100 sát thương mỗi khẩu** | trước đây mua thêm khẩu laser là mất tiền vô ích |
| Tên lửa | 950, 2000 rồi 1500 coin | 950, **800 coin** | 950 < 1000 HP nên không bao giờ hạ tàu đủ HP bằng một phát; giá dưới tiền thưởng thắng trận (1000) nên dùng một quả vẫn có lãi |
| Giáp cơ bản | +500, 1000 coin | giữ | 0,5 điểm / coin |
| Giáp tăng cường | +1500, 2000 coin | +1500, **2500 coin** | trước đây 0,75 điểm / coin nên luôn là lựa chọn đúng; nay 0,6: vẫn lợi hơn giáp cơ bản khi thiếu ô giáp nhưng không còn áp đảo |
| Sửa tàu | 1 coin / 1 HP | giữ | sửa hết 1000 HP bằng đúng tiền thưởng khi hạ một đội đầy HP |
| Thưởng thắng | 1000 coin | **theo sát thương**: giáp + HP cả đội đã lấy đi, chia đều, tối đa 1000 | hạ hết một đội đầy HP vẫn được đủ 1000. Bên thua luôn phải trả ít nhất bằng số đó để sửa tàu, nên hai tài khoản tự đấu với nhau không kiếm được coin, trừ 1000 HP mà mỗi tài khoản mới có sẵn |
| Rương Đồng / Bạc / Vàng | 100 / 500 / 2000 | **150** / 500 / 2000 | issue #13: câu dễ vẫn đủ mua một thùng đạn và sửa 50 HP |
| Thời gian một lượt | 12 giây | giữ | trận 3v3 trung bình 37 – 39 lượt, tối đa khoảng 8 phút nếu ai cũng nghĩ hết giờ |

## 5. Giới hạn của kết luận

- Chiến thuật mô phỏng đơn giản hơn người thật: không phối hợp dồn hoả lực theo lượt của đồng đội, không đoán ý đối phương.
- Mô phỏng xét từng trận riêng lẻ. Trong game, laser giữ lại được sang trận sau còn tên lửa và giáp thì mất dần, nên về lâu dài laser lợi hơn trong bảng.
- Bốn ô vẫn còn cách áp đảo, trong đó ô "3v3 với 3000 coin" chỉ hơn kém sát ngưỡng (54 – 55 %).
