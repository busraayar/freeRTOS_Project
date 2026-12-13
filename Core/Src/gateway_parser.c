/*
 * gateway_parser.c
 *
 * HAL ve FreeRTOS'a bagimli olmayan donusum fonksiyonlari.
 */

#include "gateway_parser.h"

#include <stdio.h>
#include <string.h>

/* JSON icindeki bir metin parcasi ('\0' ile bitmez). */
typedef struct
{
    const char * ptr;
    size_t len;
} Token_s;

typedef bool ( * JsonFieldHandler_t )( const Token_s * key, const Token_s * value, void * ctx );

static bool tokenEquals( const Token_s * token, const char * text )
{
    return ( token->len == strlen( text ) ) && ( memcmp( token->ptr, text, token->len ) == 0 );
}

static const char * skipSpaces( const char * p )
{
    while( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' ) p++;
    return p;
}

/* Tirnak icindeki metni okur. Basarida kapanis tirnagindan sonrasini dondurur. */
static const char * readString( const char * p, Token_s * out )
{
    if( *p != '"' ) return NULL;

    out->ptr = ++p;
    while( *p != '"' )
    {
        /* Escape dizileri bu protokolde kullanilmiyor. */
        if( *p == '\0' || *p == '\\' ) return NULL;
        p++;
    }
    out->len = ( size_t ) ( p - out->ptr );
    return p + 1;
}

/*
 * Tek seviyeli ve degerleri string olan bir JSON nesnesini okur:
 *   {"key":"value", ...}
 * Her alan icin handler cagrilir. Bicim bozuksa veya handler reddederse false doner.
 */
static bool parseFlatObject( const char * json, JsonFieldHandler_t handler, void * ctx )
{
    const char * p = skipSpaces( json );
    if( *p != '{' ) return false;
    p++;

    for( ;; )
    {
        Token_s key, value;

        p = readString( skipSpaces( p ), &key );
        if( p == NULL ) return false;

        p = skipSpaces( p );
        if( *p != ':' ) return false;

        p = readString( skipSpaces( p + 1 ), &value );
        if( p == NULL ) return false;

        if( !handler( &key, &value, ctx ) ) return false;

        p = skipSpaces( p );
        if( *p == '}' ) break;
        if( *p != ',' ) return false;
        p++;
    }

    /* Nesneden sonra baska veri olmamali. */
    return *skipSpaces( p + 1 ) == '\0';
}

static int hexNibble( char c )
{
    if( c >= '0' && c <= '9' ) return c - '0';
    if( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
    if( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
    return -1;
}

static bool parseCanId( const Token_s * value, uint32_t * outId )
{
    size_t i = 0;
    uint32_t id = 0;

    if( value->len >= 2u && value->ptr[ 0 ] == '0' &&
        ( value->ptr[ 1 ] == 'x' || value->ptr[ 1 ] == 'X' ) )
    {
        i = 2;
    }
    if( i == value->len ) return false;

    for( ; i < value->len; i++ )
    {
        int nibble = hexNibble( value->ptr[ i ] );
        if( nibble < 0 ) return false;

        id = ( id << 4 ) | ( uint32_t ) nibble;
        if( id > CAN_STD_ID_MAX ) return false;
    }

    *outId = id;
    return true;
}

static bool parseHexBytes( const Token_s * value, CanMessage_s * msg )
{
    if( ( value->len % 2u ) != 0u || value->len > 2u * CAN_MAX_DATA_LEN ) return false;

    for( size_t i = 0; i < value->len; i += 2u )
    {
        int hi = hexNibble( value->ptr[ i ] );
        int lo = hexNibble( value->ptr[ i + 1u ] );
        if( hi < 0 || lo < 0 ) return false;

        msg->data[ i / 2u ] = ( uint8_t ) ( ( hi << 4 ) | lo );
    }

    msg->dataLen = ( uint8_t ) ( value->len / 2u );
    return true;
}

/*------------------ Topic ------------------*/

mqtt_topic_t Parser_GetTopicId( const char * topic, size_t topicLength )
{
    if( topic == NULL ) return MQTT_TOPIC_UNKNOWN;

    const Token_s token = { topic, topicLength };

    if( tokenEquals( &token, mqtt_GATEAWAY_COMMAND ) ) return MQTT_TOPIC_CAN_CMD_SEND;
    if( tokenEquals( &token, mqtt_GATEAWAY_STATUS ) )  return MQTT_TOPIC_GET_STATUS;
    if( tokenEquals( &token, mqtt_GATEAWAY_CAN ) )     return MQTT_TOPIC_SETTINGS;

    return MQTT_TOPIC_UNKNOWN;
}

/*------------------ gateaway/cmd ------------------*/

typedef struct
{
    CanMessage_s msg;
    bool hasId;
} CanCmdCtx_s;

static bool canCmdField( const Token_s * key, const Token_s * value, void * ctx )
{
    CanCmdCtx_s * cmd = ctx;

    if( tokenEquals( key, RECEIVED_CAN_ID_FROM_MQTT ) )
    {
        cmd->hasId = parseCanId( value, &cmd->msg.canId );
        return cmd->hasId;
    }
    if( tokenEquals( key, RECEIVED_CAN_CMD_FROM_MQTT ) )
    {
        return parseHexBytes( value, &cmd->msg );
    }
    return true;   /* Bilinmeyen alanlar yok sayilir. */
}

bool Parser_CanCmdFromJson( const char * json, CanMessage_s * outMsg )
{
    if( json == NULL || outMsg == NULL ) return false;

    CanCmdCtx_s cmd = { 0 };
    if( !parseFlatObject( json, canCmdField, &cmd ) || !cmd.hasId ) return false;

    *outMsg = cmd.msg;
    return true;
}

/*------------------ gateaway/settings ------------------*/

static bool ledField( const Token_s * key, const Token_s * value, void * ctx )
{
    LedSettings_s * settings = ctx;
    uint8_t bit;

    if( tokenEquals( key, "LedRED" ) )        bit = LED_RED_BIT;
    else if( tokenEquals( key, "LedGREEN" ) ) bit = LED_GREEN_BIT;
    else if( tokenEquals( key, "LedBLUE" ) )  bit = LED_BLUE_BIT;
    else return false;   /* Yazim hatasi sessizce SUCCESS donmesin. */

    if( tokenEquals( value, "ON" ) )       settings->state |= bit;
    else if( tokenEquals( value, "OFF" ) ) settings->state &= ( uint8_t ) ~bit;
    else return false;

    settings->mask |= bit;
    return true;
}

bool Parser_LedSettingsFromJson( const char * json, LedSettings_s * outSettings )
{
    if( json == NULL || outSettings == NULL ) return false;

    LedSettings_s settings = { 0 };
    if( !parseFlatObject( json, ledField, &settings ) ) return false;

    *outSettings = settings;
    return true;
}

void Parser_LedSettingsToCan( const LedSettings_s * settings, CanMessage_s * outMsg )
{
    memset( outMsg, 0, sizeof( *outMsg ) );
    outMsg->canId = CAN_ID_LED_SETTINGS;
    outMsg->dataLen = 2;
    outMsg->data[ 0 ] = settings->mask;
    outMsg->data[ 1 ] = settings->state;
}

bool Parser_LedSettingsFromCan( const CanMessage_s * msg, LedSettings_s * outSettings )
{
    if( msg->isExtended || msg->canId != CAN_ID_LED_SETTINGS || msg->dataLen != 2u ) return false;
    if( ( msg->data[ 0 ] & ~LED_ALL_BITS ) != 0u ) return false;

    outSettings->mask = msg->data[ 0 ];
    outSettings->state = msg->data[ 1 ] & msg->data[ 0 ];
    return true;
}

/*------------------ JSON uretimi ------------------*/

/* snprintf sonucunu "yazilan karakter, sigmadiysa 0" degerine cevirir. */
static size_t checkedLength( int len, size_t outSize )
{
    return ( len > 0 && ( size_t ) len < outSize ) ? ( size_t ) len : 0u;
}

size_t Parser_CanFrameToJson( const CanMessage_s * msg, char * out, size_t outSize )
{
    static const char hex[] = "0123456789ABCDEF";
    char dataHex[ 2u * CAN_MAX_DATA_LEN + 1u ];
    uint8_t dlc = ( msg->dataLen > CAN_MAX_DATA_LEN ) ? CAN_MAX_DATA_LEN : msg->dataLen;

    for( uint8_t i = 0; i < dlc; i++ )
    {
        dataHex[ 2u * i ]      = hex[ msg->data[ i ] >> 4 ];
        dataHex[ 2u * i + 1u ] = hex[ msg->data[ i ] & 0x0Fu ];
    }
    dataHex[ 2u * dlc ] = '\0';

    int len = snprintf( out, outSize,
                        msg->isExtended ? "{\"canId\":\"0x%08lX\",\"ext\":1,\"dlc\":%u,\"data\":\"%s\"}"
                                        : "{\"canId\":\"0x%03lX\",\"ext\":0,\"dlc\":%u,\"data\":\"%s\"}",
                        ( unsigned long ) msg->canId, ( unsigned ) dlc, dataHex );
    return checkedLength( len, outSize );
}

size_t Parser_ResultToJson( const char * errorReason, char * out, size_t outSize )
{
    int len = ( errorReason == NULL )
              ? snprintf( out, outSize, "{\"result\":\"SUCCESS\"}" )
              : snprintf( out, outSize, "{\"result\":\"ERROR\",\"reason\":\"%s\"}", errorReason );
    return checkedLength( len, outSize );
}
