#include "ParkingLogic.h"
#include "StorageManager.h"

ParkingLogic::ParkingLogic() {}

void ParkingLogic::init(GlobalParkingState* state, HardwareManager* hw, StorageManager* storage) {
    _state = state;
    _hw = hw;
    _storage = storage;

    // Slotları varsayılan başlangıç değerleriyle hazırla
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _state->slots[i].id = i + 1;
        _state->slots[i].status = SlotStatus::BOS;
        _state->slots[i].reservedAtMs = 0;
        _state->slots[i].assignedUid[0] = '\0';
        _state->slots[i].entryAuthorized = false;
        _state->slots[i].authorizedAtMs = 0;
        _state->slots[i].timeoutDurationMs = _state->config.demoMode ? 
            DEFAULT_RESERVATION_TIMEOUT_DEMO_MS : DEFAULT_RESERVATION_TIMEOUT_REAL_MS;
    }

    // Kalıcı hafızadan kayıtlı kartları ve ayarları yüklemeyi dene
    bool loadedFromStorage = false;
    if (_storage) {
        loadedFromStorage = _storage->loadAll(_state);
    }

    // Yalnızca ilk kurulumda (hafızada henüz kayıt yoksa) demo kartları kaydet
    if (!loadedFromStorage) {
        registerCard(AUTHORIZED_NFC_CARD_1, "Demo Surucu 1");
        registerCard(AUTHORIZED_NFC_CARD_2, "Demo Surucu 2");
        if (_storage) {
            _storage->saveCards(*_state);
            _storage->saveConfig(_state->config);
        }
    }

    _state->logs.add(EventType::INFO, 0, "Sistem baslatildi. Tum slotlar bos.", millis());
    Serial.println(F("[KISI A] ParkingLogic: Cekirdek Mantik ve FSM Baslatildi."));
}

bool ParkingLogic::registerCard(const char* uid, const char* ownerName) {
    if (!_state || !uid || strlen(uid) == 0) return false;

    // Kart zaten kayıtlı mı kontrol et
    for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
        if (strcmp(_state->registeredCards[i].uid, uid) == 0) {
            if (ownerName && strlen(ownerName) > 0) {
                strncpy(_state->registeredCards[i].ownerName, ownerName, sizeof(_state->registeredCards[i].ownerName) - 1);
                _state->registeredCards[i].ownerName[sizeof(_state->registeredCards[i].ownerName) - 1] = '\0';
                if (_storage) {
                    _storage->saveCards(*_state);
                }
            }
            return true;
        }
    }

    if (_state->registeredCardCount >= MAX_REGISTERED_CARDS) {
        Serial.println(F("[KART KAYIT HATA] Maksimum kayitli kart limitine ulasildi!"));
        return false;
    }

    RegisteredCard& card = _state->registeredCards[_state->registeredCardCount];
    strncpy(card.uid, uid, sizeof(card.uid) - 1);
    card.uid[sizeof(card.uid) - 1] = '\0';

    if (ownerName && strlen(ownerName) > 0) {
        strncpy(card.ownerName, ownerName, sizeof(card.ownerName) - 1);
        card.ownerName[sizeof(card.ownerName) - 1] = '\0';
    } else {
        snprintf(card.ownerName, sizeof(card.ownerName), "Surucu %u", _state->registeredCardCount + 1);
    }
    card.assignedSlotId = 0;
    _state->registeredCardCount++;

    if (_storage) {
        _storage->saveCards(*_state);
    }

    Serial.print(F("[KART KAYDEDILDI] UID: "));
    Serial.print(card.uid);
    Serial.print(F(" | Sahip: "));
    Serial.println(card.ownerName);
    return true;
}

bool ParkingLogic::removeCard(const char* uid) {
    if (!_state || !uid || strlen(uid) == 0) return false;

    int foundIndex = -1;
    for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
        if (strcmp(_state->registeredCards[i].uid, uid) == 0) {
            foundIndex = i;
            break;
        }
    }

    if (foundIndex < 0) {
        Serial.print(F("[KART SILME RET] Kart bulunamadi: "));
        Serial.println(uid);
        return false;
    }

    uint8_t assignedSlot = _state->registeredCards[foundIndex].assignedSlotId;
    if (assignedSlot >= 1 && assignedSlot <= TOTAL_SLOTS) {
        if (_state->slots[assignedSlot - 1].status == SlotStatus::REZERVE) {
            // Silinen karta bağlı aktif rezervasyonu da iptal et
            cancelReservation(assignedSlot, millis());
        } else {
            _state->slots[assignedSlot - 1].assignedUid[0] = '\0';
        }
    }

    // Kart listesinde silinen kartı kaydırarak listeden çıkar
    for (uint8_t i = (uint8_t)foundIndex; i < _state->registeredCardCount - 1; i++) {
        _state->registeredCards[i] = _state->registeredCards[i + 1];
    }
    _state->registeredCardCount--;
    memset(&_state->registeredCards[_state->registeredCardCount], 0, sizeof(RegisteredCard));

    if (_storage) {
        _storage->saveCards(*_state);
    }

    char logMsg[48];
    snprintf(logMsg, sizeof(logMsg), "Kart silindi: %s", uid);
    _state->logs.add(EventType::INFO, 0, logMsg, millis());

    Serial.print(F("[KART SILINDI] "));
    Serial.println(uid);
    return true;
}

void ParkingLogic::update(uint32_t nowMs) {
    if (!_state || !_hw) return;

    // 1. NFC Okuma Denetimi
    char uidBuffer[24];
    if (_hw->checkNfcSwipe(uidBuffer, sizeof(uidBuffer))) {
        processNfcCard(uidBuffer, nowMs);
    }

    // 2. Her Slot için Durum Makinesini (FSM) Çalıştır
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _updateSlotStateMachine(i, nowMs);
    }

    // 3. Yanlış Park Alarmlarını ve Buzzer'ı Güncelle
    _checkWrongParkAlarms(nowMs);

    // 4. Eylemcileri ve Ekranı Senkronize Et
    _syncActuators(nowMs);
}

const char* ParkingLogic::reserveResultToMessage(ReserveResult res) {
    switch (res) {
        case ReserveResult::OK:             return "Rezervasyon basarili!";
        case ReserveResult::INVALID_SLOT:   return "Gecersiz slot numarasi!";
        case ReserveResult::SLOT_NOT_FREE:  return "Slot su an bos degil!";
        case ReserveResult::CARD_BUSY:      return "Bu kart baska bir slota atanmis!";
        case ReserveResult::CARD_NOT_FOUND: return "Secilen kart sistemde kayitli degil!";
        case ReserveResult::NO_FREE_CARD:   return "Bosta kayitli kart yok! Once yeni kart ekleyin.";
        default:                            return "Rezervasyon yapilamadi!";
    }
}

ReserveResult ParkingLogic::reserveSlotWithResult(uint8_t slotId, uint32_t nowMs, const char* assignedCardUid) {
    if (!_state || slotId < 1 || slotId > TOTAL_SLOTS) return ReserveResult::INVALID_SLOT;

    SlotData& slot = _state->slots[slotId - 1];

    // Yalnızca BOŞ olan yerler rezerve edilebilir
    if (slot.status != SlotStatus::BOS) {
        Serial.print(F("[REZERVASYON RET] Slot "));
        Serial.print(slotId);
        Serial.println(F(" bos degil, rezerve edilemez."));
        return ReserveResult::SLOT_NOT_FREE;
    }

    // Kart Eşleştirme ve Dinamik Havuz Kontrolü
    int matchedCardIdx = -1;
    bool explicitCard = (assignedCardUid && strlen(assignedCardUid) > 0);
    if (explicitCard) {
        for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
            if (strcmp(_state->registeredCards[i].uid, assignedCardUid) == 0) {
                if (_state->registeredCards[i].assignedSlotId > 0 && _state->registeredCards[i].assignedSlotId != slotId) {
                    Serial.print(F("[REZERVASYON RET] Kart zaten baska bir slota atanmis: Slot "));
                    Serial.println(_state->registeredCards[i].assignedSlotId);
                    return ReserveResult::CARD_BUSY;
                }
                matchedCardIdx = i;
                break;
            }
        }
        if (matchedCardIdx < 0) {
            Serial.println(F("[REZERVASYON RET] Secilen kart sistemde kayitli degil!"));
            return ReserveResult::CARD_NOT_FOUND;
        }
    } else {
        // Belirtilmediyse boştaki ilk kayıtlı kartı otomatik ata
        for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
            if (_state->registeredCards[i].assignedSlotId == 0) {
                matchedCardIdx = i;
                break;
            }
        }
        if (matchedCardIdx < 0) {
            Serial.println(F("[REZERVASYON RET] Bosta kayitli kart yok!"));
            return ReserveResult::NO_FREE_CARD;
        }
    }

    slot.status = SlotStatus::REZERVE;
    slot.reservedAtMs = nowMs;
    slot.timeoutDurationMs = (_state->config.timeoutSeconds * 1000);
    slot.entryAuthorized = false;
    slot.authorizedAtMs = 0;

    strncpy(slot.assignedUid, _state->registeredCards[matchedCardIdx].uid, sizeof(slot.assignedUid) - 1);
    slot.assignedUid[sizeof(slot.assignedUid) - 1] = '\0';
    _state->registeredCards[matchedCardIdx].assignedSlotId = slotId;

    char msg[48];
    snprintf(msg, sizeof(msg), "Slot %u rezerve edildi (%lus, Kart: %s)", 
             slotId, (unsigned long)_state->config.timeoutSeconds, slot.assignedUid);
    _state->logs.add(EventType::RESERVATION, slotId, msg, nowMs);
    _state->stats.totalReservations++;

    Serial.print(F("[REZERVASYON ONAY] "));
    Serial.println(msg);
    return ReserveResult::OK;
}

bool ParkingLogic::cancelReservation(uint8_t slotId, uint32_t nowMs) {
    if (!_state || slotId < 1 || slotId > TOTAL_SLOTS) return false;

    SlotData& slot = _state->slots[slotId - 1];

    if (slot.status != SlotStatus::REZERVE) {
        return false;
    }

    _releaseCardForSlot(slotId);

    slot.status = SlotStatus::BOS;
    slot.reservedAtMs = 0;
    slot.assignedUid[0] = '\0';
    slot.entryAuthorized = false;
    slot.authorizedAtMs = 0;

    char msg[48];
    snprintf(msg, sizeof(msg), "Slot %u rezervasyonu iptal edildi", slotId);
    _state->logs.add(EventType::CANCELLATION, slotId, msg, nowMs);

    Serial.println(msg);
    return true;
}

void ParkingLogic::updateConfig(uint32_t timeoutSeconds, bool demoMode) {
    if (!_state) return;

    _state->config.timeoutSeconds = timeoutSeconds > 0 ? timeoutSeconds : 20;
    _state->config.demoMode = demoMode;

    if (_storage) {
        _storage->saveConfig(_state->config);
    }

    char msg[48];
    snprintf(msg, sizeof(msg), "Ayar: Demo=%s, Sure=%lus", demoMode ? "1" : "0", (unsigned long)timeoutSeconds);
    _state->logs.add(EventType::INFO, 0, msg, millis());

    Serial.print(F("[AYAR GUNCELLENDI] "));
    Serial.println(msg);
}

bool ParkingLogic::processNfcCard(const char* uid, uint32_t nowMs) {
    if (!_state || !_hw || !uid) return false;

    Serial.print(F("[NFC OKUNDU] Kart UID: "));
    Serial.println(uid);

    // 1. Bu karta atanmış aktif bir REZERVE slot var mı kontrol et (Master key yok; her kart kendi slotunu açar)
    uint8_t matchedSlotId = 0;
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        if (_state->slots[i].status == SlotStatus::REZERVE &&
            _state->slots[i].assignedUid[0] != '\0' &&
            strcmp(_state->slots[i].assignedUid, uid) == 0) {
            matchedSlotId = _state->slots[i].id;
            break;
        }
    }

    // 2. Eğer rezerve slot eşleşmesi varsa (Otopark dolu olsa dahi) o slota giriş izni ver
    if (matchedSlotId > 0) {
        SlotData& matchedSlot = _state->slots[matchedSlotId - 1];
        matchedSlot.entryAuthorized = true;
        matchedSlot.authorizedAtMs = nowMs;

        char msg[48];
        snprintf(msg, sizeof(msg), "NFC Onay: Rezerve Kart! Slot %u acildi", matchedSlotId);
        _state->logs.add(EventType::ENTRY_ALLOWED, matchedSlotId, msg, nowMs);

        _hw->setEntryBarrier(true, nowMs);
        _state->entryBarrierOpen = true;
        return true;
    }

    // 3. Kenar Durumu: Otopark Tam Dolu mu?
    if (_state->isFull()) {
        _state->logs.add(EventType::ENTRY_DENIED, 0, "Giris Red: Otopark Tamamen DOLU!", nowMs);
        _hw->updateDisplay(0, false, _state->slots, _state->isApMode, "OTOPARK DOLU!");
        Serial.println(F("[NFC RET] Otopark tamamen DOLU! Rezervasyonsuz arac giremez, bariyer acilmadi."));
        return false;
    }

    // 4. Rezerve yeri yok ama otoparkta boş yer var: Kayıtlı kart havuzunda var mı?
    bool isRegistered = false;
    for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
        if (strcmp(_state->registeredCards[i].uid, uid) == 0) {
            isRegistered = true;
            break;
        }
    }

    if (isRegistered) {
        _state->logs.add(EventType::ENTRY_ALLOWED, 0, "Yetkili Kart: Bos yere giris izni", nowMs);
        _hw->setEntryBarrier(true, nowMs);
        _state->entryBarrierOpen = true;
        return true;
    }

    // 5. Kayıtsız yetkisiz kart
    _state->logs.add(EventType::ENTRY_DENIED, 0, "Yetkisiz NFC Kart Reddedildi!", nowMs);
    _hw->updateDisplay(_state->getFreeSlotCount(), false, _state->slots, _state->isApMode, "YETKISIZ KART!");
    Serial.println(F("[NFC RET] Kayitsiz yetkisiz kart!"));
    return false;
}

// ----------------------------------------------------------------------------
// DURUM MAKİNESİ (FINITE STATE MACHINE) İÇ ADIMLARI
// ----------------------------------------------------------------------------

void ParkingLogic::_releaseCardForSlot(uint8_t slotId) {
    if (!_state || slotId < 1 || slotId > TOTAL_SLOTS) return;
    for (uint8_t i = 0; i < _state->registeredCardCount; i++) {
        if (_state->registeredCards[i].assignedSlotId == slotId) {
            _state->registeredCards[i].assignedSlotId = 0;
        }
    }
}

void ParkingLogic::_updateSlotStateMachine(uint8_t slotIndex, uint32_t nowMs) {
    SlotData& slot = _state->slots[slotIndex];
    bool physicallyOccupied = _hw->isSlotPhysicallyOccupied(slot.id);

    switch (slot.status) {
        // --------------------------------------------------------------------
        // DURUM 1: BOS (Yeşil)
        // --------------------------------------------------------------------
        case SlotStatus::BOS: {
            if (physicallyOccupied) {
                // Araç doğrudan boş yere park etti (Rezervasyonsuz normal giriş)
                slot.status = SlotStatus::DOLU;
                _state->stats.totalParked++;
                char msg[48];
                snprintf(msg, sizeof(msg), "Slot %u dogrudan park edildi", slot.id);
                _state->logs.add(EventType::PARKED, slot.id, msg, nowMs);
                Serial.println(msg);
            }
            break;
        }

        // --------------------------------------------------------------------
        // DURUM 2: REZERVE (Sarı / Geri Sayım)
        // --------------------------------------------------------------------
        case SlotStatus::REZERVE: {
            // A) NFC Onay Toleransı Kontrolü (15 sn içinde park edilmezse yetkiyi düşür)
            if (slot.entryAuthorized && (nowMs - slot.authorizedAtMs > NFC_AUTH_HOLD_TIMEOUT_MS)) {
                slot.entryAuthorized = false;
                slot.authorizedAtMs = 0;
                char msg[48];
                snprintf(msg, sizeof(msg), "Slot %u: NFC giris suresi (15s) doldu!", slot.id);
                _state->logs.add(EventType::INFO, slot.id, msg, nowMs);
                Serial.println(msg);
            }

            // B) Rezervasyon Genel Zaman Aşımı Kontrolü
            uint32_t elapsed = nowMs - slot.reservedAtMs;
            if (elapsed >= slot.timeoutDurationMs) {
                slot.status = SlotStatus::BOS;
                slot.reservedAtMs = 0;
                slot.assignedUid[0] = '\0';
                slot.entryAuthorized = false;
                slot.authorizedAtMs = 0;
                _releaseCardForSlot(slot.id);

                _state->stats.totalTimeouts++;
                char msg[48];
                snprintf(msg, sizeof(msg), "Slot %u rezervasyon suresi DOLDU!", slot.id);
                _state->logs.add(EventType::TIMEOUT, slot.id, msg, nowMs);
                Serial.println(msg);
                break;
            }

            // C) Fiziksel Araç Geldi mi?
            if (physicallyOccupied) {
                // Bu araç NFC ile 15 sn içinde doğrulanmış rezerve araç mı?
                if (slot.entryAuthorized) {
                    // Beklenen araç başarıyla park etti
                    slot.status = SlotStatus::DOLU;
                    slot.entryAuthorized = false;
                    slot.authorizedAtMs = 0;
                    _state->stats.totalParked++;

                    char msg[48];
                    snprintf(msg, sizeof(msg), "Slot %u rezerve arac park etti", slot.id);
                    _state->logs.add(EventType::PARKED, slot.id, msg, nowMs);
                    Serial.println(msg);
                } else {
                    // İZİNSİZ / YANLIŞ PARK! (Bariyerden kart okutmadan veya başka araç girdi)
                    slot.status = SlotStatus::YANLIS_PARK;
                    _state->stats.totalWrongParks++;

                    char msg[48];
                    snprintf(msg, sizeof(msg), "ALARM: Slot %u izinsiz/yanlis park!", slot.id);
                    _state->logs.add(EventType::WRONG_PARK_ALERT, slot.id, msg, nowMs);
                    Serial.println(msg);
                }
            }
            break;
        }

        // --------------------------------------------------------------------
        // DURUM 3: DOLU (Kırmızı)
        // --------------------------------------------------------------------
        case SlotStatus::DOLU: {
            if (!physicallyOccupied) {
                // Araç ayrıldı, slot boşaldı ve bağlı kart tekrar serbest bırakıldı
                slot.status = SlotStatus::BOS;
                slot.reservedAtMs = 0;
                slot.assignedUid[0] = '\0';
                slot.entryAuthorized = false;
                slot.authorizedAtMs = 0;
                _releaseCardForSlot(slot.id);

                char msg[48];
                snprintf(msg, sizeof(msg), "Slot %u araci ayrildi, yer bos", slot.id);
                _state->logs.add(EventType::EXITED, slot.id, msg, nowMs);
                Serial.println(msg);

                // Çıkış bariyerini tetikle
                _hw->setExitBarrier(true, nowMs);
                _state->exitBarrierOpen = true;
            }
            break;
        }

        // --------------------------------------------------------------------
        // DURUM 4: YANLIS_PARK (Alarm / Flaş)
        // --------------------------------------------------------------------
        case SlotStatus::YANLIS_PARK: {
            if (!physicallyOccupied) {
                // Hatalı araç ayrıldı
                uint32_t elapsed = nowMs - slot.reservedAtMs;
                if (elapsed < slot.timeoutDurationMs) {
                    // Rezervasyon süresi henüz bitmediyse tekrar REZERVE durumuna dön
                    slot.status = SlotStatus::REZERVE;
                    char msg[48];
                    snprintf(msg, sizeof(msg), "Slot %u hatali arac ayrildi, rezerve devam", slot.id);
                    _state->logs.add(EventType::INFO, slot.id, msg, nowMs);
                    Serial.println(msg);
                } else {
                    // Rezervasyon süresi geçmişse BOS durumuna dön ve bağlı kartı serbest bırak
                    slot.status = SlotStatus::BOS;
                    slot.reservedAtMs = 0;
                    slot.assignedUid[0] = '\0';
                    slot.entryAuthorized = false;
                    slot.authorizedAtMs = 0;
                    _releaseCardForSlot(slot.id);
                    char msg[48];
                    snprintf(msg, sizeof(msg), "Slot %u hatali arac ayrildi, yer bosa dustu", slot.id);
                    _state->logs.add(EventType::INFO, slot.id, msg, nowMs);
                    Serial.println(msg);
                }
            }
            break;
        }
    }
}

void ParkingLogic::_checkWrongParkAlarms(uint32_t nowMs) {
    bool anyWrongPark = false;
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        if (_state->slots[i].status == SlotStatus::YANLIS_PARK) {
            anyWrongPark = true;
            break;
        }
    }

    _state->hasWrongParkAlert = anyWrongPark;
    _hw->setWrongParkBuzzer(anyWrongPark, nowMs);
}

void ParkingLogic::_syncActuators(uint32_t nowMs) {
    _state->entryBarrierOpen = _hw->isEntryBarrierOpen();
    _state->exitBarrierOpen  = _hw->isExitBarrierOpen();

    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _hw->updateSlotLed(_state->slots[i].id, _state->slots[i].status, nowMs);
    }
    _hw->updateDisplay(_state->getFreeSlotCount(), _state->hasWrongParkAlert, _state->slots, _state->isApMode, nullptr);
}

