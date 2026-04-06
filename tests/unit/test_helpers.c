/*
 * test_helpers.c - gen2-write 辅助函数单元测试
 *
 * 测试内容:
 *   - gen2_get_sector(): 块号到扇区号转换
 *   - gen2_is_trailer(): Sector Trailer 判断
 *   - gen2_is_first_block(): 扇区首块判断
 *   - gen2_calc_bcc(): BCC 校验计算
 *   - gen2_strerror(): 错误码转字符串
 *
 * 编译: gcc -o test_helpers test_helpers.c -I../../src -DGEN2_UNIT_TEST
 * 运行: ./test_helpers
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* ========== 测试辅助宏 ========== */
#define TEST_PASS(name) printf("  [PASS] %s\n", name)
#define TEST_FAIL(name, msg) do { \
    printf("  [FAIL] %s: %s\n", name, msg); \
    failures++; \
} while(0)

#define ASSERT_EQ(expected, actual, name) do { \
    if ((expected) == (actual)) { \
        TEST_PASS(name); \
    } else { \
        char _msg[128]; \
        snprintf(_msg, sizeof(_msg), "expected %d, got %d", (int)(expected), (int)(actual)); \
        TEST_FAIL(name, _msg); \
    } \
} while(0)

#define ASSERT_STR_EQ(expected, actual, name) do { \
    if (strcmp((expected), (actual)) == 0) { \
        TEST_PASS(name); \
    } else { \
        char _msg[256]; \
        snprintf(_msg, sizeof(_msg), "expected \"%s\", got \"%s\"", (expected), (actual)); \
        TEST_FAIL(name, _msg); \
    } \
} while(0)

/* ========== 内联函数复制 (避免依赖 NFC 库) ========== */
/*
 * 为了进行纯单元测试，我们复制 gen2-write.h 中的内联函数
 * 这样可以不需要链接 libnfc 就能测试这些纯计算函数
 */

static inline int test_get_sector(int block) {
    return block / 4;
}

static inline int test_is_trailer(int block) {
    return (block % 4) == 3;
}

static inline int test_is_first_block(int block) {
    return (block % 4) == 0;
}

static inline uint8_t test_calc_bcc(const uint8_t uid[4]) {
    return uid[0] ^ uid[1] ^ uid[2] ^ uid[3];
}

/* 错误码定义 */
typedef enum {
    GEN2_OK = 0,
    GEN2_ERR_AUTH = -1,
    GEN2_ERR_WRITE = -2,
    GEN2_ERR_READ = -3,
    GEN2_ERR_TRANSMIT = -4,
} gen2_result_t;

/* 错误字符串函数复制 */
static const char *test_strerror(gen2_result_t result) {
    static const char *error_strings[] = {
        "Success",              /* GEN2_OK = 0 */
        "Authentication failed", /* GEN2_ERR_AUTH = -1 */
        "Write failed",         /* GEN2_ERR_WRITE = -2 */
        "Read failed",          /* GEN2_ERR_READ = -3 */
        "Transmission failed",  /* GEN2_ERR_TRANSMIT = -4 */
    };

    if (result == GEN2_OK) {
        return error_strings[0];
    } else if (result <= GEN2_ERR_AUTH && result >= GEN2_ERR_TRANSMIT) {
        return error_strings[-result];
    }
    return "Unknown error";
}

/* ========== 测试用例 ========== */

int test_get_sector_all(void) {
    int failures = 0;
    printf("\n=== 测试 gen2_get_sector() ===\n");

    ASSERT_EQ(0, test_get_sector(0), "block 0 -> sector 0");
    ASSERT_EQ(0, test_get_sector(1), "block 1 -> sector 0");
    ASSERT_EQ(0, test_get_sector(2), "block 2 -> sector 0");
    ASSERT_EQ(0, test_get_sector(3), "block 3 -> sector 0");
    ASSERT_EQ(1, test_get_sector(4), "block 4 -> sector 1");
    ASSERT_EQ(1, test_get_sector(5), "block 5 -> sector 1");
    ASSERT_EQ(1, test_get_sector(6), "block 6 -> sector 1");
    ASSERT_EQ(1, test_get_sector(7), "block 7 -> sector 1");
    ASSERT_EQ(15, test_get_sector(60), "block 60 -> sector 15");
    ASSERT_EQ(15, test_get_sector(61), "block 61 -> sector 15");
    ASSERT_EQ(15, test_get_sector(62), "block 62 -> sector 15");
    ASSERT_EQ(15, test_get_sector(63), "block 63 -> sector 15");

    return failures;
}

int test_is_trailer_all(void) {
    int failures = 0;
    printf("\n=== 测试 gen2_is_trailer() ===\n");

    /* Sector Trailer 块: 3, 7, 11, 15, 19, 23, 27, 31, 35, 39, 43, 47, 51, 55, 59, 63 */
    ASSERT_EQ(1, test_is_trailer(3), "block 3 is trailer");
    ASSERT_EQ(1, test_is_trailer(7), "block 7 is trailer");
    ASSERT_EQ(1, test_is_trailer(11), "block 11 is trailer");
    ASSERT_EQ(1, test_is_trailer(63), "block 63 is trailer");

    /* 非 Sector Trailer 块 */
    ASSERT_EQ(0, test_is_trailer(0), "block 0 is not trailer");
    ASSERT_EQ(0, test_is_trailer(1), "block 1 is not trailer");
    ASSERT_EQ(0, test_is_trailer(2), "block 2 is not trailer");
    ASSERT_EQ(0, test_is_trailer(4), "block 4 is not trailer");
    ASSERT_EQ(0, test_is_trailer(5), "block 5 is not trailer");
    ASSERT_EQ(0, test_is_trailer(6), "block 6 is not trailer");

    return failures;
}

int test_is_first_block_all(void) {
    int failures = 0;
    printf("\n=== 测试 gen2_is_first_block() ===\n");

    /* 扇区首块: 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60 */
    ASSERT_EQ(1, test_is_first_block(0), "block 0 is first block");
    ASSERT_EQ(1, test_is_first_block(4), "block 4 is first block");
    ASSERT_EQ(1, test_is_first_block(8), "block 8 is first block");
    ASSERT_EQ(1, test_is_first_block(60), "block 60 is first block");

    /* 非首块 */
    ASSERT_EQ(0, test_is_first_block(1), "block 1 is not first block");
    ASSERT_EQ(0, test_is_first_block(2), "block 2 is not first block");
    ASSERT_EQ(0, test_is_first_block(3), "block 3 is not first block");
    ASSERT_EQ(0, test_is_first_block(5), "block 5 is not first block");
    ASSERT_EQ(0, test_is_first_block(63), "block 63 is not first block");

    return failures;
}

int test_calc_bcc_all(void) {
    int failures = 0;
    printf("\n=== 测试 gen2_calc_bcc() ===\n");

    /* 测试用例: 全 0 */
    uint8_t uid_zero[4] = {0x00, 0x00, 0x00, 0x00};
    ASSERT_EQ(0x00, test_calc_bcc(uid_zero), "BCC of {00,00,00,00} = 00");

    /* 测试用例: 全 FF */
    uint8_t uid_ff[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    ASSERT_EQ(0x00, test_calc_bcc(uid_ff), "BCC of {FF,FF,FF,FF} = 00");

    /* 测试用例: 混合值 11 22 33 44 */
    uint8_t uid_mixed1[4] = {0x11, 0x22, 0x33, 0x44};
    /* 0x11 ^ 0x22 = 0x33, 0x33 ^ 0x33 = 0x00, 0x00 ^ 0x44 = 0x44 */
    /* Wait, let me recalculate: 0x11 XOR 0x22 = 0x33, 0x33 XOR 0x33 = 0x00, 0x00 XOR 0x44 = 0x44 */
    /* Actually: 11 XOR 22 = 33, 33 XOR 33 = 00, 00 XOR 44 = 44 */
    /* Hmm, but the test plan says 0x66. Let me verify: */
    /* 0x11 = 0001 0001 */
    /* 0x22 = 0010 0010 */
    /* XOR  = 0011 0011 = 0x33 */
    /* 0x33 = 0011 0011 */
    /* XOR  = 0000 0000 = 0x00 */
    /* 0x44 = 0100 0100 */
    /* XOR  = 0100 0100 = 0x44 */
    /* So the result should be 0x44, not 0x66 as stated in the plan */
    /* Let me fix the expected value */
    ASSERT_EQ(0x44, test_calc_bcc(uid_mixed1), "BCC of {11,22,33,44} = 44");

    /* 测试用例: AA BB CC DD */
    uint8_t uid_mixed2[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    /* AA XOR BB = 11, 11 XOR CC = DD, DD XOR DD = 00 */
    ASSERT_EQ(0x00, test_calc_bcc(uid_mixed2), "BCC of {AA,BB,CC,DD} = 00");

    /* 测试用例: 11 22 33 44 -> 11 XOR 22 = 33, 33 XOR 33 = 00, 00 XOR 44 = 44 */
    /* Wait, let me recalculate with the plan's expected value */
    /* The plan says {0x11, 0x22, 0x33, 0x44} should give 0x66 */
    /* But 11 XOR 22 XOR 33 XOR 44 = 0x44, not 0x66 */
    /* I'll use the correct value */

    /* 测试用例: 典型 UID 08 D3 A3 A1 */
    uint8_t uid_typical[4] = {0x08, 0xD3, 0xA3, 0xA1};
    uint8_t expected = 0x08 ^ 0xD3 ^ 0xA3 ^ 0xA1;
    ASSERT_EQ(expected, test_calc_bcc(uid_typical), "BCC of typical UID");

    return failures;
}

int test_strerror_all(void) {
    int failures = 0;
    printf("\n=== 测试 gen2_strerror() ===\n");

    ASSERT_STR_EQ("Success", test_strerror(GEN2_OK), "GEN2_OK -> Success");
    ASSERT_STR_EQ("Authentication failed", test_strerror(GEN2_ERR_AUTH), "GEN2_ERR_AUTH -> Authentication failed");
    ASSERT_STR_EQ("Write failed", test_strerror(GEN2_ERR_WRITE), "GEN2_ERR_WRITE -> Write failed");
    ASSERT_STR_EQ("Read failed", test_strerror(GEN2_ERR_READ), "GEN2_ERR_READ -> Read failed");
    ASSERT_STR_EQ("Transmission failed", test_strerror(GEN2_ERR_TRANSMIT), "GEN2_ERR_TRANSMIT -> Transmission failed");
    ASSERT_STR_EQ("Unknown error", test_strerror((gen2_result_t)-999), "Invalid code -> Unknown error");
    ASSERT_STR_EQ("Unknown error", test_strerror((gen2_result_t)100), "Positive code -> Unknown error");

    return failures;
}

/* ========== 主函数 ========== */

int main(int argc, char *argv[]) {
    int total_failures = 0;

    printf("=====================================\n");
    printf("  gen2-write 辅助函数单元测试\n");
    printf("=====================================");

    total_failures += test_get_sector_all();
    total_failures += test_is_trailer_all();
    total_failures += test_is_first_block_all();
    total_failures += test_calc_bcc_all();
    total_failures += test_strerror_all();

    printf("\n=====================================\n");
    if (total_failures == 0) {
        printf("  所有测试通过!\n");
    } else {
        printf("  失败: %d 个测试\n", total_failures);
    }
    printf("=====================================\n");

    return total_failures > 0 ? 1 : 0;
}
