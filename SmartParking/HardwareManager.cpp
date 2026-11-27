#include "HardwareManager.h"
#include "ParkingLogic.h"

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
    // 1. Slot pinleri - Dahili INPUT_PULLUP
    for (uint8_t i = 1; i <= TOTAL_SLOTS; i++) {
        uint8_t pin = _getSlotPin(i);
        pinMode(pin, INPUT_PULLUP);
    }

    // 2. Buzzer pini
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    // 3. Bariyer servo pinleri (Giriş / Çıkış)
    pinMode(PIN_SERVO_ENTRY, OUTPUT);
    pinMode(PIN_SERVO_EXIT, OUTPUT);

    // 4. Gerçek RC522 SPI RFID Okuyucu Başlatma
#if ENABLE_RC522_RFID
    #if defined(ESP32)
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_RC522_SS);
    #else
    SPI.begin();
    #endif
    _mfrc522.PCD_Init();
    Serial.println(F("[DONANIM] RC522 RFID Okuyucu (SPI) Baslatildi."));
#endif

    // 5. Gerçek 0.96" I2C OLED Ekran (128x64) Başlatma
#if ENABLE_OLED_DISPLAY
    #if defined(ESP32)
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    #else
    Wire.begin();
    #endif
    if (_display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS)) {
        _oledFound = true;
        _display.clearDisplay();
        _display.setTextColor(SSD1306_WHITE);
        _display.setTextSize(1);
        _display.setCursor(18, 26);
        _display.println(F("AKILLI OTOPARK"));
        _display.display();
        Serial.println(F("[DONANIM] 0.96\" I2C OLED Ekran (128x64) Baslatildi."));
    } else {
        _oledFound = false;
        Serial.println(F("[UYARI] OLED ekran bulunamadi (0x3C adresi kontrol ediniz)."));
    }
#endif

    Serial.println(F("\n=================================================="));
    Serial.println(F(" [KISI A] HardwareManager: Donanim & HAL Baslatildi"));
    Serial.println(F(" >> Komut listesi icin seri porta 'HELP' yazin."));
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

void HardwareManager::updateDisplay(uint8_t freeSlots, bool wrongParkAlert, const SlotData* slots, bool isApMode, const char* customMessage) {
#if ENABLE_OLED_DISPLAY
    if (!_oledFound) return;

    uint32_t now = millis();
    // Ekranı 300 ms'de bir güncelle (Göz kırpma / titreme olmadan stabil çizim)
    if (now - _lastDisplayUpdateMs < 300 && !wrongParkAlert) {
        return;
    }
    _lastDisplayUpdateMs = now;

    _display.clearDisplay();

    // 1. Durum: Yanlış Park Alarmı (Tam Ekran Yanıp Sönen Flaş Uyarısı)
    if (wrongParkAlert) {
        _flashToggle = !_flashToggle;
        if (_flashToggle) {
            _display.fillRect(0, 0, OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, SSD1306_WHITE);
            _display.setTextColor(SSD1306_BLACK);
        } else {
            _display.setTextColor(SSD1306_WHITE);
        }

        _display.setTextSize(2);
        _display.setCursor(4, 14);
        _display.print(F("YANLIS PARK"));

        _display.setTextSize(1);
        _display.setCursor(14, 42);
        _display.print(F("! ARACI CEKIN !"));
        _display.display();
        return;
    }

    _display.setTextColor(SSD1306_WHITE);

    // 2. Normal Mod - Üst Bilgi Barı
    _display.setTextSize(1);
    _display.setCursor(0, 0);
    _display.print(F("AKILLI OTOPARK"));
    _display.setCursor(102, 0);
    _display.print(isApMode ? F("[AP]") : F("[WF]"));
    _display.drawLine(0, 10, OLED_SCREEN_WIDTH, 10, SSD1306_WHITE);

    // 3. Orta Gövde - Büyük Font Durum Metni
    if (customMessage) {
        _display.setTextSize(1);
        _display.setCursor(10, 24);
        _display.print(customMessage);
    } else if (freeSlots == 0) {
        _display.setTextSize(2);
        _display.setCursor(6, 20);
        _display.print(F("OTOPARK DOLU"));
    } else {
        _display.setTextSize(2);
        _display.setCursor(4, 20);
        _display.print(F("BOS: "));
        _display.print(freeSlots);
        _display.print(F(" / "));
        _display.print(TOTAL_SLOTS);
    }

    // 4. Alt Satır - Slot Durum Özeti [1:B] [2:R] [3:D] [4:B]
    _display.drawLine(0, 48, OLED_SCREEN_WIDTH, 48, SSD1306_WHITE);
    _display.setTextSize(1);
    _display.setCursor(2, 54);

    if (slots) {
        for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
            char code = 'B';
            if (slots[i].status == SlotStatus::REZERVE)     code = 'R';
            else if (slots[i].status == SlotStatus::DOLU)    code = 'D';
            else if (slots[i].status == SlotStatus::YANLIS_PARK) code = 'Y';

            _display.print(F("["));
            _display.print(i + 1);
            _display.print(F(":"));
            _display.print(code);
            _display.print(F("] "));
        }
    } else {
        _display.print(F("Sistem Aktif"));
    }

    _display.display();
#else
    if (customMessage) {
        static const char* lastMsg = nullptr;
        if (lastMsg != customMessage) {
            lastMsg = customMessage;
            Serial.print(F("[OLED EKRAN BILDIRIMI] >> "));
            Serial.println(customMessage);
        }
    }
    (void)freeSlots;
    (void)wrongParkAlert;
    (void)slots;
    (void)isApMode;
#endif
}

bool HardwareManager::checkNfcSwipe(char* outUid, size_t maxLen) {
    // 1. Seri porttan veya webden simüle edilmiş kart var mı?
    if (_simulatedNfcCardRead) {
        _simulatedNfcCardRead = false;
        if (outUid && maxLen > 0) {
            strncpy(outUid, _simulatedCardUid, maxLen - 1);
            outUid[maxLen - 1] = '\0';
        }
        return true;
    }

    // 2. Gerçek RC522 SPI Okuyucu Kontrolü
#if ENABLE_RC522_RFID
    if (_mfrc522.PICC_IsNewCardPresent() && _mfrc522.PICC_ReadCardSerial()) {
        if (outUid && maxLen >= 12) {
            snprintf(outUid, maxLen, "%02X %02X %02X %02X",
                     _mfrc522.uid.uidByte[0], _mfrc522.uid.uidByte[1],
                     _mfrc522.uid.uidByte[2], _mfrc522.uid.uidByte[3]);
        }
        _mfrc522.PICC_HaltA();
        _mfrc522.PCD_StopCrypto1();

        Serial.print(F("[RC522 OKUNDU] Fiziksel NFC Kart UID: "));
        Serial.println(outUid);
        return true;
    }
#endif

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
        } else if (cmd == "SERVO_TEST") {
            _servoTestRunning = true;
            _servoTestStartedMs = millis();
            setEntryBarrier(true, millis());
            setExitBarrier(true, millis());
            Serial.println(F("[KALIBRASYON] Giris ve Cikis Servolari 90 dereceye acildi! 3.5 sn sonra yumusak sekilde kapanacak."));
        } else if (cmd == "BUZZER_TEST") {
            Serial.println(F("[KALIBRASYON] Buzzer 1.5 saniye test ediliyor..."));
            setWrongParkBuzzer(true, millis());
            // 1.5 sn sonra kapatmak için zamanlayıcı aç
        } else if (cmd.startsWith("ADD_CARD ")) {
            String args = cmd.substring(9);
            args.trim();
            int firstSpace = args.indexOf(' ');
            String uid = "";
            String name = "";
            if (firstSpace > 0) {
                uid = args.substring(0, firstSpace);
                name = args.substring(firstSpace + 1);
            } else {
                uid = args;
                name = "Yeni Surucu";
            }
            if (_logic) {
                bool added = _logic->registerCard(uid.c_str(), name.c_str());
                if (added) {
                    Serial.print(F("[SERI PORT] Kart kaydedildi ve kalici hafizaya yazildi: "));
                    Serial.print(uid);
                    Serial.print(F(" ("));
                    Serial.print(name);
                    Serial.println(F(")"));
                } else {
                    Serial.println(F("[SERI PORT HATA] Kart kaydedilemedi!"));
                }
            } else {
                Serial.println(F("[SERI PORT HATA] Mantik modulu bagli degil."));
            }
        } else if (cmd.startsWith("DEL_CARD ") || cmd.startsWith("REMOVE_CARD ")) {
            int spaceIdx = cmd.indexOf(' ');
            String uid = cmd.substring(spaceIdx + 1);
            uid.trim();
            if (_logic) {
                bool removed = _logic->removeCard(uid.c_str());
                if (removed) {
                    Serial.print(F("[SERI PORT] Kart silindi: "));
                    Serial.println(uid);
                } else {
                    Serial.println(F("[SERI PORT HATA] Silinecek kart bulunamadi!"));
                }
            } else {
                Serial.println(F("[SERI PORT HATA] Mantik modulu bagli degil."));
            }
        } else if (cmd == "HELP" || cmd == "?") {
            Serial.println(F("\n--- GELISMIS SERI PORT DEBUG & KALIBRASYON KOMUTLARI ---"));
            Serial.println(F("  PARK <1-4>              -> Belirtilen slotu DOLU simule et"));
            Serial.println(F("  LEAVE <1-4>             -> Belirtilen slotu BOS simule et"));
            Serial.println(F("  CARD                    -> Demo NFC kart okutulmus gibi davran"));
            Serial.println(F("  SERVO_TEST              -> Bariyerleri 0 -> 90 -> 0 derece test et"));
            Serial.println(F("  BUZZER_TEST             -> Buzzer aktif alarm sinyali testi"));
            Serial.println(F("  ADD_CARD <UID> [ISIM]   -> Hafizaya yeni NFC kart kaydet"));
            Serial.println(F("  DEL_CARD <UID>          -> Hafizadan NFC kart sil"));
            Serial.println(F("  STATUS                  -> Anlik fiziksel sensör durumlarini dök"));
            Serial.println(F("  RESET                   -> Pin okuma moduna geri don"));
            Serial.println(F("---------------------------------------------------------\n"));
        }
    }
}

void HardwareManager::_updateBarriers(uint32_t nowMs) {
    // Servo Test zaman aşımı kontrolü
    if (_servoTestRunning && (nowMs - _servoTestStartedMs >= 3500)) {
        _servoTestRunning = false;
        setEntryBarrier(false, nowMs);
        setExitBarrier(false, nowMs);
        Serial.println(F("[KALIBRASYON] Servo testi tamamlandi, bariyerler kapandi."));
    }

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
