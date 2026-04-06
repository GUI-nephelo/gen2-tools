/*
 * gen2-write.c - Gen2 MIFARE 写操作共享库实现
 */

#include "gen2-write.h"
#include <string.h>
#include <stdio.h>

/* 默认密钥定义 */
const uint8_t GEN2_DEFAULT_KEY[GEN2_KEY_SIZE] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/* 错误描述 */
static const char *error_strings[] = {
    "Success",              /* GEN2_OK = 0 */
    "Authentication failed", /* GEN2_ERR_AUTH = -1 */
    "Write failed",         /* GEN2_ERR_WRITE = -2 */
    "Read failed",          /* GEN2_ERR_READ = -3 */
    "Transmission failed",  /* GEN2_ERR_TRANSMIT = -4 */
};

const char *gen2_strerror(gen2_result_t result) {
    if (result == GEN2_OK) {
        return error_strings[0];
    } else if (result <= GEN2_ERR_AUTH && result >= GEN2_ERR_TRANSMIT) {
        return error_strings[-result];
    }
    return "Unknown error";
}

/* ========== 访问位验证 ========== */

/* 默认访问位: FF 07 80 69 */
static const uint8_t DEFAULT_ACCESS_BITS[4] = { 0xFF, 0x07, 0x80, 0x69 };

/* 访问位验证等级描述 */
static const char *access_level_strings[] = {
    "Safe (factory default or known safe)",      /* GEN2_ACCESS_SAFE = 0 */
    "Caution (unusual but recoverable)",         /* GEN2_ACCESS_CAUTION = 1 */
    "Dangerous (may cause sector lockout)",      /* GEN2_ACCESS_DANGEROUS = 2 */
    "Invalid (malformed access bits)",           /* GEN2_ACCESS_INVALID = 3 */
};

const char *gen2_access_level_str(gen2_access_level_t level) {
    if (level >= GEN2_ACCESS_SAFE && level <= GEN2_ACCESS_INVALID) {
        return access_level_strings[level];
    }
    return "Unknown access level";
}

int gen2_is_default_access_bits(const uint8_t access_bits[4]) {
    return memcmp(access_bits, DEFAULT_ACCESS_BITS, 4) == 0;
}

gen2_access_level_t gen2_validate_access_bits(const uint8_t access_bits[4]) {
    /*
     * MIFARE Classic Sector Trailer 访问位结构:
     * Byte 6 (bit 0-7):  ~C2_0 ~C1_0 C2_0 C1_0 ~C2_1 ~C1_1 C2_1 C1_1
     * Byte 7 (bit 0-7):  ~C1_2 ~C2_2 C1_2 C2_2 ~C1_3 ~C2_3 C1_3 C2_3
     * Byte 8 (bit 0-7):  C2_3 C1_3 C2_2 C1_2 C2_1 C1_1 C2_0 C1_0 (用户数据)
     * Byte 9: User data (通常为 0x69)
     *
     * 简化表示: C1 C2 C3 分别控制 KeyA/Access/KeyB 的访问权限
     *
     * 访问位编码验证:
     * - Byte 6 高4位应为低4位的反码
     * - Byte 7 高4位应为低4位的反码
     * - Byte 8 是用户数据字节，包含 GPB
     */

    uint8_t byte6 = access_bits[0];
    uint8_t byte7 = access_bits[1];
    (void)access_bits[2];  /* byte8 (GPB) - currently not used for validation */

    /* 检查是否为默认配置 */
    if (gen2_is_default_access_bits(access_bits)) {
        return GEN2_ACCESS_SAFE;
    }

    /* 验证编码有效性: byte6 高4位应为低4位的反码 */
    uint8_t byte6_low = byte6 & 0x0F;
    uint8_t byte6_high = (byte6 >> 4) & 0x0F;
    if ((~byte6_low & 0x0F) != byte6_high) {
        return GEN2_ACCESS_INVALID;
    }

    /* 验证编码有效性: byte7 高4位应为低4位的反码 */
    uint8_t byte7_low = byte7 & 0x0F;
    uint8_t byte7_high = (byte7 >> 4) & 0x0F;
    if ((~byte7_low & 0x0F) != byte7_high) {
        return GEN2_ACCESS_INVALID;
    }

    /* 提取 C1, C2, C3 位 (用于每个块) */
    /* 从 byte6 和 byte7 解码访问控制位 */
    /* Sector Trailer 的 C1/C2/C3 控制密钥访问 */

    /* 解码 Sector Trailer (block 3) 的访问位 */
    /* C1 = bit 0 of byte7_high (byte7 bit 4) */
    /* C2 = bit 2 of byte6 (byte6 bit 2) */
    /* C3 = bit 0 of byte7 (byte7 bit 0) */

    int c1_trailer = (byte7 >> 4) & 0x01;  /* C1 for trailer */
    int c2_trailer = (byte6 >> 2) & 0x01;  /* C2 for trailer */
    int c3_trailer = byte7 & 0x01;          /* C3 for trailer */

    int c1c2c3 = (c1_trailer << 2) | (c2_trailer << 1) | c3_trailer;

    /*
     * Sector Trailer 访问位配置 (C1 C2 C3):
     * 0 0 0: 默认 - KeyA可读不可写, KeyB可读写 (安全)
     * 0 1 0: KeyA不可读写, KeyB可读写 (安全)
     * 1 0 0: KeyA不可读, KeyB可写 (谨慎)
     * 1 1 0: KeyA不可读写, KeyB可读写 (谨慎)
     * 0 0 1: KeyA不可读写, Access Bits可写 (危险 - 可能锁定)
     * 0 1 1: KeyA不可读写, Access Bits只读 (危险 - 可能锁定)
     * 1 0 1: 完全只读 (危险)
     * 1 1 1: 完全只读 (危险)
     *
     * C1=1, C3=1 的组合通常导致永久锁定
     */

    switch (c1c2c3) {
        case 0b000:  /* 默认配置 */
        case 0b010:  /* KeyA不可读, KeyB可读写 */
            return GEN2_ACCESS_SAFE;

        case 0b100:  /* KeyA不可读, KeyB可写 */
        case 0b110:  /* KeyA不可读写, KeyB可读写 */
            return GEN2_ACCESS_CAUTION;

        case 0b001:  /* 可能锁定 */
        case 0b011:  /* 可能锁定 */
        case 0b101:  /* 完全只读 */
        case 0b111:  /* 完全只读 */
            return GEN2_ACCESS_DANGEROUS;

        default:
            return GEN2_ACCESS_CAUTION;
    }
}

void gen2_print_hex(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x ", data[i]);
    }
    printf("\n");
}

gen2_result_t gen2_authenticate(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t uid[GEN2_UID_SIZE],
    const uint8_t *key,
    int try_key_b,
    int *used_key_b)
{
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];
    int res;
    const uint8_t *use_key = key ? key : GEN2_DEFAULT_KEY;

    /* 设置 EASY_FRAMING (ACR122U 需要) */
    nfc_device_set_property_bool(pnd, NP_EASY_FRAMING, true);

    /* 构造认证命令: 0x60/0x61 + block + key[6] + uid[4] */
    auth_cmd[1] = block;
    memcpy(auth_cmd + 2, use_key, GEN2_KEY_SIZE);
    memcpy(auth_cmd + 8, uid, GEN2_UID_SIZE);

    /* 根据 try_key_b 参数决定尝试顺序 */
    if (try_key_b == 0) {
        /* 只尝试 Key A */
        auth_cmd[0] = 0x60;
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res >= 0) {
            if (used_key_b) *used_key_b = 0;
            return GEN2_OK;
        }
    } else if (try_key_b == 1) {
        /* 只尝试 Key B */
        auth_cmd[0] = 0x61;
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res >= 0) {
            if (used_key_b) *used_key_b = 1;
            return GEN2_OK;
        }
    } else {
        /* 先尝试 Key A，失败后尝试 Key B */
        auth_cmd[0] = 0x60;
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res >= 0) {
            if (used_key_b) *used_key_b = 0;
            return GEN2_OK;
        }

        /* Key A 失败，尝试 Key B */
        auth_cmd[0] = 0x61;
        res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
        if (res >= 0) {
            if (used_key_b) *used_key_b = 1;
            return GEN2_OK;
        }
    }

    return GEN2_ERR_AUTH;
}

gen2_result_t gen2_write_block(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t data[GEN2_BLOCK_SIZE])
{
    uint8_t abtRx[265];
    uint8_t write_cmd[GEN2_BLOCK_SIZE + 2];
    int res;

    /* 构造写入命令: 0xA0 + block + data[16] */
    write_cmd[0] = 0xA0;
    write_cmd[1] = block;
    memcpy(write_cmd + 2, data, GEN2_BLOCK_SIZE);

    res = nfc_initiator_transceive_bytes(pnd, write_cmd, sizeof(write_cmd),
                                          abtRx, sizeof(abtRx), 0);

    return (res >= 0) ? GEN2_OK : GEN2_ERR_WRITE;
}

gen2_result_t gen2_read_block(
    nfc_device *pnd,
    uint8_t block,
    uint8_t data[GEN2_BLOCK_SIZE])
{
    uint8_t abtRx[265];
    uint8_t read_cmd[2] = { 0x30, block };
    int res;

    res = nfc_initiator_transceive_bytes(pnd, read_cmd, 2,
                                          abtRx, sizeof(abtRx), 0);

    /* PCSC 读卡器可能返回 16 或 18 字节 (16 + 2 SW) */
    if (res == GEN2_BLOCK_SIZE || res == (GEN2_BLOCK_SIZE + 2)) {
        memcpy(data, abtRx, GEN2_BLOCK_SIZE);
        return GEN2_OK;
    }

    return GEN2_ERR_READ;
}

gen2_result_t gen2_auth_and_write(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t key[GEN2_KEY_SIZE],
    const uint8_t uid[GEN2_UID_SIZE],
    const uint8_t data[GEN2_BLOCK_SIZE])
{
    gen2_result_t res;

    /* 先认证（尝试 Key A，失败后回退 Key B） */
    res = gen2_authenticate(pnd, block, uid, key, -1, NULL);
    if (res != GEN2_OK) {
        return res;
    }

    /* 写入数据 */
    return gen2_write_block(pnd, block, data);
}

gen2_result_t gen2_auth_and_read(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t key[GEN2_KEY_SIZE],
    const uint8_t uid[GEN2_UID_SIZE],
    uint8_t data[GEN2_BLOCK_SIZE])
{
    gen2_result_t res;

    /* 先认证（尝试 Key A，失败后回退 Key B） */
    res = gen2_authenticate(pnd, block, uid, key, -1, NULL);
    if (res != GEN2_OK) {
        return res;
    }

    /* 读取数据 */
    return gen2_read_block(pnd, block, data);
}

/* ==================== 卡类型检测函数（仅定义，不调用）==================== */

/**
 * 方法1: 写入 Block 0 测试法
 * 参见 gen2-write.h 中的详细注释
 */
int gen2_detect_by_write_test(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                               const uint8_t key[GEN2_KEY_SIZE])
{
    uint8_t original[GEN2_BLOCK_SIZE];
    uint8_t test_data[GEN2_BLOCK_SIZE] = {0};
    gen2_result_t res;

    /* 备份原始 block 0 */
    res = gen2_auth_and_read(pnd, 0, key, uid, original);
    if (res != GEN2_OK) {
        return 0;
    }

    /* 尝试写入 block 0 */
    res = gen2_auth_and_write(pnd, 0, key, uid, test_data);
    if (res == GEN2_OK) {
        /* 写入成功，恢复原始数据 */
        gen2_auth_and_write(pnd, 0, key, uid, original);
        return 1;  /* 是 Gen2 魔术卡 */
    }

    return 0;  /* 不是或密钥错误 */
}

/**
 * 方法2: BCC 校验异常检测法
 * 参见 gen2-write.h 中的详细注释
 */
int gen2_detect_by_bcc_anomaly(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                const uint8_t key[GEN2_KEY_SIZE])
{
    uint8_t block0[GEN2_BLOCK_SIZE];
    uint8_t calculated_bcc;
    gen2_result_t res;

    /* 读取 block 0 */
    res = gen2_auth_and_read(pnd, 0, key, uid, block0);
    if (res != GEN2_OK) {
        return -1;
    }

    /* 计算 BCC (从 block0 中的 UID 计算) */
    calculated_bcc = block0[0] ^ block0[1] ^ block0[2] ^ block0[3];

    /* 比较 BCC */
    if (block0[4] != calculated_bcc) {
        return 1;  /* BCC 不匹配，可能是 Gen2 魔术卡 */
    }

    return 0;  /* BCC 正确，可能是普通卡 */
}

/**
 * 方法3: 双重 UID 检测法
 * 参见 gen2-write.h 中的详细注释
 */
int gen2_detect_by_dual_uid(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                            const uint8_t key[GEN2_KEY_SIZE])
{
    uint8_t test_uid[GEN2_UID_SIZE] = {0x12, 0x34, 0x56, 0x78};
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];

    /* 使用不同 UID 进行认证测试 */
    nfc_device_set_property_bool(pnd, NP_EASY_FRAMING, true);

    auth_cmd[0] = 0x60;  /* Key A */
    auth_cmd[1] = 0;     /* block 0 */
    memcpy(auth_cmd + 2, key, GEN2_KEY_SIZE);
    memcpy(auth_cmd + 8, test_uid, GEN2_UID_SIZE);

    int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), 0);
    if (res >= 0) {
        return 1;  /* 成功，可能是 Gen2 魔术卡（支持双重 UID） */
    }

    return 0;  /* 失败，普通卡 */
}

/**
 * 方法4: ATQA/SAK 标识符分析
 * 参见 gen2-write.h 中的详细注释
 */
int gen2_detect_by_atqa_sak(const uint8_t atqa[2], uint8_t sak)
{
    /* 常见 MIFARE Classic 类型标识 */
    /* 1K: ATQA=0400 (little-endian), SAK=08 */
    /* 4K: ATQA=0400, SAK=18 */
    /* Mini: ATQA=0400, SAK=09 */

    /* 检查是否为标准 MIFARE Classic ATQA */
    if (atqa[1] != 0x04) {
        /* 非标准 ATQA，可能是 Gen2 魔术卡或其他特殊卡 */
        return 1;
    }

    /* 检查 SAK 是否为已知值 */
    switch (sak) {
        case 0x08:  /* MIFARE Classic 1K */
        case 0x18:  /* MIFARE Classic 4K */
        case 0x09:  /* MIFARE Classic Mini */
            return 0;  /* 标准卡 */
        default:
            /* 未知 SAK，可能是 Gen2 魔术卡 */
            if ((sak & 0x20) != 0) {
                return 1;  /* 保留位被使用，可能是魔术卡 */
            }
            return -1;  /* 无法判断 */
    }
}

/**
 * 方法5: 读写一致性测试
 * 参见 gen2-write.h 中的详细注释
 */
int gen2_detect_by_rw_consistency(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                   const uint8_t key[GEN2_KEY_SIZE])
{
    uint8_t original[GEN2_BLOCK_SIZE];
    uint8_t test_data[GEN2_BLOCK_SIZE] = {0};
    uint8_t read_back[GEN2_BLOCK_SIZE];
    gen2_result_t res;

    /* 备份原始 block 1 */
    res = gen2_auth_and_read(pnd, 1, key, uid, original);
    if (res != GEN2_OK) {
        return -1;
    }

    /* 写入全 0 */
    res = gen2_auth_and_write(pnd, 1, key, uid, test_data);
    if (res != GEN2_OK) {
        return 0;
    }

    /* 立即读取 */
    res = gen2_auth_and_read(pnd, 1, key, uid, read_back);
    if (res != GEN2_OK) {
        /* 恢复原始数据 */
        gen2_auth_and_write(pnd, 1, key, uid, original);
        return -1;
    }

    /* 恢复原始数据 */
    gen2_auth_and_write(pnd, 1, key, uid, original);

    /* 检查读出数据是否一致 */
    if (memcmp(read_back, test_data, GEN2_BLOCK_SIZE) == 0) {
        return 1;  /* 一致，可能是 Gen2 魔术卡 */
    }

    return 0;  /* 不一致，普通卡 */
}

/**
 * 方法6: 卡片响应时间分析
 * 参见 gen2-write.h 中的详细注释
 */
int64_t gen2_detect_by_response_time(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                      const uint8_t key[GEN2_KEY_SIZE], int timeout_us)
{
    uint8_t abtRx[265];
    uint8_t auth_cmd[12];
    int64_t start, end;

    nfc_device_set_property_bool(pnd, NP_EASY_FRAMING, true);

    auth_cmd[0] = 0x60;
    auth_cmd[1] = 0;
    memcpy(auth_cmd + 2, key, GEN2_KEY_SIZE);
    memcpy(auth_cmd + 8, uid, GEN2_UID_SIZE);

    start = 0;  /* TODO: 使用 clock_gettime 或 gettimeofday */
    int res = nfc_initiator_transceive_bytes(pnd, auth_cmd, 12, abtRx, sizeof(abtRx), timeout_us);
    end = 0;    /* TODO: 使用 clock_gettime 或 gettimeofday */

    if (res < 0) {
        return -1;
    }

    return (end - start);  /* 返回响应时间（微秒）*/
}
