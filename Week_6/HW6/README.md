# HW6 - Bài tập tuần 6

**Sinh viên:** HoangKimVinh — **MSSV:** 20235876

---

## 1. Cấu trúc project

```
HW6/
├── core/
│   ├── inc/
│   │   ├── common.h          # Hằng số, mã thoát, đường dẫn
│   │   ├── account.h         # Quản lý tài khoản (Bài 2)
│   │   ├── hw6_protocol.h    # Giao thức mã hóa file (Bài 1)
│   │   └── logger.h          # Ghi log có đồng bộ hoá
│   └── src/
│       ├── account.c         # Kho tài khoản + khoá liên tiến trình
│       ├── hw6_protocol.c    # Cài đặt giao thức nhị phân
│       ├── logger.c          # Logger
│       ├── b1_server.c       # Bài 1: server mã hóa file (đa luồng)
│       ├── b1_client.c       # Bài 1: client mã hóa file
│       ├── b2_server.c       # Bài 2: server đăng nhập (đa tiến trình)
│       └── b2_client.c       # Bài 2: client đăng nhập
├── data/
│   ├── account.txt           # Cơ sở dữ liệu tài khoản
│   └── sample.txt            # File mẫu để thử
├── server_storage/           # File tạm của server (được xoá sau mỗi request)
├── bin/                      # File thực thi
├── build/                    # File object
├── logs/                     # File log
├── Makefile
├── hw6_b1_test.ps1           # Test tự động Bài 1 (raw TCP protocol)
├── hw6_test.ps1              # Test tự động Bài 2 (raw TCP protocol)
├── run_tests.ps1             # Build + test + sinh ảnh PNG kết quả
├── run_demo.ps1              # Chụp ảnh server/client đang chạy
└── README.md
```

---

## 2. Bài 1 — Mã hóa / giải mã file (TCP + đa luồng)

### 2.1. Giao thức nhị phân

Mỗi message trên wire gồm 3 phần:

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
| `3` | `OP_ERROR` | Server báo lỗi; payload = thông báo |

### 2.2. Luồng xử lý

```
Client                                    Server
  |---- Opcode=0, Length=len("3") -------->|   đọc opcode + key
  |---- Opcode=2, Length=N, data ----------|   ghi vào file tạm
  |     (lặp lại cho từng chunk)            |   server_storage/hw6_up_cX_*.dat
  |---- Opcode=2, Length=0 ---------------->|   kết thúc upload
  |                                        |   Caesar cipher -> file kết quả
  |                                        |   server_storage/hw6_res_cX_*.dat
  |<--- Opcode=2, Length=N, data -----------|   trả kết quả (chia chunk 1024 byte)
  |     (lặp lại cho từng chunk)            |
  |<--- Opcode=2, Length=0 -----------------|   kết thúc
  |                                        |   xoá cả 2 file tạm
```

Điểm quan trọng: **file tạm luôn được xoá** ở cả nhánh thành công lẫn thất bại
(đặt trong khối `done:` của `handle_client`).

### 2.3. Đa luồng

Mỗi kết nối được phục vụ bởi **một luồng riêng** (`CreateThread` trên Windows,
`pthread_create` trên POSIX) qua `spawn_worker()`. Nhờ vậy nhiều client có thể
gửi file song song; mỗi luồng có bộ đệm và file tạm riêng nên không xung đột.

### 2.4. Thuật toán Caesar

Chỉ áp dụng cho chữ cái `A-Z` / `a-z`, giữ nguyên phần còn lại:

```
mã hóa  : c' = (c + key) mod 26
giải mã : c' = (c - key) mod 26
```

### 2.5. Cách chạy

```bash
# 1. Build
mingw32-make

# 2. Chạy server (terminal 1)
./bin/server.exe 5700

# 3. Chạy client (terminal 2)
./bin/client.exe 127.0.0.1 5700
```

Client hỏi:

```
Select operation (ENCRYPT/DECRYPT): ENCRYPT
Enter Caesar cipher key (1-25): 3
Enter input file path: data/sample.txt
```

Kết quả được ghi **cạnh file input**: `data/sample.txt.enc` hoặc `data/sample.txt.dec`.

Ví dụ output:

```
Connected to 127.0.0.1:5700
=== HW6 File Encryption/Decryption Client ===
Select operation (ENCRYPT/DECRYPT): ENCRYPT
Enter Caesar cipher key (positive integer, 1-25): 3
Enter input file path: data/sample.txt
File size: 247 bytes
Sending ENCRYPT request with key=3...
Sending file data...
Receiving processed file...
Success! Processed file saved as: data/sample.txt.enc (247 bytes)
```

---

## 3. Bài 2 — Đăng nhập / đăng xuất (TCP + đa tiến trình)

### 3.1. Quy tắc

1. Mỗi cửa sổ client chỉ được đăng nhập **1 tài khoản** (lần `LOGIN` thứ hai
   trên cùng kết nối → `ERR 11`).
2. Một tài khoản **có thể** đăng nhập đồng thời từ nhiều cửa sổ.
3. Sai mật khẩu **3 lần** → tài khoản bị khoá, trạng thái ghi ngay vào
   `data/account.txt` (`Status = 0`).
4. Tài khoản đã khoá vẫn bị từ chối ngay cả khi mật khẩu đúng.

### 3.2. Giao thức (dạng dòng, kết thúc bằng `\n`)

**Client → Server**

```
LOGIN <userid> <password>
LOGOUT
QUIT
```

**Server → Client**

```
OK welcome <userid>
BYE <userid>
LOCKED <userid>
ERR <code> <message>
```

**Mã lỗi**

| Code | Ý nghĩa |
|------|---------|
| `10` | Chưa đăng nhập mà đã gọi `LOGOUT` |
| `11` | Đã đăng nhập, không được `LOGIN` lần nữa trên cùng kết nối |
| `12` | Không tồn tại tài khoản |
| `13` | Sai mật khẩu (kèm số lần thử) |
| `15` | Sai định dạng lệnh |

### 3.3. Đa tiến trình & đồng bộ hoá

Mỗi kết nối được phục vụ bởi **một tiến trình riêng**:

- **POSIX:** `fork()` — tiến trình cha `close()` socket và `waitpid()` con.
- **Windows:** `CreateProcess()` chạy lại chính file `.exe` với tham số `_child <socket>`,
  nhờ đó vẫn giữ mô hình "mỗi tiến trình một client" mà vẫn build được bằng MinGW.

Vì các tiến trình là độc lập, việc đồng bộ hoá được đặt trong `core/src/account.c`:

- Mọi thao tác ghi đều đi qua **khoá tệp ở mức hệ điều hành**
  (`LockFileEx` trên Windows, `flock` trên POSIX) trên `data/account.lock`.
- Bảng tài khoản được **đọc lại từ `account.txt` bên trong khoá**, nên tiến trình
  không bao giờ hành động trên dữ liệu cũ.
- Khoá do kernel thu hồi nếu một tiến trình bị giết → không deadlock.
- Bộ đếm số lần sai được giữ trong `data/account.lock` (dạng nhị phân) vì
  `account.txt` chỉ có 3 cột `UserID Password Status` theo đề bài.

### 3.4. Cách chạy

```bash
# 1. Build
mingw32-make

# 2. Chạy server (terminal 1)
./bin/server_b2.exe 5800

# 3. Chạy client (mỗi cửa sổ client là 1 tiến trình riêng)
./bin/client_b2.exe 127.0.0.1 5800
```

Ví dụ:

```
Connected to 127.0.0.1:5800
Commands: LOGIN <userid> <password> | LOGOUT | QUIT

login> LOGIN admin admin123
server> OK welcome admin
hw6-b2> LOGOUT
server> BYE admin
login> LOGIN admin wrongpass
server> ERR 13 wrong password (attempt 1/3)
login> LOGIN admin wrongpass
server> ERR 13 wrong password (attempt 2/3)
login> LOGIN admin wrongpass
server> LOCKED admin
login> LOGIN admin admin123
server> LOCKED admin
login> QUIT
```

### 3.5. Tài khoản mẫu (`data/account.txt`)

```
admin admin123 1
user1 password1 1
user2 password2 1
testuser testpass 1
```

Định dạng: `UserID Password Status` — `Status = 1` là đang hoạt động, `Status = 0` là bị khoá.

---

## 4. Chạy test tự động + chụp ảnh

Hai script dùng **raw .NET `TcpClient`** nên kiểm tra trực tiếp giao thức, không phụ
thuộc vào client CLI.

### 4.1. Chạy test (in kết quả ra console)

```bash
# Bài 1 — 10 assertion: mã hóa/giải mã, độ dài, byte đầu, xoá file tạm, 2 client song song
powershell -ExecutionPolicy Bypass -File ./hw6_b1_test.ps1

# Bài 2 — 13 assertion: login, logout, nhiều cửa sổ, khoá sau 3 lần sai, lưu trạng thái
powershell -ExecutionPolicy Bypass -File ./hw6_test.ps1
```

Cả hai script tự dựng lại `data/account.txt` về trạng thái ban đầu khi kết thúc.

### 4.2. Chạy test + sinh ảnh PNG tự động (để nộp báo cáo)

```bash
# Build + chạy cả 2 bộ test + xuất ảnh vào logs/screenshots/
powershell -ExecutionPolicy Bypass -File ./run_tests.ps1

# Chụp ảnh màn hình thật của server + client (Bài 1 và Bài 2)
powershell -ExecutionPolicy Bypass -File ./run_demo.ps1
```

**Ảnh sinh ra** (`logs/screenshots/`):

| File | Nội dung |
|------|----------|
| `hw6_bai1_test.png` | Kết quả 10 test case Bài 1 |
| `hw6_bai2_test.png` | Kết quả 13 test case Bài 2 |
| `demo_bai1_client.png` | Client Bài 1 đang chạy (ENCRYPT key=3) |
| `demo_bai1_server.png` | Server Bài 1 log (nhận file, cipher, xoá file tạm) |
| `demo_bai2_client.png` | Client Bài 2 đang chạy (LOGIN / LOGOUT) |
| `demo_bai2_server.png` | Server Bài 2 log (mỗi client 1 tiến trình riêng) |

Kèm theo mỗi ảnh là file `.txt` cùng nội dung để chèn vào báo cáo Word.

> Ảnh được render bằng `System.Drawing` với nền terminal tối, chữ Consolas,
> màu xanh cho `PASS` / đỏ cho `FAIL`, kèm MSSV trên thanh tiêu đề.

### 4.3. Chạy thủ công (không dùng script)

```bash
# Terminal 1
./bin/server.exe 5700          # Bài 1
./bin/server_b2.exe 5800       # Bài 2

# Terminal 2
./bin/client.exe 127.0.0.1 5700
./bin/client_b2.exe 127.0.0.1 5800
```

---

## 5. Ghi chú

- Server tự dò `data/`, `logs/` và `server_storage/` **tương đối so với thư mục
  project** (thư mục cha của `bin/`), nên có thể gọi binary từ bất kỳ đâu.
- File tạm nằm trong `server_storage/`, tên có kèm mã client, thread và pid để
  không trùng lặp giữa các tiến trình.
- Log ghi vào `logs/hw6_20235876.log`.
- Khi tài khoản bị khoá, dòng tương ứng trong `account.txt` được ghi lại ngay
  với `Status = 0`.
- Build bằng MinGW-w64 (`mingw32-make`); mã nguồn cũng chạy được trên Linux
  với `make` (dùng `fork()` và `pthread`).
