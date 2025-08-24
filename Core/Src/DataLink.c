//******************************************************************************
//include
//******************************************************************************
#include "datalink.h"
#include "usart1.h"

//******************************************************************************
// Секция определения переменных, используемых в модуле
//******************************************************************************
//------------------------------------------------------------------------------
// Глобальные
//------------------------------------------------------------------------------

//------------------------------------------------------------------------------
// Локальные
//------------------------------------------------------------------------------
static uint16_t rx_len = 0;
static uint16_t rx_index = 0;
static uint8_t rx_buffer[DATALINK_MAX_PACKET_SIZE];   // буфер для данных
static uint8_t header[3];        // для l_l, l_h, crc
static DataLinkRXState_DType rx_state = WAIT_START; // текущее состояние приёма

// Callback верхнего уровня (когда пакет готов)
static void (*packet_ready_callback)(uint8_t *data, uint16_t size) = NULL;

// Watchdog
static uint32_t time_WatchDog = 0;
//******************************************************************************
// Секция прототипов локальных функций
//******************************************************************************
static uint8_t crc8(uint8_t *data, uint8_t len);
static void WatchDogReset(void);
static uint8_t WatchDogCheck(void);
//******************************************************************************
// Секция описания функций
//******************************************************************************

//------------------------------------------------------------------------------
// Watchdog
//------------------------------------------------------------------------------
static void WatchDogReset(void)
{
    time_WatchDog = HAL_GetTick();
}
//------------------------------------------------------------------------------
static uint8_t WatchDogCheck(void)
{
    if(HAL_GetTick() - time_WatchDog > DATALINK_PACKET_TIMEOUT_MS) 
        return 1; // Таймаут
    return 0;
}

//------------------------------------------------------------------------------
// crc8
//------------------------------------------------------------------------------
static uint8_t crc8(uint8_t *data, uint8_t len)
{
    uint8_t crc = DATALINK_START_BYTE_CRC8; // Начальное значение CRC 
    uint8_t poly = DATALINK_POLY_CRC8; // Полином для CRC-8 
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i]; // XOR текущего байта с CRC 
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x80)
                crc = (crc << 1) ^ poly;
            else
                crc <<= 1;
        }
    }
    return crc;
}

//------------------------------------------------------------------------------
// Инициализация
//------------------------------------------------------------------------------
void DATALINK_Init(void)
{
    rx_state = WAIT_START;
    rx_len = 0;
    rx_index = 0;

    time_WatchDog = HAL_GetTick();
    UART1_SetRxCallback(DATALINK_ReceiveByte);
}

//------------------------------------------------------------------------------
// Установка callback
//------------------------------------------------------------------------------
void DATALINK_SetRxCallback(void (*callback)(uint8_t *data, uint16_t size))
{
    packet_ready_callback = callback;
}

//------------------------------------------------------------------------------
// Обработка входящего байта
//------------------------------------------------------------------------------
void DATALINK_ReceiveByte(uint8_t byte)
{
    if(WatchDogCheck()) 
    {
        // Таймаут - сбрасываем состояние
        rx_state = WAIT_START;
        rx_index = 0;
        rx_len = 0;
    }

    switch (rx_state) 
    {
    case WAIT_START:
        if (byte == 0xFA) 
        {
            rx_state = READ_LEN_L;
            WatchDogReset();
        }
        break;

    case READ_LEN_L:
        header[0] = byte;
        rx_state = READ_LEN_H;
        WatchDogReset();
        break;

    case READ_LEN_H:
        header[1] = byte;
        rx_state = READ_CRC;
        WatchDogReset();
        break;

    case READ_CRC:
        header[2] = byte;   
        uint8_t hdr[3] = {0xFA, header[0], header[1]};     
        if (crc8(hdr, 3) == header[2]) // Проверяем CRC8
        {
            rx_len = (uint16_t)header[0] | ((uint16_t)header[1] << 8);
            if (rx_len > sizeof(rx_buffer))
                rx_state = WAIT_START; // ошибка
            else
            {
                rx_state = WAIT_DATA_START;
                WatchDogReset();
            }
        } 
        else 
        {
            rx_state = WAIT_START; // ошибка CRC
        }
        break;

    case WAIT_DATA_START:
        if (byte == 0xFB) 
        {
            rx_index = 0;
            rx_state = READ_DATA;
            WatchDogReset();
        } 
        else 
        {
            rx_state = WAIT_START;
        }
        break;

    case READ_DATA:
        rx_buffer[rx_index++] = byte;
        WatchDogReset();
        if (rx_index >= rx_len) // Пакет готов
        {            
            if (packet_ready_callback) 
            {
                packet_ready_callback(rx_buffer, rx_len);
            }
            rx_state = WAIT_START;
        }
        break;
    }
}

//------------------------------------------------------------------------------
// Передача пакета
//------------------------------------------------------------------------------
uint8_t DATALINK_SendPacket(uint8_t *data, uint16_t size)
{
    if(WatchDogCheck()) 
    {
        // Таймаут - сбрасываем состояние
        rx_state = WAIT_START;
        rx_index = 0;
        rx_len = 0;
    }

    if(rx_state != WAIT_START) 
        return 0;

    uint8_t header[5];
    header[0] = 0xFA;
    header[1] = size & 0xFF;
    header[2] = (size >> 8) & 0xFF;
    header[3] = crc8(header, 3);
    header[4] = 0xFB;

    UART1_SendBlocking(header, 5);       // сначала заголовок
    UART1_SendBlocking(data, size);      // потом полезная нагрузка

    return 1;
}