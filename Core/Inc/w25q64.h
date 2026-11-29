#ifndef __W25Q64_H
#define __W25Q64_H

#include "stm32f1xx_hal.h"
#include "stdint.h"

// 总容量 8MB = 128 块 = 2048 扇区 = 32768 页
#define W25Q64_PAGE_SIZE 256
#define W25Q64_SECTOR_SIZE 4096
#define W25Q64_BLOCK_SIZE (8U * 1024U * 1024U)

// W25Q64 标准 JEDEC ID: 厂商(0xEF) + 存储类型(0x40) + 容量(0x17)
#define W25Q64_JEDEC_ID         0xEF4017UL

void W25Q64_Init(void);
uint32_t W25Q64_ReadID(void);
void W25Q64_Read(uint32_t addr, uint8_t *buf, uint16_t len);
void W25Q64_EraseSector(uint32_t sector_addr);
void W25Q64_WritePage(uint32_t addr, const uint8_t *buf, uint16_t len);
void W25Q64_WriteNoCheck(uint32_t addr, const uint8_t *buf, uint16_t len);

#endif