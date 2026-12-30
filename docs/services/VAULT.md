# VAULT – mã hóa và giải mã tệp qua TCP

Đội trưởng viết kế hoạch tác chiến ra một tệp, mã hóa bằng khóa mà cả đội đã thống nhất rồi mới chia sẻ (ví dụ qua
ARCHIVE); đồng đội giải mã bằng đúng khóa đó. VAULT không giữ lại tệp nào. Mã Caesar chỉ có 26 khóa và đường truyền
không được mã hóa, nên nó giữ kế hoạch khỏi con mắt tình cờ, không phải cách giữ bí mật thật sự.

Tệp có thể nặng tới 16 MB, vừa phải chờ mạng vừa phải tính, nên việc này nằm ngoài server game. VAULT có hai động cơ thay
thế được cho nhau: **mỗi khách một luồng**, hoặc **một vòng `poll()`** chia việc thành đoạn nhỏ. Chọn bằng
`--vault-engine threads|poll` (mặc định `threads`); client không phân biệt được chúng.

| Mã nguồn | Việc |
|---|---|
| `common/vault.c`, `vault.h` | Khung thông điệp, bộ đệm nhận, đọc khóa, mã Caesar: client và server dùng chung |
| `src/services/vault.c`, `vault_job.h` | Trọn việc cho một tệp: lưu tệp tạm, mã hóa, đọc kết quả, xóa |
| `src/services/vault_threads.c` | Mỗi khách một luồng, gọi hàm bị chặn |
| `src/services/vault_poll.c` | Một luồng, mỗi khách một máy trạng thái |
| `src/client/vault_menu.c` | Menu và hàm `vault_transform()` (menu ARCHIVE cũng gọi được) |

## Thông điệp: `Opcode (1 byte) | Length (2 byte, thứ tự byte mạng) | Payload (Length byte)`

| Opcode | Ý nghĩa | Payload |
|---|---|---|
| 0 / 1 | Mở đầu một tệp cần mã hóa / giải mã | Khóa: số nguyên thập phân viết bằng chữ số (`3`, `-7`, `1000003`), tối đa 32 ký tự |
| 2 | Dữ liệu của tệp, cả hai chiều | Tối đa 65535 byte; `Length = 0`: hết tệp |
| 3 | Báo lỗi | Không có; kết nối kết thúc sau khung này |

Client gửi trọn một tệp, nhận kết quả bằng các khung 2, rồi có thể gửi tệp kế tiếp trên cùng kết nối. Chỉ chữ cái A–Z,
a–z bị dịch (khóa lấy modulo 26), mọi byte khác giữ nguyên nên tệp nhị phân cũng khôi phục được. Chạy thật:

```
$ printf '\x00\x00\x013\x02\x00\x0dHello, World!\x02\x00\x00' | nc -N 127.0.0.1 5503 | xxd     # khóa 3
00000000: 0200 0d4b 686f 6f72 2c20 5a72 756f 6721  ...Khoor, Zruog!
00000010: 0200 00                                  ...
$ printf '\x00\x00\x03abc' | nc -N 127.0.0.1 5503 | xxd                                        # khóa không phải số
00000000: 0300 00                                  ...
```

## Hai mô hình server

| | `threads` | `poll` |
|---|---|---|
| Chờ mạng | `recv()`, `send()` bị chặn, giới hạn bằng `SO_RCVTIMEO` / `SO_SNDTIMEO` | Socket non-blocking, một `poll()` cho mọi khách |
| Trạng thái của khách | Vị trí đang chạy của luồng | `RECEIVING → TRANSFORMING → SENDING`; khi lỗi `REFUSING → DISCARDING` |
| Khách khác không phải chờ tệp lớn | Hệ điều hành chia CPU cho các luồng | Mỗi vòng, mỗi khách chỉ được một `recv()`, một đoạn tệp 16 KB hoặc một `send()`. Riêng ổ đĩa chậm thì mọi khách cùng chờ, vì `poll()` không theo dõi được tệp |
| Dữ liệu dùng chung | Chỉ có danh sách địa chỉ của khách đang được phục vụ, mutex bảo vệ | Không cần khóa: chỉ có một luồng |
| Số kết nối bị chặn trên | Semaphore 64; luồng tách rời (detached) tự trả chỗ khi xong | Mảng 64 khách |

Những quyết định quan trọng, chung cho cả hai mô hình:

- **TCP là dòng byte.** Một lần `recv()` có thể được nửa phần đầu của khung hoặc nhiều khung dính nhau. `VaultInput` giữ
  phần chưa đủ và chứa vừa một khung dài nhất. Khung sai bị từ chối ngay khi có 3 byte đầu, không chờ payload.
- **Tệp tạm không có tên.** Dữ liệu được ghi vào `data/vault/` ngay khi đến, kết quả vào tệp thứ hai: Linux `O_TMPFILE`
  (ổ không hỗ trợ như `/mnt/c` thì `mkstemp()` rồi `unlink()` ngay), Windows đặt tên duy nhất và dùng
  `FILE_FLAG_DELETE_ON_CLOSE`. Hai người gửi tệp trùng tên không đụng nhau, và hệ điều hành tự xóa tệp khi nó được đóng,
  kể cả khi server bị `kill -9`. Trên Linux, trong lúc nhận tệp `ls data/vault` vẫn trống, còn `ls -l /proc/<pid>/fd`
  cho thấy `data/vault/#349701 (deleted)`.
- **Từ chối mà client vẫn nhận được Opcode 3.** `close()` khi còn dữ liệu chưa đọc khiến TCP gửi RST, và RST xóa luôn
  khung báo lỗi trong bộ đệm của client. Server gửi Opcode 3, `shutdown()` chiều gửi, đọc bỏ tới khung kết thúc, EOF
  hoặc hết 5 giây, rồi mới `close()`.
- **`TCP_NODELAY`**: nếu không, thuật toán Nagle có thể giữ khung kết thúc 3 byte lại tới 40 ms ở mỗi tệp.
- **Client vừa gửi vừa nhận** bằng `poll()`: nếu hai bên cùng chỉ gửi, cả hai kẹt mãi khi các bộ đệm đầy. Kết quả được
  ghi vào `<tệp đích>.<pid>.part` và chỉ đổi tên khi đã nhận đủ, nên lỗi giữa chừng không làm hỏng tệp cũ.

## Giới hạn

| Giới hạn | Khi vượt |
|---|---|
| 16 MB mỗi tệp; ổ đĩa luôn còn ít nhất 200 MB (xem lại sau mỗi MB) | Opcode 3 |
| 32 khách được phục vụ cùng lúc, tối đa 16 từ một địa chỉ IP để một máy không giữ hết chỗ | Khách thừa nhận Opcode 3 ngay |
| 64 kết nối, gồm cả khách đang bị từ chối, tối đa 32 từ một địa chỉ IP | Khách mới chờ trong hàng đợi của `listen()`; kết nối thứ 33 của một máy bị đóng ngay |
| 60 giây không gửi được hoặc không nhận được gì (`VAULT_IDLE_MS`) | Ngắt kết nối; khách chậm mà vẫn gửi, vẫn đọc thì được giữ |

## Tự thử

```
./server 5500 --vault-engine poll                      # server game, VAULT ở cổng 5503
./server --service VAULT 5503 --engine poll --local    # hoặc chỉ chạy riêng VAULT
./client --service VAULT 127.0.0.1 5503                # 1: mã hóa, 2: giải mã; hỏi khóa, tệp nguồn, tệp đích
```

Tệp đích đã có thì client hỏi trước khi ghi đè. Trên Windows, tên tệp gõ trong client phải là chữ không dấu.

Ví dụ `Doi Alpha tan cong luc 21h30` với khóa `3` thành `Grl Doskd wdq frqj oxf 21k30`; giải mã được đúng tệp gốc.

## Kiểm thử chứng minh điều gì

`python3 tests/test_vault.py` (10 – 20 giây) thử cả hai mô hình bằng một client thứ hai, viết độc lập với client của game:

- Mọi giá trị byte, khóa âm và khóa rất lớn, tệp từ 0 byte tới đúng 16 MB, khung đến từng byte hoặc dính nhau.
- 20 kiểu sai giao thức đều nhận được Opcode 3; khung này vẫn tới nơi khi client còn 4 MB đang gửi dở.
- 104 kết nối im lặng chỉ chiếm 64 descriptor (thêm 64 luồng với `threads`); 144 khách biến mất ở 6 thời điểm khác nhau
  không để lại descriptor, luồng hay tệp nào; `kill -9` giữa chín lượt truyền cũng không để lại tệp.
- Trong lúc server mã hóa tệp 16 MB (0,1 – 0,4 giây trên Linux), tệp 1,5 KB của khách khác vẫn xong sau khoảng 1,5 ms.
  Chờ ba khách không chịu đọc trong 2 giây tốn chưa tới 0,1 giây CPU.
- Menu của client, từng thông báo lỗi, và mười client cùng gửi một tệp trùng tên. Ổ đĩa đầy chỉ thử được trên Linux.
