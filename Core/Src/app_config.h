#ifndef SRC_APP_CONFIG_H_
#define SRC_APP_CONFIG_H_

#include "rtos.h"
#include "mqtt_task.h"
#include "gateway_parser.h"

#define MAX_MQTT_MSG_LENGTH       64u

#define MQTT_TASK_QUEUE_LENGTH    3U
#define CAN_TASK_QUEUE_LENGTH     3U

typedef enum
{
    MQTT_SUBS_MSG_RCV = 0,
    MQTT_PUBL_MSG_SEND,
    MQTT_GET_STATUS,
    MQTT_SETTINGS,
    CAN_MSG_RECEIVED
} AppMessageType;

/* MQTT mesaji: payload her zaman '\0' ile biter (en fazla MAX_MQTT_MSG_LENGTH-1 karakter) */
typedef struct
{
    mqtt_topic_t topic;
    uint16_t payloadLength;
    char payload[MAX_MQTT_MSG_LENGTH];
} MqttMessage_s;


typedef struct
{
	AppMessageType TypeId;

    union{
        MqttMessage_s mqttMsg;
        CanMessage_s canMsg;
    };

} AppMessage_t;

#endif /* SRC_APP_CONFIG_H_ */
