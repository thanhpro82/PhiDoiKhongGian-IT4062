# PHÂN CÔNG CÔNG VIỆC NHÓM (3 THÀNH VIÊN)

- **Thành (TV1):** Nguyễn Tuấn Thành, 20235833
- **Khải (TV2):** Đặng Xuân Khải, 20235749
- **Khánh (TV3):** Nguyễn Đức Nam Khánh, 20235755

Mỗi thành viên phụ trách một nhóm tệp, dùng chung đặc tả [PROTOCOL.md](PROTOCOL.md), nên có thể làm song song mà ít khi xung đột khi gộp nhánh.

## 1. Theo issue

| Issue | Nội dung | Phụ trách | Tệp chính | Trạng thái |
|---|---|---|---|---|
| #4 | Tích hợp, client, kiểm thử end-to-end, demo | Cả nhóm, Khánh chủ trì | `src/client/`, `tests/`, [DEMO.md](DEMO.md) | ✅ |
| #5, #6 | Vòng đời đội chơi, tuyển quân, quyền đội trưởng | Thành (TV1) | `src/server/team.c` | ✅ PR #11 |
| #7, #8 | Rương & ngân hàng câu hỏi, cửa hàng & sửa tàu | Khải (TV2) | `src/server/chest.c`, `shop.c`, `data/questions.txt` | ✅ |
| #9, #10 | Thách đấu, vũ khí – giáp – HP, thắng thua | Khánh (TV3) | `src/server/battle.c` | ✅ |
| #12 | Giao diện trận đấu: hiệu ứng, lượt, kết quả | Khải | `src/client/web/`, `tests/test_browser.mjs` | ✅ |
| #13 | Câu hỏi theo độ khó, không lặp; cân bằng giá và thưởng | Khải | `chest.c`, `shop.c`, `data/questions.txt` | ✅ |
| #14 | Responsive, bàn phím, trợ năng, chống bấm trùng | Khải | `src/client/web/` | ✅ |
| #15 | Tự kết nối lại, khôi phục phiên và trận | Thành | `auth.c`, `main.c`, `play.mjs`, `src/client/session.c`, `tests/test_recovery.py`, `tests/test_lan.py` | ✅ trừ việc thử trên nhiều máy thật |
| #16 | Băm mật khẩu, giới hạn đăng nhập | Thành | `auth.c`, `credentials.c`, `workers.c` | ✅ PR #21 |
| #17 | Phòng chờ, sẵn sàng, hết hạn lời mời | Thành | `team.c` | ✅ PR #21 |
| #18 | Phòng thủ, đội đi trước, đồng hồ, nhật ký trận, cân bằng | Khánh | `battle.c`, `battle_log.c`, `tools/balance_sim.py`, [BALANCE.md](BALANCE.md) | ✅ |
| #19 | Thống kê, bảng xếp hạng | Khánh | `records.c`, `stats.c` | ✅ |
| #20 | Lịch sử trận, đấu lại | Khánh | `records.c`, `battle.c` | ✅ |

## 2. Các dịch vụ đi kèm và phần mạng dùng chung

Năm dịch vụ mạng và các kỹ thuật dùng trong server game chưa gắn với issue nào, nên khi bảo vệ nhóm tự chia người trình bày; cách chia gợi ý nằm ở [kịch bản thuyết trình](slides/script.md). Mỗi phần giải quyết tình huống nào trong game: [NETWORKING.md](NETWORKING.md).

| Phần | Việc trong game, kỹ thuật | Tệp |
|---|---|---|
| Server game | Trận đấu chung cho mọi người: `poll()`, non-blocking, `readv` / `writev`, luồng băm mật khẩu | `src/server/main.c`, `net.c`, `workers.c` |
| PORTAL | Hồ sơ ở nhiều cửa sổ: `fork()`, `SIGCHLD` | `src/services/portal.c` |
| OBSERVER | Khán đài: `select()` | `src/services/observer.c` |
| VAULT | Mã hóa kế hoạch: đa luồng và `poll()`, thông điệp Opcode – Length – Payload | `src/services/vault*.c`, `common/vault.c` |
| BEACON | Tìm server, tra tên miền: UDP, `SIGIO`, DNS | `src/services/beacon.c` |
| ARCHIVE | Báo cáo trận, tệp của đồng đội: giao thức truyền tệp tin cậy trên UDP | `src/services/archive.c`, `common/stp.c` |

## 3. Quy trình Git

```bash
git checkout main && git pull
git checkout -b feat/<ten-viec>      # mỗi việc một nhánh
make test                            # chạy hết kiểm thử trước khi đẩy lên
git push -u origin feat/<ten-viec>   # rồi mở pull request, ghi "Closes #<issue>"
```

- Đổi lệnh hoặc giá thì sửa cả `docs/PROTOCOL.md`: `tests/test_docs.py` báo lỗi nếu quên.
- Không commit `data/accounts.txt` sau khi chạy thử: server ghi lại tệp này ngay lần khởi động đầu tiên (băm mật khẩu) và mỗi khi có người mua đồ hoặc bắn nhau.
