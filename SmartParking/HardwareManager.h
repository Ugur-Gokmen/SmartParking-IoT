#pragma once

#include <Arduino.h>
#include "Config.h"
#include "State.h"

/**
 * ============================================================================
 * DONANIM SOYUTLAMA KATMANI (HARDWARE MANAGER - HAL) - KİŞİ A
 * ============================================================================
 * Bu sınıf fiziksel parçaları (veya simülasyonunu) mantıksal sistemden ayırır.
 * 
 * Özellikler:
 *  - 2 saniyelik kararlılık (Debounce) filtresi.
 *  - Parçalar gelene kadar Seri Port simülasyonu ("PARK 1", "LEAVE 1", "CARD").
 *  - Jumper kablo ile GND'ye temas simülasyonu (INPUT_PULLUP).
 *  - Bloklamayan (millis tabanlı) servo açma/kapama ve buzzer kontrolü.
 */

class HardwareManager {
public:
    HardwareManager();

    // Donanım başlatma (Pin modları, haberleşme)
    void init();

    // Periyodik donanım güncellemesi (loop içinde sürekli çağrılır)
    void update(uint32_t nowMs);

    // ------------------------------------------------------------------------
    // SENSÖR & DOLULUK ARAYÜZÜ (HAL)
    // ------------------------------------------------------------------------
    /**
     * @brief Slot üzerinde fiziksel bir aracın var olup olmadığını döner.
     * 2 saniye kararlı okuma filtresinden (debounce) geçmiş değeri verir.
     * @param slotId 1 .. TOTAL_SLOTS
     */
    bool isSlotPhysicallyOccupied(uint8_t slotId) const;

    // ------------------------------------------------------------------------
    // EYLEMCİLER (ACTUATORS)
    // ------------------------------------------------------------------------
    void setEntryBarrier(bool open, uint32_t nowMs);
    void setExitBarrier(bool open, uint32_t nowMs);
    void setWrongParkBuzzer(bool active, uint32_t nowMs);

    // Slot LED göstergesi (Duruma göre yeşil/sarı/kırmızı)
    void updateSlotLed(uint8_t slotId, SlotStatus status, uint32_t nowMs);

    // OLED ekran bilgilendirmesi
    void updateDisplay(uint8_t freeSlots, bool wrongParkAlert);

    // Simüle edilmiş veya donanımsal NFC kart okundu mu?
    bool checkNfcSwipe(char* outUid, size_t maxLen);

    // Telefon Web Arayüzünden veya Seri Porttan Simülasyon Tetikleyicileri
    void simulateSlot(uint8_t slotId, bool occupied);
    void simulateNfcCard(const char* uid);

private:
    // 4 Slot için sensör debounce verisi
    struct SlotDebounce {
        int      rawState{HIGH};
        int      stableState{HIGH};
        uint32_t lastDebounceTime{0};
        bool     forceSimulatedState{false}; // Seri port simülasyonu için
        bool     simulatedOccupied{false};
    } _debounces[TOTAL_SLOTS];

    // Bariyer zamanlayıcıları
    bool     _entryBarrierOpen{false};
    uint32_t _entryBarrierOpenedAtMs{0};

    bool     _exitBarrierOpen{false};
    uint32_t _exitBarrierOpenedAtMs{0};

    // Buzzer durum ve yanıp sönme (blink) zamanlayıcısı
    bool     _buzzerActive{false};
    uint32_t _lastBuzzerToggleMs{0};
    bool     _buzzerPinState{false};

    // NFC Simülasyon bayrağı
    bool     _simulatedNfcCardRead{false};
    char     _simulatedCardUid[16]{0};

    // Dahili metodlar
    void _readSensors(uint32_t nowMs);
    void _handleSerialCommands();
    void _updateBarriers(uint32_t nowMs);
    void _updateBuzzer(uint32_t nowMs);
    uint8_t _getSlotPin(uint8_t slotId) const;
};
