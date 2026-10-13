# HW5 - Lập trình mạng — Week 5

> Sinh viên: **Hoàng Kim Vĩnh** — MSSV **20235876**

Bài tập gồm **2 phần**:

| Phần   | Điểm    | Nội dung                                                                                |
| ------ | ------- | --------------------------------------------------------------------------------------- |
| Bài 1  | bắt buộc | TCP socket **login / logout** đa client, khóa tài khoản sau 3 lần nhập sai mật khẩu     |
| Bài 2  | +20%    | Tự thiết kế giao thức **upload / download file** trên UDP (MinGW C)                    |

---

## 1. Cấu trúc thư mục

```
HW5/
├── core/
│   ├── inc/                    # header chung
│   │   ├── common.h
│   │   ├── logger.h
│   │   ├── account.h
│   │   ├── b1_protocol.h
│   │   ├── b2_protocol.h
│   │   └── b2_req_payload.h
│   └── src/                    # implementation
│       ├── logger.c
│       ├── account.c
│       ├── b1_protocol.c
│       ├── b1_server.c
│       ├── b1_client.c
│       ├── b2_protocol.c
│       ├── b2_server.c
│       ├── b2_client.c
│       └── b2_probe.c         # công cụ debug UDP
├── bin/                        # sinh ra sau khi make
├── build/                      # object files
├── data/
│   ├── account.txt             # CSDL user (Bài 1)
│   ├── hello.txt
│   └── sample.bin
├── logs/                       # file log hoạt động
├── server_storage/             # file upload của Bài 2
├── docs/
│   └── PROTOCOL_DESIGN.md      # đặc tả giao thức UDP Bài 2
├── Makefile
├── hw5_test.ps1                # smoke test Bài 1 (9 case)
├── hw5_b2_test.ps1             # smoke test Bài 2 (100 KB round-trip)
└── README.md
```

---

## 2. Cách build

Yêu cầu: MinGW (gcc + ws2_32). Mở PowerShell trong thư mục `Week_5/HW5` rồi:

```powershell
mingw32-make            # build tất cả
mingw32-make clean      # xoá build/
```

Sinh ra 5 binary trong `bin/`:

| File              | Mô tả                                   |
| ----------------- | --------------------------------------- |
| `server_b1.exe`   | TCP login server (Bài 1)                |
| `client_b1.exe`   | TCP login client dòng lệnh (Bài 1)     |
| `server_b2.exe`   | UDP file transfer server (Bài 2)        |
| `client_b2.exe`   | UDP file transfer client (Bài 2)        |
| `b2_probe.exe`    | Công cụ test thủ công giao thức UDP     |

---

## 3. Bài 1 — TCP login / logout

### 3.1 Giao thức (line-delimited ASCII)

Client gửi (mỗi dòng kết thúc `\n`):

```
LOGIN <user> <password>\n
LOGOUT\n
QUIT\n
```

Server trả:

```
OK welcome <user>\n
BYE goodbye <user>\n
ERR <code> <message>\n
LOCKED <user>\n
```

Mã lỗi (`ERR <code>`):

| Code | Nghĩa                                                 |
| ---- | ----------------------------------------------------- |
| 10   | chưa đăng nhập mà đã `LOGOUT`/`QUIT`                |
| 11   | lệnh không hợp lệ                                    |
| 12   | user không tồn tại                                    |
| 13   | sai mật khẩu                                          |

### 3.2 Quy tắc nghiệp vụ

1. Mỗi TCP connection chỉ cho phép **đúng 1 user đăng nhập**. Đăng nhập lần
   thứ 2 trên cùng connection bị từ chối (`ERR 11`).
2. Cùng 1 user có thể đăng nhập **đồng thời trên nhiều connection khác nhau**
   (server quản lý `login_count` theo `user_id`).
3. Nhập sai mật khẩu **3 lần** → khoá tài khoản (`Status = 0`) và ghi ngay
   xuống `data/account.txt`. User khoá nhận `LOCKED <user>`.
4. Mọi sự kiện (login thành công/thất bại, lock, logout, sai lệnh) đều
   ghi log ra `logs/hw5_20235876.log` theo format:

   ```
   [dd/mm/yyyy hh:mm:ss] $ <tag> $ <user_value> $ <+OK|-ERR>
   ```

### 3.3 CSDL user — `data/account.txt`

```
# account.txt for HW5 - Bai 1
# Format: userid  password  status
#   status 0 = locked
#   status 1 = active
hoang    kimvinh     1
vinh     20235876    1
kim      kim2024     1
test     testpass    1
kimvinh  hvpass      0   # pre-locked
```

Tài khoản mặc định phục vụ test cho MSSV **20235876**:

| User     | Password     | Status | Mục đích test                          |
| -------- | ------------ | ------ | -------------------------------------- |
| `hoang`  | `kimvinh`    | active | login đúng                             |
| `vinh`   | `20235876`   | active | login sai mật khẩu (ERR 13)            |
| `kim`    | `kim2024`    | active | bị khóa sau 3 lần nhập sai             |
| `test`   | `testpass`   | active | dùng cho probe / lệnh khác             |
| `kimvinh`| `hvpass`     | locked | account bị khóa sẵn                    |

### 3.4 Chạy thử thủ công

Mở 2 terminal:

**Terminal 1 — server**
```powershell
.\bin\server_b1.exe 5500
```

**Terminal 2 — client**
```powershell
.\bin\client_b1.exe 127.0.0.1 5500
LOGIN hoang kimvinh
LOGOUT
QUIT
```

Mở thêm terminal 3, kết nối lần 2 với cùng `hoang kimvinh` → thành công (vì
cho phép nhiều cửa sổ). Trên cùng terminal 2, gõ `LOGIN hoang kimvinh` lần
nữa → server trả `ERR 11`.

### 3.5 Chạy test tự động

```powershell
# Bật server ở terminal khác trước
.\bin\server_b1.exe 5500

# Terminal khác, chạy:
powershell -ExecutionPolicy Bypass -File .\hw5_test.ps1
```

Script chạy 9 kịch bản:

```
PASS: hoang login ok
PASS: wrong password -> ERR 13
PASS: second login on same conn refused
PASS: second window for hoang also OK
PASS: hoang-w1 logout -> BYE
PASS: logout without login -> ERR 10
PASS: kim locked after 3 fails
PASS: unknown user -> ERR 12
PASS: pre-locked account -> LOCKED
Summary: PASS=9 FAIL=0
```

Sau khi test, nếu `kim` bị khoá, khôi phục bằng cách sửa tay
`data/account.txt` (đổi `0` cuối dòng thành `1`) hoặc dùng:

```powershell
(Get-Content data\account.txt) `
  -replace '^kim\s+kim2024\s+0', 'kim  kim2024  1' `
  | Set-Content data\account.txt
```

---

## 4. Bài 2 — UDP file transfer

Thiết kế đầy đủ nằm trong [`docs/PROTOCOL_DESIGN.md`](docs/PROTOCOL_DESIGN.md).
Tóm tắt:

* **Header 24 byte** cố định (network order):

  | Offset | Field         | Size |
  | ------ | ------------- | ---- |
  | 0..2   | magic `0xC0DE` | 2    |
  | 2      | op             | 1    |
  | 3      | flags          | 1    |
  | 4..8   | session_id     | 4    |
  | 8..12  | seq_or_size    | 4    |
  | 12..16 | ack_or_offset  | 4    |
  | 16..20 | payload_len    | 4    |
  | 20..24 | checksum CRC32 | 4    |

* **Opcode**: `REQ(1) READY(2) DATA(3) ACK(4) FIN(5) FIN_ACK(6) ERROR(7)`.
* **Sliding window 16 chunk**, chunk 1024 byte, có **timeout 1000 ms × 10 lần
  retry** cho mỗi chunk.
* **CRC32** tính trên toàn bộ header+payload **với checksum = 0** ở cả
  bên gửi và nhận (đảm bảo 2 phía tính ra cùng giá trị).
* **Server** quản lý tối đa 16 session song song (mỗi client = 1 session),
  lưu file upload xuống `server_storage/`, đọc file download từ đó.

### 4.1 Chạy thử thủ công

**Terminal 1**
```powershell
.\bin\server_b2.exe 5600
```

**Terminal 2 — upload**
```powershell
.\bin\client_b2.exe 127.0.0.1 5600 upload data\hello.txt
```

**Terminal 2 — download (file vừa upload)**
```powershell
.\bin\client_b2.exe 127.0.0.1 5600 download hello.txt data\hello_downloaded.txt
```

So sánh:
```powershell
fc /b data\hello.txt data\hello_downloaded.txt
```

### 4.2 Chạy test tự động (100 KB round-trip)

```powershell
powershell -ExecutionPolicy Bypass -File .\hw5_b2_test.ps1
```

Script sinh 100 KB dữ liệu ngẫu nhiên, upload, download và so sánh byte:

```
Sample data/sample.bin : 102400 bytes
PASS: upload+download roundtrip (102400 bytes, 0 diffs)
```

### 4.3 Công cụ debug `b2_probe.exe`

```powershell
# Gửi 1 REQ upload, đợi 1 reply
.\bin\b2_probe.exe 127.0.0.1 5600 hello.txt 5000 1 0

# Gửi 1 REQ download, ACK tự động tối đa 6 gói DATA
.\bin\b2_probe.exe 127.0.0.1 5600 hello.txt 5000 2 6
```

Tham số: `b2_probe <ip> <port> <name> <size> <dir=1|2> <extra_acks>`.

---

## 5. Ghi chú triển khai

* Toàn bộ code dùng **Winsock2**, biên dịch bằng `gcc -std=c11 -O2` của
  MinGW (`-lws2_32`).
* Mọi file `.c` đều `#include` từ `core/inc/*.h`. Không phụ thuộc thư viện
  ngoài Winsock + libc chuẩn.
* Makefile build song song các target; dùng `.NOTPARALLEL:` để tránh xung
  đột ghi file `bin/`.
* Server Bài 1 chấp nhận nhiều kết nối đồng thời, mỗi connection = 1
  thread (`CreateThread`). Tài khoản khoá được flush xuống đĩa ngay khi
  số lần sai mật khẩu vượt 3.
* Server Bài 2 dùng **select** ngầm qua `SO_RCVTIMEO = 200 ms`; mỗi gói
  đến xử lý xong quay lại `recvfrom` ngay. Không dùng thread.
