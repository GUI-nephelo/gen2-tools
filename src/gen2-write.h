/*
 * gen2-write.h - Gen2 MIFARE 写操作共享库头文件
 *
 * 提供统一的认证、读取、写入功能，支持：
 * - Key A/B 认证和自动回退
 * - ACR122U 兼容性
 */

#ifndef GEN2_WRITE_H
#define GEN2_WRITE_H

#include <stdint.h>
#include <nfc/nfc.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========== 常量定义 ========== */
#define GEN2_BLOCK_SIZE       16
#define GEN2_SECTOR_COUNT     16
#define GEN2_BLOCK_COUNT      64
#define GEN2_KEY_SIZE         6
#define GEN2_UID_SIZE         4

/* ========== 默认密钥 ========== */
extern const uint8_t GEN2_DEFAULT_KEY[GEN2_KEY_SIZE];

/* ========== 结果码 ========== */
typedef enum {
    GEN2_OK = 0,
    GEN2_ERR_AUTH = -1,          /* 认证失败 */
    GEN2_ERR_WRITE = -2,         /* 写入失败 */
    GEN2_ERR_READ = -3,          /* 读取失败 */
    GEN2_ERR_TRANSMIT = -4,      /* 传输失败 */
} gen2_result_t;

/* ========== 访问位验证等级 ========== */
typedef enum {
    GEN2_ACCESS_SAFE = 0,       /* 工厂默认或已知安全配置 */
    GEN2_ACCESS_CAUTION = 1,    /* 不寻常但可恢复 */
    GEN2_ACCESS_DANGEROUS = 2,  /* 可能导致锁定 */
    GEN2_ACCESS_INVALID = 3,    /* 无效位编码 */
} gen2_access_level_t;

/**
 * 验证访问位配置
 *
 * 检查访问位是否为有效的编码，并评估其危险程度
 *
 * @param access_bits  访问位 (4 字节: byte6-9 of sector trailer)
 * @return 验证等级 (GEN2_ACCESS_SAFE/CAUTION/DANGEROUS/INVALID)
 */
gen2_access_level_t gen2_validate_access_bits(const uint8_t access_bits[4]);

/**
 * 检查是否为默认访问位
 *
 * @param access_bits  访问位 (4 字节)
 * @return 1=默认配置, 0=非默认
 */
int gen2_is_default_access_bits(const uint8_t access_bits[4]);

/**
 * 获取访问位验证等级的描述字符串
 *
 * @param level  验证等级
 * @return 描述字符串
 */
const char *gen2_access_level_str(gen2_access_level_t level);

/* ========== 核心函数 ========== */

/**
 * 认证指定块
 *
 * @param pnd       NFC 设备句柄
 * @param block     块号 (0-63)
 * @param uid       卡片 UID (4 字节)
 * @param key       密钥 (6 字节)，NULL 则使用默认密钥
 * @param try_key_b 0=只尝试 Key A, 1=只尝试 Key B, -1=先 A 后 B
 * @param used_key_b 输出参数，返回是否使用了 Key B (可为 NULL)
 * @return GEN2_OK 成功，其他值失败
 */
gen2_result_t gen2_authenticate(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t uid[GEN2_UID_SIZE],
    const uint8_t *key,
    int try_key_b,
    int *used_key_b
);

/**
 * 写入单个块（需先认证）
 *
 * @param pnd       NFC 设备句柄
 * @param block     块号 (0-63)
 * @param data      要写入的数据 (16 字节)
 * @return GEN2_OK 成功，其他值失败
 */
gen2_result_t gen2_write_block(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t data[GEN2_BLOCK_SIZE]
);

/**
 * 读取单个块（需先认证）
 *
 * @param pnd       NFC 设备句柄
 * @param block     块号 (0-63)
 * @param data      输出缓冲区 (至少 16 字节)
 * @return GEN2_OK 成功，其他值失败
 */
gen2_result_t gen2_read_block(
    nfc_device *pnd,
    uint8_t block,
    uint8_t data[GEN2_BLOCK_SIZE]
);

/**
 * 认证并写入块（一步完成）
 *
 * 这是 gen2-data.c 原有 authenticate_and_write() 的替代函数
 *
 * @param pnd       NFC 设备句柄
 * @param block     块号 (0-63)
 * @param key       密钥 (6 字节)
 * @param uid       卡片 UID (4 字节)
 * @param data      要写入的数据 (16 字节)
 * @return GEN2_OK 成功，其他值失败
 */
gen2_result_t gen2_auth_and_write(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t key[GEN2_KEY_SIZE],
    const uint8_t uid[GEN2_UID_SIZE],
    const uint8_t data[GEN2_BLOCK_SIZE]
);

/**
 * 认证并读取块（一步完成）
 *
 * 这是 gen2-data.c 原有 read_block_with_auth() 的替代函数
 *
 * @param pnd       NFC 设备句柄
 * @param block     块号 (0-63)
 * @param key       密钥 (6 字节)
 * @param uid       卡片 UID (4 字节)
 * @param data      输出缓冲区 (至少 16 字节)
 * @return GEN2_OK 成功，其他值失败
 */
gen2_result_t gen2_auth_and_read(
    nfc_device *pnd,
    uint8_t block,
    const uint8_t key[GEN2_KEY_SIZE],
    const uint8_t uid[GEN2_UID_SIZE],
    uint8_t data[GEN2_BLOCK_SIZE]
);

/* ========== 辅助函数 ========== */

/**
 * 打印十六进制数据
 */
void gen2_print_hex(const uint8_t *data, size_t len);

/**
 * 获取块所在扇区
 */
static inline int gen2_get_sector(int block) {
    return block / 4;
}

/**
 * 判断是否为 Sector Trailer
 */
static inline int gen2_is_trailer(int block) {
    return (block % 4) == 3;
}

/**
 * 判断是否为扇区第一个块
 */
static inline int gen2_is_first_block(int block) {
    return (block % 4) == 0;
}

/**
 * 计算 Block 0 的 BCC (UID 校验字节)
 */
static inline uint8_t gen2_calc_bcc(const uint8_t uid[4]) {
    return uid[0] ^ uid[1] ^ uid[2] ^ uid[3];
}

/**
 * 获取错误描述字符串
 */
const char *gen2_strerror(gen2_result_t result);

/* ========== 卡类型检测函数（仅定义，不调用）========== */

/**
 * 方法1: 写入 Block 0 测试法
 *
 * 原理: Gen2 魔术卡可以通过标准认证写入 block 0，而普通 MIFARE Classic
 *       的 block 0 是厂商块，只读且无法通过标准认证写入。
 *
 * 检测步骤:
 *   1. 读取原始 block 0 数据并备份
 *   2. 认证 block 0
 *   3. 写入测试数据到 block 0
 *   4. 如果写入成功 → Gen2 魔术卡
 *   5. 恢复原始 block 0 数据
 *
 * @param pnd       NFC 设备句柄
 * @param uid       卡片 UID (4 字节)
 * @param key       认证密钥 (6 字节)
 * @return 1=是 Gen2 魔术卡, 0=不是或检测失败
 */
int gen2_detect_by_write_test(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                               const uint8_t key[GEN2_KEY_SIZE]);

/**
 * 方法2: BCC 校验异常检测法
 *
 * 原理: Gen2 魔术卡在修改 UID 时可能不重新计算 BCC，或者 BCC 被故意设置
 *       为错误值。正常 MIFARE Classic 的 BCC = UID[0]^UID[1]^UID[2]^UID[3]
 *
 * 检测步骤:
 *   1. 读取 block 0
 *   2. 计算实际 BCC = UID[0]^UID[1]^UID[2]^UID[3]
 *   3. 比较实际 BCC 与 block 0[4]
 *   4. 如果不匹配 → 可能是 Gen2 魔术卡（修改过 UID 但未更新 BCC）
 *
 * 注意: 某些 Gen2 卡的 BCC 可能是正确的，此方法不 100% 准确
 *
 * @param pnd       NFC 设备句柄
 * @param uid       卡片 UID (4 字节)
 * @param key       认证密钥 (6 字节)
 * @return 1=可能是 Gen2 魔术卡, 0=可能是普通卡, -1=检测失败
 */
int gen2_detect_by_bcc_anomaly(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                const uint8_t key[GEN2_KEY_SIZE]);

/**
 * 方法3: 双重 UID 检测法
 *
 * 原理: 某些 Gen2 魔术卡支持双重 UID 功能，可以同时响应两个 UID。
 *       通过发送不同 UID 的认证请求来检测卡片行为差异。
 *
 * 检测步骤:
 *   1. 使用当前 UID 认证 block 0
 *   2. 使用不同的测试 UID 认证 block 0
 *   3. 如果两次认证都成功 → 可能是 Gen2 魔术卡（支持双重 UID）
 *
 * @param pnd       NFC 设备句柄
 * @param uid       卡片当前 UID (4 字节)
 * @param key       认证密钥 (6 字节)
 * @return 1=支持双重 UID, 0=不支持, -1=检测失败
 */
int gen2_detect_by_dual_uid(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                            const uint8_t key[GEN2_KEY_SIZE]);

/**
 * 方法4: ATQA/SAK 标识符分析
 *
 * 原理: 虽然 Gen2 魔术卡通常模拟标准 MIFARE Classic，但某些卡可能在
 *       ATQA 或 SAK 中有特殊的标识位。
 *
 * 常见 MIFARE Classic ATQA/SAK:
 *   - 1K: ATQA=0400, SAK=08
 *   - 4K: ATQA=0400, SAK=18
 *   - Mini: ATQA=0400, SAK=09
 *
 * Gen2 魔术卡通常伪装成标准 ATQA/SAK，但可以通过以下特征检测:
 *   - ATQA 字节顺序异常
 *   - SAK 保留位被使用
 *   - 多个卡片同时响应（魔术卡特性）
 *
 * @param atqa      ATQA 值 (2 字节)
 * @param sak       SAK 值 (1 字节)
 * @return 1=可能是 Gen2 魔术卡, 0=标准卡, -1=无法判断
 */
int gen2_detect_by_atqa_sak(const uint8_t atqa[2], uint8_t sak);

/**
 * 方法5: 读写一致性测试
 *
 * 原理: Gen2 魔术卡写入后，读出的数据应与写入完全一致。
 *       而某些普通卡或早期克隆卡可能有写入延迟或数据线异常。
 *
 * 检测步骤:
 *   1. 读取 block 1 并备份
 *   2. 写入全 0x00 到 block 1
 *   3. 立即读取 block 1
 *   4. 如果读出全 0x00 → 可能是 Gen2 魔术卡
 *   5. 恢复原始数据
 *
 * @param pnd       NFC 设备句柄
 * @param uid       卡片 UID (4 字节)
 * @param key       认证密钥 (6 字节)
 * @return 1=是 Gen2 魔术卡, 0=不是, -1=检测失败
 */
int gen2_detect_by_rw_consistency(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                   const uint8_t key[GEN2_KEY_SIZE]);

/**
 * 方法6: 卡片响应时间分析
 *
 * 原理: Gen2 魔术卡使用专用芯片，响应时间可能与原始 MIFARE IC 不同。
 *       通过测量认证和读写操作的响应时间可以初步判断卡片类型。
 *
 * 注意: 此方法受系统负载和 NFC 读卡器性能影响，不够可靠
 *
 * @param pnd       NFC 设备句柄
 * @param uid       卡片 UID (4 字节)
 * @param key       认证密钥 (6 字节)
 * @param timeout_us  超时时间（微秒）
 * @return 响应时间（微秒），-1 表示超时或失败
 */
int64_t gen2_detect_by_response_time(nfc_device *pnd, const uint8_t uid[GEN2_UID_SIZE],
                                      const uint8_t key[GEN2_KEY_SIZE], int timeout_us);

#ifdef __cplusplus
}
#endif

#endif /* GEN2_WRITE_H */
