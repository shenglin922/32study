#include "flash_cfg.h"
#include "w25q64.h"
#include <stddef.h>

#define CFG_SECTOR_A_ADDR   0x000000UL
#define CFG_SECTOR_B_ADDR   0x001000UL
#define CFG_MAGIC           0x5A5AA5A5UL
#define CFG_DEFAULT_TH      3000        /* 默认报警阈值 30.00°C */

typedef struct {
    uint32_t magic;          /* 魔数：区分有效配置与未初始化的 0xFF 空白扇区 */
    uint32_t seq;            /* 单调递增序列号：A/B 区同时有效时选 seq 更大的 */
    int16_t  alarm_th_x100;  /* 报警阈值（放大 100 倍） */
    uint16_t reserved;       /* 对齐填充（方便后续扩展从机地址等参数） */
    uint16_t crc16;          /* 校验和：覆盖前面所有字段 */
} SysConfig_t;

static uint8_t  s_active_slot = 0;  /* 0 表示当前最新数据在 A 区，1 表示在 B 区 */
static uint32_t s_current_seq = 0;

// CRC16 计算，用于校验结构体完整性
static uint16_t Cfg_CalcCRC16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x0001U) {
                crc = (crc >> 1) ^ 0xA001U;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

// 校验读出的配置结构体是否合法（魔数匹配 + CRC16 通过）
static uint8_t Cfg_IsValid(const SysConfig_t *cfg)
{
    if (cfg->magic != CFG_MAGIC) {
        return 0;
    }
    uint16_t calc = Cfg_CalcCRC16((const uint8_t *)cfg, offsetof(SysConfig_t, crc16));
    return (calc == cfg->crc16) ? 1 : 0;
}

static void Cfg_WriteSlot(uint8_t slot, uint32_t seq, int16_t alarm_th_x100)
{
    SysConfig_t cfg;
    uint32_t addr = (slot == 0) ? CFG_SECTOR_A_ADDR : CFG_SECTOR_B_ADDR;

    cfg.magic = CFG_MAGIC;
    cfg.seq = seq;
    cfg.alarm_th_x100 = alarm_th_x100;
    cfg.reserved = 0;
    cfg.crc16 = Cfg_CalcCRC16((const uint8_t *)&cfg, offsetof(SysConfig_t, crc16));

    W25Q64_EraseSector(addr);
    W25Q64_WriteNoCheck(addr, (const uint8_t *)&cfg, sizeof(SysConfig_t));
}

// 上电加载配置：校验通过则恢复上次保存的阈值，空芯片则写入默认值 3000 (30.00°C)
void FlashCfg_Init(int16_t *alarm_th_x100)
{
    SysConfig_t cfg_a, cfg_b;
    W25Q64_Read(CFG_SECTOR_A_ADDR, (uint8_t *)&cfg_a, sizeof(SysConfig_t));
    W25Q64_Read(CFG_SECTOR_B_ADDR, (uint8_t *)&cfg_b, sizeof(SysConfig_t));

    uint8_t valid_a = Cfg_IsValid(&cfg_a);
    uint8_t valid_b = Cfg_IsValid(&cfg_b);

    if (valid_a && valid_b) {
        /* 两个扇区都合法：选用序列号更大的最新一份 */
        if (cfg_a.seq >= cfg_b.seq) {
            s_active_slot = 0;
            s_current_seq = cfg_a.seq;
            *alarm_th_x100 = cfg_a.alarm_th_x100;
        } else {
            s_active_slot = 1;
            s_current_seq = cfg_b.seq;
            *alarm_th_x100 = cfg_b.alarm_th_x100;
        }
    } else if (valid_a) {
        /* 仅 A 区合法（可能上次写 B 区时突然断电）：无缝从 A 区恢复 */
        s_active_slot = 0;
        s_current_seq = cfg_a.seq;
        *alarm_th_x100 = cfg_a.alarm_th_x100;
    } else if (valid_b) {
        /* 仅 B 区合法：无缝从 B 区恢复 */
        s_active_slot = 1;
        s_current_seq = cfg_b.seq;
        *alarm_th_x100 = cfg_b.alarm_th_x100;
    } else {
        /* 首次上电的全新芯片：写入出厂默认值到 A 区 */
        s_active_slot = 0;
        s_current_seq = 1;
        *alarm_th_x100 = CFG_DEFAULT_TH;
        Cfg_WriteSlot(0, s_current_seq, *alarm_th_x100);
    }
}

void FlashCfg_Save(int16_t alarm_th_x100)
{
    /* 乒乓切换：永远擦写当前未使用的另一块扇区 */
    uint8_t target_slot = (s_active_slot == 0) ? 1 : 0;
    uint32_t next_seq = s_current_seq + 1;

    Cfg_WriteSlot(target_slot, next_seq, alarm_th_x100);

    s_active_slot = target_slot;
    s_current_seq = next_seq;
}