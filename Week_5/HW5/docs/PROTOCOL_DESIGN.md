# HW5 - Bài 2 : UDP file-transfer protocol (thiết kế + demo)

## 1. Mục tiêu
Thiết kế giao thức **upload / download** file giữa một client và một server khi
tầng giao vận bị giới hạn còn **UDP** (không có kết nối, không đảm bảo thứ tự,
không đảm bảo giao hàng, MTU thực dụng ~ 1400 byte).

Các yêu cầu cốt lõi:

| # | Yêu cầu | Cách giải quyết |
|---|--------|------------------|
| 1 | Truyền đúng và đủ từng byte của file | Sequence number per chunk + selective ACK |
| 2 | Chống trùng / mất gói | Sliding window + timeout + retransmit |
| 3 | Xử lý file lớn (>64KB) | Đọc/ghi theo chunk 1024 byte, kích thước file 64-bit |
| 4 | Hỗ trợ upload và download | Cùng một bộ gói tin, cờ `op` phân biệt |
| 5 | Cho phép thử lại mà không rò rỉ tài nguyên | Server cấp session id, dọn tài nguyên sau FIN |

## 2. Mô hình truyền thông

```
+-----------------+              UDP datagrams             +-----------------+
|     client      | <------------------------------------> |     server      |
|  (sender/receiver)|   request, DATA, ACK, FIN, ERROR     |  (receiver/sender)|
+-----------------+                                       +-----------------+
```

* Mỗi phiên làm việc gồm **3 giai đoạn**:
  1. **Handshake** – client gửi `REQ`, server phản hồi `READY` (hoặc `ERROR`).
  2. **Data transfer** – một chiều, dùng sliding window.
  3. **Teardown** – client gửi `FIN`, server xác nhận bằng `FIN_ACK`.

* Mỗi gói tin UDP mang theo **session id** (`u32`) do server cấp để
  tách riêng nhiều phiên đồng thời trên cùng một `recvfrom` loop.

## 3. Định dạng gói tin

Tất cả các gói đều có header 8 byte cố định (network byte order), theo sau là
payload tùy biến:

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|        magic (0xC0DE)         |   op   | reserved|    flags    |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       session_id                              |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       seq_or_size                             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       ack_or_offset                           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       payload_len                             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       checksum (CRC32)                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       payload (variable)                      |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

| Trường | Ý nghĩa |
|--------|----------|
| `magic` | Hằng số 0xC0DE giúp phát hiện gói rác / gói của ứng dụng khác |
| `op` | Mã thao tác (xem bảng dưới) |
| `flags` | Bit 0 = EOB (end-of-body), Bit 1 = RST, Bit 2 = need-ACK |
| `session_id` | 0 cho gói `REQ`, do server cấp cho các gói sau |
| `seq_or_size` | Với DATA là số thứ tự gói (0-based), với REQ là kích thước file |
| `ack_or_offset` | Với ACK là số thứ tự mong nhận tiếp, với REQ là offset khi resume |
| `payload_len` | Độ dài payload theo byte (0..1024) |
| `checksum` | CRC32 của header + payload; 0 nếu payload rỗng |

**Mã thao tác (`op`)**:

| Mã | Tên      | Hướng           | Ý nghĩa |
|----|----------|-----------------|----------|
| 1  | REQ      | C -> S          | Mở phiên (upload/download, tên file, kích thước) |
| 2  | READY    | S -> C          | Chấp nhận phiên, kèm `session_id` và `mtu` |
| 3  | DATA     | S/C -> C/S      | Mang một chunk dữ liệu |
| 4  | ACK      | ngược lại DATA  | Xác nhận đã nhận gói có `seq = ack - 1` |
| 5  | FIN      | C -> S          | Đóng phiên (luồng đi từ client) |
| 6  | FIN_ACK  | S -> C          | Phản hồi FIN, giải phóng tài nguyên server |
| 7  | ERROR    | S -> C          | Lỗi (mã trong `ack_or_offset`) |
| 8  | PING     | hai chiều       | Keep-alive, không cần trong bản demo nhưng để dành |

**Mã lỗi (`ack_or_offset` khi `op=ERROR`)**:

| Mã | Ý nghĩa |
|----|----------|
| 1  | unknown session id |
| 2  | file not found (download) |
| 3  | file already exists (upload, không cho ghi đè) |
| 4  | access denied |
| 5  | bad magic / checksum |
| 6  | protocol violation |
| 7  | timeout / connection aborted |

## 4. Sliding window

* Cửa sổ gửi có kích thước **`WIN = 16` chunk** (mỗi chunk 1024 byte).
* Sender ghi số seq vào mỗi gói DATA, lưu vào hàng đợi cho tới khi nhận
  ACK tương ứng hoặc hết timeout.
* ACK mang seq "kế tiếp mong nhận" (cumulative ACK), ví dụ ACK seq=4 nghĩa là
  đã nhận đầy đủ các gói 0..3.
* Khi nhận ACK, sender loại bỏ các gói đã xác nhận, dịch cửa sổ sang phải,
  gửi tiếp các gói mới.
* Timeout 300 ms cho mỗi gói chưa được ACK; quá 5 lần gửi lại liên tiếp thì
  đóng phiên và báo lỗi `7`.
* Receiver ghi tuần tự vào file theo seq, bỏ qua các gói trùng seq.

## 5. Luồng upload

```
client                                            server
   |  REQ  op=UP file=foo.bin size=N  -------->   |
   |                                              | kiểm tra quyền, đường dẫn
   |  <------------------  READY  sid=X win=16    |
   |  DATA sid=X seq=0 chunk[0..1023] ---------->  | mở file, ghi
   |  DATA sid=X seq=1 chunk[1024..2047] ------>  |
   |  ...                                          |
   |  DATA sid=X seq=K-1 chunk[last]  EOB=1 --->  | đóng file
   |  <----------------  ACK sid=X seq=K           |
   |  FIN  sid=X ----------------------------->   | huỷ session
   |  <---------------  FIN_ACK sid=X              |
```

## 6. Luồng download

```
client                                            server
   |  REQ  op=DOWN file=foo.bin offset=0  ----->   |
   |                                              | mở file
   |  <------------------  READY  sid=X size=N     |
   |  <---------  DATA sid=X seq=0 chunk[0..1023]  |
   |  ACK sid=X seq=1 -------------------------->  |
   |  <---------  DATA sid=X seq=1 chunk[1024..2047]|
   |  ...                                          |
   |  <---------  DATA sid=X seq=K-1 chunk[last] EOB=1
   |  ACK sid=X seq=K -------------------------->  |
   |  FIN  sid=X ----------------------------->   |
   |  <---------------  FIN_ACK sid=X              |
```

## 7. Tính đúng đắn

* **Checksum**: CRC32 của toàn bộ header + payload. Receiver tính lại, so
  với giá trị trong gói, sai thì bỏ qua gói (ACK sẽ không tăng).
* **End of body**: bit `EOB` trong `flags` của gói DATA cuối cùng.
  Receiver dừng vòng lặp khi đã nhận đủ `size` byte và `EOB = 1`.
* **Phiên ngắn**: mỗi phiên chỉ xử lý một file. Sau khi FIN/FIN_ACK
  server giải phóng cấu trúc phiên.

## 8. Hạn chế và hướng mở rộng

* Chưa hỗ trợ resume nhiều segment (chỉ có 1 `offset` ban đầu).
* Không mã hoá (đề bài không yêu cầu).
* Không có cơ chế congestion control; `WIN` cố định.
* Khi cần bảo mật có thể thêm HMAC-SHA256 thay cho CRC32.
