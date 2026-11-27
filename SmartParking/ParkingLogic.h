#pragma once

#include <Arduino.h>
#include "State.h"
#include "HardwareManager.h"

// Forward declaration
class StorageManager;

/**
 * ============================================================================
 * PARK ÇEKİRDEK MANTIĞI & DURUM MAKİNESİ (PARKING LOGIC) - KİŞİ A
 * ============================================================================
 * Bu sınıf tüm durum geçişlerini (FSM), zaman aşımı sayaçlarını,
 * yanlış park alarmlarını ve NFC giriş doğrulamasını yönetir.
 * 
 * Kesinlikle bloklayıcı delay() içermez, tamamen millis() tabanlıdır.
 */

class ParkingLogic {
public:
    ParkingLogic();

    // Çekirdek mantığı başlatır ve referansları bağlar
    void init(GlobalParkingState* state, HardwareManager* hw, StorageManager* storage = nullptr);

    // Her döngüde (loop) durum makinesini günceller
    void update(uint32_t nowMs);

    // ------------------------------------------------------------------------
    // API VE ETKİLEŞİM İŞLEYİCİLERİ
    // ------------------------------------------------------------------------
    bool reserveSlot(uint8_t slotId, uint32_t nowMs, const char* assignedCardUid = nullptr);
    bool cancelReservation(uint8_t slotId, uint32_t nowMs);
    void updateConfig(uint32_t timeoutSeconds, bool demoMode);
    bool registerCard(const char* uid, const char* ownerName);
    bool removeCard(const char* uid);
    
    // NFC Kart doğrulama ve giriş kararı (Edge case: Dolu otopark koruması)
    bool processNfcCard(const char* uid, uint32_t nowMs);

private:
    GlobalParkingState* _state{nullptr};
    HardwareManager*    _hw{nullptr};
    StorageManager*     _storage{nullptr};

    // NFC ile giriş yapmış ve park etmeyi bekleyen rezerve slot ID'si (1..4, 0 ise yok)
    uint8_t             _authorizedPendingSlot{0};
    uint32_t            _authorizedPendingAtMs{0};

    // Dahili Durum Makinesi adımları
    void _updateSlotStateMachine(uint8_t slotIndex, uint32_t nowMs);
    void _checkWrongParkAlarms(uint32_t nowMs);
    void _syncActuators(uint32_t nowMs);
};

