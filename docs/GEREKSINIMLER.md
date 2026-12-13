# Gereksinimler

Yazım tarihi: 12.12.2026. Testler `Tests/` klasöründe, `make` ile PC'de çalışır.

| No | Gereksinim | Doğrulama | Durum |
|---|---|---|---|
| GRK-01 | Cihaz, Ethernet üzerinden MQTT broker'ına bağlanır. Bağlanamazsa 5 saniye sonra yeniden dener. | Kart | Denenecek |
| GRK-02 | Bağlanınca `gateaway/cmd`, `gateaway/status` ve `gateaway/settings` topic'lerine abone olur. | Kart | Denenecek |
| GRK-03 | Gelen mesaj topic'ine göre doğru işleyiciye gider. Bilinmeyen topic yok sayılır. | Birim test | Geçti |
| GRK-04 | `cmd` mesajı CAN frame'ine çevrilir. ID en fazla `0x7FF`, veri 0-8 byte. | Birim test + kart | Birim test geçti |
| GRK-05 | Geçersiz `cmd` mesajı CAN'e gönderilmez. | Birim test + kart | Birim test geçti |
| GRK-06 | `settings` mesajı `0x200` ID'li CAN frame'ine çevrilir. LED'ler bu frame loopback'ten dönünce değişir. | Birim test (çeviri) + kart | Birim test geçti |
| GRK-07 | CAN'den alınan frame'ler JSON olarak `gateaway/can/rx` topic'ine yayınlanır. | Birim test (JSON) + kart | Birim test geçti |
| GRK-08 | `settings/rsp`, ayar uygulandıysa `SUCCESS`, uygulanamadıysa neden içeren `ERROR` döner. Hatalı mesajda hiçbir LED değişmez. | Birim test (JSON) + kart | Birim test geçti |
| GRK-09 | `status` isteğine `gateaway/status/rsp` üzerinden yanıt verilir. | Kart | Denenecek |
| GRK-10 | CAN kesmesi beklemeden çalışır ve kuyruğa yalnızca `FromISR` fonksiyonlarıyla yazar. | Kod incelemesi | Uygun |
| GRK-11 | 63 karakterden uzun payload bellek taşırmaz ve bağlantıyı koparmaz. | Kart | Denenecek |
| GRK-12 | Kuyruk doluysa yeni mesaj atılır. Task'lar beklemez, bağlantı korunur. | Kod incelemesi + kart | Kartta denenecek |
| GRK-13 | Broker bağlantısı koparsa cihaz kendiliğinden yeniden bağlanır. | Kart | Denenecek |
| GRK-14 | Parser kodu HAL ve FreeRTOS'a bağımlı değildir, satır kapsaması en az %60'tır. | `make coverage` | Geçti (%100) |

## Mesaj biçimleri

| Topic | Örnek |
|---|---|
| `gateaway/cmd` | `{"canId":"0x123","cmnd":"01AABB"}` |
| `gateaway/can/rx` | `{"canId":"0x123","ext":0,"dlc":3,"data":"01AABB"}` |
| `gateaway/settings` | `{"LedRED":"ON","LedGREEN":"OFF","LedBLUE":"ON"}` |
| `gateaway/settings/rsp` | `{"result":"SUCCESS"}` veya `{"result":"ERROR","reason":"invalid_settings"}` |

Hata nedenleri: `invalid_settings`, `can_send_failed`, `can_timeout`, `queue_full`.

LED frame'i (`0x200`): birinci byte hangi LED'lerin değişeceğini, ikinci byte yeni durumlarını taşır. Bit 0 kırmızı, bit 1 yeşil, bit 2 mavi.
