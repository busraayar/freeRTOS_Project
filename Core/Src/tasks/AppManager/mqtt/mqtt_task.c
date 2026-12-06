#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_Sockets.h"
#include "FreeRTOS_IP.h"
#include "core_mqtt.h"
#include "core_mqtt_config.h"
#include "../Src/app_config.h"

F_TCP_UDP_Handler_t xHandler;

#define mqttBROKER_IP     "192.168.2.10"
#define mqttBROKER_PORT   ( 1883U )
#define mqttCLIENT_ID     "stm32-gateway-01"
#define mqttTOPIC         "gateaway/test"

#define NUMBER_OF_SUBSCRIPTIONS		3
#define MQTT_SUBSCRIBE_RETRY_COUNT	3
#define mqtt_GATEAWAY_COMMAND			"gateaway/cmd"
#define mqtt_GATEAWAY_STATUS			"gateaway/status"
#define mqtt_GATEAWAY_STATUS_RSP		"gateaway/status/rsp"
#define mqtt_GATEAWAY_CAN				"gateaway/settings"
#define mqtt_GATEAWAY_CAN_RSP			"gateaway/settings/rsp"
#define mqtt_GATEAWAY_CAN_RX			"gateaway/can/rx"

#define MQTT_MAX_MSGS_PER_LOOP			8u

static uint8_t ucNetworkBuffer[ 1024 ];
static TaskAppQueues_s* TaskQueuesPtr = NULL;
static TaskHandle_t TcpTaskHandle = NULL;

static mqtt_topic_t GetTopicId(const char *topic, uint16_t topicLength);
static bool MqttPublishFunction( MQTTContext_t * pMqttCtx, const char* pcPayload, size_t len, const char* topic);
static void HandleLedSettings( const char * payload );
static void HandleIncomingMqttMsg( MQTTContext_t * pMqttCtx, const AppMessage_t * pMsg );
static void PublishCanFrame( MQTTContext_t * pMqttCtx, const CanMessage_s * pFrame );
static MQTTStatus_t mqttSubscribeTopic( MQTTContext_t * pMqttContext );
static bool mqttEventCallback( MQTTContext_t * pMqttContext,
                               MQTTPacketInfo_t * pPacketInfo,
                               MQTTDeserializedInfo_t * pDeserializedInfo,
                               MQTTSuccessFailReasonCode_t * pReasonCode,
                               MQTTPropBuilder_t * pSendPropsBuffer,
                               MQTTPropBuilder_t * pGetPropsBuffer );

uint32_t prvGetTimeMs( void )
{
    return ( uint32_t ) ( xTaskGetTickCount() * portTICK_PERIOD_MS );
}

static int32_t prvTransportSend( NetworkContext_t * pCtx,
                                 const void * pBuffer,
								 size_t xBytes )
{
    return FreeRTOS_send( pCtx->xTCPSocket, pBuffer, xBytes, 0 );
}

int32_t prvTransportRecv( NetworkContext_t * pCtx,
                        void * pBuffer,
                        size_t xBytes )
{
    int32_t lResult = FreeRTOS_recv( pCtx->xTCPSocket, pBuffer, xBytes, 0 );

    if( lResult < 0 )
    {

        return -1;
    }

    return lResult;
}

/*------------------ TCP connection ------------------*/
static Socket_t prvTcpConnect( void )
{
	Socket_t xSocket;
	struct freertos_sockaddr serverAddress = { 0 };
	struct freertos_sockaddr localAddress = { 0 };
	TickType_t receiveTimeout;
	BaseType_t result;

	xSocket = FreeRTOS_socket( FREERTOS_AF_INET,
								FREERTOS_SOCK_STREAM,
								FREERTOS_IPPROTO_TCP );

	if( xSocket == FREERTOS_INVALID_SOCKET )
	{
		return FREERTOS_INVALID_SOCKET;
	}

	receiveTimeout = pdMS_TO_TICKS( 20 );

	result = FreeRTOS_setsockopt( xSocket,
									0,
									FREERTOS_SO_RCVTIMEO,
									&receiveTimeout,
									sizeof( receiveTimeout ) );

	if( result != 0 )
	{
		printf( "setsockopt failed: %ld\r\n", ( long ) result );
		FreeRTOS_closesocket( xSocket );
		return FREERTOS_INVALID_SOCKET;
	}

	localAddress.sin_family = FREERTOS_AF_INET;
	localAddress.sin_port = 0;
	localAddress.sin_address.ulIP_IPv4 = 0;

	result = FreeRTOS_bind( xSocket,
							&localAddress,
							sizeof( localAddress ) );

	if( result != 0 )
	{
		printf( "bind failed: %ld\r\n", ( long ) result );
		FreeRTOS_closesocket( xSocket );
		return FREERTOS_INVALID_SOCKET;
	}

	serverAddress.sin_family = FREERTOS_AF_INET;
	serverAddress.sin_port =
	FreeRTOS_htons( mqttBROKER_PORT );
	serverAddress.sin_address.ulIP_IPv4 =
	FreeRTOS_inet_addr( mqttBROKER_IP );

	result = FreeRTOS_connect( xSocket,
								&serverAddress,
								sizeof( serverAddress ) );

	if( result != 0 )
	{
		printf( "connect failed: %ld\r\n", ( long ) result );
		FreeRTOS_closesocket( xSocket );
		return FREERTOS_INVALID_SOCKET;
	}

	return xSocket;
}

/*------------------ MQTT TASK ------------------*/
void vMQTTTask( void * pvParameters )
{
    ( void ) pvParameters;

    AppMessage_t queueRxMsg;
    static NetworkContext_t xNetworkCtx;
    static TransportInterface_t xTransport;
    static MQTTContext_t xMqttCtx;
    MQTTFixedBuffer_t xBuffer = { .pBuffer = ucNetworkBuffer,
                                  .size    = sizeof( ucNetworkBuffer ) };

    for( ;; )
    {
        Socket_t xSocket = prvTcpConnect();
        if( xSocket == FREERTOS_INVALID_SOCKET )
        {
            printf( "TCP connection error\r\n" );
            vTaskDelay( pdMS_TO_TICKS( 5000 ) );
            continue;
        }

	xNetworkCtx.xTCPSocket = xSocket;
	xTransport.send = prvTransportSend;
	xTransport.pNetworkContext = &xNetworkCtx;
	xTransport.recv = prvTransportRecv;

	if( MQTT_Init( &xMqttCtx,
				   &xTransport,
				   prvGetTimeMs,
				   mqttEventCallback,
				   &xBuffer ) != MQTTSuccess )
	{
		FreeRTOS_closesocket( xSocket );
		vTaskDelay( pdMS_TO_TICKS( 5000 ) );
		continue;
	}

	MQTTConnectInfo_t xConnect = { 0 };
	xConnect.cleanSession = true;
	xConnect.keepAliveSeconds = 60;
	xConnect.pClientIdentifier = mqttCLIENT_ID;
	xConnect.clientIdentifierLength = ( uint16_t ) strlen( mqttCLIENT_ID );

		bool xSessionPresent;
		MQTTStatus_t status;
		status = MQTT_Connect(&xMqttCtx, &xConnect, NULL, 2000, &xSessionPresent, NULL, NULL);
		if(status != MQTTSuccess){
			printf( "MQTT CONNECT ERROR: Code = %d (0x%X)\r\n", status, status );

			FreeRTOS_closesocket( xSocket );
			xSocket = FREERTOS_INVALID_SOCKET;
			vTaskDelay( pdMS_TO_TICKS( 5000 ) );
			continue;
		}

		printf( "MQTT CONNECTED!\r\n" );

		TickType_t xLastPublish = xTaskGetTickCount();

		static MQTTStatus_t stat = MQTTSuccess;

		stat = mqttSubscribeTopic(&xMqttCtx);

		if(stat != MQTTSuccess){
		    printf("Subscribe failed: %d\r\n", (int)stat);

		    FreeRTOS_closesocket(xSocket);
		    xSocket = FREERTOS_INVALID_SOCKET;

		    vTaskDelay(pdMS_TO_TICKS(5000));
		    continue;
		}

		for( ;; )
		{
			stat = MQTT_ProcessLoop( &xMqttCtx );
			if( ( stat != MQTTSuccess ) && ( stat != MQTTNeedMoreBytes ) ){
				printf( "Baglanti koptu: %d\r\n", (int)stat );
				break;   /* Socket dongu sonunda kapatilir. */
			}

			if( ( xTaskGetTickCount() - xLastPublish ) >= pdMS_TO_TICKS( 5000 ) )
			{
				xLastPublish = xTaskGetTickCount();

				char pcPayload[ 64 ];
				int iLen = snprintf( pcPayload, sizeof( pcPayload ),
									 "{\"tick\": %lu}",
									 ( unsigned long ) xLastPublish );

				if( iLen > 0 ) MqttPublishFunction(&xMqttCtx, pcPayload, (size_t)iLen, mqttTOPIC);
			}

			/* Ilk mesaj icin kisa bekle, sonra kuyrukta birikenleri bir turda isle
			 * (CAN trafigi yogunken kuyrugun dolmasini engeller). */
			TickType_t xWait = MQTT_TASK_QUEUE_RECEIVE_TIMEOUT_MS;
			for( uint8_t n = 0; n < MQTT_MAX_MSGS_PER_LOOP; n++ )
			{
				if( xQueueReceive( TaskQueuesPtr->mqttTaskQueue, &queueRxMsg, xWait ) != pdPASS )
				{
					break;
				}
				xWait = 0;

				switch( queueRxMsg.TypeId )
				{
					case MQTT_SUBS_MSG_RCV:
						HandleIncomingMqttMsg( &xMqttCtx, &queueRxMsg );
						break;

					case CAN_MSG_RECEIVED:
						PublishCanFrame( &xMqttCtx, &queueRxMsg.canMsg );
						break;

					default:
						break;
				}
			}
		}

		FreeRTOS_closesocket( xSocket );
}
}

void vTCPInitializeTask( TaskAppQueues_s* pTaskQueues ){
	BaseType_t xReturned;

	configASSERT(pTaskQueues != NULL && pTaskQueues->mqttTaskQueue != NULL);
	TaskQueuesPtr = pTaskQueues;

	xReturned = xTaskCreate(
			vMQTTTask,
			"TCP TASK",
			MQTT_TASK_STACK_SIZE,
			( void * ) pTaskQueues,
			MQTT_TASK_PRIORITY,
			&TcpTaskHandle);

	configASSERT(xReturned == pdPASS);
}

static bool MqttPublishFunction( MQTTContext_t * pMqttCtx, const char* pcPayload, size_t len, const char* topic)
{
	MQTTPublishInfo_t xPub = { 0 };
	xPub.qos             = MQTTQoS0;
	xPub.pTopicName      = topic;
	xPub.topicNameLength = ( uint16_t ) strlen( topic );
	xPub.pPayload        = pcPayload;
	xPub.payloadLength   = ( size_t ) len;

	if( MQTT_Publish( pMqttCtx,
					  &xPub,
					  0,
					  NULL ) == MQTTSuccess ){
		return true;
	}
	printf( "Publish FAILED (%s)\r\n", topic );
	return false;
}

/* {"LedRED":"ON","LedGREEN":"OFF","LedBLUE":"ON"} */
static void SetLedFromJson( const char * payload, const char * key, uint16_t pin )
{
	const char * p = strstr( payload, key );
	if( p == NULL ) return;

	p += strlen( key );
	while( *p == ' ' || *p == ':' ) p++;

	if( strncmp( p, "\"ON\"", 4 ) == 0 ) {
		HAL_GPIO_WritePin( GPIOB, pin, GPIO_PIN_SET );
	} else if( strncmp( p, "\"OFF\"", 5 ) == 0 ) {
		HAL_GPIO_WritePin( GPIOB, pin, GPIO_PIN_RESET );
	}
}

static void HandleLedSettings( const char * payload )
{
	SetLedFromJson( payload, "\"LedRED\"",   GPIO_PIN_14 );
	SetLedFromJson( payload, "\"LedGREEN\"", GPIO_PIN_0 );
	SetLedFromJson( payload, "\"LedBLUE\"",  GPIO_PIN_7 );
}

/* Broker'dan gelen (abone olunan topic) mesajlari isler. */
static void HandleIncomingMqttMsg( MQTTContext_t * pMqttCtx, const AppMessage_t * pMsg )
{
	switch( pMsg->mqttMsg.topic )
	{
		case MQTT_TOPIC_CAN_CMD_SEND:
		{
			/* Komutu CAN task'a ilet. */
			if( xQueueSend( TaskQueuesPtr->canTaskQueue, pMsg, 0 ) != pdPASS )
			{
				printf( "CAN queue full, cmd dropped\r\n" );
			}
			break;
		}
		case MQTT_TOPIC_GET_STATUS:
		{
			MQTTStatus_t status = MQTT_CheckConnectStatus( pMqttCtx );
			char sendStatus[ 64 ];
			int len = snprintf( sendStatus, sizeof( sendStatus ),
								"{\"status\": %d}", (int)status );
			if( len > 0 ) MqttPublishFunction( pMqttCtx, sendStatus, (size_t)len, mqtt_GATEAWAY_STATUS_RSP );
			break;
		}
		case MQTT_TOPIC_SETTINGS:
		{
			HandleLedSettings( pMsg->mqttMsg.payload );

			static const char rsp[] = "{\"result\":\"SUCCESS\"}";
			MqttPublishFunction( pMqttCtx, rsp, sizeof( rsp ) - 1u, mqtt_GATEAWAY_CAN_RSP );
			break;
		}
		default:
			break;
	}
}

/*
 * CAN'den gelen frame'i JSON olarak gateaway/can/rx topic'ine yayinlar:
 *   {"canId":"0x100","ext":0,"dlc":3,"data":"0102AB"}
 * "data" formati gateaway/cmd'deki "cmnd" alaniyla ayni (hex byte dizisi).
 */
static void PublishCanFrame( MQTTContext_t * pMqttCtx, const CanMessage_s * pFrame )
{
	static const char hex[] = "0123456789ABCDEF";
	char dataHex[ 2u * 8u + 1u ];
	uint8_t dlc = ( pFrame->dataLen > 8u ) ? 8u : pFrame->dataLen;

	for( uint8_t i = 0; i < dlc; i++ )
	{
		dataHex[ 2u * i ]      = hex[ pFrame->data[ i ] >> 4 ];
		dataHex[ 2u * i + 1u ] = hex[ pFrame->data[ i ] & 0x0Fu ];
	}
	dataHex[ 2u * dlc ] = '\0';

	char payload[ 80 ];
	int len = snprintf( payload, sizeof( payload ),
						pFrame->isExtended ? "{\"canId\":\"0x%08lX\",\"ext\":1,\"dlc\":%u,\"data\":\"%s\"}"
						                   : "{\"canId\":\"0x%03lX\",\"ext\":0,\"dlc\":%u,\"data\":\"%s\"}",
						( unsigned long ) pFrame->canId, ( unsigned ) dlc, dataHex );

	if( len > 0 && ( size_t ) len < sizeof( payload ) )
	{
		MqttPublishFunction( pMqttCtx, payload, ( size_t ) len, mqtt_GATEAWAY_CAN_RX );
	}
}
static mqtt_topic_t GetTopicId(const char *topic,
                               uint16_t topicLength)
{
    if ((topicLength == strlen(mqtt_GATEAWAY_COMMAND)) &&
        (memcmp(topic,
                mqtt_GATEAWAY_COMMAND,
                topicLength) == 0))
    {
        return MQTT_TOPIC_CAN_CMD_SEND;
    }

    if ((topicLength == strlen(mqtt_GATEAWAY_STATUS)) &&
        (memcmp(topic,
                mqtt_GATEAWAY_STATUS,
                topicLength) == 0))
    {
        return MQTT_TOPIC_GET_STATUS;
    }

    if ((topicLength == strlen(mqtt_GATEAWAY_CAN)) &&
        (memcmp(topic,
                mqtt_GATEAWAY_CAN,
                topicLength) == 0))
    {
        return MQTT_TOPIC_SETTINGS;
    }

    return MQTT_TOPIC_UNKNOWN;
}

static MQTTStatus_t mqttSubscribeTopic( MQTTContext_t * pMqttContext )
{
    MQTTStatus_t xResult = MQTTSuccess;


    MQTTSubscribeInfo_t xMQTTSubscription[ NUMBER_OF_SUBSCRIPTIONS ];

    memset( ( void * ) &xMQTTSubscription, 0x00, sizeof( xMQTTSubscription ) );

    xMQTTSubscription[0].qos = MQTTQoS0;
    xMQTTSubscription[0].pTopicFilter = mqtt_GATEAWAY_COMMAND;
    xMQTTSubscription[0].topicFilterLength = strlen( mqtt_GATEAWAY_COMMAND );

    xMQTTSubscription[1].qos = MQTTQoS0;
    xMQTTSubscription[1].pTopicFilter = mqtt_GATEAWAY_STATUS;
    xMQTTSubscription[1].topicFilterLength = strlen( mqtt_GATEAWAY_STATUS );

    xMQTTSubscription[2].qos = MQTTQoS0;
    xMQTTSubscription[2].pTopicFilter = mqtt_GATEAWAY_CAN;
    xMQTTSubscription[2].topicFilterLength = strlen( mqtt_GATEAWAY_CAN );

    for( uint8_t attempt = 0; attempt < MQTT_SUBSCRIBE_RETRY_COUNT; attempt++ )
    {
        uint16_t packetId = MQTT_GetPacketId( pMqttContext );

        MQTTPropBuilder_t propertyBuilder;
        uint8_t propertyBuffer[ 100 ];
        xResult = MQTTPropertyBuilder_Init( &propertyBuilder, propertyBuffer, sizeof( propertyBuffer ) );
        if( xResult != MQTTSuccess )
        {
            break;
        }

        xResult = MQTT_Subscribe( pMqttContext, xMQTTSubscription, NUMBER_OF_SUBSCRIPTIONS, packetId, &propertyBuilder );
        if( xResult == MQTTSuccess )
        {
            break;
        }

        vTaskDelay( pdMS_TO_TICKS( 500 ) );
    }

    return xResult;

}

static bool mqttEventCallback( MQTTContext_t * pMqttContext,
                               MQTTPacketInfo_t * pPacketInfo,
                               MQTTDeserializedInfo_t * pDeserializedInfo,
                               MQTTSuccessFailReasonCode_t * pReasonCode,
                               MQTTPropBuilder_t * pSendPropsBuffer,
                               MQTTPropBuilder_t * pGetPropsBuffer )
{
	( void ) pMqttContext;
	( void ) pReasonCode;
	( void ) pSendPropsBuffer;
	( void ) pGetPropsBuffer;

	switch( pPacketInfo->type )
    {
        case MQTT_PACKET_TYPE_CONNACK:
            break;

        case MQTT_PACKET_TYPE_PUBLISH:
        {
        	const MQTTPublishInfo_t *publishInfo = pDeserializedInfo->pPublishInfo;

        	mqtt_topic_t topicID = GetTopicId( publishInfo->pTopicName, publishInfo->topicNameLength );

        	AppMessage_t appMsg = {0};
        	MqttMessage_s * pRx = &appMsg.mqttMsg;
        	appMsg.TypeId = MQTT_SUBS_MSG_RCV;
        	size_t payloadLength = publishInfo->payloadLength;

        	/* Son byte '\0' icin ayrilir; strstr vb. buffer disina tasmaz. */
        	if (payloadLength > sizeof(pRx->payload) - 1u)
        	{
        	    payloadLength = sizeof(pRx->payload) - 1u;
        	}

        	pRx->topic = topicID;
        	pRx->payloadLength = (uint16_t)payloadLength;
        	memcpy(pRx->payload, publishInfo->pPayload, pRx->payloadLength);

        	if( xQueueSend(TaskQueuesPtr->mqttTaskQueue, &appMsg, 0) != pdPASS )
        	{
        		/* Kuyruk dolu: mesaj atlanir, baglanti koparilmaz. */
        		printf( "MQTT queue full, msg dropped\r\n" );
        	}

        	break;
        }
        case MQTT_PACKET_TYPE_PUBACK:
            /* Incoming publish verisi */
            break;

        case MQTT_PACKET_TYPE_SUBACK:
            printf( "SUBACK alindi.\r\n" );
            break;

        case MQTT_PACKET_TYPE_PINGRESP:
            printf( "PINGRESP alindi.\r\n" );
            break;

        default:
            break;
    }

    /* false donulurse coreMQTT MQTTEventCallbackFailed verip baglantiyi dusurur. */
    return true;
}
