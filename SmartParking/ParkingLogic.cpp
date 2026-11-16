#include "ParkingLogic.h"

ParkingLogic::ParkingLogic() {}

void ParkingLogic::init(GlobalParkingState* state, HardwareManager* hw) {
    _state = state;
    _hw = hw;

    // Slotları varsayılan başlangıç değerleriyle hazırla
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _state->slots[i].id = i + 1;
        _state->slots[i].status = SlotStatus::BOS;
        _state->slots[i].reservedAtMs = 0;
        _state->slots[i].timeoutDurationMs = _state->config.demoMode ? 
            DEFAULT_RESERVATION_TIMEOUT_DEMO_MS : DEFAULT_RESERVATION_TIMEOUT_REAL_MS;
    }

    _state->logs.add(EventType::INFO, 0, "Sistem baslatildi. Tum slotlar bos.", millis());
    Serial.println(F("[KISI A] ParkingLogic: Cekirdek Mantik ve FSM Baslatildi."));
}

void ParkingLogic::update(uint32_t nowMs) {
    if (!_state || !_hw) return;

    // 1. NFC Okuma Denetimi
    char uidBuffer[16];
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

bool ParkingLogic::reserveSlot(uint8_t slotId, uint32_t nowMs, const char* assignedCardUid) {
    if (!_state || slotId < 1 || slotId > TOTAL_SLOTS) return false;

    SlotData& slot = _state->slots[slotId - 1];

    // Yalnızca BOŞ olan yerler rezerve edilebilir
    if (slot.status != SlotStatus::BOS) {
        Serial.print(F("[REZERVASYON RET] Slot "));
        Serial.print(slotId);
        Serial.println(F(" bos degil, rezerve edilemez."));
        return false;
    }

    slot.status = SlotStatus::REZERVE;
    slot.reservedAtMs = nowMs;
    slot.timeoutDurationMs = (_state->config.timeoutSeconds * 1000);

    // Kart Eşleştirme: Eğer özel bir kart belirtilmemişse, demo kartları slota göre eşleştir
    if (assignedCardUid && strlen(assignedCardUid) > 0) {
        strncpy(slot.assignedUid, assignedCardUid, sizeof(slot.assignedUid) - 1);
        slot.assignedUid[sizeof(slot.assignedUid) - 1] = '\0';
    } else {
        if (slotId == 1) {
            strncpy(slot.assignedUid, AUTHORIZED_NFC_CARD_1, sizeof(slot.assignedUid) - 1);
        } else if (slotId == 2) {
            strncpy(slot.assignedUid, AUTHORIZED_NFC_CARD_2, sizeof(slot.assignedUid) - 1);
        } else {
            strncpy(slot.assignedUid, AUTHORIZED_NFC_UID_DEMO, sizeof(slot.assignedUid) - 1);
        }
        slot.assignedUid[sizeof(slot.assignedUid) - 1] = '\0';
    }

    char msg[48];
    snprintf(msg, sizeof(msg), "Slot %u rezerve edildi (%lus, Kart: %s)", 
             slotId, (unsigned long)_state->config.timeoutSeconds, slot.assignedUid);
    _state->logs.add(EventType::RESERVATION, slotId, msg, nowMs);

    Serial.print(F("[REZERVASYON ONAY] "));
    Serial.println(msg);
    return true;
}

bool ParkingLogic::cancelReservation(uint8_t slotId, uint32_t nowMs) {
    if (!_state || slotId < 1 || slotId > TOTAL_SLOTS) return false;

    SlotData& slot = _state->slots[slotId - 1];

    if (slot.status != SlotStatus::REZERVE) {
        return false;
    }

    slot.status = SlotStatus::BOS;
    slot.reservedAtMs = 0;
    slot.assignedUid[0] = '\0';

    if (_authorizedPendingSlot == slotId) {
        _authorizedPendingSlot = 0;
    }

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

    // 1. Bu karta atanmış aktif bir REZERVE slot var mı kontrol et
    uint8_t matchedSlotId = 0;
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        if (_state->slots[i].status == SlotStatus::REZERVE) {
            if (strcmp(_state->slots[i].assignedUid, uid) == 0 || strcmp(uid, AUTHORIZED_NFC_UID_DEMO) == 0) {
                matchedSlotId = _state->slots[i].id;
                break;
            }
        }
    }

    // 2. Eğer rezerve slot eşleşmesi varsa giriş izni ver
    if (matchedSlotId > 0) {
        _authorizedPendingSlot = matchedSlotId;
        _authorizedPendingAtMs = nowMs;
        
        char msg[48];
        snprintf(msg, sizeof(msg), "NFC Onay: Kart dogrulandi! Slot %u acildi", matchedSlotId);
        _state->logs.add(EventType::ENTRY_ALLOWED, matchedSlotId, msg, nowMs);
        
        _hw->setEntryBarrier(true, nowMs);
        _state->entryBarrierOpen = true;
        return true;
    }

    // 3. Rezerve yeri yoksa: Sistemde bilinen geçerli bir kart mı? (Rezervasyonsuz misafir girişi)
    bool isKnownCard = (strcmp(uid, AUTHORIZED_NFC_UID_DEMO) == 0 ||
                        strcmp(uid, AUTHORIZED_NFC_CARD_1) == 0 ||
                        strcmp(uid, AUTHORIZED_NFC_CARD_2) == 0);

    if (isKnownCard && _state->getFreeSlotCount() > 0) {
        _authorizedPendingSlot = 0; // Herhangi bir rezerve slota izin vermiyoruz
        _state->logs.add(EventType::ENTRY_ALLOWED, 0, "Yetkili Kart: Bos yere giris izni", nowMs);
        _hw->setEntryBarrier(true, nowMs);
        _state->entryBarrierOpen = true;
        return true;
    }

    // 4. Eşleşmeyen / yetkisiz kart veya otopark tamamen dolu
    _state->logs.add(EventType::ENTRY_DENIED, 0, "Yetkisiz Kart veya Yer Yok!", nowMs);
    Serial.println(F("[NFC RET] Gecersiz kart veya otopark dolu!"));
    return false;
}

// ----------------------------------------------------------------------------
// DURUM MAKİNESİ (FINITE STATE MACHINE) İÇ ADIMLARI
// ----------------------------------------------------------------------------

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
            if (_authorizedPendingSlot == slot.id && (nowMs - _authorizedPendingAtMs > NFC_AUTH_HOLD_TIMEOUT_MS)) {
                _authorizedPendingSlot = 0;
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
                if (_authorizedPendingSlot == slot.id) {
                    _authorizedPendingSlot = 0;
                }

                char msg[48];
                snprintf(msg, sizeof(msg), "Slot %u rezervasyon suresi DOLDU!", slot.id);
                _state->logs.add(EventType::TIMEOUT, slot.id, msg, nowMs);
                Serial.println(msg);
                break;
            }

            // C) Fiziksel Araç Geldi mi?
            if (physicallyOccupied) {
                // Bu araç NFC ile 15 sn içinde doğrulanmış rezerve araç mı?
                if (_authorizedPendingSlot == slot.id) {
                    // Beklenen araç başarıyla park etti
                    slot.status = SlotStatus::DOLU;
                    _authorizedPendingSlot = 0;

                    char msg[48];
                    snprintf(msg, sizeof(msg), "Slot %u rezerve arac park etti", slot.id);
                    _state->logs.add(EventType::PARKED, slot.id, msg, nowMs);
                    Serial.println(msg);
                } else {
                    // İZİNSİZ / YANLIŞ PARK! (Bariyerden kart okutmadan veya başka araç girdi)
                    slot.status = SlotStatus::YANLIS_PARK;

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
                // Araç ayrıldı, slot boşaldı
                slot.status = SlotStatus::BOS;
                slot.reservedAtMs = 0;
                slot.assignedUid[0] = '\0';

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
                    // Rezervasyon süresi geçmişse BOS durumuna dön
                    slot.status = SlotStatus::BOS;
                    slot.reservedAtMs = 0;
                    slot.assignedUid[0] = '\0';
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
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _hw->updateSlotLed(_state->slots[i].id, _state->slots[i].status, nowMs);
    }
    _hw->updateDisplay(_state->getFreeSlotCount(), _state->hasWrongParkAlert);
}

