# HW7 - Bài tập tuần 7

**Sinh viên:** HoangKimVinh — **MSSV:** 20235876

> Thư mục này chứa cả **Bài 1** (mã hóa / giải mã file bằng TCP + `poll()`)
> và **Bài 2** (đăng nhập / đăng xuất bằng TCP + `select()`).

---

## 1. Cấu trúc project

```
HW7/
├── core/
│   ├── inc/
│   │   ├── common.h            # Hằng số, mã thoát, đường dẫn
│   │   ├── hw7_protocol.h      # Giao thức nhị phân + hàm bọc poll()
│   │   ├── hw7_auth_protocol.h # Giao thức dạng dòng (Bài 2)
│   │   ├── hw7_account.h       # API quản lý tài khoản (Bài 2)
│   │   └── logger.h            # Ghi log
│   └── src/
│       ├── hw7_protocol.c    # Mã hóa/giải mã Caesar + I/O qua poll()
│       ├── hw7_auth_protocol.c # send_line / recv_line / tách chuỗi (Bài 2)
│       ├── hw7_account.c      # Đọc/ghi account.txt, khóa tài khoản (Bài 2)
│       ├── logger.c          # Logger
│       ├── server.c          # Server event-driven (poll(), 1 luồng)
│       ├── client.c          # Client
│       ├── b2_server.c       # Server event-driven (select(), 1 luồng) - Bài 2
│       └── b2_client.c       # Client đăng nhập/đăng xuất - Bài 2
├── data/
│   ├── sample.txt            # File mẫu để thử (Bài 1)
│   └── account.txt           # Danh sách tài khoản (Bài 2)
├── server_storage/           # File tạm của server (được xoá sau mỗi request)
├── bin/                      # File thực thi (server.exe, client.exe, server_b2.exe, client_b2.exe)
├── build/                    # File object
├── logs/                     # File log + ảnh chụp kết quả test
├── Makefile
├── hw7_b1_test.ps1           # Test tự động Bài 1 (raw TCP protocol)
├── hw7_b2_test.ps1           # Test tự động Bài 2 (raw TCP line protocol)
├── hw7_stress.ps1            # Stress test (nhiều client song song + client hỏng)
├── run_tests.ps1             # Build + test + sinh ảnh PNG kết quả
├── run_demo.ps1              # Chụp ảnh server/client Bài 1 đang chạy
├── run_demo_b2.ps1           # Chụp ảnh server/client Bài 2 đang chạy
├── HUONG_DAN_CHUP_MANHINH.md # Hướng dẫn chạy + checklist ảnh cần chụp
└── README.md
```

---

## 2. Bài 1 — Mã hóa / giải mã file (TCP + `poll()`)

### 2.1. Kỹ thuật `poll()`

Yêu cầu của đề là dùng `poll()` (không phải `select()`, không phải thread).

- **Server**: mọi socket (kể cả socket listen) được đặt ở chế độ **non-blocking**.
  Một vòng lặp duy nhất gọi `poll()` trên tập fd gồm socket listen + tất cả socket client:

  ```c
  pfd[nfd].fd     = listen_sock;
  pfd[nfd].events = POLLIN;
  for (từng client đang hoạt động) {
      pfd[nfd].fd     = client.sock;
      pfd[nfd].events = (client.state == 2) ? POLLOUT : POLLIN;
  }
  poll(pfd, nfd, 1000);
  ```

  Nhờ vậy **một tiến trình duy nhất** phục vụ được nhiều client song song, không cần
  tạo thread cho mỗi kết nối.

- **Client**: socket cũng non-blocking, mọi lần chờ dữ liệu đều đi qua `poll()`
  trong `hw7_recv_exact()`.

Trên Windows dùng `WSAPoll()` (tương đương `poll()` của POSIX).

### 2.2. Khuôn dạng thông điệp

| Trường | Kích thước | Mô tả |
|--------|------------|-------|
| `Opcode` | 1 byte | Loại message |
| `Length` | 2 bytes | Độ dài payload, **big-endian** |
| `Payload` | `Length` byte | Nội dung |

**Các opcode:**

| Opcode | Tên | Ý nghĩa |
|--------|-----|---------|
| `0` | `OP_ENCRYPT` | Yêu cầu mã hóa; payload = key dạng chuỗi ASCII |
| `1` | `OP_DECRYPT` | Yêu cầu giải mã; payload = key dạng chuỗi ASCII |
| `2` | `OP_FILE_DATA` | Dữ liệu file. `Length > 0` → một chunk dữ liệu, `Length == 0` → kết thúc truyền |
| `3` | `OP_ERROR` | Server báo lỗi; payload = thông báo lỗi |

### 2.3. Luồng xử lý

```
Client                                    Server
  |---- Opcode=0, Length=len("3") -------->|   đọc opcode + key
  |---- Opcode=2, Length=N, data ----------|   ghi vào file tạm
  |     (lặp lại cho từng chunk)            |   server_storage/hw7_up_cX_*.dat
  |---- Opcode=2, Length=0 ---------------->|   kết thúc upload
  |                                        |   Caesar cipher -> file kết quả
  |                                        |   server_storage/hw7_res_cX_*.dat
  |<--- Opcode=2, Length=N, data -----------|   trả kết quả (chia chunk 1024 byte)
  |     (lặp lại cho từng chunk)            |
  |<--- Opcode=2, Length=0 -----------------|   kết thúc
  |                                        |   xoá cả 2 file tạm
```

Điểm quan trọng: **file tạm luôn được xoá** ở cả nhánh thành công lẫn thất bại
(hàm `close_client()` gọi `remove()` cho cả `tmp_in` và `tmp_out`).

Tên file tạm chứa `client id` + `pid` + `bộ đếm`, nên **hai người dùng gửi file
cùng tên không bị đụng nhau**, đúng yêu cầu "người dùng có thể gửi file có tên
trùng nhau".

### 2.4. Thuật toán Caesar

Chỉ áp dụng cho chữ cái `A-Z` / `a-z`, giữ nguyên phần còn lại:

```
mã hóa  : c' = (c + key) mod 26
giải mã : c' = (c - key) mod 26
```

Key được chuẩn hoá về khoảng `0..25` ở phía server (`((key % 26) + 26) % 26`).

### 2.5. Cách chạy

```bash
# 1. Build
mingw32-make

# 2. Chạy server (terminal 1)
./bin/server.exe 5900

# 3. Chạy client (terminal 2)
./bin/client.exe 127.0.0.1 5900
```

Client hỏi:

```
Select operation (ENCRYPT/DECRYPT): ENCRYPT
Enter the Caesar cipher key (an integer): 3
Enter the input file path: data/sample.txt
```

Kết quả được ghi **cạnh file input**: `data/sample.txt.enc` hoặc `data/sample.txt.dec`.

Ví dụ output:

```
Connected to 127.0.0.1:5900
=== HW7 File Encryption/Decryption Client ===
Select operation (ENCRYPT/DECRYPT): ENCRYPT
Enter the Caesar cipher key (an integer): 3
Enter the input file path: data/sample.txt
File size: 86 bytes
Sending the ENCRYPT request with key=3...
Sending the file data...
File data sent (86 bytes)
Receiving the processed file...
Success! The processed file was saved as: data\sample.txt.enc (86 bytes)
```

---

## 3. Bài 2 — Đăng nhập / đăng xuất (TCP + select())

Xây dựng ứng dụng đăng nhập, đăng xuất theo mô hình client-server sử dụng TCP socket và kỹ thuật ghép kênh I/O bằng hàm `select()`. Server nhận số hiệu cổng qua tham số dòng lệnh (`./server Port_Number`), client nhận địa chỉ IP và cổng server (`./client IP_Addr Port_Number`). Trong project này, Makefile biên dịch Bài 2 thành `bin/server_b2.exe` và `bin/client_b2.exe` (tách biệt với `bin/server.exe` và `bin/client.exe` dùng `poll()` ở Bài 1).

| Thành phần | Vai trò |
| :--- | :--- |
| `core/inc/hw7_account.h` | API quản lý danh sách tài khoản |
| `core/inc/hw7_auth_protocol.h` | API giao thức dòng (`LOGIN`, `LOGOUT`, `QUIT`) |
| `core/src/hw7_account.c` | Đọc/ghi `account.txt`, khóa tài khoản, đếm phiên |
| `core/src/hw7_auth_protocol.c` | Các hàm `send_line`, `recv_line` và tách chuỗi |
| `core/src/b2_server.c` | Server đơn tiến trình hướng sự kiện dùng `select()` |
| `core/src/b2_client.c` | Client tương tác dòng lệnh |
| `data/account.txt` | File văn bản lưu thông tin tài khoản |
| `hw7_b2_test.ps1` | Script kiểm thử tự động end-to-end |

Hoạt động đăng nhập/đăng xuất của server được ghi vào file log `logs/hw7_20235876.log`, ví dụ:

```text
[2026-12-01 14:40:00] [INFO] LOGIN admin: login accepted
```

### 3.1. Kỹ thuật select()

Server chạy trong một tiến trình duy nhất, không dùng thread. Một lời gọi `select()` theo dõi đồng thời listening socket và toàn bộ các client socket đang kết nối:

```c
fd_set read_set, write_set;
FD_ZERO(&read_set);
FD_SET(listen_sock, &read_set);
for (từng client đang hoạt động) {
    FD_SET(g_clients[i].sock, &read_set);
}
struct timeval tv;
tv.tv_sec  = SELECT_TIMEOUT_MS / 1000;   /* SELECT_TIMEOUT_MS = 1000 */
tv.tv_usec = (SELECT_TIMEOUT_MS % 1000) * 1000;
select(max_fd + 1, &read_set, &write_set, NULL, &tv);
```

- **Non-blocking socket:** Các client socket được chuyển sang chế độ non-blocking (`ioctlsocket(s, FIONBIO, &mode)` trên Windows; `fcntl` với `O_NONBLOCK` trên POSIX) để một client ngừng gửi dữ liệu không làm treo toàn bộ server.
- **Giới hạn kết nối:** `MAX_CLIENTS = 64`, `BACKLOG = 16`.
- **Xử lý giá trị trả về:** `select()` trả về `0` nghĩa là hết timeout (tiếp tục vòng lặp); trả về `< 0` với `EINTR` thì bỏ qua và lặp lại.
- **Tương thích nền tảng:** Trên Windows dùng Winsock `select()` với kiểu `SOCKET`, mã nguồn cũng biên dịch được trên POSIX.

### 3.2. Giao thức dạng dòng

Mỗi thông điệp là một dòng kết thúc bằng ký tự `'\n'` (định nghĩa trong `core/inc/hw7_auth_protocol.h`). Client gửi một dòng yêu cầu, server phản hồi đúng một dòng kết quả.

**Yêu cầu (Client -> Server) và Phản hồi (Server -> Client):**

| Hướng | Cú pháp | Ý nghĩa |
| :--- | :--- | :--- |
| Client -> Server | `LOGIN <userid> <password>` | Yêu cầu đăng nhập với tài khoản và mật khẩu |
| Client -> Server | `LOGOUT` | Đăng xuất tài khoản hiện tại trên cửa sổ client |
| Client -> Server | `QUIT` | Đóng phiên làm việc và ngắt kết nối |
| Server -> Client | `OK welcome <userid>` | Đăng nhập thành công |
| Server -> Client | `BYE <userid>` | Đăng xuất thành công |
| Server -> Client | `LOCKED <userid>` | Tài khoản đã bị khóa |
| Server -> Client | `ERR <code> <message>` | Yêu cầu thất bại kèm mã lỗi |

**Bảng mã lỗi (`ERR <code> <message>`):**

| Mã lỗi | Ý nghĩa |
| :---: | :--- |
| `10` | Chưa đăng nhập (`not signed in`) |
| `11` | Cửa sổ hiện tại đã đăng nhập một tài khoản khác (`already signed in`) |
| `12` | Tài khoản không tồn tại (`unknown account`) |
| `13` | Sai mật khẩu (thông điệp kèm `attempt x/3`) |
| `15` | Yêu cầu sai định dạng hoặc lệnh không hợp lệ |

### 3.3. Luồng xử lý

```text
Client                                        Server (select() loop)
  |                                                     |
  |--- TCP connect() ---------------------------------->| accept() -> thêm vào fd_set
  |                                                     |
  |--- LOGIN <userid> <password>\n -------------------->| kiểm tra account & sessions
  |<-- OK welcome <userid>\n ---------------------------| (nếu đúng & Status == 1)
  |<-- ERR 13 wrong password (attempt x/3)\n -----------| (nếu sai, lần < 3)
  |<-- LOCKED <userid>\n -------------------------------| (nếu sai lần 3 -> Status = 0)
  |                                                     |
  |--- LOGOUT\n --------------------------------------->| giảm biến đếm sessions
  |<-- BYE <userid>\n ----------------------------------|
  |                                                     |
  |--- QUIT\n ----------------------------------------->| đóng socket, xóa khỏi fd_set
```

### 3.4. Quy tắc tài khoản

Danh sách tài khoản được lưu trong file văn bản `data/account.txt`, mỗi dòng một tài khoản theo định dạng `UserID Password Status` (`0`: tài khoản bị khóa, `1`: tài khoản đang hoạt động).

Các quy tắc nghiệp vụ được áp dụng:

1. **Một cửa sổ — tối đa 1 tài khoản:** Mỗi cửa sổ client chỉ giữ một phiên đăng nhập tại một thời điểm. Nếu gửi `LOGIN` lần thứ hai khi chưa `LOGOUT`, server trả về `ERR 11 already signed in`.
2. **Đa cửa sổ — cùng 1 tài khoản:** Một tài khoản có thể đăng nhập đồng thời trên nhiều cửa sổ client khác nhau; server theo dõi số phiên đang mở qua biến đếm `sessions` trong bộ nhớ.
3. **Khóa khi sai quá 3 lần (`MAX_LOGIN_ATTEMPTS = 3`):** Đăng nhập đúng sẽ đặt lại bộ đếm số lần sai về `0`. Khi nhập sai mật khẩu đến lần thứ 3, `Status` chuyển thành `0` và `data/account.txt` được ghi lại với dòng tương ứng thành `UserID Password 0`.

> Trạng thái runtime (bộ đếm số lần sai, biến đếm `sessions` đang hoạt động) được lưu trong bộ nhớ; file `data/account.txt` chỉ lưu 3 cột `UserID Password Status`.

### 3.5. Cách chạy

Project biên dịch bằng toolchain **MinGW-w64** với `mingw32-make` (Makefile ép `SHELL := cmd.exe` do các recipe dùng cú pháp Windows batch). Cấu hình biên dịch: `CFLAGS = -std=c11 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0601 -Icore/inc` và `LDFLAGS = -lws2_32`.

```bash
# 1. Biên dịch
mingw32-make

# 2. Chạy Server (terminal 1)
./bin/server_b2.exe 5901

# 3. Chạy Client (terminal 2)
./bin/client_b2.exe 127.0.0.1 5901
```

Client hỗ trợ các lệnh `LOGIN <userid> <password> | LOGOUT | QUIT`. Dấu nhắc lệnh là `login> ` khi chưa đăng nhập và `hw7-b2> ` sau khi đăng nhập thành công.

Output thực tế ghi nhận trên client:

```text
Connected to 127.0.0.1:5903
Commands: LOGIN <userid> <password> | LOGOUT | QUIT
One window holds one account at a time; the same account may
be signed in from several windows at the same time.

login> server> OK welcome admin
hw7-b2> server> BYE admin
login>
```

Output thực tế trên `stderr` của server:

```text
[srv-b2] HW7 B2 login server on 0.0.0.0:5903 (select() mode)
[srv-b2] 4 accounts loaded from data/account.txt
[srv-b2] client #1 connected
[srv-b2] LOGIN admin : OK (client #1)
[srv-b2] LOGOUT admin
[srv-b2] QUIT from client #1
[srv-b2] client #1 closed
```

### 3.6. Test tự động

Script `hw7_b2_test.ps1` sử dụng .NET `TcpClient` để kiểm thử trực tiếp giao thức dòng với **14 assertions** (`PASS=14 FAIL=0`):

```bash
powershell -ExecutionPolicy Bypass -File ./hw7_b2_test.ps1
```

| STT | Kịch bản kiểm thử | Kết quả mong đợi |
| :---: | :--- | :--- |
| 1 | Đăng nhập đúng mật khẩu | Trả về `OK welcome admin` |
| 2 | Đăng nhập tài khoản thứ 2 trên cùng cửa sổ | Từ chối với mã `ERR 11` |
| 3 | Đăng nhập cùng tài khoản từ cửa sổ khác | Cho phép, trả về `OK welcome admin` |
| 4 | Gửi lệnh `LOGOUT` | Xác nhận `BYE admin` |
| 5 | Đăng nhập lại sau khi `LOGOUT` | Thành công trên cùng cửa sổ |
| 6 | Đăng nhập tài khoản không tồn tại | Từ chối với mã `ERR 12` |
| 7 | Sai mật khẩu lần 1 | Từ chối với `ERR 13 wrong password (attempt 1/3)` |
| 8 | Kiểm tra bộ đếm số lần thử sai (lần 1) | Thông báo đúng bộ đếm `1/3` |
| 9 | Sai mật khẩu lần 2 | Từ chối với `attempt 2/3` |
| 10 | Kiểm tra bộ đếm số lần thử sai (lần 2) | Thông báo đúng bộ đếm `2/3` |
| 11 | Sai mật khẩu lần 3 | Khóa tài khoản, trả về `LOCKED lockme` |
| 12 | Đăng nhập tài khoản đã bị khóa bằng mật khẩu đúng | Vẫn bị từ chối |
| 13 | Kiểm tra file `data/account.txt` sau khi khóa | Dòng cập nhật thành `lockme secret 0` (`Status = 0`) |
| 14 | Gửi lệnh không hợp lệ / không xác định | Từ chối với mã `ERR 15` |

## 4. Chạy test tự động

Script test dùng **raw .NET `TcpClient`** nên kiểm tra trực tiếp giao thức nhị phân,
không phụ thuộc vào client CLI.

```bash
# Bài 1 - in kết quả ra console
powershell -ExecutionPolicy Bypass -File ./hw7_b1_test.ps1

# Bài 2 - in kết quả ra console
powershell -ExecutionPolicy Bypass -File ./hw7_b2_test.ps1

# Stress test: nhiều client song song + client ngắt giữa chừng
powershell -ExecutionPolicy Bypass -File ./hw7_stress.ps1

# Build + test + sinh ảnh PNG kết quả (logs/screenshots/)
powershell -ExecutionPolicy Bypass -File ./run_tests.ps1
```

Kết quả hiện tại: **13 assertion, PASS=13 FAIL=0**, gồm:

| Nhóm | Kiểm tra |
|------|----------|
| 1 | Mã hóa key 3: độ dài giữ nguyên, nội dung thay đổi, `H`→`K`, `a`→`d` |
| 2 | Giải mã bằng cùng key: byte-for-byte khớp file gốc |
| 3 | Server đã xoá file tạm |
| 4 | File rỗng vẫn xử lý đúng |
| 5 | 2 client kết nối song song đều nhận đúng dữ liệu riêng |
| 6 | Key sai → server trả lỗi với `Opcode = 3` |
| 7 | File tạm vẫn bị xoá sau khi có lỗi |

Stress test (`hw7_stress.ps1`) — **PASS=4 FAIL=0**:

| Nhóm | Kiểm tra |
|------|----------|
| 1 | 8 client kết nối đồng thời, mỗi client nhận đúng dữ liệu của riêng mình |
| 2 | Client ngắt kết nối giữa chừng (không gửi marker kết thúc) → server không treo |
| 3 | Sau khi có client hỏng, server vẫn phục vụ client mới bình thường |
| 4 | Không còn file tạm nào sót lại trong `server_storage/` |

---

## 5. Ghi chú

- Server tự dò `logs/`, `server_storage/` và `data/` **tương đối so với thư mục project**
  (thư mục cha của `bin/`), nên có thể gọi binary từ bất kỳ đâu.
- Log ghi vào `logs/hw7_20235876.log`.
- Build bằng MinGW-w64 (`mingw32-make`); Makefile ép `SHELL := cmd.exe` vì các recipe
  dùng cú pháp Windows batch. Mã nguồn cũng chạy được trên Linux với `make`
  (dùng `poll()` / `select()` của POSIX).
- Bài 1 dùng `poll()`, Bài 2 dùng `select()` — cả hai server đều là **đơn tiến trình**,
  không tạo thread cho mỗi kết nối.
