/*
 * canTask.c
 *
 *  Created on: 2 Tem 2026
 *      Author: busra.ayar
 */
#include "rtos.h"
#include <stdio.h>
#include <stdbool.h>
#include "can.h"
#include "../../Core/Src/app_config.h"

/* LED ayar frame'i loopback'ten bu surede donmezse hata yaniti gonderilir. */
#define SETTINGS_CAN_TIMEOUT_TICK   pdMS_TO_TICKS( 100 )

/*
 * CAN TASK CREATE
 *
 */
TaskHandle_t CanTaskHandle = NULL;
static TaskAppQueues_s* TaskQueuesPtr = NULL;
static volatile uint32_t canToMqttDropCount = 0;   /* MQTT'ye iletilemeyen CAN frame sayisi */
extern CAN_HandleTypeDef hcan1;

static bool CAN_Send(const CanMessage_s* msg);
static void HandleSettings(const char* json);
static void ApplyLedSettings(const LedSettings_s* settings);
static void SendSettingsResponse(const char* errorReason);
static void CheckSettingsTimeout(void);

/* CAN'e gonderilmis, loopback'ten donmesi beklenen LED ayar frame'leri.
 * Sadece CAN task kullanir. */
static uint32_t pendingSettingsCount = 0;
static TickType_t lastSettingsTick = 0;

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
    	CheckSettingsTimeout();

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

					if (Parser_CanCmdFromJson(mqttReceivedMsg->payload, &canMsg))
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
				case MQTT_TOPIC_SETTINGS:
					HandleSettings(mqttReceivedMsg->payload);
					break;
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
				case CAN_ID_LED_SETTINGS:
				{
					LedSettings_s settings;
					if (Parser_LedSettingsFromCan(canReceivedMsg, &settings))
					{
						ApplyLedSettings(&settings);
						if (pendingSettingsCount > 0u)
						{
							pendingSettingsCount--;
							SendSettingsResponse(NULL);
						}
					}
					break;
				}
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

/* gateaway/settings: JSON -> CAN frame. LED'ler burada degil, frame
 * loopback'ten geri gelince surulur; SUCCESS yaniti da o zaman gonderilir. */
static void HandleSettings(const char* json)
{
    LedSettings_s settings;
    CanMessage_s canMsg;

    if (!Parser_LedSettingsFromJson(json, &settings))
    {
        SendSettingsResponse("invalid_settings");
        return;
    }

    Parser_LedSettingsToCan(&settings, &canMsg);
    if (!CAN_Send(&canMsg))
    {
        SendSettingsResponse("can_send_failed");
        return;
    }

    pendingSettingsCount++;
    lastSettingsTick = xTaskGetTickCount();
}

static void ApplyLed(const LedSettings_s* settings, uint8_t bit, uint16_t pin)
{
    if (settings->mask & bit)
    {
        HAL_GPIO_WritePin(GPIOB, pin, (settings->state & bit) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

static void ApplyLedSettings(const LedSettings_s* settings)
{
    ApplyLed(settings, LED_RED_BIT,   GPIO_PIN_14);
    ApplyLed(settings, LED_GREEN_BIT, GPIO_PIN_0);
    ApplyLed(settings, LED_BLUE_BIT,  GPIO_PIN_7);
}

/* Yaniti publish etmesi icin MQTT task'a iletir. errorReason NULL ise SUCCESS. */
static void SendSettingsResponse(const char* errorReason)
{
    AppMessage_t rsp = {0};

    rsp.TypeId = MQTT_PUBL_MSG_SEND;
    rsp.mqttMsg.topic = MQTT_TOPIC_SETTINGS;
    rsp.mqttMsg.payloadLength = (uint16_t)Parser_ResultToJson(errorReason, rsp.mqttMsg.payload,
                                                              sizeof(rsp.mqttMsg.payload));

    if (xQueueSend(TaskQueuesPtr->mqttTaskQueue, &rsp, 0) != pdPASS)
    {
        printf("MQTT queue full, settings rsp dropped\r\n");
    }
}

static void CheckSettingsTimeout(void)
{
    if (pendingSettingsCount > 0u &&
        (xTaskGetTickCount() - lastSettingsTick) > SETTINGS_CAN_TIMEOUT_TICK)
    {
        while (pendingSettingsCount > 0u)
        {
            pendingSettingsCount--;
            SendSettingsResponse("can_timeout");
        }
    }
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
