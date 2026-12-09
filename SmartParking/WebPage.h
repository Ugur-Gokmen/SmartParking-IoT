#pragma once

#include <Arduino.h>

/**
 * ============================================================================
 * MOBİL UYUMLU WEB ARAYÜZÜ (WEBPAGE.H) - KİŞİ B
 * ============================================================================
 * ESP'nin Flash belleğinde (PROGMEM) saklanan tek sayfalık modern web arayüzü.
 * Harici CDN veya internet bağlantısı gerektirmez; cihaz kendi Access Point (AP)
 * modundayken de telefon tarayıcısından eksiksiz çalışır.
 * 
 * Özellikler:
 *  - Canlı durum güncellemesi (1.5 saniyede bir fetch ile arka planda)
 *  - 4 Slot renkli kart gösterimi (Yeşil: Boş, Sarı: Rezerve, Kırmızı: Dolu, Flaş: Alarm)
 *  - Rezerve et / İptal et butonları
 *  - Rezerve slot için canlı geri sayım sayacı
 *  - Telefon üzerinden test yapmayı sağlayan "Simülasyon Çekmecesi"
 *  - Son 10 olay günlüğü (Log) akışı
 */

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="tr">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
  <title>Akıllı Otopark Paneli</title>
  <style>
    :root {
      --bg: #0f172a;
      --card-bg: #1e293b;
      --text: #f8fafc;
      --text-muted: #94a3b8;
      --green: #10b981;
      --yellow: #f59e0b;
      --red: #ef4444;
      --blue: #3b82f6;
    }
    * { box-sizing: border-box; margin: 0; padding: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }
    body { background-color: var(--bg); color: var(--text); padding: 14px; padding-bottom: 50px; }
    
    .header { display: flex; justify-content: space-between; align-items: center; padding-bottom: 14px; border-bottom: 1px solid #334155; margin-bottom: 16px; }
    .header h1 { font-size: 1.25rem; font-weight: 700; }
    .badge { padding: 4px 10px; border-radius: 9999px; font-size: 0.75rem; font-weight: 600; background: #334155; }
    .badge-green { background: rgba(16, 185, 129, 0.2); color: var(--green); border: 1px solid var(--green); }
    .badge-red { background: rgba(239, 68, 68, 0.2); color: var(--red); border: 1px solid var(--red); animation: pulse 1s infinite; }

    @keyframes pulse { 0%, 100% { opacity: 1; } 50% { opacity: 0.4; } }

    .alert-banner { display: none; background: #dc2626; color: white; padding: 12px; border-radius: 8px; margin-bottom: 16px; font-weight: bold; text-align: center; }

    .grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 12px; margin-bottom: 20px; }
    .slot-card {
      background: var(--card-bg);
      border-radius: 12px;
      padding: 14px;
      border: 2px solid transparent;
      display: flex;
      flex-direction: column;
      justify-content: space-between;
      min-height: 145px;
      transition: all 0.2s ease;
    }
    .slot-card.status-0 { border-color: var(--green); }
    .slot-card.status-1 { border-color: var(--yellow); }
    .slot-card.status-2 { border-color: var(--red); }
    .slot-card.status-3 { border-color: var(--red); animation: pulse 0.8s infinite; background: rgba(239, 68, 68, 0.15); }

    .slot-top { display: flex; justify-content: space-between; align-items: center; }
    .slot-title { font-size: 1.1rem; font-weight: bold; }
    .status-pill { font-size: 0.7rem; font-weight: 700; padding: 2px 8px; border-radius: 6px; }
    .pill-0 { background: var(--green); color: black; }
    .pill-1 { background: var(--yellow); color: black; }
    .pill-2 { background: var(--red); color: white; }
    .pill-3 { background: #b91c1c; color: white; }

    .slot-info { margin: 10px 0; font-size: 0.85rem; color: var(--text-muted); }
    .countdown { font-size: 1.1rem; font-weight: 800; color: var(--yellow); }

    button {
      cursor: pointer;
      border: none;
      border-radius: 8px;
      padding: 8px 12px;
      font-size: 0.85rem;
      font-weight: 600;
      transition: 0.15s;
    }
    .btn-reserve { background: var(--blue); color: white; width: 100%; }
    .btn-cancel { background: #475569; color: white; width: 100%; }
    .btn-reserve:active, .btn-cancel:active { transform: scale(0.96); }

    .section-title { font-size: 0.95rem; font-weight: 700; margin-bottom: 8px; color: var(--text-muted); }

    .sim-panel {
      background: #1e293b;
      border-radius: 12px;
      padding: 12px;
      margin-bottom: 20px;
      border: 1px dashed #475569;
    }
    .sim-grid { display: grid; grid-template-columns: repeat(4, 1fr); gap: 6px; margin-top: 8px; margin-bottom: 8px; }
    .btn-sim { background: #334155; color: white; font-size: 0.75rem; padding: 6px 2px; }
    .btn-sim-nfc { background: #8b5cf6; color: white; width: 100%; margin-top: 6px; }

    .logs-panel { background: var(--card-bg); border-radius: 12px; padding: 12px; font-size: 0.8rem; }
    .log-item { display: flex; justify-content: space-between; padding: 6px 0; border-bottom: 1px solid #334155; }
    .log-item:last-child { border-bottom: none; }
    .log-type { font-weight: bold; margin-right: 6px; }

        /* --- Ayarlar paneli --- */
    .settings-panel { background: var(--card-bg); border-radius: 12px; padding: 12px; margin-bottom: 20px; }
    .setting-row { display: flex; justify-content: space-between; align-items: center; font-size: 0.85rem; margin-bottom: 10px; }
    .preset-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; margin-bottom: 8px; }
    .btn-preset { background: #334155; color: white; }
    .custom-row { display: flex; gap: 6px; }
    .custom-row input { flex: 1; padding: 8px; border-radius: 8px; border: 1px solid #475569; background: #0f172a; color: var(--text); font-size: 0.85rem; }
    .btn-save { background: var(--green); color: black; }
    .form-msg { font-size: 0.75rem; margin-top: 6px; min-height: 1em; }

    /* --- İstatistik paneli --- */
    .stats-grid { display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; margin-bottom: 16px; }
    .stat-card { background: var(--card-bg); border-radius: 10px; padding: 10px 4px; text-align: center; border: 1px solid #334155; }
    .stat-val { font-size: 1.15rem; font-weight: 800; color: var(--blue); }
    .stat-lbl { font-size: 0.65rem; color: var(--text-muted); margin-top: 2px; }

    /* --- Kart listesi --- */
    .settings-divider { border: none; border-top: 1px solid #334155; margin: 14px 0; }
    .card-list { margin-bottom: 8px; font-size: 0.8rem; }
    .card-item { display: flex; justify-content: space-between; align-items: center; padding: 6px 0; border-bottom: 1px solid #334155; }
    .card-item:last-child { border-bottom: none; }
    .card-uid { font-family: monospace; color: #c4b5fd; }
    .btn-del { background: rgba(239, 68, 68, 0.2); color: #f87171; border: 1px solid #ef4444; padding: 3px 8px; font-size: 0.7rem; border-radius: 6px; }
    .btn-del:hover { background: #ef4444; color: white; }
    .custom-row input { min-width: 0; }

    /* --- AP bağlantı bilgisi kutusu --- */
    .connect-box { display: none; background: var(--card-bg); border: 1px dashed var(--blue); border-radius: 12px; padding: 10px 12px; margin-bottom: 16px; font-size: 0.8rem; line-height: 1.7; color: var(--text-muted); }
    .connect-box b { color: var(--text); }

    /* --- Bariyer durumu & rezervasyon kart seçici --- */
    .barrier-bar { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-bottom: 12px; }
    .barrier-pill { background: var(--card-bg); border: 1px solid #334155; border-radius: 10px; padding: 8px 10px; font-size: 0.78rem; display: flex; justify-content: space-between; align-items: center; }
    .barrier-open { border-color: var(--green); color: var(--green); }
    .btn-mini { background: #334155; color: white; padding: 3px 10px; font-size: 0.72rem; margin-left: 8px; }
    .reserve-bar { display: flex; align-items: center; gap: 8px; background: var(--card-bg); border: 1px solid #334155; border-radius: 10px; padding: 8px 10px; margin-bottom: 12px; font-size: 0.8rem; }
    .reserve-bar select { flex: 1; min-width: 0; padding: 6px 8px; border-radius: 8px; border: 1px solid #475569; background: #0f172a; color: var(--text); font-size: 0.8rem; }

    /* --- Doluluk grafiği --- */
    .chart-box { background: var(--card-bg); border-radius: 12px; padding: 10px 12px; margin-bottom: 16px; }
    .chart-head { display: flex; justify-content: space-between; font-size: 0.75rem; color: var(--text-muted); margin-bottom: 4px; }

  </style>
</head>
<body>

  <!-- AP modunda görünen bağlantı talimatı -->
  <div id="connectBox" class="connect-box"></div>

  <div id="alertBanner" class="alert-banner">
    ⚠️ DIKKAT: YANLIS PARK ALGILANDI! (BUZZER AKTIF)
  </div>

  <div class="header">
    <div>
      <h1>🚗 Akıllı Otopark</h1>
      <span style="font-size:0.75rem; color:var(--text-muted);" id="connectionStatus">Baglaniyor...</span>
    </div>
    <div id="freeBadge" class="badge badge-green">Boş: 4 / 4</div>
  </div>

  <!-- İstatistik Özeti -->
  <div class="stats-grid">
    <div class="stat-card">
      <div class="stat-val" id="statParked">0</div>
      <div class="stat-lbl">Toplam Park</div>
    </div>
    <div class="stat-card">
      <div class="stat-val" id="statReservations">0</div>
      <div class="stat-lbl">Rezervasyon</div>
    </div>
    <div class="stat-card">
      <div class="stat-val" id="statTimeouts">0</div>
      <div class="stat-lbl">Zaman Aşımı</div>
    </div>
    <div class="stat-card">
      <div class="stat-val" style="color:var(--red);" id="statWrongParks">0</div>
      <div class="stat-lbl">Yanlış Park</div>
    </div>
  </div>

  <!-- Doluluk grafiği (son 5 dk) -->
  <div class="chart-box">
    <div class="chart-head"><span>📈 Doluluk (son 5 dk)</span><span id="chartNow">-</span></div>
    <svg id="occChart" viewBox="0 0 300 60" preserveAspectRatio="none" style="width:100%; height:60px; display:block">
      <line x1="0" y1="59" x2="300" y2="59" stroke="#334155" stroke-width="1"/>
      <polyline id="occLine" fill="none" stroke="#3b82f6" stroke-width="2" points=""/>
    </svg>
  </div>

  <!-- Bariyer Durumu -->
  <div class="barrier-bar">
       <div id="entryBarrierPill" class="barrier-pill">
      <span>🚧 Giriş Bariyeri</span>
      <span><b id="entryBarrierText">Kapalı</b><button class="btn-mini" onclick="openBarrier('entry')">Aç</button></span>
    </div>
    <div id="exitBarrierPill" class="barrier-pill">
      <span>🚧 Çıkış Bariyeri</span>
      <span><b id="exitBarrierText">Kapalı</b><button class="btn-mini" onclick="openBarrier('exit')">Aç</button></span>
    </div>
  </div>

  <!-- Rezervasyon İçin Kart Seçimi -->
  <div class="reserve-bar">
    <span style="color:var(--text-muted); white-space:nowrap;">💳 Kart:</span>
    <select id="reserveCardSelect">
      <option value="">Otomatik (İlk Boş Kart)</option>
    </select>
  </div>

  <!-- Slot Kartları -->
  <div class="grid" id="slotsGrid"></div>

  <!-- Parçasız Test İçin Web Simülasyon Paneli -->
  <div class="sim-panel">
    <div style="display:flex; justify-content:space-between; align-items:center;">
      <span style="font-size:0.8rem; font-weight:bold; color:#cbd5e1;">🧪 Telefon Simülasyon Kumandası</span>
      <span style="font-size:0.7rem; color:#94a3b8;">(Parça gelmeden test)</span>
    </div>
    <div class="sim-grid">
      <button class="btn-sim" onclick="simulate('PARK', 1)">P1 Park</button>
      <button class="btn-sim" onclick="simulate('PARK', 2)">P2 Park</button>
      <button class="btn-sim" onclick="simulate('PARK', 3)">P3 Park</button>
      <button class="btn-sim" onclick="simulate('PARK', 4)">P4 Park</button>
      <button class="btn-sim" onclick="simulate('LEAVE', 1)">P1 Çıkış</button>
      <button class="btn-sim" onclick="simulate('LEAVE', 2)">P2 Çıkış</button>
      <button class="btn-sim" onclick="simulate('LEAVE', 3)">P3 Çıkış</button>
      <button class="btn-sim" onclick="simulate('LEAVE', 4)">P4 Çıkış</button>
    </div>
    <div style="display:grid; grid-template-columns: 1fr 1fr; gap:6px; margin-top:6px;">
      <button class="btn-sim-nfc" onclick="simulate('CARD', 0, 'A1 B2 C3 D4')">💳 Kart 1 Okut</button>
      <button class="btn-sim-nfc" style="background:#06b6d4;" onclick="simulate('CARD', 0, 'E5 F6 07 18')">💳 Kart 2 Okut</button>
    </div>
    <button class="btn-sim-nfc" style="background:#e11d48; margin-top:6px;" onclick="simulate('CARD', 0, 'FF FF FF FF')">🚫 Kayıtsız Yabancı Kart Okut (Red Testi)</button>
  </div>

  <!-- Ayarlar -->
  <div class="section-title">⚙️ Ayarlar</div>
  <div class="settings-panel">
    <div class="setting-row">
      <span>Rezervasyon süresi</span>
      <span id="currentTimeout" class="badge">-</span>
    </div>
    <div class="preset-grid">
      <button class="btn-preset" onclick="saveConfig(20, 1)">Demo · 20 sn</button>
      <button class="btn-preset" onclick="saveConfig(900, 0)">Gerçek · 15 dk</button>
    </div>
    <div class="custom-row">
      <input id="timeoutInput" type="number" min="5" max="3600" placeholder="Özel süre (saniye)">
      <button class="btn-save" onclick="saveCustomTimeout()">Kaydet</button>
    </div>
    <div id="configMsg" class="form-msg"></div>
        <hr class="settings-divider">
    <div class="setting-row">
      <span>Kayıtlı kartlar</span>
      <span id="cardCount" class="badge">0 / 8</span>
    </div>
    <div id="cardList" class="card-list"></div>
    <div class="custom-row">
      <input id="cardUidInput" type="text" maxlength="23" placeholder="UID (ör. A1 B2 C3 D4)">
      <input id="cardNameInput" type="text" maxlength="23" placeholder="Sahip adı">
      <button class="btn-save" onclick="addCard()">Ekle</button>
    </div>
    <div id="cardMsg" class="form-msg"></div>
  </div>

  <!-- Olay Günlüğü -->
  <div class="section-title">📋 Canlı Olay Günlüğü</div>
  <div class="logs-panel" id="logsList">
    <div style="color:var(--text-muted); text-align:center;">Kayıtlar bekleniyor...</div>
  </div>

  <script>
    let isFetching = false;

    let deviceInfo = '';   // /api/info'dan gelen özet yazı burada tutulur

    // --- Doluluk grafiği ---
    const occHistory = [];          // son ölçümler (dolu yer sayısı)
    const OCC_MAX_POINTS = 200;     // 200 × 1,5 sn ≈ 5 dk
    function updateChart(data) {
      if (!data.totalSlots) return;
      const occupied = data.totalSlots - data.freeSlots;
      occHistory.push(occupied);
      if (occHistory.length > OCC_MAX_POINTS) occHistory.shift();
      const stepX = 300 / (OCC_MAX_POINTS - 1);
      const startX = 300 - (occHistory.length - 1) * stepX;   // grafik sağdan sola dolar
      const pts = occHistory.map((v, i) => {
        const x = startX + i * stepX;
        const y = 58 - (v / data.totalSlots) * 54;             // 0 dolu = alt, hepsi dolu = üst
        return `${x.toFixed(1)},${y.toFixed(1)}`;
      }).join(' ');
      document.getElementById('occLine').setAttribute('points', pts);
      const pct = Math.round((occupied / data.totalSlots) * 100);
      document.getElementById('chartNow').innerText = `${occupied} / ${data.totalSlots} dolu · %${pct}`;
    }

    let devUptimeMs = null;   // cihazın son bilinen açık kalma süresi (ms)
    let devUptimeAt = 0;      // bu bilginin alındığı an (tarayıcı saati)

    // Olay zamanını "3 dk önce" biçimine çevirir
    function agoText(t) {
      if (devUptimeMs === null) return Math.floor(t / 1000) + 's';   // bilgi yoksa eski biçim
      const nowMs = devUptimeMs + (Date.now() - devUptimeAt);       // cihazın tahmini şimdiki zamanı
      const s = Math.max(0, Math.floor((nowMs - t) / 1000));
      if (s < 10) return 'şimdi';
      if (s < 60) return s + ' sn önce';
      const m = Math.floor(s / 60);
      if (m < 60) return m + ' dk önce';
      return Math.floor(m / 60) + ' sa önce';
    }

    // Cihaz bilgisini çeker ve "NodeMCU · Wi-Fi: Sude123 · -55 dBm" gibi bir yazı hazırlar
    async function loadInfo() {
      try {
        const res = await fetch('/api/info');
        const i = await res.json();
        devUptimeMs = i.uptimeSec * 1000;
        devUptimeAt = Date.now();
        if (i.mode === 'AP') {
          deviceInfo = `${i.board} · AP modu (${i.ssid})`;
        } else {
          deviceInfo = `${i.board} · Wi-Fi: ${i.ssid} · ${i.rssi} dBm`;
        }

        // AP modundaysak başkalarının bağlanabilmesi için talimatı göster
        const box = document.getElementById('connectBox');
        if (i.mode === 'AP') {
          box.style.display = 'block';
          box.innerHTML =
            `📶 <b>Başka bir telefondan bağlanmak için:</b><br>` +
            `1) Wi-Fi ağı: <b>${escapeHtml(i.ssid)}</b> · Şifre: <b>${escapeHtml(i.apPass)}</b><br>` +
            `2) Panel kendiliğinden açılmazsa tarayıcıya yaz: <b>http://${escapeHtml(i.ip)}</b>`;
        } else {
          box.style.display = 'none';   // normal modda gizle
        }

                
        if (i.cloud === 'ok')       deviceInfo += ' · ☁️ Firebase bağlı';
        else if (i.cloud === 'err') deviceInfo += ' · ☁️ Bulut yok';

      } catch (e) {
        deviceInfo = '';   // hata olursa sessizce geç, ana panel çalışmaya devam etsin
      }
    }

    async function updateStatus() {
      if (isFetching) return;
      isFetching = true;
      try {
        const res = await fetch('/api/status');
        if (!res.ok) throw new Error('API Hatası');
        const data = await res.json();
        
        document.getElementById('connectionStatus').innerText = 'Canlı · ' + (deviceInfo || 'bağlı');
        document.getElementById('connectionStatus').style.color = '#10b981';

        // Boş slot sayısı
        document.getElementById('freeBadge').innerText = `Boş: ${data.freeSlots} / ${data.totalSlots}`;
        
        // Yanlış Park Alarm Banner
        const alertBanner = document.getElementById('alertBanner');
        if (data.wrongPark) {
          alertBanner.style.display = 'block';
        } else {
          alertBanner.style.display = 'none';
        }

        // İstatistikleri güncelle
        if (data.stats) {
          document.getElementById('statParked').innerText = data.stats.parked || 0;
          document.getElementById('statReservations').innerText = data.stats.reservations || 0;
          document.getElementById('statTimeouts').innerText = data.stats.timeouts || 0;
          document.getElementById('statWrongParks').innerText = data.stats.wrongParks || 0;
        }

        // Bariyer durumlarını güncelle
        if (data.barrier) {
          const entryPill = document.getElementById('entryBarrierPill');
          const exitPill  = document.getElementById('exitBarrierPill');
          document.getElementById('entryBarrierText').innerText = data.barrier.entry ? 'Açık (90°)' : 'Kapalı';
          document.getElementById('exitBarrierText').innerText  = data.barrier.exit  ? 'Açık (90°)' : 'Kapalı';
          entryPill.className = 'barrier-pill' + (data.barrier.entry ? ' barrier-open' : '');
          exitPill.className  = 'barrier-pill' + (data.barrier.exit  ? ' barrier-open' : '');
        }

        // Slot kartlarını çiz
        renderSlots(data.slots);

        // Logları çiz
        renderLogs(data.logs);
        renderConfig(data);
        updateChart(data);   // doluluk grafiğine yeni nokta ekle

        } catch (err) {
        document.getElementById('connectionStatus').innerText =
          'Bağlantı Kesildi! (Cihaz başka bir ağa geçmiş olabilir)';
        document.getElementById('connectionStatus').style.color = '#ef4444';
        // Eski ağ bilgisi artık geçersiz olabilir, gizle
        document.getElementById('connectBox').style.display = 'none';

      } finally {
        isFetching = false;
      }
    }

    function renderSlots(slots) {
      const container = document.getElementById('slotsGrid');
      let html = '';

      slots.forEach(s => {
        let actionBtn = '';
        let extraInfo = '';

        if (s.status === 0) {
          actionBtn = `<button class="btn-reserve" onclick="reserveSlot(${s.id})">Rezerve Et</button>`;
          extraInfo = '<span>Park yeri müsait</span>';
        } else if (s.status === 1) {
          actionBtn = `<button class="btn-cancel" onclick="cancelSlot(${s.id})">İptal Et</button>`;
          extraInfo = `<span class="countdown">⏱️ ${s.remainingSec} sn</span><div style="font-size:0.7rem; color:#fde68a;">Kart: ${s.assignedCard || 'Demo'}</div>`;
        } else if (s.status === 2) {
          extraInfo = '<span style="color:#ef4444; font-weight:bold;">Araç Park Halinde</span>';
        } else if (s.status === 3) {
          extraInfo = '<span style="color:#f87171; font-weight:bold;">⚠️ Hatalı Park!</span>';
        }

        html += `
          <div class="slot-card status-${s.status}">
            <div class="slot-top">
              <span class="slot-title">Slot ${s.id}</span>
              <span class="status-pill pill-${s.status}">${s.statusText}</span>
            </div>
            <div class="slot-info">${extraInfo}</div>
            ${actionBtn}
          </div>
        `;
      });

      container.innerHTML = html;
    }

    function renderLogs(logs) {
      const container = document.getElementById('logsList');
      if (!logs || logs.length === 0) {
        container.innerHTML = '<div style="color:var(--text-muted); text-align:center;">Henüz olay yok.</div>';
        return;
      }

      let html = '';
      logs.forEach(l => {
        html += `
          <div class="log-item">
            <div>
              <span class="log-type">[${l.type}]</span>
              <span>${escapeHtml(l.msg)}</span>
            </div>
            <span style="color:var(--text-muted); font-size:0.7rem;">${agoText(l.time)}</span>
          </div>
        `;
      });
      container.innerHTML = html;
    }

    // /api/status'tan gelen süreyi etikete yazar: "Demo · 20 sn" veya "Gerçek · 15 dk"
    function renderConfig(data) {
      const sec = data.timeoutSec;
      const text = sec >= 60 ? `${Math.round(sec / 60)} dk` : `${sec} sn`;
      document.getElementById('currentTimeout').innerText =
        (data.demoMode ? 'Demo · ' : 'Gerçek · ') + text;
    }

    // Ayarı ESP'ye gönderir ve sonucu kutunun altına yazar
    async function saveConfig(timeout, demo) {
      const msg = document.getElementById('configMsg');
      try {
        const res = await fetch(`/api/config?timeout=${timeout}&demo=${demo}`, { method: 'POST' });
        const data = await res.json();
        msg.style.color = data.success ? 'var(--green)' : 'var(--red)';
        msg.innerText = data.message;
        updateStatus();   // etiket hemen güncellensin
      } catch (e) {
        msg.style.color = 'var(--red)';
        msg.innerText = 'Cihaza ulaşılamadı.';
      }
    }

    // Özel süre kutusundaki sayıyı kontrol eder, sonra kaydeder
    function saveCustomTimeout() {
      const v = parseInt(document.getElementById('timeoutInput').value, 10);
      const msg = document.getElementById('configMsg');
      if (isNaN(v) || v < 5 || v > 3600) {          // boş veya aralık dışı
        msg.style.color = 'var(--red)';
        msg.innerText = '5 ile 3600 arasında bir sayı girin.';
        return;                                     // sunucuya hiç gitme
      }
      saveConfig(v, v <= 60 ? 1 : 0);               // 1 dk ve altı demo sayılsın
    }

    // HTML'e yazmadan önce özel karakterleri zararsız hâle getirir (XSS koruması)
    function escapeHtml(s) {
      return String(s).replace(/[&<>"']/g, c => ({
        '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
      }[c]));
    }

    // Kart listesini /api/cards'tan çekip ekrana çizer
    async function loadCards() {
      try {
        const res = await fetch('/api/cards');
        const data = await res.json();
        document.getElementById('cardCount').innerText = `${data.count} / 8`;

        const list = document.getElementById('cardList');
        const sel  = document.getElementById('reserveCardSelect');
        const prevUid = sel ? sel.value : '';

        if (data.count === 0) {
          list.innerHTML = '<div style="color:var(--text-muted)">Kayıtlı kart yok.</div>';
          if (sel) sel.innerHTML = '<option value="">Otomatik (Kayıtlı kart yok)</option>';
          return;
        }

        let html = '';
        let selHtml = '<option value="">Otomatik (İlk Boş Kart)</option>';
        data.cards.forEach(c => {
          // assignedSlot 0 ise kart hiçbir rezervasyona bağlı değil
          const slotText = c.assignedSlot > 0 ? `Slot ${c.assignedSlot}` : 'Boşta';
          html += `
            <div class="card-item">
              <span><span class="card-uid">${escapeHtml(c.uid)}</span> · ${escapeHtml(c.owner)}</span>
              <div style="display:flex; align-items:center; gap:8px;">
                <span style="color:var(--text-muted)">${slotText}</span>
                <button class="btn-del" onclick="deleteCard('${escapeHtml(c.uid)}')">Sil</button>
              </div>
            </div>`;
          if (c.assignedSlot === 0) {
            selHtml += `<option value="${escapeHtml(c.uid)}">${escapeHtml(c.uid)} · ${escapeHtml(c.owner)}</option>`;
          }
        });
        list.innerHTML = html;
        if (sel) {
          sel.innerHTML = selHtml;
          if ([...sel.options].some(o => o.value === prevUid)) sel.value = prevUid;
        }
      } catch (e) {
        // ulaşılamazsa eski liste ekranda kalsın
      }
    }

    // Kart silme işlemi
    async function deleteCard(uid) {
      if (!confirm(`"${uid}" kartını silmek istediğinize emin misiniz?`)) return;
      const msg = document.getElementById('cardMsg');
      try {
        const res = await fetch(`/api/cards/delete?uid=${encodeURIComponent(uid)}`, { method: 'POST' });
        const data = await res.json();
        msg.style.color = data.success ? 'var(--green)' : 'var(--red)';
        msg.innerText = data.message;
        if (data.success) {
          loadCards();
        }
      } catch (e) {
        msg.style.color = 'var(--red)';
        msg.innerText = 'Cihaza ulaşılamadı.';
      }
    }

    // Formdaki kartı kontrol edip ESP'ye kaydeder
    async function addCard() {
      const uid  = document.getElementById('cardUidInput').value.trim().toUpperCase();
      const name = document.getElementById('cardNameInput').value.trim();
      const msg  = document.getElementById('cardMsg');

      // Düzenli ifade (regex): sadece 0-9, A-F ve boşluk, 1 ile 23 karakter arası (4 ve 7 bayt UID)
      if (!/^[0-9A-F ]{1,23}$/.test(uid)) {
        msg.style.color = 'var(--red)';
        msg.innerText = 'UID sadece 0-9, A-F ve boşluk içerebilir.';
        return;
      }

      try {
        // encodeURIComponent: boşluk, Türkçe harf gibi karakterleri adrese uygun hâle getirir
        const url = `/api/cards?uid=${encodeURIComponent(uid)}&name=${encodeURIComponent(name)}`;
        const res = await fetch(url, { method: 'POST' });
        const data = await res.json();
        msg.style.color = data.success ? 'var(--green)' : 'var(--red)';
        msg.innerText = data.message;
        if (data.success) {   // başarılıysa formu temizle ve listeyi yenile
          document.getElementById('cardUidInput').value = '';
          document.getElementById('cardNameInput').value = '';
          loadCards();
        }
      } catch (e) {
        msg.style.color = 'var(--red)';
        msg.innerText = 'Cihaza ulaşılamadı.';
      }
    }


    // Bariyeri elle açar (4 sn sonra kendiliğinden kapanır)
    async function openBarrier(gate) {
      try {
        await fetch(`/api/barrier?gate=${gate}`, { method: 'POST' });
        updateStatus();   // gösterge hemen "Açık" olsun
      } catch (e) {
        alert('Cihaza ulaşılamadı.');
      }
    }
  

    async function reserveSlot(id) {
      try {
        const cardUid = document.getElementById('reserveCardSelect')?.value || '';
        let url = `/api/reserve?slot=${id}`;
        if (cardUid) url += `&card=${encodeURIComponent(cardUid)}`;
        const res = await fetch(url, { method: 'POST' });
        const data = await res.json();
        if (!data.success) alert(data.message);
        updateStatus();
        loadCards();
      } catch (e) {
        alert('İşlem başarısız.');
      }
    }

    async function cancelSlot(id) {
      try {
        const res = await fetch(`/api/cancel?slot=${id}`, { method: 'POST' });
        const data = await res.json();
        if (!data.success) alert(data.message);
        updateStatus();
        loadCards();
      } catch (e) {
        alert('İşlem başarısız.');
      }
    }

    async function simulate(action, slotId, uid) {
      try {
        let url = `/api/simulate?action=${action}&slot=${slotId}`;
        if (uid) url += `&uid=${encodeURIComponent(uid)}`;
        await fetch(url, { method: 'POST' });
        updateStatus();
      } catch (e) {}
    }

    // İlk yükleme ve periyodik sorgulama (1.5 sn)
    loadInfo();                          // sayfa açılınca cihaz bilgisini al
    setInterval(loadInfo, 10000);        // sinyal gücü değişir, 10 sn'de bir tazele
    loadCards();                       // sayfa açılınca kartları getir
    setInterval(loadCards, 5000);      // rezervasyonla "Slot X" bilgisi değişir, 5 sn'de bir tazele
    updateStatus();
    setInterval(updateStatus, 1500);
  </script>
</body>
</html>
)rawliteral";