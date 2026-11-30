#ifndef __FLASH_LOG_H
#define __FLASH_LOG_H
#include <stdint.h>

typedef struct {
    uint32_t magic;       /* 魔数 0x4C4F4754 ("LOGT")，区分已写入记录与空白 0xFF */
    uint32_t seq;         /* 单调递增日志序号（1, 2, 3...） */
    uint32_t uptime_sec;  /* 相对开机运行秒数 */
    int16_t  temp_x100;   /* 温度值（放大 100 倍） */
    uint8_t  status;      /* 报警状态（0 正常，1 越限报警） */
    uint8_t  crc8;        /* 前 15 字节的 CRC8 校验码，防掉电半写入残缺数据 */
} TempLogRecord_t;

/* 开机扫描 Flash 恢复历史日志写指针与总数（在 osKernelStart 前调用） */
void FlashLog_Init(void);

/* 追加写入一条温度记录（内部自动处理扇区边界擦除与环形回绕） */
void FlashLog_Append(int16_t temp_x100, uint8_t status);

/* 读取最新第 back_idx 条有效记录（back_idx=0 表示最新一条），成功返回 1，无记录返回 0 */
uint8_t FlashLog_ReadLatest(uint16_t back_idx, TempLogRecord_t *out_rec);

/* 获取当前有效历史记录总条数 */
uint32_t FlashLog_GetCount(void);

#endif

