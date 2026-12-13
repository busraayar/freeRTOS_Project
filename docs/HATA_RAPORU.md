# Hata Raporu

STM32F767ZI, FreeRTOS, MQTT-CAN gateway. Son güncelleme: 12.12.2026

| # | Tür | Hata | Nasıl bulundu | Düzeltme |
|---|---|---|---|---|
| 1 | Bellek / DMA | Ethernet verisi cache yüzünden tutarsız | Geliştirme sırasında, ping testinde | `3e64d11` |
| 2 | Bellek | Dolu payload'da buffer dışı okuma | Kod incelemesi | `7540674` |
| 3 | Kuyruk / callback | Kuyruk dolunca MQTT bağlantısının kopması | Kod incelemesi | `7540674` |
| 4 | Bellek / stack | MQTT context'inin kopyasıyla çalışılması | Kod incelemesi | `7540674` |

## 1. Ethernet DMA ve cache tutarsızlığı

- **Belirti:** Ping yanıtları kararlı gelmiyordu.
- **Neden:** Ethernet DMA'sı RAM'e CPU'dan bağımsız erişir. D-Cache açıkken CPU, RAM'deki yeni veri yerine cache'teki eski veriyi görebilir.
- **Çözüm:** DMA descriptor ve buffer'ları SRAM2'de ayrı bölümlere taşındı. I-Cache ve D-Cache geçici olarak kapatıldı.
- **Kanıt:** `3e64d11` commit'i. _Eklenecek: ping ekran görüntüsü._
- **Kalan iş:** Cache hâlâ kapalı. Kalıcı çözüm, SRAM2'yi MPU ile cache dışı tutup cache'i yeniden açmak ve denemek.

## 2. Payload'ın `\0` ile bitmemesi

- **Belirti:** Çalışırken gözlenmedi. 64 byte ve üzeri payload'da hatalı ayrıştırmaya yol açabilirdi.
- **Neden:** 64 byte'lık buffer tamamen dolunca sonda `\0` için yer kalmıyordu. `strstr` de `\0` bulana kadar buffer'ın dışını okuyordu.
- **Çözüm:** En fazla 63 byte kopyalanıyor, son byte `\0` kalıyor. Kesilmiş JSON artık geçersiz sayılıyor.
- **Kanıt:** Aynı kopyalama mantığı PC'de AddressSanitizer ile çalıştırıldı. Eski sınırla `heap-buffer-overflow, READ of size 65` hatası alındı, yeni sınırla alınmadı.

## 3. MQTT callback'inin dönüş değeri

- **Belirti:** Kartta gözlenmedi. Yoğun trafikte "Baglanti koptu" olarak görülürdü.
- **Neden:** coreMQTT `bool` dönen 6 parametreli bir callback bekliyor. Kodda `void` dönen 3 parametreli bir fonksiyon vardı ve cast, derleyici uyarısını gizliyordu. Kütüphane, `r0` register'ında kalan değeri sonuç sandı. Bu değer `xQueueSend` sonucuydu. Kuyruk dolunca 0 oluyor, kütüphane bunu hata sayıyor ve uygulama bağlantıyı kapatıyordu.
- **Çözüm:** Callback doğru imzayla yazıldı, cast kaldırıldı. Kuyruk doluysa mesaj atılıyor, bağlantı korunuyor.
- **Kanıt:** Eski kodun makine kodunda `xQueueGenericSend` çağrısından hemen sonra, `r0` değiştirilmeden fonksiyondan çıkılıyor.

## 4. MQTT context'inin değerle geçirilmesi

- **Belirti:** Kartta gözlenmedi.
- **Neden:** `MqttPublishFunction`, 148 byte'lık `MQTTContext_t` yapısını kopya olarak alıyordu. Son gönderim zamanı kopyada güncelleniyor, asıl context değişmiyordu. Keep-alive hesabı bu yüzden yanlış zamana bakıyordu.
- **Çözüm:** Context pointer ile geçiriliyor.
- **Kanıt:** Derleyicinin `.su` raporunda `vMQTTTask` stack kullanımı 480 byte'tan 344 byte'a indi. Task stack'i 2000 byte olduğu için taşma yaşanmadı. Farkın bir kısmı aynı commit'teki diğer düzenlemelerden gelebilir.

## Küçük bulgu

CAN RX callback'i her kesmede iki kez çağrılıyordu: bir kez HAL, bir kez de `stm32f7xx_it.c` içinden. İkinci çağrı boş FIFO'yu okuyup HAL hata kodunu set ediyordu. Fazla çağrı silindi (`7540674`).
