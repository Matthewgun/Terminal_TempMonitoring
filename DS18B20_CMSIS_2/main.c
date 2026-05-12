#include "stm32f10x.h"
#include "ds18b20.h"
#include <stdio.h>

#define MAX_SENSORS 2

char tx_buffer[128];
Sensor sensors[MAX_SENSORS];
uint8_t devCount = 0;
float lm75a_temp = 0.0;
uint8_t lm75a_present = 0;

float tmp36_temp = 0.0;

#define TMP36_FILTER_SIZE 10
float tmp36_buffer[TMP36_FILTER_SIZE];
uint8_t tmp36_buf_index = 0;
uint8_t tmp36_buf_filled = 0;

extern volatile uint32_t msTicks;

//=============================================================================
// UART Functions
//=============================================================================
void USART_Init(void) {
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    
    GPIOA->CRL &= ~GPIO_CRL_CNF2_0;
    GPIOA->CRL |= GPIO_CRL_CNF2_1 | GPIO_CRL_MODE2;
    
    GPIOA->CRL &= ~GPIO_CRL_CNF3_0;
    GPIOA->CRL |= GPIO_CRL_CNF3_1;
    GPIOA->CRL &= ~GPIO_CRL_MODE3;
    GPIOA->BSRR |= GPIO_ODR_ODR3;
    
    USART2->BRR = 0x0EA6;
    USART2->CR1 |= USART_CR1_TE | USART_CR1_UE;
}

void USART_SendChar(char c) {
    while ((USART2->SR & USART_SR_TXE) == 0);
    USART2->DR = c;
}

void USART_SendString(char* s) {
    while (*s) {
        USART_SendChar(*s++);
    }
}

void SendSensorData(const char* sensor_name, float temperature) {
    sprintf(tx_buffer, "<%s,%.3f>\r\n", sensor_name, temperature);
    USART_SendString(tx_buffer);
}

void SendDebugMessage(const char* message) {
    sprintf(tx_buffer, "[DEBUG] %s\r\n", message);
    USART_SendString(tx_buffer);
}

void Delay_ms(uint32_t ms) {
    uint32_t target = msTicks + (ms * 1000);
    while (msTicks < target);
}

//=============================================================================
// ADC Functions for TMP36
//=============================================================================
void ADC_Init(void) {
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN;
    
    GPIOA->CRL &= ~(GPIO_CRL_CNF0 | GPIO_CRL_MODE0);
    GPIOA->CRL |= GPIO_CRL_CNF0_0;
    
    RCC->APB2RSTR |= RCC_APB2RSTR_ADC1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_ADC1RST;
    
    ADC1->CR2 |= ADC_CR2_ADON;
    Delay_ms(1);
    
    ADC1->CR2 |= ADC_CR2_CAL;
    while(ADC1->CR2 & ADC_CR2_CAL);
    
    ADC1->SMPR2 |= ADC_SMPR2_SMP0_0 | ADC_SMPR2_SMP0_1 | ADC_SMPR2_SMP0_2;
}

uint16_t ADC_Read(void) {
    ADC1->CR2 |= ADC_CR2_ADON;
    ADC1->CR2 |= ADC_CR2_RSTCAL;
    ADC1->CR2 &= ~ADC_CR2_RSTCAL;
    
    ADC1->SQR3 = 0;
    ADC1->SQR3 |= 0;
    
    ADC1->CR2 |= ADC_CR2_SWSTART;
    
    while(!(ADC1->SR & ADC_SR_EOC));
    
    return ADC1->DR;
}

float TMP36_ReadTemperature(void) {
    uint16_t adc_value = ADC_Read();
    float voltage = (adc_value * 3.3f) / 4096.0f;
    float temp = (voltage - 0.5f) * 100.0f;
    
    temp += 8.0f;
    
    tmp36_buffer[tmp36_buf_index] = temp;
    tmp36_buf_index++;
    if (tmp36_buf_index >= TMP36_FILTER_SIZE) {
        tmp36_buf_index = 0;
        tmp36_buf_filled = 1;
    }
    
    int count = tmp36_buf_filled ? TMP36_FILTER_SIZE : tmp36_buf_index;
    float sum = 0;
    for (int i = 0; i < count; i++) {
        sum += tmp36_buffer[i];
    }
    
    return sum / count;
}

//=============================================================================
// System clock
//=============================================================================
void SystemClock_Config(void) {
    RCC->CR |= RCC_CR_HSEON;
    while (!(RCC->CR & RCC_CR_HSERDY));
    
    FLASH->ACR = FLASH_ACR_LATENCY_2;
    
    RCC->CFGR |= RCC_CFGR_PLLSRC_HSE | RCC_CFGR_PLLMULL9;
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY));
    
    RCC->CFGR |= RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);
    
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;
    RCC->CFGR |= RCC_CFGR_ADCPRE_DIV6;
    
    SystemCoreClockUpdate();
}

void Init_Sensors(void) {
    for (uint8_t i = 0; i < MAX_SENSORS; i++) {
        sensors[i].raw_temp = 0;
        sensors[i].temp = 0;
        sensors[i].crc8_data_error = 0;
    }
}

//=============================================================================
// MAIN
//=============================================================================
int main(void) {
    uint32_t main_loop_counter = 0;
    uint32_t last_lm75a_retry = 0;
    
    SystemClock_Config();
    SysTick_Config(SystemCoreClock / 1000000);
    USART_Init();
    Delay_ms(100);
    
    SendDebugMessage("STM32 Starting...");
    
    ADC_Init();
    SendDebugMessage("ADC initialized for TMP36");
    
    ds18b20_PortInit();
    SendDebugMessage("DS18B20 port initialized");
    
    LM75A_Init();
    SendDebugMessage("I2C initialized for LM75A");
    
    lm75a_present = LM75A_Detect();
    if (lm75a_present) {
        SendDebugMessage("LM75A sensor found!");
    } else {
        SendDebugMessage("WARNING: LM75A not found!");
    }
    
    Init_Sensors();
    
    SendDebugMessage("Searching for DS18B20 sensors...");
    Delay_ms(100);
    
    if (ds18b20_Reset() == 0) {
        devCount = Search_ROM(0xF0, sensors);
        sprintf(tx_buffer, "Found %d DS18B20 sensor(s)", devCount);
        SendDebugMessage(tx_buffer);
        
        for (uint8_t i = 0; i < devCount; i++) {
            sprintf(tx_buffer, "DS18B20 %d ROM: %02X%02X%02X%02X%02X%02X%02X%02X", 
                    i+1,
                    sensors[i].ROM_code[0], sensors[i].ROM_code[1],
                    sensors[i].ROM_code[2], sensors[i].ROM_code[3],
                    sensors[i].ROM_code[4], sensors[i].ROM_code[5],
                    sensors[i].ROM_code[6], sensors[i].ROM_code[7]);
            SendDebugMessage(tx_buffer);
            
            // Устанавливаем 12-битный режим
            DS18B20_Set12BitMode(sensors[i].ROM_code);
            
            // Проверяем разрешение
            uint8_t resolution = DS18B20_GetResolution(sensors[i].ROM_code);
            sprintf(tx_buffer, "DS18B20 %d resolution: %d-bit", i+1, resolution);
            SendDebugMessage(tx_buffer);
        }
    } else {
        SendDebugMessage("No DS18B20 sensors found!");
        devCount = 0;
    }
    
    SendDebugMessage("Starting temperature measurement...");
    SendDebugMessage("Ready!");
    
    while (1) {
        main_loop_counter++;
        
        // READ TMP36
        tmp36_temp = TMP36_ReadTemperature();
        SendSensorData("TMP36", tmp36_temp);
        
        // READ LM75A
        if (lm75a_present) {
            lm75a_temp = LM75A_ReadTemperature();
            if (lm75a_temp > -50.0f && lm75a_temp < 150.0f) {
                SendSensorData("LM75A", lm75a_temp);
            } else {
                lm75a_present = 0;
                SendDebugMessage("LM75A: Sensor disconnected!");
            }
        } else {
            if ((main_loop_counter % 100) == 0) {
                lm75a_present = LM75A_Detect();
                if (lm75a_present) {
                    SendDebugMessage("LM75A: Reconnected!");
                }
            }
        }
        
        // READ DS18B20
        if (devCount > 0) {
            for (uint8_t i = 0; i < devCount; i++) {
                // Запускаем преобразование
                ds18b20_ConvertTemp(1, sensors[i].ROM_code);
                
                // Ждем преобразование (750ms для 12-бит)
                Delay_ms(750);
                
                // Читаем scratchpad
                ds18b20_ReadStratchpad(1, sensors[i].scratchpad_data, sensors[i].ROM_code);
                
                // Проверяем CRC
                sensors[i].crc8_data_error = (Compute_CRC8(sensors[i].scratchpad_data, 9) != 0);
                
                if (!sensors[i].crc8_data_error) {
                    // Собираем raw значение температуры
                    sensors[i].raw_temp = ((uint16_t)sensors[i].scratchpad_data[1] << 8) | sensors[i].scratchpad_data[0];
                    
                    // Преобразуем в градусы (для 12-бит: 0.0625 град на бит)
                    sensors[i].temp = sensors[i].raw_temp * 0.0625f;
                    
                    // Отправляем данные
                    if (devCount == 1) {
                        SendSensorData("DS18B20", sensors[i].temp);
                    } else {
                        char sensor_name[20];
                        sprintf(sensor_name, "DS18B20_%d", i+1);
                        SendSensorData(sensor_name, sensors[i].temp);
                    }
                } else {
                    sprintf(tx_buffer, "[ERROR] DS18B20 %d CRC error", i+1);
                    SendDebugMessage(tx_buffer);
                }
                
                Delay_ms(100);
            }
        } else {
            // Периодически проверяем появление DS18B20
            static uint32_t last_scan = 0;
            if ((msTicks - last_scan) > 30000) {
                last_scan = msTicks;
                if (ds18b20_Reset() == 0) {
                    uint8_t newCount = Search_ROM(0xF0, sensors);
                    if (newCount > 0) {
                        devCount = newCount;
                        sprintf(tx_buffer, "DS18B20: Found %d sensor(s) after re-scan!", devCount);
                        SendDebugMessage(tx_buffer);
                        
                        for (uint8_t i = 0; i < devCount; i++) {
                            DS18B20_Set12BitMode(sensors[i].ROM_code);
                        }
                    }
                }
            }
        }
        
        Delay_ms(500);
    }
}