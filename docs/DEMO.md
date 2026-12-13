# Demo Adımları

## Hazırlık

1. Broker'ı `192.168.2.10` adresli bilgisayarda çalıştırın.
2. CubeIDE'de projeye sağ tıklayıp **Refresh**, ardından **Clean Project** ve **Build Project** yapın. Yeni `gateway_parser.c` dosyası derlemeye böyle girer.
3. Kodu karta yükleyin.
4. MQTTX'te broker'a bağlanıp `gateaway/#` topic'ine abone olun.
5. 5 saniyede bir `gateaway/test` mesajı geldiğini görün. Gelmiyorsa demoya başlamayın, ağ ve broker'ı kontrol edin.

JSON'ları tek satır gönderin. Payload sınırı 63 karakterdir.

## Demo

| # | Topic | Gönderilecek mesaj | Beklenen sonuç | Ne gösteriyor? |
|---|---|---|---|---|
| 1 | `gateaway/status` | `{}` | `status/rsp` yanıtı gelir | MQTT istek-yanıt |
| 2 | `gateaway/cmd` | `{"canId":"0x100","cmnd":"01"}` | `can/rx` içinde `0x100` görünür, üç LED yanar | MQTT → CAN → MQTT |
| 3 | `gateaway/cmd` | `{"canId":"0x123","cmnd":"01AABB"}` | `can/rx` içinde `01AABB` görünür, üç LED söner | Veri bozulmadan taşınıyor |
| 4 | `gateaway/settings` | `{"LedRED":"ON","LedGREEN":"OFF","LedBLUE":"ON"}` | `can/rx` içinde `0x200` ve `0705` görünür, kırmızı ve mavi yanar, `SUCCESS` gelir | Ayar CAN üzerinden uygulanıyor |
| 5 | `gateaway/settings` | `{"LedRED":"MAVI"}` | `ERROR` ve `invalid_settings` gelir, LED'ler değişmez | Hata yönetimi |
| 6 | `gateaway/cmd` | `{"canId":"0x800","cmnd":"01"}` | `can/rx` mesajı gelmez, LED'ler değişmez | ID sınır kontrolü |

Sırayı bozmayın. `0x100`, `0x111`, `0x002` ve `0x200` dışındaki her CAN ID LED'leri söndürür. 4. adımdan sonra `0x123` gönderirseniz LED'ler söner, bu beklenen davranıştır.

## Birim testleri

```bash
cd Tests && make
```

Son satırlarda `17 Tests 0 Failures` görünmeli. Kapsama için `make coverage` çalıştırın.

## Yedek

Demodan önce 1-6 adımlarını bir kez deneyin. MQTTX ekran görüntülerini ve kısa bir LED videosunu hazır tutun.
