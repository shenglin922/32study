#include "flash_log.h"
#include "w25q64.h"
#include "stm32f1xx_hal.h"
#include <stddef.h>

#define LOG_BASE_ADDR       0x002000UL                  /* 从第 2 扇区开始 */
#define LOG_SECTOR_COUNT    16U                         /* 占用 16 个扇区 = 64KB */
#define LOG_RECORD_SIZE     16U                         /* 每条记录严格 16 字节 */
#define LOG_RECS_PER_SEC    (W25Q64_SECTOR_SIZE / LOG_RECORD_SIZE)  /* 256 条/扇区 */
#define LOG_TOTAL_SLOTS     (LOG_SECTOR_COUNT * LOG_RECS_PER_SEC)   /* 4096 条总容量 */
#define LOG_MAGIC           0x4C4F4754UL                /* "LOGT" */

static uint32_t s_max_seq   = 0;   /* 当前已写入的最大序号 */
static uint32_t s_write_idx = 0;   /* 下一次写入的全局槽位索引 [0, 4095] */
static uint32_t s_valid_cnt = 0;   /* 当前保存的有效记录总数 */

/* 计算 CRC8（多项式 0x31），校验单条日志完整性 */
static uint8_t Log_CalcCRC8(const uint8_t *data, uint16_t len)
{
    uint8_t crc = 0x00U;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x80U) {
                crc = (uint8_t)((crc << 1) ^ 0x31U);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

static uint8_t Log_IsValid(const TempLogRecord_t *rec)
{
    if (rec->magic != LOG_MAGIC) {
        return 0;
    }
    uint8_t calc = Log_CalcCRC8((const uint8_t *)rec, offsetof(TempLogRecord_t, crc8));
    return (calc == rec->crc8) ? 1 : 0;
}

/* 判断读取的 16 字节是否全为未写入的 0xFF */
static uint8_t Log_IsErased(const uint8_t *buf)
{
    for (uint8_t i = 0; i < LOG_RECORD_SIZE; i++) {
        if (buf[i] != 0xFFU) {
            return 0;
        }
    }
    return 1;
}

void FlashLog_Init(void)
{
    TempLogRecord_t rec;
    uint32_t best_seq = 0;
    int32_t  best_sec = -1;

    /* 第一步：快速扫描 16 个扇区的首条记录，锁定最新写入所在的活跃扇区 */
    for (uint32_t sec = 0; sec < LOG_SECTOR_COUNT; sec++) {
        uint32_t addr = LOG_BASE_ADDR + sec * W25Q64_SECTOR_SIZE;
        W25Q64_Read(addr, (uint8_t *)&rec, sizeof(TempLogRecord_t));
        if (Log_IsValid(&rec) && rec.seq > best_seq) {
            best_seq = rec.seq;
            best_sec = (int32_t)sec;
        }
    }

    if (best_sec < 0) {
        /* 全新空白日志区 */
        s_max_seq   = 0;
        s_write_idx = 0;
        s_valid_cnt = 0;
        return;
    }

    /* 第二步：在锁定扇区内顺序扫描 256 个槽位，定位精确的写指针 */
    uint32_t sec_base_slot = (uint32_t)best_sec * LOG_RECS_PER_SEC;
    uint32_t last_valid_slot = sec_base_slot;
    uint8_t  found_empty = 0;

    for (uint32_t i = 0; i < LOG_RECS_PER_SEC; i++) {
        uint32_t slot = sec_base_slot + i;
        uint32_t addr = LOG_BASE_ADDR + slot * LOG_RECORD_SIZE;
        W25Q64_Read(addr, (uint8_t *)&rec, sizeof(TempLogRecord_t));

        if (Log_IsValid(&rec)) {
            if (rec.seq >= best_seq) {
                best_seq = rec.seq;
                last_valid_slot = slot;
            }
        } else if (Log_IsErased((const uint8_t *)&rec)) {
            s_write_idx = slot;
            found_empty = 1;
            break;
        }
    }

    if (!found_empty) {
        /* 当前扇区已写满 256 条（或末尾存在断电残缺脏槽位），跳到下一个槽位 */
        s_write_idx = (last_valid_slot + 1U) % LOG_TOTAL_SLOTS;
    }

    s_max_seq = best_seq;
    s_valid_cnt = (s_max_seq > LOG_TOTAL_SLOTS) ? LOG_TOTAL_SLOTS : s_max_seq;
}

void FlashLog_Append(int16_t temp_x100, uint8_t status)
{
    TempLogRecord_t rec;
    uint32_t addr = LOG_BASE_ADDR + s_write_idx * LOG_RECORD_SIZE;

    /* 写指针刚好落在 4KB 扇区起始位置时，先整扇区擦除（覆盖最旧的 256 条记录） */
    if ((s_write_idx % LOG_RECS_PER_SEC) == 0U) {
        W25Q64_EraseSector(addr);
    }

    s_max_seq++;
    rec.magic      = LOG_MAGIC;
    rec.seq        = s_max_seq;
    rec.uptime_sec = HAL_GetTick() / 1000UL;
    rec.temp_x100  = temp_x100;
    rec.status     = status;
    rec.crc8       = Log_CalcCRC8((const uint8_t *)&rec, offsetof(TempLogRecord_t, crc8));

    W25Q64_WriteNoCheck(addr, (const uint8_t *)&rec, sizeof(TempLogRecord_t));

    s_write_idx = (s_write_idx + 1U) % LOG_TOTAL_SLOTS;
    if (s_valid_cnt < LOG_TOTAL_SLOTS) {
        s_valid_cnt++;
    }
}

uint8_t FlashLog_ReadLatest(uint16_t back_idx, TempLogRecord_t *out_rec)
{
    if (out_rec == NULL || back_idx >= s_valid_cnt) {
        return 0;
    }

    /* 从当前写指针往回倒推 (back_idx + 1) 个槽位 */
    uint32_t offset = (uint32_t)back_idx + 1U;
    uint32_t target_slot = (s_write_idx + LOG_TOTAL_SLOTS - offset) % LOG_TOTAL_SLOTS;
    uint32_t addr = LOG_BASE_ADDR + target_slot * LOG_RECORD_SIZE;

    W25Q64_Read(addr, (uint8_t *)out_rec, sizeof(TempLogRecord_t));
    return Log_IsValid(out_rec);
}

uint32_t FlashLog_GetCount(void)
{
    return s_valid_cnt;
}