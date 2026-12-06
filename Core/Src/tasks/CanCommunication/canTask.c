/*
 * canTask.c
 *
 *  Created on: 2 Tem 2026
 *      Author: busra.ayar
 */
#include "rtos.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <ctype.h>
#include "can.h"
#include "../../Core/Src/app_config.h"

#define CAN_STD_ID_MAX          0x7FFu
#define CAN_MAX_DATA_LEN        8u

/*
 * CAN TASK CREATE
 *
 */
TaskHandle_t CanTaskHandle = NULL;
static TaskAppQueues_s* TaskQueuesPtr = NULL;
static volatile uint32_t canToMqttDropCount = 0;   /* MQTT'ye iletilemeyen CAN frame sayisi */
extern CAN_HandleTypeDef hcan1;

static bool CAN_Send(const CanMessage_s* msg);
static bool parseCanCmdFromJson(const char* json, CanMessage_s* outMsg);

static void canTaskFunc( void * pvParameters )
{
    ( void ) pvParameters;

    AppMessage_t queueRxMsg;

    /* Kuyruklar hazir: artik CAN'i baslatip RX kesmesini acmak guvenli. */
    if (CAN_StartReception() != HAL_OK)
    {
        printf("CAN start failed\r\n");
    }

    for( ;; )
    {
    	if(xQueueReceive(TaskQueuesPtr->canTaskQueue, &queueRxMsg, CAN_CONNECTION_TIMEOUT_TICK) != pdPASS){
    		continue;
    	}

		switch(queueRxMsg.TypeId){
		case MQTT_SUBS_MSG_RCV:
		{
			MqttMessage_s* mqttReceivedMsg = &queueRxMsg.mqttMsg;

			switch (mqttReceivedMsg->topic) {
				case MQTT_TOPIC_CAN_CMD_SEND:
				{
					CanMessage_s canMsg = {0};

					if (parseCanCmdFromJson(mqttReceivedMsg->payload, &canMsg))
					{
						if (!CAN_Send(&canMsg))
						{
							printf("CAN send failed (id=0x%03lX)\r\n", (unsigned long)canMsg.canId);
						}
					}
					else
					{
						printf("Invalid CAN cmd JSON\r\n");
					}
					break;
				}
				default:
					break;
			}
			break;
		}
		case CAN_MSG_RECEIVED:
		{
			CanMessage_s* canReceivedMsg = &queueRxMsg.canMsg;

			/* Frame'i MQTT task'a ilet; MQTT task JSON'a cevirip publish eder.
			 * MQTT bagli degilken kuyruk dolarsa frame atlanir. */
			if (xQueueSend(TaskQueuesPtr->mqttTaskQueue, &queueRxMsg, 0) != pdPASS)
			{
				canToMqttDropCount++;
			}

			switch (canReceivedMsg->canId) {
				case 0x100:
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0,  GPIO_PIN_SET);
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7,  GPIO_PIN_SET);
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET);
					break;
				case 0x111:
				case 0x002:
					break;
				default:
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0,  GPIO_PIN_RESET);
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7,  GPIO_PIN_RESET);
					HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_RESET);
					break;
			}
			break;
		}
		default:
			break;
		}
    }
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan){

	CAN_RxHeaderTypeDef rxHeader;
    AppMessage_t canMsg = {0};
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    /* FIFO'daki tum mesajlari bosalt. */
    while (HAL_CAN_GetRxFifoFillLevel(hcan, CAN_RX_FIFO0) > 0u)
    {
        if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rxHeader, canMsg.canMsg.data) != HAL_OK)
        {
            break;
        }

        if (TaskQueuesPtr == NULL || TaskQueuesPtr->canTaskQueue == NULL)
        {
            continue;   /* Kuyruk yok: mesaji at. */
        }

        canMsg.TypeId = CAN_MSG_RECEIVED;
        canMsg.canMsg.isExtended = (rxHeader.IDE == CAN_ID_EXT) ? 1u : 0u;
        canMsg.canMsg.canId = canMsg.canMsg.isExtended ? rxHeader.ExtId : rxHeader.StdId;
        canMsg.canMsg.dataLen = (uint8_t)rxHeader.DLC;

        (void)xQueueSendFromISR(TaskQueuesPtr->canTaskQueue, &canMsg, &xHigherPriorityTaskWoken);
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static bool CAN_Send(const CanMessage_s* msg)
{
    CAN_TxHeaderTypeDef txHeader = {0};
    uint32_t txMailbox;

    if (msg->canId > CAN_STD_ID_MAX || msg->dataLen > CAN_MAX_DATA_LEN)
    {
        return false;
    }

    /* Tum mailbox'lar doluysa kisa bir sure bekle. */
    for (uint8_t i = 0; i < 5u && HAL_CAN_GetTxMailboxesFreeLevel(&hcan1) == 0u; i++)
    {
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    txHeader.StdId              = msg->canId;
    txHeader.RTR                = CAN_RTR_DATA;
    txHeader.IDE                = CAN_ID_STD;
    txHeader.DLC                = msg->dataLen;
    txHeader.TransmitGlobalTime = DISABLE;

    return HAL_CAN_AddTxMessage(&hcan1, &txHeader, (uint8_t*)msg->data, &txMailbox) == HAL_OK;
}

/* "key": "value" yapisinda, key'e ait string degerin ilk karakterini dondurur. */
static const char* findJsonStringValue(const char* json, const char* quotedKey)
{
    const char* p = strstr(json, quotedKey);
    if (p == NULL) return NULL;

    p += strlen(quotedKey);
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    return (*p == '"') ? (p + 1) : NULL;
}

static int hexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)toupper((unsigned char)c);
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/*
 * Beklenen format:
 *   {"canId":"0x123","cmnd":"01AABB"}
 * canId : hex string (0x on eki opsiyonel), en fazla 0x7FF
 * cmnd  : hex byte dizisi, en fazla 8 byte (16 karakter)
 */
static bool parseCanCmdFromJson(const char* json, CanMessage_s* outMsg)
{
    if (json == NULL || outMsg == NULL) return false;

    const char* idStr = findJsonStringValue(json, "\"" RECEIVED_CAN_ID_FROM_MQTT "\"");
    if (idStr == NULL) return false;

    char* end = NULL;
    unsigned long canId = strtoul(idStr, &end, 16);
    if (end == idStr || *end != '"' || canId > CAN_STD_ID_MAX) return false;
    outMsg->canId = (uint32_t)canId;

    outMsg->dataLen = 0;
    const char* dataStr = findJsonStringValue(json, "\"" RECEIVED_CAN_CMD_FROM_MQTT "\"");
    if (dataStr == NULL) return true;   /* Data'siz (DLC=0) frame. */

    while (*dataStr != '"' && *dataStr != '\0')
    {
        int hi = hexNibble(dataStr[0]);
        int lo = (hi >= 0) ? hexNibble(dataStr[1]) : -1;
        if (lo < 0 || outMsg->dataLen >= CAN_MAX_DATA_LEN) return false;

        outMsg->data[outMsg->dataLen++] = (uint8_t)((hi << 4) | lo);
        dataStr += 2;
    }

    return *dataStr == '"';
}

void CanTaskCreate(  TaskAppQueues_s* pTaskQueues ){
	BaseType_t xReturned;

	configASSERT(pTaskQueues != NULL && pTaskQueues->canTaskQueue != NULL &&
	             pTaskQueues->mqttTaskQueue != NULL);
	TaskQueuesPtr = pTaskQueues;

	xReturned = xTaskCreate(
			canTaskFunc,
			"CAN TASK",
			CAN_TASK_STACK_SIZE,
			( void * ) pTaskQueues,
			CAN_TASK_PRIORITY,
			&CanTaskHandle );

	configASSERT(xReturned == pdPASS);
}
