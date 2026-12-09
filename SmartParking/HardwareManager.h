#pragma once

#include <Arduino.h>
#include "Config.h"
#include "State.h"

#if defined(ESP8266)
    #include <Servo.h>
#elif defined(ESP32)
    #if __has_include(<esp_arduino_version.h>)
        #include <esp_arduino_version.h>
    #endif
#endif

#if ENABLE_RC522_RFID
    #include <SPI.h>
    #include <MFRC522.h>
#endif

#if ENABLE_OLED_DISPLAY
    #include <Wire.h>
    #include <Adafruit_GFX.h>
    #include <Adafruit_SSD1306.h>
#endif

#if defined(ESP32) && defined(PIN_WS2812) && __has_include(<Adafruit_NeoPixel.h>)
    #define ENABLE_WS2812_LEDS 1
    #include <Adafruit_NeoPixel.h>
#else
    #define ENABLE_WS2812_LEDS 0
#endif

// Forward declaration
class ParkingLogic;

/**
 * ============================================================================
 * DONANIM SOYUTLAMA VE SÜRÜCÜ KATMANI (HARDWARE MANAGER) - KİŞİ A
 * ============================================================================
 *  - Gerçek RC522 SPI RFID/NFC Sürücüsü
 *  - 0.96" I2C OLED (128x64) Ekran Sürücüsü (Adafruit SSD1306)
 *  - Adım adım yumuşak servo kontrolü (SmoothBarrierServo)
 *  - 300 ms kararlılık (Debounce) filtresi
 *  - 8'li WS2812 LED tabela sürücüsü (Her slota 2 LED)
 *  - Gelişmiş Seri Port Debug & Kalibrasyon Komutları
 */

class HardwareManager {
public:
    HardwareManager();

    // Donanım başlatma (Pin modları, SPI, I2C, OLED, RC522)
    void init();

    // Mantık modülünü bağlama (Seri port komutlarından kart kaydetmek için)
    void setLogicReference(ParkingLogic* logic) { _logic = logic; }

    // Periyodik donanım güncellemesi (loop içinde sürekli çağrılır)
    void update(uint32_t nowMs);

    // ------------------------------------------------------------------------
    // SENSÖR & DOLULUK ARAYÜZÜ (HAL)
    // ------------------------------------------------------------------------
    bool isSlotPhysicallyOccupied(uint8_t slotId) const;

    // ------------------------------------------------------------------------
    // EYLEMCİLER (ACTUATORS)
    // ------------------------------------------------------------------------
    void setEntryBarrier(bool open, uint32_t nowMs);
    void setExitBarrier(bool open, uint32_t nowMs);
    void setWrongParkBuzzer(bool active, uint32_t nowMs);

    // Slot LED göstergesi
    void updateSlotLed(uint8_t slotId, SlotStatus status, uint32_t nowMs);

    // 0.96" OLED Ekran Arayüzü (Detaylı grafiksel durum ekranı)
    void updateDisplay(uint8_t freeSlots, bool wrongParkAlert, const SlotData* slots = nullptr, bool isApMode = true, const char* customMessage = nullptr);
    void updateDisplay(uint8_t freeSlots, bool wrongParkAlert, const char* customMessage) {
        updateDisplay(freeSlots, wrongParkAlert, nullptr, true, customMessage);
    }

    // RC522 Donanımsal veya Simüle Edilmiş NFC Kart Okuma
    bool checkNfcSwipe(char* outUid, size_t maxLen);

    // Telefon Web Arayüzünden veya Seri Porttan Simülasyon Tetikleyicileri
    void simulateSlot(uint8_t slotId, bool occupied);
    void simulateNfcCard(const char* uid);

    // Bariyer anlık açı ve durum bilgileri
    int getEntryBarrierAngle() const;
    int getExitBarrierAngle() const;
    bool isEntryBarrierOpen() const { return _entryServo.isOpen; }
    bool isExitBarrierOpen() const { return _exitServo.isOpen; }

private:
    ParkingLogic* _logic{nullptr};

    // Bloklamayan, adım adım yumuşak servo kontrol yapısı
    struct SmoothBarrierServo {
        uint8_t  pin{0};
        uint8_t  ledcChannel{0};
        uint8_t  pwmBits{12};
        int      currentAngle{SERVO_BARRIER_CLOSED_ANGLE};
        int      targetAngle{SERVO_BARRIER_CLOSED_ANGLE};
        uint32_t lastStepMs{0};
        uint32_t stepIntervalMs{20};
        bool     isOpen{false};
        uint32_t openedAtMs{0};
    #if defined(ESP8266)
        Servo    driver;
    #endif
    };

    SmoothBarrierServo _entryServo;
    SmoothBarrierServo _exitServo;

    // 4 Slot için sensör debounce verisi
    struct SlotDebounce {
        int      rawState{HIGH};
        int      stableState{HIGH};
        uint32_t lastDebounceTime{0};
        bool     forceSimulatedState{false};
        bool     simulatedOccupied{false};
    } _debounces[TOTAL_SLOTS];

    // Buzzer durum ve yanıp sönme zamanlayıcısı
    bool     _buzzerActive{false};
    uint32_t _lastBuzzerToggleMs{0};
    bool     _buzzerPinState{false};
    bool     _buzzerTestRunning{false};
    uint32_t _buzzerTestStartedMs{0};

    // Servo Test Bayrakları
    bool     _servoTestRunning{false};
    bool     _servoTestEntryOnly{false};
    bool     _servoTestExitOnly{false};
    uint32_t _servoTestStartedMs{0};

    // NFC Simülasyon ve tekrar okuma koruması (Cooldown)
    bool     _simulatedNfcCardRead{false};
    char     _simulatedCardUid[24]{0};
    char     _lastReadUid[24]{0};
    uint32_t _lastReadUidMs{0};

    // OLED ekran tazeleme zamanlayıcısı ve geçici öncelikli uyarı mesajı
    uint32_t _lastDisplayUpdateMs{0};
    bool     _flashToggle{false};
    char     _customDisplayMsg[24]{0};
    uint32_t _customDisplayUntilMs{0};
    bool     _hasCustomDisplayMsg{false};
    bool     _oledTestRunning{false};
    uint32_t _oledTestStartedMs{0};

#if ENABLE_RC522_RFID
    MFRC522 _mfrc522{PIN_RC522_SS, PIN_RC522_RST};
#endif

#if ENABLE_OLED_DISPLAY
    Adafruit_SSD1306 _display{OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, OLED_RESET_PIN};
    bool             _oledFound{false};
#endif

#if ENABLE_WS2812_LEDS
    Adafruit_NeoPixel _strip{WS2812_LED_COUNT, PIN_WS2812, NEO_GRB + NEO_KHZ800};
    uint32_t          _lastLedColors[WS2812_LED_COUNT]{0};
    bool              _ledDirty{false};
#endif

    // Dahili metodlar
    void _readSensors(uint32_t nowMs);
    void _handleSerialCommands();
    void _attachServo(SmoothBarrierServo& servo);
    void _writeServoAngle(SmoothBarrierServo& servo, int angle);
    void _stepBarrierServo(SmoothBarrierServo& servo, uint32_t nowMs);
    void _updateBarriers(uint32_t nowMs);
    void _updateBuzzer(uint32_t nowMs);
    uint8_t _getSlotPin(uint8_t slotId) const;
};
