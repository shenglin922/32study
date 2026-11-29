#ifndef __FLASH_CFG_H
#define __FLASH_CFG_H

#include "stdint.h"

// 上电加载配置：校验通过则恢复上次保存的阈值，空芯片则写入默认值 3000 (30.00°C)
void FlashCfg_Init(int16_t *alarm_th_x100);

// 保存新阈值：交替写入 A/B 备用扇区并递增序列号
void FlashCfg_Save(int16_t alarm_th_x100);

#endif
