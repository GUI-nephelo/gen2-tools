# Gen2 魔术卡读写工具 Makefile

CC = gcc
CFLAGS = -Wall -O2
LDFLAGS = -lnfc

SRC_DIR = src
BIN_DIR = bin

# 主要工具
TOOLS = gen2_block0 gen2-write write_data

all: $(TOOLS)

gen2_block0: $(SRC_DIR)/gen2_block0.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

gen2-write: $(SRC_DIR)/gen2-write.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

write_data: $(SRC_DIR)/write_data.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

clean:
	rm -f $(BIN_DIR)/*

install: all
	cp $(BIN_DIR)/* /usr/local/bin/

.PHONY: all clean install
