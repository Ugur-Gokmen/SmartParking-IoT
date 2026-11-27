#pragma once

#include <Arduino.h>
#include "Config.h"
#include "State.h"

#if ENABLE_RC522_RFID
    #include <SPI.h>
    #include <MFRC522.h>
#endif

#if ENABLE_OLED_DISPLAY
    #include <Wire.h>
    #include <Adafruit_GFX.h>
    #include <Adafruit_SSD1306.h>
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
 *  - 2 saniyelik kararlılık (Debounce) filtresi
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

    // Bariyer anlık açı bilgileri
    int getEntryBarrierAngle() const;
    int getExitBarrierAngle() const;

private:
    ParkingLogic* _logic{nullptr};

    // Bloklamayan, adım adım yumuşak servo kontrol yapısı
    struct SmoothBarrierServo {
        uint8_t  pin{0};
        int      currentAngle{SERVO_BARRIER_CLOSED_ANGLE};
        int      targetAngle{SERVO_BARRIER_CLOSED_ANGLE};
        uint32_t lastStepMs{0};
        uint32_t stepIntervalMs{20};
        bool     isOpen{false};
        uint32_t openedAtMs{0};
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

    // Servo Test Bayrağı
    bool     _servoTestRunning{false};
    uint32_t _servoTestStartedMs{0};

    // NFC Simülasyon bayrağı
    bool     _simulatedNfcCardRead{false};
    char     _simulatedCardUid[16]{0};

    // OLED ekran tazeleme zamanlayıcısı
    uint32_t _lastDisplayUpdateMs{0};
    bool     _flashToggle{false};

#if ENABLE_RC522_RFID
    MFRC522 _mfrc522{PIN_RC522_SS, PIN_RC522_RST};
#endif

#if ENABLE_OLED_DISPLAY
    Adafruit_SSD1306 _display{OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, OLED_RESET_PIN};
    bool             _oledFound{false};
#endif

    // Dahili metodlar
    void _readSensors(uint32_t nowMs);
    void _handleSerialCommands();
    void _updateBarriers(uint32_t nowMs);
    void _updateBuzzer(uint32_t nowMs);
    uint8_t _getSlotPin(uint8_t slotId) const;
};
