# Gen2 MIFARE 魔术卡读写工具 Makefile

CC = gcc
CFLAGS = -Wall -O2
LDFLAGS = -lnfc

SRC_DIR = src
BIN_DIR = bin

# 主工具 (对齐 nfc-mfclassic)
MAIN_TOOL = nfc-mfgen2

# 辅助工具
UTIL_TOOLS = gen2-block0 gen2-data

all: $(MAIN_TOOL) $(UTIL_TOOLS)

# 主工具
nfc-mfgen2: $(SRC_DIR)/nfc-mfgen2.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

# 辅助工具
gen2-block0: $(SRC_DIR)/gen2-block0.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

gen2-data: $(SRC_DIR)/gen2-data.c
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $< $(LDFLAGS)

clean:
	rm -f $(BIN_DIR)/*

install: all
	cp $(BIN_DIR)/* /usr/local/bin/

.PHONY: all clean install
