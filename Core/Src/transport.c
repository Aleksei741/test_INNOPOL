//******************************************************************************
//include
//******************************************************************************
#include "transport.h"
#include <string.h>
#include "datalink.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
//******************************************************************************
// Секция определения переменных, используемых в модуле
//******************************************************************************
//------------------------------------------------------------------------------
// Глобальные
//------------------------------------------------------------------------------

//------------------------------------------------------------------------------
// Локальные
//------------------------------------------------------------------------------
static TransportFunction_DType functions[TRANSPORT_MAX_FUNCTIONS];
static uint8_t function_count = 0;

// Очереди для запросов и ответов
static QueueHandle_t queueInPacket;
static QueueHandle_t queueResponseToOutReq;
//******************************************************************************
// Секция прототипов локальных функций
//******************************************************************************
static uint8_t find_function(const char *name, TransportFunction_DType **func);
static void ReceivePacket(uint8_t *data, uint16_t size);
static void TRANSPORT_Process(void *params);
//******************************************************************************
// Секция описания функций
//******************************************************************************

//------------------------------------------------------------------------------
// Поиск доступных функций
//------------------------------------------------------------------------------
static uint8_t find_function(const char *name, TransportFunction_DType **func)
{
    for (uint8_t i = 0; i < function_count; i++)
    {
        if (strncmp(functions[i].name, name, TRANSPORT_MAX_NAME_LEN) == 0)
        {
            *func = &functions[i];
            return 1;
        }
    }
    return 0;
}

//------------------------------------------------------------------------------
// Обработка входящего пакета
//------------------------------------------------------------------------------
static void ReceivePacket(uint8_t *data, uint16_t size)
{
    TransportPacket_DType packet;
    if (size < 3) return;

    packet.dir = TRANSPORT_DIR_RX;

    packet.type = (TransportMsgType_DType)data[0];
    packet.msg_number = data[1];

    uint16_t name_end = 2;
    while (name_end < size && data[name_end] != 0) 
        name_end++;
    if (name_end >= size) 
        return; // нет терминатора

    uint16_t name_len = name_end - 2;
    if (name_len >= TRANSPORT_MAX_NAME_LEN) 
        name_len = TRANSPORT_MAX_NAME_LEN - 1;

    memcpy(packet.name, &data[2], name_len);
    packet.name[name_len] = 0;
    packet.name_len = name_len;

    packet.payload_size = size - (name_end + 1);
    memcpy(packet.payload, &data[name_end + 1], packet.payload_size);

    // Отправляем пакет в очередь задач
    xQueueSendFromISR(queueInPacket, &packet, NULL);
}

//------------------------------------------------------------------------------
// Задача обработки входных пакетов, отправки ответов и запросов
//------------------------------------------------------------------------------
static void TRANSPORT_Process(void *params)
{
    TransportPacket_DType packet;
    TransportFunction_DType *func;
    while(1)
    {        
        if (xQueueReceive(queueInPacket, &packet, portMAX_DELAY) == pdTRUE) // Ждем пакет из очереди
        {
            if(packet.dir == TRANSPORT_DIR_RX)
            {
                switch(packet.type)
                {
                    case TRANSPORT_MSG_STREAM:
                        if(find_function(packet.name, &func))
                            func->func(packet.payload, packet.payload_size, NULL, NULL);
                        break;
                    case TRANSPORT_MSG_REQUEST:
                        if(find_function(packet.name, &func))
                        {
                            uint8_t resp[TRANSPORT_MAX_PAYLOAD];
                            uint16_t resp_len = 0;
                            
                            // Выполняем функцию
                            func->func(packet.payload, packet.payload_size, resp, &resp_len);
                            
                            uint8_t tx_packet[TRANSPORT_MAX_PAYLOAD + 16];
                            uint16_t pos = 0;

                            // Формируем ответ
                            tx_packet[pos++] = TRANSPORT_MSG_RESPONSE;
                            tx_packet[pos++] = packet.msg_number;
                            memcpy(&tx_packet[pos], packet.name, packet.name_len);
                            pos += packet.name_len;
                            tx_packet[pos++] = 0;

                            // Копируем полезную нагрузку ответа
                            memcpy(&tx_packet[pos], resp, resp_len);
                            pos += resp_len;

                            while(DATALINK_SendPacket(tx_packet, pos) == 0)
                                vTaskDelay(pdMS_TO_TICKS(10)); // Ждем пока не отправится
                        }
                        else
                        {
                            uint8_t tx_packet[TRANSPORT_MAX_PAYLOAD + 16];
                            uint16_t pos = 0;

                            // Формируем ошибку
                            tx_packet[pos++] = TRANSPORT_MSG_ERROR;
                            tx_packet[pos++] = packet.msg_number;
                            memcpy(&tx_packet[pos], packet.name, packet.name_len);
                            pos += packet.name_len;
                            tx_packet[pos++] = 0;
                            
                            while(DATALINK_SendPacket(tx_packet, pos) == 0)
                                vTaskDelay(pdMS_TO_TICKS(10)); // Ждем пока не отправится
                        }
                        break;
                    case TRANSPORT_MSG_RESPONSE:                        
                    case TRANSPORT_MSG_ERROR:
                        xQueueSend(queueResponseToOutReq, &packet, 0);
                        break;
                    default:
                        uint8_t tx_packet[TRANSPORT_MAX_PAYLOAD + 16];
                        uint16_t pos = 0;

                        // Формируем ошибку
                        tx_packet[pos++] = TRANSPORT_MSG_ERROR;
                        tx_packet[pos++] = packet.msg_number;
                        memcpy(&tx_packet[pos], packet.name, packet.name_len);
                        pos += packet.name_len;
                        tx_packet[pos++] = 0;
                        
                        while(DATALINK_SendPacket(tx_packet, pos) == 0)
                                vTaskDelay(pdMS_TO_TICKS(10)); // Ждем пока не отправится
                        continue;
                }
            }
            else if(packet.dir == TRANSPORT_DIR_TX)
            {
                // Пакет для передачи
                while(DATALINK_SendPacket((uint8_t*)&packet, sizeof(TransportPacket_DType)) == 0)
                    vTaskDelay(pdMS_TO_TICKS(10)); // Ждем пока не отправится
            }
        }
    }
}

//------------------------------------------------------------------------------
// Инициализация
//------------------------------------------------------------------------------
void TRANSPORT_Init(void)
{
    function_count = 0;

    queueInPacket  = xQueueCreate(TRANSPORT_QUEUE_LEN, sizeof(TransportPacket_DType));
    queueResponseToOutReq = xQueueCreate(TRANSPORT_QUEUE_LEN, sizeof(TransportPacket_DType));

    DATALINK_SetRxCallback(ReceivePacket);

    xTaskCreate(TRANSPORT_Process, "TransportProcess", 512, NULL, 2, NULL);
}

//------------------------------------------------------------------------------
// Отправка запроса асинхронно
//------------------------------------------------------------------------------
uint8_t TRANSPORT_SendRequestAsync(const char *name, uint8_t *args, uint16_t args_size)
{
    static uint8_t msg_counter = 0;
    TransportPacket_DType packet;

    packet.dir = TRANSPORT_DIR_TX;

    // Формируем пакет
    packet.type = TRANSPORT_MSG_REQUEST;
    packet.msg_number = msg_counter++;
    packet.payload_size = args_size > TRANSPORT_MAX_PAYLOAD ? TRANSPORT_MAX_PAYLOAD : args_size;
    
    // Копируем аргументы
    memcpy(packet.payload, args, packet.payload_size);
    packet.name_len = strlen(name);

    if (packet.name_len >= TRANSPORT_MAX_NAME_LEN) 
        packet.name_len = TRANSPORT_MAX_NAME_LEN - 1;

    memcpy(packet.name, name, packet.name_len);

    // Очищаем очередь ответов
    TransportPacket_DType packetResponse;
    while (xQueueReceive(queueResponseToOutReq, &packetResponse, 0) == pdTRUE) {}
    
    return xQueueSend(queueInPacket, &packet, 0) == pdTRUE ? 1 : 0;
}

//------------------------------------------------------------------------------
// Получение ответа из очереди
//------------------------------------------------------------------------------
uint8_t TRANSPORT_GetResponse(uint8_t *resp, uint16_t *resp_size, uint32_t timeout_ms)
{
    TransportPacket_DType packet;
    if (xQueueReceive(queueResponseToOutReq, &packet, pdMS_TO_TICKS(timeout_ms)) == pdTRUE)
    {
        if(packet.type != TRANSPORT_MSG_RESPONSE)
            return 0; // Ошибка

        if (resp && resp_size)
        {
            memcpy(resp, packet.payload, packet.payload_size);
            *resp_size = packet.payload_size;
        }
        return 1;
    }
    return 0;
}

//------------------------------------------------------------------------------
// Регистрация функции
//------------------------------------------------------------------------------
void TRANSPORT_RegisterFunction(const char *name,
                                void (*func)(uint8_t *args, uint16_t size,
                                             uint8_t *resp, uint16_t *resp_size))
{
    if (function_count >= TRANSPORT_MAX_FUNCTIONS) return;

    strncpy(functions[function_count].name, name, TRANSPORT_MAX_NAME_LEN - 1);
    functions[function_count].name[TRANSPORT_MAX_NAME_LEN - 1] = 0;
    functions[function_count].func = func;
    function_count++;
}