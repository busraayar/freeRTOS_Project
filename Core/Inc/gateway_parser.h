/*
 * gateway_parser.h
 *
 * MQTT JSON <-> CAN donusumleri ve topic yonlendirme.
 * HAL ve FreeRTOS'a bagimli degildir; PC uzerinde test edilir (Tests/).
 */

#ifndef INC_GATEWAY_PARSER_H_
#define INC_GATEWAY_PARSER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* MQTT topic'leri */
#define mqttTOPIC						"gateaway/test"
#define mqtt_GATEAWAY_COMMAND			"gateaway/cmd"
#define mqtt_GATEAWAY_STATUS			"gateaway/status"
#define mqtt_GATEAWAY_STATUS_RSP		"gateaway/status/rsp"
#define mqtt_GATEAWAY_CAN				"gateaway/settings"
#define mqtt_GATEAWAY_CAN_RSP			"gateaway/settings/rsp"
#define mqtt_GATEAWAY_CAN_RX			"gateaway/can/rx"

/* JSON key'leri */
#define RECEIVED_CAN_ID_FROM_MQTT		"canId"
#define RECEIVED_CAN_CMD_FROM_MQTT		"cmnd"

#define CAN_STD_ID_MAX					0x7FFu
#define CAN_MAX_DATA_LEN				8u

/*
 * LED ayar frame'i (gateaway/settings -> CAN)
 *   data[0]: hangi LED'ler degisecek (LED_*_BIT)
 *   data[1]: yeni durumlari (1 = yanik)
 */
#define CAN_ID_LED_SETTINGS				0x200u
#define LED_RED_BIT						0x01u
#define LED_GREEN_BIT					0x02u
#define LED_BLUE_BIT					0x04u
#define LED_ALL_BITS					( LED_RED_BIT | LED_GREEN_BIT | LED_BLUE_BIT )

typedef enum
{
	MQTT_TOPIC_UNKNOWN,
	MQTT_TOPIC_CAN_CMD_SEND,
	MQTT_TOPIC_GET_STATUS,
	MQTT_TOPIC_SETTINGS
} mqtt_topic_t;

typedef struct
{
    uint32_t canId;
    uint8_t isExtended;   /* 0: 11 bit standart ID, 1: 29 bit extended ID */
    uint8_t dataLen;
    uint8_t data[CAN_MAX_DATA_LEN];
} CanMessage_s;

typedef struct
{
    uint8_t mask;    /* degisecek LED'ler */
    uint8_t state;   /* mask icindeki LED'lerin yeni durumu */
} LedSettings_s;

/* topic '\0' ile bitmek zorunda degildir, uzunluk ayrica verilir. */
mqtt_topic_t Parser_GetTopicId( const char * topic, size_t topicLength );

/* {"canId":"0x123","cmnd":"01AABB"} -> CAN frame. Hata olursa outMsg degismez. */
bool Parser_CanCmdFromJson( const char * json, CanMessage_s * outMsg );

/* {"LedRED":"ON","LedGREEN":"OFF"} -> LED ayari. Hata olursa outSettings degismez. */
bool Parser_LedSettingsFromJson( const char * json, LedSettings_s * outSettings );

void Parser_LedSettingsToCan( const LedSettings_s * settings, CanMessage_s * outMsg );
bool Parser_LedSettingsFromCan( const CanMessage_s * msg, LedSettings_s * outSettings );

/* CAN frame -> {"canId":"0x100","ext":0,"dlc":3,"data":"0102AB"}
 * Yazilan karakter sayisini, buffer yetmezse 0 dondurur. */
size_t Parser_CanFrameToJson( const CanMessage_s * msg, char * out, size_t outSize );

/* errorReason NULL ise {"result":"SUCCESS"}, degilse
 * {"result":"ERROR","reason":"..."}. Buffer yetmezse 0 dondurur. */
size_t Parser_ResultToJson( const char * errorReason, char * out, size_t outSize );

#endif /* INC_GATEWAY_PARSER_H_ */
