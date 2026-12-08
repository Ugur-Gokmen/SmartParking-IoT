#pragma once

#include <Arduino.h>

/**
 * ============================================================================
 * SİSTEM VE PİN YAPILANDIRMASI (CONFIG.H) - KİŞİ A
 * ============================================================================
 * Bu dosya hem NodeMCU (ESP8266) hem de ESP32 DevKit için pin eşlemelerini 
 * içerir. Kart türünü otomatik algılar (#ifdef ESP32 / #ifdef ESP8266).
 * 
 * Fiziksel sensör pinleri dahili INPUT_PULLUP olarak açılır; aynı anda seri
 * porttan ("PARK 1", "LEAVE 1", "CARD") veya web simülasyonundan da test edilebilir.
 */

// ----------------------------------------------------------------------------
// 1. DONANIM SÜRÜCÜ AYARLARI
// ----------------------------------------------------------------------------
// Donanım Sürücüleri Etkinleştirme Bayrakları
// ESP32'de gerçek OLED ve RC522 aktif; NodeMCU'da pin kısıtlaması nedeniyle simülasyon modunda çalışır
#if defined(ESP32)
    #define ENABLE_OLED_DISPLAY 1
    #define ENABLE_RC522_RFID   1
#else
    #define ENABLE_OLED_DISPLAY 0
    #define ENABLE_RC522_RFID   0
#endif

// OLED Ekran Parametreleri (0.96" I2C 128x64)
constexpr uint8_t  OLED_SCREEN_WIDTH  = 128;
constexpr uint8_t  OLED_SCREEN_HEIGHT = 64;
constexpr uint8_t  OLED_I2C_ADDRESS   = 0x3C;
constexpr int8_t   OLED_RESET_PIN     = -1; // Reset pini kullanılmıyor

// Seri haberleşme hızı
constexpr uint32_t SERIAL_BAUD_RATE = 115200;

// ----------------------------------------------------------------------------
// 2. KART TİPİNE GÖRE PİN TANIMLAMALARI
// ----------------------------------------------------------------------------

#if defined(ESP8266)
    // ------------------------------------------------------------------------
    // NodeMCU v2 / v3 (ESP8266) Pin Haritası
    // Dikkat: D3, D4, D8 açılışta (boot) özel durumlara sahiptir.
    // ------------------------------------------------------------------------
    #define PIN_SLOT_1          D1 // GPIO 5  - Slot 1 Simülasyon / Sensör
    #define PIN_SLOT_2          D2 // GPIO 4  - Slot 2 Simülasyon / Sensör
    #define PIN_SLOT_3          D5 // GPIO 14 - Slot 3 Simülasyon / Sensör
    #define PIN_SLOT_4          D6 // GPIO 12 - Slot 4 Simülasyon / Sensör

    #define PIN_SERVO_ENTRY     D7 // GPIO 13 - Giriş Bariyeri Servosu
    #define PIN_SERVO_EXIT      D4 // GPIO 2  - Çıkış Bariyeri Servosu (D8/GPIO 15 boot hatasını önlemek için D4 seçildi)

    #define PIN_BUZZER          D0 // GPIO 16 - Yanlış Park Alarm Buzzerı

    // Not: NodeMCU üzerinde D1 ve D2 slot simülasyonunda kullanıldığı için
    // NodeMCU aşamasında OLED ekran devre dışıdır. OLED, ESP32'ye geçildiğinde aktif olacaktır.

#elif defined(ESP32)
    // ------------------------------------------------------------------------
    // ESP32 DevKit (30 Pin) Haritası
    // Dahili PULL-UP destekleyen güvenli GPIO pinleri seçilmiştir: 32, 33, 13, 14
    // SPI (18, 19, 23) ve I2C (21, 22) pinleriyle çakışma tamamen önlenmiştir.
    // ------------------------------------------------------------------------
    #define PIN_SLOT_1          32 // GPIO 32 - Slot 1 Mikroswitch / IR (Dahili Pull-up var)
    #define PIN_SLOT_2          33 // GPIO 33 - Slot 2 Mikroswitch / IR (Dahili Pull-up var)
    #define PIN_SLOT_3          13 // GPIO 13 - Slot 3 Mikroswitch / IR (Dahili Pull-up var)
    #define PIN_SLOT_4          14 // GPIO 14 - Slot 4 Mikroswitch / IR (Dahili Pull-up var)

    #define PIN_SERVO_ENTRY     25 // GPIO 25 - Giriş Bariyeri SG90
    #define PIN_SERVO_EXIT      26 // GPIO 26 - Çıkış Bariyeri SG90

    #define PIN_BUZZER          27 // GPIO 27 - Aktif Buzzer
    #define PIN_WS2812          16 // GPIO 16 - 8'li WS2812 Slot Durum Tabelasi (Her slota 2 LED)

    // I2C OLED (0.96")
    #define PIN_I2C_SDA         21 // Varsayılan ESP32 I2C SDA
    #define PIN_I2C_SCL         22 // Varsayılan ESP32 I2C SCL

    // SPI RC522 RFID / NFC Okuyucu
    #define PIN_RC522_SS        5  // SDA / SS
    #define PIN_RC522_RST       4  // RST
    #define PIN_SPI_SCK         18 // SCK
    #define PIN_SPI_MISO        19 // MISO
    #define PIN_SPI_MOSI        23 // MOSI

#else
    #error "Desteklenmeyen kart tipi! Lütfen Arduino IDE'den NodeMCU veya ESP32 seçin."
#endif

// ----------------------------------------------------------------------------
// 3. MEKANİK VE EYLEMCİ SABİTLERİ
// ----------------------------------------------------------------------------
// Bariyer Servo Açıları
constexpr int SERVO_BARRIER_CLOSED_ANGLE = 0;   // Bariyer kapalı (0 derece)
constexpr int SERVO_BARRIER_OPEN_ANGLE   = 90;  // Bariyer açık (90 derece)

// Bariyerin araç geçtikten sonra açık kalma süresi (Milisaniye)
constexpr uint32_t BARRIER_HOLD_OPEN_MS = 4000;

// NFC ile bariyer açıldıktan sonra aracın park etmesi için tanınan tolerans süresi
// (15 sn içinde park edilmezse yetki iptal edilir, izinsiz araç parkı önlenir)
constexpr uint32_t NFC_AUTH_HOLD_TIMEOUT_MS = 15000;

// Sensör lojik seviyesi (Mikroswitch veya IR aktif olduğunda ne veriyor?)
// Simülasyon modunda GND'ye değdirildiğinde LOW okunur (ACTIVE_LOW).
constexpr uint8_t SENSOR_TRIGGERED_LEVEL = LOW;

// Buzzer tetikleme seviyesi:
// Kart uzerinde "Low Level Trigger" yaziyorsa LOW, "High Level" ise HIGH yapin.
constexpr uint8_t BUZZER_ACTIVE_LEVEL   = LOW;
constexpr uint8_t BUZZER_INACTIVE_LEVEL = (BUZZER_ACTIVE_LEVEL == LOW) ? HIGH : LOW;

// WS2812 8'li LED Tabela Ayarlari (4 Slot x 2 LED)
constexpr uint8_t WS2812_LED_COUNT      = 8;
constexpr uint8_t WS2812_LEDS_PER_SLOT  = 2;
constexpr uint8_t WS2812_BRIGHTNESS     = 50; // 0-255 (ESP32 guc tuketimini dusuk tutar)

// Kayıtlı Demo NFC Kart UID'leri
// Kart 1 -> Slot 1 eşleşmesi, Kart 2 -> Slot 2 eşleşmesi
constexpr const char* AUTHORIZED_NFC_UID_DEMO = "A1 B2 C3 D4"; // Genel demo kartı
constexpr const char* AUTHORIZED_NFC_CARD_1   = "A1 B2 C3 D4"; // Slot 1 etiketi
constexpr const char* AUTHORIZED_NFC_CARD_2   = "E5 F6 07 18"; // Slot 2 etiketi

