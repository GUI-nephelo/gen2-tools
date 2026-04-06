# Gen2 MIFARE 魔术卡读写工具 Makefile (重构版)

CC = gcc
CFLAGS = -Wall -O2 -I$(SRC_DIR)
LDFLAGS = -lnfc

# 调试模式: make DEBUG=1
ifdef DEBUG
CFLAGS += -DDEBUG
endif

SRC_DIR = src
BIN_DIR = ./bin/
TEST_DIR = tests

# 共享库
LIB_SRC = $(SRC_DIR)/gen2-write.c
LIB_OBJ = $(SRC_DIR)/gen2-write.o

# 主工具
MAIN_TOOL = nfc-mfgen2
MAIN_SRC = $(SRC_DIR)/nfc-mfgen2.c

# 辅助工具
UTIL_TOOLS = gen2-block0 gen2-data

all: $(LIB_OBJ) $(MAIN_TOOL) $(UTIL_TOOLS)

# 编译共享库对象
$(LIB_OBJ): $(SRC_DIR)/gen2-write.h $(LIB_SRC)
	$(CC) $(CFLAGS) -c -o $@ $(LIB_SRC)

# 主工具 - 链接共享库
$(MAIN_TOOL): $(MAIN_SRC) $(LIB_OBJ)
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $^ $(LDFLAGS)

# 辅助工具 - 链接共享库
gen2-block0: $(SRC_DIR)/gen2-block0.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $^ $(LDFLAGS)

gen2-data: $(SRC_DIR)/gen2-data.c $(LIB_OBJ)
	$(CC) $(CFLAGS) -o $(BIN_DIR)/$@ $^ $(LDFLAGS)

clean:
	rm -f $(BIN_DIR)/* $(SRC_DIR)/*.o
	rm -f $(TEST_DIR)/unit/test_helpers $(TEST_DIR)/integration/test_cli

install: all
	cp $(BIN_DIR)/* /usr/local/bin/

# ========== 测试目标 ==========

# 编译单元测试 (不需要 libnfc)
test_helpers: $(TEST_DIR)/unit/test_helpers.c
	$(CC) $(CFLAGS) -o $(TEST_DIR)/unit/test_helpers $^

# 编译集成测试 (不需要 libnfc)
test_cli: $(TEST_DIR)/integration/test_cli.c
	$(CC) $(CFLAGS) -o $(TEST_DIR)/integration/test_cli $^

# 运行单元测试
test-unit: test_helpers
	@echo "=== 运行单元测试 ==="
	@./$(TEST_DIR)/unit/test_helpers

# 运行集成测试 (需要先编译主程序)
test-integration: all test_cli
	@echo "=== 运行集成测试 ==="
	@./$(TEST_DIR)/integration/test_cli

# 运行所有不需要硬件的测试
test: test-unit test-integration
	@echo ""
	@echo "=== 所有测试完成 ==="

# 运行 E2E 测试 (需要 NFC 硬件)
test-e2e:
	@echo "=== 运行 E2E 测试 (需要 NFC 硬件) ==="
	@./$(TEST_DIR)/e2e/run_e2e_tests.sh

# 生成测试数据
test-fixtures:
	@echo "=== 生成测试 fixtures ==="
	@./$(TEST_DIR)/fixtures/generate_fixtures.sh

# 完整测试流程
test-all: clean all test-fixtures test

.PHONY: all clean install test test-unit test-integration test-e2e test-fixtures test-all test_helpers test_cli
