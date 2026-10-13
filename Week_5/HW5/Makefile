# Makefile for HW5
#  - Bài 1 (TCP  login)   -> bin/server_b1.exe, bin/client_b1.exe
#  - Bài 2 (UDP  file)   -> bin/server_b2.exe, bin/client_b2.exe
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
SRCS_B1 := core/src/account.c \
           core/src/b1_protocol.c \
           core/src/b1_server.c \
           core/src/b1_client.c

OBJS_B1 := $(patsubst core/src/%.c,$(BUILD_DIR)/b1_%.o,$(SRCS_B1))

# -------- Bài 2 --------
SRCS_B2 := core/src/b2_protocol.c \
           core/src/b2_server.c \
           core/src/b2_client.c \
           core/src/b2_probe.c

OBJS_B2 := $(patsubst core/src/%.c,$(BUILD_DIR)/b2_%.o,$(SRCS_B2))

# -------- logger shared --------
OBJS_COMMON := $(BUILD_DIR)/logger.o

# Common object compiled once and re-used by both binaries.
all: $(BIN_DIR)/server_b1.exe $(BIN_DIR)/client_b1.exe \
     $(BIN_DIR)/server_b2.exe $(BIN_DIR)/client_b2.exe \
     $(BIN_DIR)/b2_probe.exe

$(BIN_DIR)/server_b1.exe: $(BUILD_DIR)/b1_server.o $(BUILD_DIR)/account.o $(BUILD_DIR)/b1_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BIN_DIR)/client_b1.exe: $(BUILD_DIR)/b1_client.o $(BUILD_DIR)/account.o $(BUILD_DIR)/b1_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BIN_DIR)/server_b2.exe: $(BUILD_DIR)/b2_server.o $(BUILD_DIR)/b2_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BIN_DIR)/client_b2.exe: $(BUILD_DIR)/b2_client.o $(BUILD_DIR)/b2_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BIN_DIR)/b2_probe.exe: $(BUILD_DIR)/b2_probe.o $(BUILD_DIR)/b2_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Generic pattern rule
$(BUILD_DIR):
	@if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)

$(BIN_DIR):
	@if not exist $(BIN_DIR) mkdir $(BIN_DIR)

$(BUILD_DIR)/%.o: core/src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Run a quick smoke test (no-op when there is no account file).
smoke: all
	@if exist data\account.txt ( \
	  $(BIN_DIR)\server_b1.exe $(HW5_B1_DEFAULT_PORT) & \
	) else ( \
	  echo No data\account.txt, skipping smoke test. \
	)

clean:
	@if exist $(BUILD_DIR) rmdir /S /Q $(BUILD_DIR)
	@if exist $(BIN_DIR)    rmdir /S /Q $(BIN_DIR)
	@echo Cleaned.

# Force sequential compilation on Windows to avoid the parallel make
# creating build/ twice.
.NOTPARALLEL:

.PHONY: all clean smoke
