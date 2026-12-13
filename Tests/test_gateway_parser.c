/*
 * gateway_parser birim testleri. Gereksinim numaralari: docs/GEREKSINIMLER.md
 */
#include <string.h>

#include "unity.h"
#include "gateway_parser.h"

void setUp( void ) {}
void tearDown( void ) {}

static mqtt_topic_t topicOf( const char * topic )
{
    return Parser_GetTopicId( topic, strlen( topic ) );
}

/*------------------ GRK-03: topic yonlendirme ------------------*/

static void test_topic_bilinen_topicler( void )
{
    TEST_ASSERT_EQUAL( MQTT_TOPIC_CAN_CMD_SEND, topicOf( mqtt_GATEAWAY_COMMAND ) );
    TEST_ASSERT_EQUAL( MQTT_TOPIC_GET_STATUS, topicOf( mqtt_GATEAWAY_STATUS ) );
    TEST_ASSERT_EQUAL( MQTT_TOPIC_SETTINGS, topicOf( mqtt_GATEAWAY_CAN ) );
}

static void test_topic_bilinmeyen_topicler( void )
{
    TEST_ASSERT_EQUAL( MQTT_TOPIC_UNKNOWN, topicOf( "" ) );
    TEST_ASSERT_EQUAL( MQTT_TOPIC_UNKNOWN, topicOf( mqtt_GATEAWAY_COMMAND "x" ) );
    TEST_ASSERT_EQUAL( MQTT_TOPIC_UNKNOWN, topicOf( mqtt_GATEAWAY_STATUS_RSP ) );
    TEST_ASSERT_EQUAL( MQTT_TOPIC_UNKNOWN, Parser_GetTopicId( NULL, 5 ) );
}

static void test_topic_sonunda_null_olmadan_okunur( void )
{
    /* coreMQTT topic'i ag buffer'i icinden verir: arkasinda payload vardir. */
    const char * buffer = mqtt_GATEAWAY_COMMAND "{\"canId\"";
    TEST_ASSERT_EQUAL( MQTT_TOPIC_CAN_CMD_SEND,
                       Parser_GetTopicId( buffer, strlen( mqtt_GATEAWAY_COMMAND ) ) );
}

/*------------------ GRK-04, GRK-05: gateaway/cmd ------------------*/

static void test_cmd_gecerli( void )
{
    CanMessage_s msg;
    const uint8_t expected[] = { 0x01, 0xAA, 0xBB };

    TEST_ASSERT_TRUE( Parser_CanCmdFromJson( "{\"canId\":\"0x123\",\"cmnd\":\"01AAbb\"}", &msg ) );
    TEST_ASSERT_EQUAL_HEX32( 0x123, msg.canId );
    TEST_ASSERT_EQUAL_UINT8( 0, msg.isExtended );
    TEST_ASSERT_EQUAL_UINT8( 3, msg.dataLen );
    TEST_ASSERT_EQUAL_HEX8_ARRAY( expected, msg.data, 3 );
}

static void test_cmd_bosluk_sira_ve_fazladan_alan( void )
{
    CanMessage_s msg;
    TEST_ASSERT_TRUE( Parser_CanCmdFromJson(
        " {\r\n\t\"cmnd\" : \"FF\" , \"not\":\"x\", \"canId\" : \"7ff\" } \n", &msg ) );
    TEST_ASSERT_EQUAL_HEX32( 0x7FF, msg.canId );
    TEST_ASSERT_EQUAL_UINT8( 1, msg.dataLen );
    TEST_ASSERT_EQUAL_HEX8( 0xFF, msg.data[ 0 ] );
}

static void test_cmd_data_siniri( void )
{
    CanMessage_s msg;
    const uint8_t expected[] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    TEST_ASSERT_TRUE( Parser_CanCmdFromJson( "{\"canId\":\"0x1\"}", &msg ) );
    TEST_ASSERT_EQUAL_UINT8( 0, msg.dataLen );

    TEST_ASSERT_TRUE( Parser_CanCmdFromJson(
        "{\"canId\":\"0x1\",\"cmnd\":\"0102030405060708\"}", &msg ) );
    TEST_ASSERT_EQUAL_UINT8( 8, msg.dataLen );
    TEST_ASSERT_EQUAL_HEX8_ARRAY( expected, msg.data, 8 );

    TEST_ASSERT_FALSE( Parser_CanCmdFromJson(
        "{\"canId\":\"0x1\",\"cmnd\":\"010203040506070809\"}", &msg ) );
}

static void test_cmd_gecersizler_reddedilir_ve_cikti_degismez( void )
{
    static const char * const invalid[] = {
        "",
        "merhaba",
        "{}",
        "{\"cmnd\":\"01\"}",                        /* canId yok */
        "{\"canId\":\"\"}",
        "{\"canId\":\"0x\"}",
        "{\"canId\":\"0x800\"}",                    /* 11 bit siniri */
        "{\"canId\":\"0x100000001\"}",              /* 32 bit tasma */
        "{\"canId\":\"-1\"}",
        "{\"canId\":\"0x12G\"}",
        "{\"canId\":291}",                          /* tirnaksiz */
        "{\"canId\" \"0x1\"}",
        "{canId:\"0x1\"}",
        "{\"canId\":\"0x1\",\"cmnd\":\"1\"}",       /* yarim byte */
        "{\"canId\":\"0x1\",\"cmnd\":\"0G\"}",
        "{\"canId\":\"0x1\",\"cmnd\":\"G0\"}",
        "{\"canId\":\"0x1\" \"cmnd\":\"01\"}",      /* virgul yok */
        "{\"canId\":\"0x1\",}",
        "{\"canId\":\"0x1\"",                       /* kapanmamis */
        "{\"canId\":\"0x1",
        "{\"canId\":\"0x1\"}x",
        "{\"can\\u0049d\":\"0x1\"}",                /* escape */
    };

    for( size_t i = 0; i < sizeof( invalid ) / sizeof( invalid[ 0 ] ); i++ )
    {
        CanMessage_s msg, before;
        memset( &msg, 0xA5, sizeof( msg ) );
        before = msg;
        TEST_ASSERT_FALSE_MESSAGE( Parser_CanCmdFromJson( invalid[ i ], &msg ), invalid[ i ] );
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE( &before, &msg, sizeof( msg ), invalid[ i ] );
    }
}

static void test_null_parametreler( void )
{
    CanMessage_s msg;
    LedSettings_s led;
    TEST_ASSERT_FALSE( Parser_CanCmdFromJson( NULL, &msg ) );
    TEST_ASSERT_FALSE( Parser_CanCmdFromJson( "{\"canId\":\"0x1\"}", NULL ) );
    TEST_ASSERT_FALSE( Parser_LedSettingsFromJson( NULL, &led ) );
    TEST_ASSERT_FALSE( Parser_LedSettingsFromJson( "{\"LedRED\":\"ON\"}", NULL ) );
}

/*------------------ GRK-06, GRK-08: gateaway/settings ------------------*/

static void test_settings_uc_led( void )
{
    LedSettings_s led;
    TEST_ASSERT_TRUE( Parser_LedSettingsFromJson(
        "{\"LedRED\":\"ON\",\"LedGREEN\":\"OFF\",\"LedBLUE\":\"ON\"}", &led ) );
    TEST_ASSERT_EQUAL_HEX8( LED_ALL_BITS, led.mask );
    TEST_ASSERT_EQUAL_HEX8( LED_RED_BIT | LED_BLUE_BIT, led.state );
}

static void test_settings_verilmeyen_led_maskede_yok( void )
{
    LedSettings_s led;
    TEST_ASSERT_TRUE( Parser_LedSettingsFromJson( "{\"LedGREEN\":\"OFF\"}", &led ) );
    TEST_ASSERT_EQUAL_HEX8( LED_GREEN_BIT, led.mask );
    TEST_ASSERT_EQUAL_HEX8( 0, led.state );
}

static void test_settings_gecersizler_reddedilir( void )
{
    static const char * const invalid[] = {
        "", "{}", "bozuk",
        "{\"LedRED\":}",
        "{\"LedRED\":\"on\"}",
        "{\"LedRED\":\"ACIK\"}",
        "{\"LedRed\":\"ON\"}",                          /* yazim hatasi */
        "{\"LedRED\":\"ON\",\"LedBLUE\":\"MAVI\"}",     /* biri hatali: hicbiri uygulanmaz */
        "{\"LedRED\":\"ON\",\"LedGREEN\":\"O",          /* kesilmis payload */
    };

    for( size_t i = 0; i < sizeof( invalid ) / sizeof( invalid[ 0 ] ); i++ )
    {
        LedSettings_s led = { 0xA5, 0x5A };
        TEST_ASSERT_FALSE_MESSAGE( Parser_LedSettingsFromJson( invalid[ i ], &led ), invalid[ i ] );
        TEST_ASSERT_EQUAL_HEX8_MESSAGE( 0xA5, led.mask, invalid[ i ] );
        TEST_ASSERT_EQUAL_HEX8_MESSAGE( 0x5A, led.state, invalid[ i ] );
    }
}

static void test_settings_can_gidis_donus( void )
{
    const LedSettings_s in = { LED_ALL_BITS, LED_BLUE_BIT };
    LedSettings_s out;
    CanMessage_s msg;

    Parser_LedSettingsToCan( &in, &msg );
    TEST_ASSERT_EQUAL_HEX32( CAN_ID_LED_SETTINGS, msg.canId );
    TEST_ASSERT_EQUAL_UINT8( 0, msg.isExtended );
    TEST_ASSERT_EQUAL_UINT8( 2, msg.dataLen );
    TEST_ASSERT_EQUAL_HEX8( LED_ALL_BITS, msg.data[ 0 ] );
    TEST_ASSERT_EQUAL_HEX8( LED_BLUE_BIT, msg.data[ 1 ] );

    TEST_ASSERT_TRUE( Parser_LedSettingsFromCan( &msg, &out ) );
    TEST_ASSERT_EQUAL_HEX8( in.mask, out.mask );
    TEST_ASSERT_EQUAL_HEX8( in.state, out.state );
}

static void test_settings_yanlis_can_frame_reddedilir( void )
{
    const CanMessage_s valid = { .canId = CAN_ID_LED_SETTINGS, .dataLen = 2, .data = { 1, 1 } };
    LedSettings_s out;
    CanMessage_s msg;

    msg = valid; msg.canId = 0x123;    TEST_ASSERT_FALSE( Parser_LedSettingsFromCan( &msg, &out ) );
    msg = valid; msg.isExtended = 1;   TEST_ASSERT_FALSE( Parser_LedSettingsFromCan( &msg, &out ) );
    msg = valid; msg.dataLen = 1;      TEST_ASSERT_FALSE( Parser_LedSettingsFromCan( &msg, &out ) );
    msg = valid; msg.data[ 0 ] = 0x08; TEST_ASSERT_FALSE( Parser_LedSettingsFromCan( &msg, &out ) );
}

/*------------------ GRK-07: CAN -> JSON ------------------*/

static void test_can_json_standart_ve_extended( void )
{
    char out[ 80 ];
    CanMessage_s msg = { .canId = 0x100, .dataLen = 3, .data = { 0x01, 0x02, 0xAB } };
    const char * expected = "{\"canId\":\"0x100\",\"ext\":0,\"dlc\":3,\"data\":\"0102AB\"}";

    TEST_ASSERT_EQUAL_size_t( strlen( expected ), Parser_CanFrameToJson( &msg, out, sizeof( out ) ) );
    TEST_ASSERT_EQUAL_STRING( expected, out );

    msg.isExtended = 1;
    msg.dataLen = 0;
    Parser_CanFrameToJson( &msg, out, sizeof( out ) );
    TEST_ASSERT_EQUAL_STRING( "{\"canId\":\"0x00000100\",\"ext\":1,\"dlc\":0,\"data\":\"\"}", out );
}

static void test_can_json_dlc_8e_sinirlanir( void )
{
    char out[ 80 ];
    const CanMessage_s msg = { .canId = 1, .dataLen = 15, .data = { 1, 2, 3, 4, 5, 6, 7, 8 } };
    Parser_CanFrameToJson( &msg, out, sizeof( out ) );
    TEST_ASSERT_EQUAL_STRING( "{\"canId\":\"0x001\",\"ext\":0,\"dlc\":8,\"data\":\"0102030405060708\"}", out );
}

static void test_json_buffer_yetmezse_sifir_doner( void )
{
    char out[ 10 ];
    const CanMessage_s msg = { .canId = 1 };
    TEST_ASSERT_EQUAL_size_t( 0, Parser_CanFrameToJson( &msg, out, sizeof( out ) ) );
    TEST_ASSERT_EQUAL_size_t( 0, Parser_ResultToJson( NULL, out, sizeof( out ) ) );
}

/*------------------ GRK-08: settings/rsp ------------------*/

static void test_sonuc_json( void )
{
    char out[ 64 ];
    TEST_ASSERT_EQUAL_size_t( 20, Parser_ResultToJson( NULL, out, sizeof( out ) ) );
    TEST_ASSERT_EQUAL_STRING( "{\"result\":\"SUCCESS\"}", out );

    TEST_ASSERT_GREATER_THAN_size_t( 0, Parser_ResultToJson( "invalid_settings", out, sizeof( out ) ) );
    TEST_ASSERT_EQUAL_STRING( "{\"result\":\"ERROR\",\"reason\":\"invalid_settings\"}", out );
}

int main( void )
{
    UNITY_BEGIN();
    RUN_TEST( test_topic_bilinen_topicler );
    RUN_TEST( test_topic_bilinmeyen_topicler );
    RUN_TEST( test_topic_sonunda_null_olmadan_okunur );
    RUN_TEST( test_cmd_gecerli );
    RUN_TEST( test_cmd_bosluk_sira_ve_fazladan_alan );
    RUN_TEST( test_cmd_data_siniri );
    RUN_TEST( test_cmd_gecersizler_reddedilir_ve_cikti_degismez );
    RUN_TEST( test_null_parametreler );
    RUN_TEST( test_settings_uc_led );
    RUN_TEST( test_settings_verilmeyen_led_maskede_yok );
    RUN_TEST( test_settings_gecersizler_reddedilir );
    RUN_TEST( test_settings_can_gidis_donus );
    RUN_TEST( test_settings_yanlis_can_frame_reddedilir );
    RUN_TEST( test_can_json_standart_ve_extended );
    RUN_TEST( test_can_json_dlc_8e_sinirlanir );
    RUN_TEST( test_json_buffer_yetmezse_sifir_doner );
    RUN_TEST( test_sonuc_json );
    return UNITY_END();
}
