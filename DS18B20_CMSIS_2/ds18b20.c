#include "ds18b20.h"

volatile uint32_t msTicks; 
uint8_t onewire_enum_fork_bit; 

#define I2C_TIMEOUT 10000

void SysTick_Handler(void) {
  msTicks++;
}

void DelayMicro (uint32_t dlyTicks) {
  uint32_t curTicks;
  curTicks = msTicks;
  while ((msTicks - curTicks) < dlyTicks) { __NOP(); }
}

// ========== I2C ФУНКЦИИ ДЛЯ LM75A ==========
void I2C1_Init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    
    GPIOB->CRL &= ~(0xFUL << 24);
    GPIOB->CRL |= (0xDUL << 24);
    GPIOB->CRL &= ~(0xFUL << 28);
    GPIOB->CRL |= (0xDUL << 28);
    
    RCC->APB1RSTR |= RCC_APB1RSTR_I2C1RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_I2C1RST;
    
    I2C1->CR2 = 36;
    I2C1->CCR = 180;
    I2C1->TRISE = 37;
    
    I2C1->CR1 |= I2C_CR1_PE;
}

static uint8_t I2C1_StartWithTimeout(void) {
    uint32_t timeout = I2C_TIMEOUT;
    I2C1->CR1 |= I2C_CR1_START;
    while(!(I2C1->SR1 & I2C_SR1_SB)) {
        if(--timeout == 0) return 0;
    }
    return 1;
}

static uint8_t I2C1_SendAddressWithTimeout(uint8_t addr, uint8_t direction) {
    uint32_t timeout = I2C_TIMEOUT;
    uint8_t address = (addr << 1) | direction;
    I2C1->DR = address;
    while(!(I2C1->SR1 & I2C_SR1_ADDR)) {
        if(--timeout == 0) return 0;
    }
    (void)I2C1->SR2;
    return 1;
}

static uint8_t I2C1_SendByteWithTimeout(uint8_t data) {
    uint32_t timeout = I2C_TIMEOUT;
    I2C1->DR = data;
    while(!(I2C1->SR1 & I2C_SR1_TXE)) {
        if(--timeout == 0) return 0;
    }
    return 1;
}

static uint8_t I2C1_ReadByteWithTimeout(uint8_t *data, uint8_t ack) {
    uint32_t timeout = I2C_TIMEOUT;
    
    if(ack) {
        I2C1->CR1 |= I2C_CR1_ACK;
    } else {
        I2C1->CR1 &= ~I2C_CR1_ACK;
    }
    
    while(!(I2C1->SR1 & I2C_SR1_RXNE)) {
        if(--timeout == 0) return 0;
    }
    *data = (uint8_t)I2C1->DR;
    return 1;
}

static void I2C1_Stop(void) {
    I2C1->CR1 |= I2C_CR1_STOP;
}

void LM75A_Init(void) {
    I2C1_Init();
}

uint8_t LM75A_Detect(void) {
    uint8_t temp_msb;
    
    if(!I2C1_StartWithTimeout()) {
        I2C1_Stop();
        return 0;
    }
    
    if(!I2C1_SendAddressWithTimeout(0x48, 0)) {
        I2C1_Stop();
        return 0;
    }
    
    if(!I2C1_SendByteWithTimeout(0x00)) {
        I2C1_Stop();
        return 0;
    }
    
    if(!I2C1_StartWithTimeout()) {
        I2C1_Stop();
        return 0;
    }
    
    if(!I2C1_SendAddressWithTimeout(0x48, 1)) {
        I2C1_Stop();
        return 0;
    }
    
    if(!I2C1_ReadByteWithTimeout(&temp_msb, 0)) {
        I2C1_Stop();
        return 0;
    }
    
    I2C1_Stop();
    return (temp_msb != 0xFF);
}

float LM75A_ReadTemperature(void) {
    int16_t raw_temp;
    uint8_t temp_msb, temp_lsb;
    
    if(!I2C1_StartWithTimeout()) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_SendAddressWithTimeout(0x48, 0)) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_SendByteWithTimeout(0x00)) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_StartWithTimeout()) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_SendAddressWithTimeout(0x48, 1)) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_ReadByteWithTimeout(&temp_msb, 1)) {
        I2C1_Stop();
        return -273.15f;
    }
    
    if(!I2C1_ReadByteWithTimeout(&temp_lsb, 0)) {
        I2C1_Stop();
        return -273.15f;
    }
    
    I2C1_Stop();
    
    raw_temp = (int16_t)((temp_msb << 8) | temp_lsb);
    raw_temp >>= 5;
    
    return raw_temp * 0.125f;
}

// ================ DS18B20 Functions ================
void ds18b20_PortInit(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    GPIOB->CRH |= GPIO_CRH_MODE11;
    GPIOB->CRH |= GPIO_CRH_CNF11_0;
    GPIOB->CRH &= ~GPIO_CRH_CNF11_1;
}

void ds18b20_ResetBus(void)
{
    GPIOB->BSRR = GPIO_BSRR_BR11;
    DelayMicro(480);
    GPIOB->BSRR = GPIO_BSRR_BS11;
    DelayMicro(60);
}

uint8_t ds18b20_Reset(void)
{
    uint16_t status;
    GPIOB->BSRR = GPIO_BSRR_BR11;
    DelayMicro(480);
    GPIOB->BSRR = GPIO_BSRR_BS11;
    DelayMicro(60);
    status = GPIOB->IDR & GPIO_IDR_IDR11;
    DelayMicro(480);
    return (status ? 1 : 0);
}

uint8_t ds18b20_ReadBit(void)
{
    uint8_t bit = 0;
    GPIOB->BSRR = GPIO_BSRR_BR11;
    DelayMicro(1);
    GPIOB->BSRR = GPIO_BSRR_BS11;
    DelayMicro(14);
    bit = (GPIOB->IDR & GPIO_IDR_IDR11 ? 1 : 0);
    DelayMicro(45);
    return bit;
}

uint8_t ds18b20_ReadByte(void)
{
    uint8_t data = 0;
    for (uint8_t i = 0; i <= 7; i++)
        data |= ds18b20_ReadBit() << i;
    return data;
}

void ds18b20_WriteBit(uint8_t bit)
{
    GPIOB->BSRR = GPIO_BSRR_BR11;
    DelayMicro(bit ? 1 : 60);
    GPIOB->BSRR = GPIO_BSRR_BS11;
    DelayMicro(bit ? 60 : 1);
}

void ds18b20_WriteByte(uint8_t data)
{
    for (uint8_t i = 0; i < 8; i++)
    {
        ds18b20_WriteBit((data >> i) & 1);
        DelayMicro(5);
    }
}

void ds18b20_MatchRom(uint8_t* address)
{
    uint8_t i;
    ds18b20_WriteByte(MATCH_CODE);
    for(i=0;i<8;i++)
    {
        ds18b20_WriteByte(address[i]);
    }
}

void ds18b20_ConvertTemp(uint8_t mode, uint8_t* address)
{
    ds18b20_Reset();
    if(mode == 0) {
        ds18b20_WriteByte(SKIP_ROM);
    } else {
        ds18b20_MatchRom(address);
    }
    ds18b20_WriteByte(CONVERT_TEMP);
}

void ds18b20_ReadStratchpad(uint8_t mode, uint8_t *Data, uint8_t* address)
{
    uint8_t i;
    ds18b20_Reset();
    if(mode == 0) {
        ds18b20_WriteByte(SKIP_ROM);
    } else {
        ds18b20_MatchRom(address);
    }
    ds18b20_WriteByte(READ_SCRATCHPAD);
    for(i = 0;i < 9; i++)
    {
        Data[i] = ds18b20_ReadByte();
    }
}

uint8_t Compute_CRC8 (uint8_t* data, uint8_t length) {
    uint8_t polynomial = 0x8C, crc = 0x0, i = 0, j = 0, lsb = 0, inbyte = 0;
    while (length--) {
        inbyte = data[j];
        for (i = 0; i < 8; i++) {
            lsb = (crc ^ inbyte) & 0x01;
            crc >>= 1;
            if (lsb) 
                crc ^= polynomial;
            inbyte >>= 1;
        }
        j++;
    }
    return crc; 
}

uint8_t DS18B20_GetResolution(uint8_t* address) {
    uint8_t scratchpad[9];
    
    ds18b20_Reset();
    ds18b20_MatchRom(address);
    ds18b20_WriteByte(READ_SCRATCHPAD);
    
    for(int i = 0; i < 9; i++) {
        scratchpad[i] = ds18b20_ReadByte();
    }
    
    uint8_t config = scratchpad[4];
    
    switch(config & 0x60) {
        case 0x00: return 9;
        case 0x20: return 10;
        case 0x40: return 11;
        case 0x60: return 12;
        default: return 0;
    }
}

void DS18B20_Set12BitMode(uint8_t* address) {
    // Сбрасываем шину
    ds18b20_Reset();
    
    // Match ROM
    ds18b20_WriteByte(MATCH_CODE);
    for(int i = 0; i < 8; i++) {
        ds18b20_WriteByte(address[i]);
    }
    
    // Команда записи в scratchpad
    ds18b20_WriteByte(WRITE_SCRATCHPAD);
    
    // Записываем TH, TL и конфигурацию
    ds18b20_WriteByte(0x64);  // TH = 100°C
    ds18b20_WriteByte(0x80);  // TL = -128°C
    ds18b20_WriteByte(RESOLUTION_12BIT);  // 0x7F для 12-бит
    
    DelayMicro(10000);  // 10ms задержка
    
    // Сохраняем настройки в EEPROM датчика
    ds18b20_Reset();
    ds18b20_MatchRom(address);
    ds18b20_WriteByte(COPY_SCRATCHPAD);
    
    DelayMicro(10000);  // 10ms для сохранения
}

uint8_t Search_ROM(char command, Sensor *sensors) {
    uint8_t i = 0, sensor_num = 0;
    char DS1820_done_flag = 0;
    int DS1820_last_descrepancy = 0;
    char DS1820_search_ROM[8] = {0};
    
    int descrepancy_marker, ROM_bit_index;
    char Bit_A, Bit_B;
    char byte_counter, bit_mask;
 
    while (!DS1820_done_flag) {
        if (ds18b20_Reset()) {
            return 0;
        } else {
            ROM_bit_index=1;
            descrepancy_marker=0;
            char command_shift = command;
            for (int n=0; n<8; n++) {
                ds18b20_WriteBit(command_shift & 0x01);
                command_shift = command_shift >> 1;
            } 
            byte_counter = 0;
            bit_mask = 0x01;
            while (ROM_bit_index<=64) {
                Bit_A = ds18b20_ReadBit();
                Bit_B = ds18b20_ReadBit();
                if (Bit_A & Bit_B) {
                    descrepancy_marker = 0;
                    ROM_bit_index = 0xFF;
                } else {
                    if (Bit_A | Bit_B) {
                        if (Bit_A) {
                            DS1820_search_ROM[byte_counter] |= bit_mask;
                        } else {
                            DS1820_search_ROM[byte_counter] &= ~bit_mask;
                        }
                    } else {
                        if ( ROM_bit_index == DS1820_last_descrepancy ) {
                            DS1820_search_ROM[byte_counter] |= bit_mask;
                        } else {
                            if ( ROM_bit_index > DS1820_last_descrepancy ) {
                                DS1820_search_ROM[byte_counter] &= ~bit_mask;
                                descrepancy_marker = ROM_bit_index;
                            } else {
                                if (( DS1820_search_ROM[byte_counter] & bit_mask) == 0x00 )
                                    descrepancy_marker = ROM_bit_index;
                            }
                        }
                    }
                    ds18b20_WriteBit(DS1820_search_ROM[byte_counter] & bit_mask);
                    ROM_bit_index++;
                    if (bit_mask & 0x80) {
                        byte_counter++;
                        bit_mask = 0x01;
                    } else {
                        bit_mask = bit_mask << 1;
                    }
                }
            }
            DS1820_last_descrepancy = descrepancy_marker;
            for (i = 0; i < 8; i++) {
                sensors[sensor_num].ROM_code[i] = DS1820_search_ROM[i];
            }
            sensor_num++;
        }
        if (DS1820_last_descrepancy == 0)
            DS1820_done_flag = 1;
    }
    return sensor_num;
}