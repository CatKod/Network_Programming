# Makefile for HW7
#  - Bai 1 (TCP file encryption with poll())  -> bin/server.exe,     bin/client.exe
#  - Bai 2 (TCP login/logout with select())  -> bin/server_b2.exe,  bin/client_b2.exe
#
# Build : mingw32-make   (from the MSYS2 mingw64 environment)
# Clean : mingw32-make clean
#
# The recipes below use the Windows batch syntax, so the shell must be
# cmd.exe and not the MSYS sh.exe that MSYS2 injects by default.

SHELL    := cmd.exe
CC       := gcc
CFLAGS   := -std=c11 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0601 -Icore/inc
LDFLAGS  := -lws2_32

BIN_DIR   := bin
BUILD_DIR := build

# -------- Bai 1 --------
SRCS_B1 := core/src/hw7_protocol.c \
           core/src/server.c \
           core/src/client.c

OBJS_B1 := $(patsubst core/src/%.c,$(BUILD_DIR)/%.o,$(SRCS_B1))

# -------- Bai 2 --------
SRCS_B2 := core/src/hw7_auth_protocol.c \
           core/src/hw7_account.c \
           core/src/b2_server.c \
           core/src/b2_client.c

OBJS_B2 := $(patsubst core/src/%.c,$(BUILD_DIR)/%.o,$(SRCS_B2))

# -------- logger shared --------
OBJS_COMMON := $(BUILD_DIR)/logger.o

all: $(BIN_DIR)/server.exe $(BIN_DIR)/client.exe \
     $(BIN_DIR)/server_b2.exe $(BIN_DIR)/client_b2.exe

# Server: TCP file encryption, event driven with poll()
$(BIN_DIR)/server.exe: $(BUILD_DIR)/server.o $(BUILD_DIR)/hw7_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Client: TCP file encryption
$(BIN_DIR)/client.exe: $(BUILD_DIR)/client.o $(BUILD_DIR)/hw7_protocol.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Server: TCP login/logout, event driven with select()
$(BIN_DIR)/server_b2.exe: $(BUILD_DIR)/b2_server.o $(BUILD_DIR)/hw7_account.o \
                          $(BUILD_DIR)/hw7_auth_protocol.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Client: TCP login/logout
$(BIN_DIR)/client_b2.exe: $(BUILD_DIR)/b2_client.o $(BUILD_DIR)/hw7_auth_protocol.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Build directories
$(BUILD_DIR):
	@if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)

$(BIN_DIR):
	@if not exist $(BIN_DIR) mkdir $(BIN_DIR)

$(BUILD_DIR)/%.o: core/src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Run the automated test suite
test: all
	powershell -ExecutionPolicy Bypass -File ./hw7_b1_test.ps1
	powershell -ExecutionPolicy Bypass -File ./hw7_b2_test.ps1

clean:
	@if exist $(BUILD_DIR) rmdir /S /Q $(BUILD_DIR)
	@if exist $(BIN_DIR)    rmdir /S /Q $(BIN_DIR)
	@if exist server_storage del /S /Q server_storage\*.dat 2>nul
	@echo Cleaned.

.NOTPARALLEL:

.PHONY: all clean test
