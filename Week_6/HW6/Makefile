# Makefile for HW6
#  - Bài 1 (TCP file encryption)  -> bin/server.exe, bin/client.exe
#  - Bài 2 (TCP login/logout)     -> bin/server_b2.exe, bin/client_b2.exe
#
# Build : mingw32-make
# Clean : mingw32-make clean

CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0601 -Icore/inc
LDFLAGS := -lws2_32

BIN_DIR  := bin
BUILD_DIR:= build

SRCS_COMMON := core/src/logger.c

# -------- Bài 1 --------
SRCS_B1 := core/src/hw6_protocol.c \
           core/src/b1_server.c \
           core/src/b1_client.c

OBJS_B1 := $(patsubst core/src/%.c,$(BUILD_DIR)/b1_%.o,$(SRCS_B1))

# -------- Bài 2 --------
SRCS_B2 := core/src/account.c \
           core/src/b2_server.c \
           core/src/b2_client.c

OBJS_B2 := $(patsubst core/src/%.c,$(BUILD_DIR)/b2_%.o,$(SRCS_B2))

# -------- logger shared --------
OBJS_COMMON := $(BUILD_DIR)/logger.o

# Bài 1 binaries
all: $(BIN_DIR)/server.exe $(BIN_DIR)/client.exe \
     $(BIN_DIR)/server_b2.exe $(BIN_DIR)/client_b2.exe

# Bài 1: server (TCP file encryption)
$(BIN_DIR)/server.exe: $(BUILD_DIR)/b1_server.o $(BUILD_DIR)/hw6_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Bài 1: client (TCP file encryption)
$(BIN_DIR)/client.exe: $(BUILD_DIR)/b1_client.o $(BUILD_DIR)/hw6_protocol.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Bài 2: server (TCP login/logout)
$(BIN_DIR)/server_b2.exe: $(BUILD_DIR)/b2_server.o $(BUILD_DIR)/account.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Bài 2: client (TCP login/logout)
$(BIN_DIR)/client_b2.exe: $(BUILD_DIR)/b2_client.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Build directories
$(BUILD_DIR):
	@if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)

$(BIN_DIR):
	@if not exist $(BIN_DIR) mkdir $(BIN_DIR)

$(BUILD_DIR)/%.o: core/src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Run server and test
test: all
	@if exist data\account.txt ( \
	  echo "Account file exists. Starting server_b2.exe..." & \
	) else ( \
	  echo "No data\account.txt, cannot test server_b2.exe" \
	)

clean:
	@if exist $(BUILD_DIR) rmdir /S /Q $(BUILD_DIR)
	@if exist $(BIN_DIR)    rmdir /S /Q $(BIN_DIR)
	@if exist server_storage del /S /Q server_storage\*.dat 2>nul
	@echo Cleaned.

.NOTPARALLEL:

.PHONY: all clean test
