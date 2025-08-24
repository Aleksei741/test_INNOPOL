#pragma once

#ifdef __cplusplus
extern "C" {
#endif

//******************************************************************************
// Секция include
//******************************************************************************
#include "main.h"
#include "datalink.h"
#include <stdint.h>
//******************************************************************************
// Секция определения констант
//******************************************************************************
#define TRANSPORT_MAX_NAME_LEN   16
#define TRANSPORT_MAX_PAYLOAD    128
#define TRANSPORT_MAX_FUNCTIONS  16
#define TRANSPORT_QUEUE_LEN      8
#define TRANSPORT_TIMEOUT_MS     500
//******************************************************************************
// Секция определения типов
//******************************************************************************
typedef enum 
{
    TRANSPORT_DIR_RX,
    TRANSPORT_DIR_TX
} TransportDirection_DType;

typedef enum 
{
    TRANSPORT_MSG_REQUEST  = 0x0B,
    TRANSPORT_MSG_STREAM   = 0x0C,
    TRANSPORT_MSG_RESPONSE = 0x16,
    TRANSPORT_MSG_ERROR    = 0x21
} TransportMsgType_DType;

typedef struct 
{
    char name[TRANSPORT_MAX_NAME_LEN];
    void (*func)(uint8_t *args, uint16_t size, uint8_t *resp, uint16_t *resp_size);
} TransportFunction_DType;

typedef struct 
{
    TransportDirection_DType dir;
    TransportMsgType_DType type;
    uint8_t msg_number;
    uint8_t name_len;
    char name[TRANSPORT_MAX_NAME_LEN];
    uint8_t payload[TRANSPORT_MAX_PAYLOAD];
    uint16_t payload_size;
} TransportPacket_DType;
//******************************************************************************
// Секция определения глобальных переменных
//******************************************************************************

//******************************************************************************
// Секция прототипов глобальных функций
//******************************************************************************
uint8_t TRANSPORT_GetResponse(uint8_t *resp, uint16_t *resp_size, uint32_t timeout_ms);
uint8_t TRANSPORT_SendRequestAsync(const char *name, uint8_t *args,
                                    uint16_t args_size);
void TRANSPORT_RegisterFunction(const char *name,
                                void (*func)(uint8_t *args, uint16_t size, 
                                            uint8_t *resp, uint16_t *resp_size));
void TRANSPORT_Init(void);
//******************************************************************************
// Секция определения макросов
//******************************************************************************

#ifdef __cplusplus
}
#endif

