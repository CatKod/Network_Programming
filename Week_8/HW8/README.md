# HW8 - Bài tập tuần 8 (IT4062)

**Sinh viên:** HoangKimVinh — **MSSV:** 20235876

## 1. Cấu trúc thư mục

```
HW8/
├── bin/                    # File thực thi sau khi biên dịch
├── build/                  # File object (.o)
├── core/
│   ├── inc/
│   │   ├── common.h        # Hằng số chung, mã thoát, đường dẫn log
│   │   ├── hw8_protocol.h  # Giao thức, hàm non-blocking I/O & readv()
│   │   ├── hw8_dns.h       # API phân giải tên miền / IP (Bài 2)
│   │   └── logger.h        # API ghi log
│   └── src/
│       ├── hw8_protocol.c  # Cài đặt non-blocking I/O, readv(), tách chuỗi
│       ├── hw8_dns.c       # Phân giải DNS với gethostbyname / gethostbyaddr (Bài 2)
│       ├── logger.c        # Ghi log ra file có timestamp
│       ├── server.c        # Bài 1: TCP server non-blocking (poll() + writev())
│       ├── client.c        # Bài 1: TCP client non-blocking (readv())
│       ├── b2_server.c     # Bài 2: UDP server signal-driven I/O (SIGIO)
│       └── b2_client.c     # Bài 2: UDP client signal-driven I/O (SIGIO)
├── logs/                   # Log hoạt động của server
├── .gitignore
├── Makefile
└── README.md
```

## 2. Biên dịch

```bash
make
```

Sau khi biên dịch, hai file thực thi `server` và `client` được tạo ở thư mục gốc `HW8/` (và bản sao trong `bin/`).

Dọn dẹp file biên dịch:

```bash
make clean
```

## 3. Cách chạy

Khởi động server:

```bash
./server 5500
```

Khởi động client (ở terminal khác):

```bash
./client 127.0.0.1 5500
```

Nhập các xâu từ bàn phím (nhập xâu rỗng và nhấn Enter để thoát):

| INPUT | OUTPUT |
|---|---|
| `1ab23c` | `123`<br>`abc` |
| `123` | `123` |
| `abc` | `abc` |
| `123abc#` | `Error` |
