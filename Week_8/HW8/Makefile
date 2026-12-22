# Makefile for HW8
#  - Bai 1 (Non-blocking TCP server & client with writev/readv) -> server, client
#  - Bai 2 (Signal-driven I/O UDP DNS server & client)           -> server_b2, client_b2
#
# Build : make
# Clean : make clean

CC       := gcc
CFLAGS   := -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Icore/inc
LDFLAGS  := -lpthread

BIN_DIR   := bin
BUILD_DIR := build

SRCS_COMMON := core/src/logger.c core/src/hw8_protocol.c
OBJS_COMMON := $(patsubst core/src/%.c,$(BUILD_DIR)/%.o,$(SRCS_COMMON))

all: server client server_b2 client_b2

server: $(BUILD_DIR)/server.o $(OBJS_COMMON) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@cp -f server* $(BIN_DIR)/

client: $(BUILD_DIR)/client.o $(BUILD_DIR)/hw8_protocol.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@cp -f client* $(BIN_DIR)/

server_b2: $(BUILD_DIR)/b2_server.o $(BUILD_DIR)/hw8_dns.o $(BUILD_DIR)/logger.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@cp -f server_b2* $(BIN_DIR)/

client_b2: $(BUILD_DIR)/b2_client.o | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@cp -f client_b2* $(BIN_DIR)/

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BIN_DIR):
	@mkdir -p $(BIN_DIR)

$(BUILD_DIR)/%.o: core/src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	@rm -rf $(BUILD_DIR) $(BIN_DIR) server server.exe client client.exe server_b2 server_b2.exe client_b2 client_b2.exe
	@echo Cleaned.

.PHONY: all clean
