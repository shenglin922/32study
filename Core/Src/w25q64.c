#include "w25q64.h"
#include "main.h"

#define FLASH_CS_LOW()   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET)
#define FLASH_CS_HIGH()  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET)

// W25Q64 常用指令集
#define CMD_WRITE_ENABLE        0x06U
#define CMD_READ_STATUS_REG1    0x05U
#define CMD_READ_DATA           0x03U
#define CMD_PAGE_PROGRAM        0x02U
#define CMD_SECTOR_ERASE_4K     0x20U
#define CMD_JEDEC_ID            0x9FU
#define CMD_RELEASE_POWERDOWN   0xABU

extern SPI_HandleTypeDef hspi1;

// 发送 24 位存储地址
static void W25Q64_SendAddr24(uint32_t addr){
    uint8_t addr_buf[3];
    addr_buf[0]=(uint8_t)(addr>>16);
    addr_buf[1]=(uint8_t)(addr>>8);
    addr_buf[2]=(uint8_t)(addr);
    HAL_SPI_Transmit(&hspi1,addr_buf,3,100);
}

// 写使能：每次擦除或页编程前必须先发送 0x06
static void W25Q64_WriteEnable(void)
{
    uint8_t cmd = CMD_WRITE_ENABLE;
    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    FLASH_CS_HIGH();
}

// 轮询状态寄存器1的 BUSY 位（Bit0），带超时保护防死锁
static void W25Q64_WaitBusy(void)
{
    uint8_t cmd = CMD_READ_STATUS_REG1;
    uint8_t status = 0;
    uint32_t timeout = 500000UL;

    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    do {
        HAL_SPI_Receive(&hspi1, &status, 1, 100);
        if (--timeout == 0) {
            break;
        }
    } while (status & 0x01U);
    FLASH_CS_HIGH();
}

void W25Q64_Init(void)
{
    uint8_t cmd = CMD_RELEASE_POWERDOWN;
    FLASH_CS_HIGH();

    /* 发送唤醒指令，防止芯片处于深休眠状态 */
    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    FLASH_CS_HIGH();
}

uint32_t W25Q64_ReadID(void)
{
    uint8_t cmd = CMD_JEDEC_ID;
    uint8_t id_buf[3] = {0};

    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    HAL_SPI_Receive(&hspi1, id_buf, 3, 100);
    FLASH_CS_HIGH();

    return ((uint32_t)id_buf[0] << 16) | ((uint32_t)id_buf[1] << 8) | id_buf[2];
}

void W25Q64_Read(uint32_t addr, uint8_t *buf, uint16_t len)
{
    uint8_t cmd = CMD_READ_DATA;
    if (len == 0 || buf == NULL) return;

    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    W25Q64_SendAddr24(addr);
    HAL_SPI_Receive(&hspi1, buf, len, 500);
    FLASH_CS_HIGH();
}

void W25Q64_EraseSector(uint32_t sector_addr)
{
    uint8_t cmd = CMD_SECTOR_ERASE_4K;

    W25Q64_WriteEnable();
    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    W25Q64_SendAddr24(sector_addr);
    FLASH_CS_HIGH();

    W25Q64_WaitBusy(); /* 扇区擦除典型耗时 45ms，最大 400ms */
}

// 单页写入（调用者需确保写入区间不跨越 256 字节页边界，且目标区域已擦除为 0xFF）
void W25Q64_WritePage(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    uint8_t cmd = CMD_PAGE_PROGRAM;
    if (len == 0 || len > W25Q64_PAGE_SIZE || buf == NULL) return;

    W25Q64_WriteEnable();
    FLASH_CS_LOW();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    W25Q64_SendAddr24(addr);
    HAL_SPI_Transmit(&hspi1, (uint8_t *)buf, len, 500);
    FLASH_CS_HIGH();

    W25Q64_WaitBusy(); /* 页编程典型耗时 0.7ms，最大 3ms */
}

// 自动跨页连续写入（前提：目标区域已提前擦除）
void W25Q64_WriteNoCheck(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    uint16_t page_remain;
    if (len == 0 || buf == NULL) return;

    page_remain = W25Q64_PAGE_SIZE - (uint16_t)(addr % W25Q64_PAGE_SIZE);
    if (len <= page_remain) {
        page_remain = len;
    }

    while (1) {
        W25Q64_WritePage(addr, buf, page_remain);
        if (len == page_remain) {
            break;
        }
        buf += page_remain;
        addr += page_remain;
        len -= page_remain;
        page_remain = (len > W25Q64_PAGE_SIZE) ? W25Q64_PAGE_SIZE : len;
    }
} 