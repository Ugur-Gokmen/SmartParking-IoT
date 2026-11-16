#include "HardwareManager.h"

HardwareManager::HardwareManager() {
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        _debounces[i].rawState = HIGH;
        _debounces[i].stableState = HIGH;
        _debounces[i].lastDebounceTime = 0;
        _debounces[i].forceSimulatedState = false;
        _debounces[i].simulatedOccupied = false;
    }

    _entryServo.pin = PIN_SERVO_ENTRY;
    _entryServo.currentAngle = SERVO_BARRIER_CLOSED_ANGLE;
    _entryServo.targetAngle = SERVO_BARRIER_CLOSED_ANGLE;
    _entryServo.stepIntervalMs = 25; // 25ms'de bir 2 derece yumuşak iniş

    _exitServo.pin = PIN_SERVO_EXIT;
    _exitServo.currentAngle = SERVO_BARRIER_CLOSED_ANGLE;
    _exitServo.targetAngle = SERVO_BARRIER_CLOSED_ANGLE;
    _exitServo.stepIntervalMs = 25;
}

void HardwareManager::init() {
    // Slot pinleri - Breadboard'da jumper ile test edebilmek için INPUT_PULLUP
    for (uint8_t i = 1; i <= TOTAL_SLOTS; i++) {
        uint8_t pin = _getSlotPin(i);
        pinMode(pin, INPUT_PULLUP);
    }

    // Buzzer pini
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    // Bariyer servo pinleri (Giriş / Çıkış)
    pinMode(PIN_SERVO_ENTRY, OUTPUT);
    pinMode(PIN_SERVO_EXIT, OUTPUT);

    Serial.println(F("\n=================================================="));
    Serial.println(F(" [KISI A] HardwareManager: Donanim / HAL Baslatildi"));
#if SIMULATION_MODE
    Serial.println(F(" >> MOD: SIMULASYON AKTIF"));
    Serial.println(F(" >> Jumper Kablo: D1..D6 (veya GPIO18..22) pinini"));
    Serial.println(F("    GND'ye degdirdiginizde slot 2 sn sonra DOLU olur."));
    Serial.println(F(" >> Seri Komutlar:"));
    Serial.println(F("    'PARK 1'   -> Slot 1'e arac park et"));
    Serial.println(F("    'LEAVE 1'  -> Slot 1'den araci cikar"));
    Serial.println(F("    'CARD'     -> Yetkili NFC kart okut"));
    Serial.println(F("    'STATUS'   -> Donanim durumunu listele"));
#endif
    Serial.println(F("==================================================\n"));
}

void HardwareManager::update(uint32_t nowMs) {
    _handleSerialCommands();
    _readSensors(nowMs);
    _updateBarriers(nowMs);
    _updateBuzzer(nowMs);
}

bool HardwareManager::isSlotPhysicallyOccupied(uint8_t slotId) const {
    if (slotId < 1 || slotId > TOTAL_SLOTS) return false;
    const auto& deb = _debounces[slotId - 1];
    
    // Eğer seri porttan zorlanmış simülasyon varsa onu kullan
    if (deb.forceSimulatedState) {
        return deb.simulatedOccupied;
    }

    // Gerçek sensör / jumper okuması
    return (deb.stableState == SENSOR_TRIGGERED_LEVEL);
}

void HardwareManager::setEntryBarrier(bool open, uint32_t nowMs) {
    _entryServo.isOpen = open;
    _entryServo.targetAngle = open ? SERVO_BARRIER_OPEN_ANGLE : SERVO_BARRIER_CLOSED_ANGLE;
    if (open) {
        _entryServo.openedAtMs = nowMs;
        Serial.println(F("[DONANIM] >> Giris Bariyeri ACILIYOR (Yumusak Hareket -> 90 derece)"));
    } else {
        Serial.println(F("[DONANIM] >> Giris Bariyeri KAPANIYOR (Guvenli Adim Adim -> 0 derece)"));
    }
}

void HardwareManager::setExitBarrier(bool open, uint32_t nowMs) {
    _exitServo.isOpen = open;
    _exitServo.targetAngle = open ? SERVO_BARRIER_OPEN_ANGLE : SERVO_BARRIER_CLOSED_ANGLE;
    if (open) {
        _exitServo.openedAtMs = nowMs;
        Serial.println(F("[DONANIM] >> Cikis Bariyeri ACILIYOR (Yumusak Hareket -> 90 derece)"));
    } else {
        Serial.println(F("[DONANIM] >> Cikis Bariyeri KAPANIYOR (Guvenli Adim Adim -> 0 derece)"));
    }
}

int HardwareManager::getEntryBarrierAngle() const {
    return _entryServo.currentAngle;
}

int HardwareManager::getExitBarrierAngle() const {
    return _exitServo.currentAngle;
}

void HardwareManager::setWrongParkBuzzer(bool active, uint32_t nowMs) {
    if (_buzzerActive != active) {
        _buzzerActive = active;
        if (!active) {
            digitalWrite(PIN_BUZZER, LOW);
            _buzzerPinState = false;
        }
    }
}

void HardwareManager::updateSlotLed(uint8_t slotId, SlotStatus status, uint32_t nowMs) {
    // WS2812 şerit veya standart LED'ler takıldığında burası doğrudan pin kontrolü yapacak.
    (void)slotId;
    (void)status;
    (void)nowMs;
}

void HardwareManager::updateDisplay(uint8_t freeSlots, bool wrongParkAlert, const char* customMessage) {
    // OLED ekran takıldığında SSD1306 kütüphane çağrıları buraya gelecek.
    if (customMessage) {
        static const char* lastMsg = nullptr;
        if (lastMsg != customMessage) {
            lastMsg = customMessage;
            Serial.print(F("[OLED EKRAN BILDIRIMI] >> "));
            Serial.println(customMessage);
        }
        return;
    }

    (void)freeSlots;
    (void)wrongParkAlert;
}

bool HardwareManager::checkNfcSwipe(char* outUid, size_t maxLen) {
    if (_simulatedNfcCardRead) {
        _simulatedNfcCardRead = false;
        if (outUid && maxLen > 0) {
            strncpy(outUid, _simulatedCardUid, maxLen - 1);
            outUid[maxLen - 1] = '\0';
        }
        return true;
    }
    // RC522 kargodan geldiğinde mfrc522.PICC_IsNewCardPresent() buraya bağlanacak
    return false;
}

void HardwareManager::simulateSlot(uint8_t slotId, bool occupied) {
    if (slotId < 1 || slotId > TOTAL_SLOTS) return;
    _debounces[slotId - 1].forceSimulatedState = true;
    _debounces[slotId - 1].simulatedOccupied = occupied;
    _debounces[slotId - 1].stableState = occupied ? SENSOR_TRIGGERED_LEVEL : ((SENSOR_TRIGGERED_LEVEL == LOW) ? HIGH : LOW);
    
    Serial.print(F("[SIMULASYON] Slot "));
    Serial.print(slotId);
    Serial.println(occupied ? F(" DOLU yapildi.") : F(" BOS yapildi."));
}

void HardwareManager::simulateNfcCard(const char* uid) {
    _simulatedNfcCardRead = true;
    if (uid) {
        strncpy(_simulatedCardUid, uid, sizeof(_simulatedCardUid) - 1);
        _simulatedCardUid[sizeof(_simulatedCardUid) - 1] = '\0';
    } else {
        strncpy(_simulatedCardUid, AUTHORIZED_NFC_UID_DEMO, sizeof(_simulatedCardUid) - 1);
    }
    Serial.print(F("[SIMULASYON] NFC Kart okutuldu! UID: "));
    Serial.println(_simulatedCardUid);
}

// ----------------------------------------------------------------------------
// DAHİLİ YARDIMCI FONKSİYONLAR
// ----------------------------------------------------------------------------

void HardwareManager::_readSensors(uint32_t nowMs) {
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        if (_debounces[i].forceSimulatedState) {
            continue; // Seri porttan manüel atanmışsa pin okuma
        }

        uint8_t pin = _getSlotPin(i + 1);
        int reading = digitalRead(pin);

        // Değer değiştiyse debounce sayacını sıfırla
        if (reading != _debounces[i].rawState) {
            _debounces[i].lastDebounceTime = nowMs;
            _debounces[i].rawState = reading;
        }

        // Eğer değer belirlenen süre boyunca (2 sn) kararlı kaldıysa durumu onayla
        if ((nowMs - _debounces[i].lastDebounceTime) >= DEFAULT_DEBOUNCE_DELAY_MS) {
            if (reading != _debounces[i].stableState) {
                _debounces[i].stableState = reading;
                bool isOccupied = (reading == SENSOR_TRIGGERED_LEVEL);
                Serial.print(F("[SENSOR FILTRESI] Slot "));
                Serial.print(i + 1);
                Serial.print(F(" 2 sn kararlilikla algilandi: "));
                Serial.println(isOccupied ? F("DOLU (GND Baglandi)") : F("BOS"));
            }
        }
    }
}

void HardwareManager::_handleSerialCommands() {
    while (Serial.available() > 0) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        cmd.toUpperCase();

        if (cmd.length() == 0) continue;

        if (cmd.startsWith("PARK ")) {
            int slot = cmd.substring(5).toInt();
            if (slot >= 1 && slot <= TOTAL_SLOTS) {
                _debounces[slot - 1].forceSimulatedState = true;
                _debounces[slot - 1].simulatedOccupied = true;
                _debounces[slot - 1].stableState = SENSOR_TRIGGERED_LEVEL;
                Serial.print(F("[SERI SIMULASYON] Slot "));
                Serial.print(slot);
                Serial.println(F(" DOLU yapildi."));
            }
        } else if (cmd.startsWith("LEAVE ")) {
            int slot = cmd.substring(6).toInt();
            if (slot >= 1 && slot <= TOTAL_SLOTS) {
                _debounces[slot - 1].forceSimulatedState = true;
                _debounces[slot - 1].simulatedOccupied = false;
                _debounces[slot - 1].stableState = (SENSOR_TRIGGERED_LEVEL == LOW) ? HIGH : LOW;
                Serial.print(F("[SERI SIMULASYON] Slot "));
                Serial.print(slot);
                Serial.println(F(" BOS yapildi."));
            }
        } else if (cmd == "CARD" || cmd == "NFC") {
            _simulatedNfcCardRead = true;
            strncpy(_simulatedCardUid, AUTHORIZED_NFC_UID_DEMO, sizeof(_simulatedCardUid) - 1);
            Serial.println(F("[SERI SIMULASYON] Gecerli NFC Kart okutuldu! UID: ") + String(AUTHORIZED_NFC_UID_DEMO));
        } else if (cmd == "RESET") {
            for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
                _debounces[i].forceSimulatedState = false;
            }
            Serial.println(F("[SERI SIMULASYON] Pin okumasina geri donuldu."));
        } else if (cmd == "STATUS") {
            Serial.println(F("\n--- FIZIKSEL SENSOR DURUMLARI ---"));
            for (uint8_t i = 1; i <= TOTAL_SLOTS; i++) {
                Serial.print(F("Slot "));
                Serial.print(i);
                Serial.print(F(": "));
                Serial.println(isSlotPhysicallyOccupied(i) ? F("DOLU (Arac var)") : F("BOS"));
            }
            Serial.println(F("--------------------------------\n"));
        }
    }
}

void HardwareManager::_updateBarriers(uint32_t nowMs) {
    // 1. Giriş Bariyeri Otomatik Kapanma & Yumuşak Sürüş
    if (_entryServo.isOpen && (nowMs - _entryServo.openedAtMs >= BARRIER_HOLD_OPEN_MS)) {
        setEntryBarrier(false, nowMs);
    }
    if (_entryServo.currentAngle != _entryServo.targetAngle) {
        if (nowMs - _entryServo.lastStepMs >= _entryServo.stepIntervalMs) {
            _entryServo.lastStepMs = nowMs;
            if (_entryServo.currentAngle < _entryServo.targetAngle) {
                _entryServo.currentAngle += 3; // Açılırken seri
                if (_entryServo.currentAngle > _entryServo.targetAngle) _entryServo.currentAngle = _entryServo.targetAngle;
            } else {
                _entryServo.currentAngle -= 2; // Kapanırken yumuşak & güvenli
                if (_entryServo.currentAngle < _entryServo.targetAngle) _entryServo.currentAngle = _entryServo.targetAngle;
            }
        }
    }

    // 2. Çıkış Bariyeri Otomatik Kapanma & Yumuşak Sürüş
    if (_exitServo.isOpen && (nowMs - _exitServo.openedAtMs >= BARRIER_HOLD_OPEN_MS)) {
        setExitBarrier(false, nowMs);
    }
    if (_exitServo.currentAngle != _exitServo.targetAngle) {
        if (nowMs - _exitServo.lastStepMs >= _exitServo.stepIntervalMs) {
            _exitServo.lastStepMs = nowMs;
            if (_exitServo.currentAngle < _exitServo.targetAngle) {
                _exitServo.currentAngle += 3;
                if (_exitServo.currentAngle > _exitServo.targetAngle) _exitServo.currentAngle = _exitServo.targetAngle;
            } else {
                _exitServo.currentAngle -= 2;
                if (_exitServo.currentAngle < _exitServo.targetAngle) _exitServo.currentAngle = _exitServo.targetAngle;
            }
        }
    }
}

void HardwareManager::_updateBuzzer(uint32_t nowMs) {
    if (!_buzzerActive) {
        return;
    }

    // Alarm çalarken 250ms periyotla bip bip sesi üret (bloklamayan)
    if (nowMs - _lastBuzzerToggleMs >= 250) {
        _lastBuzzerToggleMs = nowMs;
        _buzzerPinState = !_buzzerPinState;
        digitalWrite(PIN_BUZZER, _buzzerPinState ? HIGH : LOW);
    }
}

uint8_t HardwareManager::_getSlotPin(uint8_t slotId) const {
    switch (slotId) {
        case 1: return PIN_SLOT_1;
        case 2: return PIN_SLOT_2;
        case 3: return PIN_SLOT_3;
        case 4: return PIN_SLOT_4;
        default: return PIN_SLOT_1;
    }
}
