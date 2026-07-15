#include <WiFi.h>
#include <WebServer.h>
#include <time.h>

// --- KONFIGURACJA SIECI ---
const char* ssid = "***";
const char* password = "***";

WebServer server(80);

// --- KONFIGURACJA SPRZĘTU ---
const int SENSOR_PINS[3] = {3, 5, 7};
const int PUMP_PINS[3] = {9, 11, 12};

// Kalibracja czujników pojemnościowych (13-bit ADC)
const int MOISTURE_DRY = 8190; 
const int MOISTURE_WET = 3500;

// --- STRUKTURA DANYCH ROŚLINY ---
struct Plant {
  int mode = 3; // 1 = Auto, 2 = Czas, 3 = Wyłączone
  int currentMoisture = 0;
  
  // Tryb 1: Auto
  int minMoisture = 30; // Zaczyna podlewać poniżej 30%
  int maxMoisture = 80; // Kończy podlewać na 80%
  
  // Tryb 2: Czasowy i Ręczny
  String scheduleTimes = "08:00,20:00"; // Godziny po przecinku
  int durationSec = 5; // Czas lania wody
  
  // Flagi systemowe
  bool queueRequest = false; 
  bool isPumping = false;
  unsigned long manualStartTime = 0;
  int lastWateredMinute = -1; // Zabezpieczenie przed dublowaniem w Trybie 2
};

Plant plants[3];

// --- ZARZĄDZANIE MOCĄ (KOLEJKA) ---
int activePump = -1; // -1 oznacza, że żadna pompa nie działa
unsigned long cooldownTimer = 0;
const unsigned long COOLDOWN_DELAY = 4000; // 4 sekundy przerwy między pompami
const unsigned long MAX_PUMP_SAFETY_TIME = 30000; // Max 30 sekund działania pompy (bezpiecznik)

// --- KOD HTML STRONY (PROGMEM) ---
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML><html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1" charset="UTF-8">
  <title>System Nawadniania</title>
  <style>
    body { font-family: 'Segoe UI', Arial, sans-serif; background-color: #121212; color: #e0e0e0; text-align: center; margin: 0; padding: 20px; }
    .container { display: flex; flex-wrap: wrap; justify-content: center; gap: 20px; }
    .card { background: #1e1e1e; padding: 20px; border-radius: 12px; width: 300px; box-shadow: 0 4px 15px rgba(0,0,0,0.5); }
    h2 { margin-top: 0; color: #4CAF50; }
    /* Stylizacja fiolki */
    .flask-container { width: 60px; height: 120px; border: 4px solid #fff; border-radius: 0 0 30px 30px; position: relative; overflow: hidden; margin: 15px auto; background: #333; }
    .flask-liquid { position: absolute; bottom: 0; width: 100%; background: #2196F3; transition: height 0.5s ease-in-out; }
    .flask-glass { position: absolute; top: -10px; left: 15px; width: 22px; height: 130px; background: rgba(255,255,255,0.1); transform: rotate(15deg); }
    .moisture-text { font-size: 24px; font-weight: bold; margin-bottom: 15px; }
    
    input, select, button { width: 90%; padding: 8px; margin: 5px 0; border-radius: 6px; border: none; font-size: 14px; }
    input, select { background: #333; color: white; border: 1px solid #555; }
    button { background: #4CAF50; color: white; cursor: pointer; font-weight: bold; transition: 0.3s; }
    button:hover { background: #45a049; }
    .btn-water { background: #E91E63; margin-top: 15px; padding: 12px; }
    .btn-water:hover { background: #D81B60; }
    .active-pump { color: #E91E63; animation: blink 1s infinite; }
    @keyframes blink { 50% { opacity: 0; } }
  </style>
</head>
<body>
  <h1>Panel Sterowania Pomidorami</h1>
  <div class="container" id="plants-container">
    </div>

  <script>
    function renderPlants() {
      let html = '';
      for(let i=0; i<3; i++) {
        html += `<div class="card">
          <h2>Roślina ${i+1} <span id="status-${i}"></span></h2>
          <div class="flask-container">
            <div class="flask-liquid" id="liquid-${i}" style="height: 0%;"></div>
            <div class="flask-glass"></div>
          </div>
          <div class="moisture-text"><span id="moist-${i}">0</span>%</div>
          
          <label>Tryb pracy:</label>
          <select id="mode-${i}" onchange="save(${i})">
            <option value="1">1. Auto (Min/Max Wilg.)</option>
            <option value="2">2. Czasowe (Harmonogram)</option>
            <option value="3">3. Wyłączone (Tylko odczyt)</option>
          </select>

          <div style="display:flex; gap:10px;">
            <input type="number" id="min-${i}" placeholder="Min %" onchange="save(${i})">
            <input type="number" id="max-${i}" placeholder="Max %" onchange="save(${i})">
          </div>
          <input type="text" id="times-${i}" placeholder="np. 08:00, 20:00" onchange="save(${i})">
          <input type="number" id="dur-${i}" placeholder="Czas lania (sek)" onchange="save(${i})">
          
          <button class="btn-water" onclick="waterNow(${i})">💧 PODLEJ TERAZ</button>
        </div>`;
      }
      document.getElementById('plants-container').innerHTML = html;
    }

    function updateData() {
      fetch('/data').then(r => r.json()).then(data => {
        for(let i=0; i<3; i++) {
          let m = data[i].moisture;
          document.getElementById(`moist-${i}`).innerText = m;
          document.getElementById(`liquid-${i}`).style.height = m + '%';
          document.getElementById(`status-${i}`).innerText = data[i].isPumping ? "(POMPUJE)" : "";
          document.getElementById(`status-${i}`).className = data[i].isPumping ? "active-pump" : "";
          
          if(document.activeElement.tagName !== "INPUT" && document.activeElement.tagName !== "SELECT") {
            document.getElementById(`mode-${i}`).value = data[i].mode;
            document.getElementById(`min-${i}`).value = data[i].minMoisture;
            document.getElementById(`max-${i}`).value = data[i].maxMoisture;
            document.getElementById(`times-${i}`).value = data[i].scheduleTimes;
            document.getElementById(`dur-${i}`).value = data[i].durationSec;
          }
        }
      });
    }

    function save(id) {
      let mode = document.getElementById(`mode-${id}`).value;
      let min = document.getElementById(`min-${id}`).value;
      let max = document.getElementById(`max-${id}`).value;
      let times = document.getElementById(`times-${id}`).value;
      let dur = document.getElementById(`dur-${id}`).value;
      fetch(`/save?id=${id}&mode=${mode}&min=${min}&max=${max}&times=${times}&dur=${dur}`);
    }

    function waterNow(id) {
      fetch(`/waterNow?id=${id}`);
      alert(`Wysłano żądanie wymuszenia pompy nr ${id+1}. Rozpocznie pracę jak tylko minie blokada prądowa.`);
    }

    renderPlants();
    setInterval(updateData, 2000);
  </script>
</body>
</html>)rawliteral";

void setup() {
  Serial.begin(115200);
  
  // Konfiguracja pinów
  for(int i=0; i<3; i++) {
    pinMode(PUMP_PINS[i], OUTPUT);
    digitalWrite(PUMP_PINS[i], LOW);
  }

  // Połączenie z Wi-Fi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nPołączono! IP: " + WiFi.localIP().toString());

  // Konfiguracja serwera czasu NTP (Polska strefa czasowa)
  configTime(0, 0, "pool.ntp.org");
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();

  // Endpointy serwera WWW
  server.on("/", []() { server.send(200, "text/html", index_html); });
  
  server.on("/data", []() {
    String json = "[";
    for(int i=0; i<3; i++) {
      json += "{\"moisture\":" + String(plants[i].currentMoisture) + 
              ",\"mode\":" + String(plants[i].mode) + 
              ",\"minMoisture\":" + String(plants[i].minMoisture) + 
              ",\"maxMoisture\":" + String(plants[i].maxMoisture) + 
              ",\"scheduleTimes\":\"" + plants[i].scheduleTimes + "\"" + 
              ",\"durationSec\":" + String(plants[i].durationSec) + 
              ",\"isPumping\":" + String(plants[i].isPumping) + "}";
      if(i < 2) json += ",";
    }
    json += "]";
    server.send(200, "application/json", json);
  });

  server.on("/save", []() {
    int id = server.arg("id").toInt();
    plants[id].mode = server.arg("mode").toInt();
    plants[id].minMoisture = server.arg("min").toInt();
    plants[id].maxMoisture = server.arg("max").toInt();
    plants[id].scheduleTimes = server.arg("times");
    plants[id].durationSec = server.arg("dur").toInt();
    server.send(200, "text/plain", "OK");
  });

  server.on("/waterNow", []() {
    int id = server.arg("id").toInt();
    plants[id].queueRequest = true; // Zgłoszenie żądania do kolejki blokady
    server.send(200, "text/plain", "Zgłoszono wyzwolenie ręczne");
  });

  server.begin();
}

void loop() {
  server.handleClient();
  updateSensors();
  checkSchedules();
  managePumpsState();
}

// --- FUNKCJE LOGIKI ---

void updateSensors() {
  for(int i=0; i<3; i++) {
    int raw = analogRead(SENSOR_PINS[i]);
    // Konwersja na procenty z zabezpieczeniem wykraczania poza zakres (0-100%)
    int mapped = map(raw, MOISTURE_DRY, MOISTURE_WET, 0, 100);
    plants[i].currentMoisture = constrain(mapped, 0, 100);
  }
}

void checkSchedules() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return;

  char currentTime[6];
  strftime(currentTime, sizeof(currentTime), "%H:%M", &timeinfo);
  int currentMin = timeinfo.tm_min;

  for(int i=0; i<3; i++) {
    // Logika Trybu 1: Auto Wilgotność
    if(plants[i].mode == 1 && !plants[i].isPumping) {
      if(plants[i].currentMoisture <= plants[i].minMoisture) {
        plants[i].queueRequest = true; // Wilgotność spadła, wstaw do kolejki
      }
    }
    
    // Logika Trybu 2: Harmonogram Czasowy
    if(plants[i].mode == 2 && !plants[i].isPumping) {
      if(plants[i].scheduleTimes.indexOf(String(currentTime)) != -1) {
        // Zabezpieczenie: odpal tylko raz w danej minucie
        if(plants[i].lastWateredMinute != currentMin) {
          plants[i].queueRequest = true;
          plants[i].lastWateredMinute = currentMin;
        }
      }
    }
  }
}

// GŁÓWNA MASZYNA STANÓW: Zarządzanie pompami, blokady sprzętowe prądu
void managePumpsState() {
  // 1. ZATRZYMANIE DZIAŁAJĄCEJ POMPY
  if (activePump != -1) {
    bool shouldStop = false;
    
    // Warunek stopu dla ręcznego podlania lub harmonogramu (Czasowy)
    if (millis() - plants[activePump].manualStartTime > (plants[activePump].durationSec * 1000)) {
      shouldStop = true;
    }
    
    // Zastąpienie warunku czasowego w trybie Auto -> pompujemy do osiągnięcia maxMoisture
    if (plants[activePump].mode == 1 && plants[activePump].currentMoisture >= plants[activePump].maxMoisture) {
      shouldStop = true;
    }

    // Twardy bezpiecznik (np. jeśli wężyk wypadnie z doniczki, wyłącz po MAX_PUMP_SAFETY_TIME)
    if (millis() - plants[activePump].manualStartTime > MAX_PUMP_SAFETY_TIME) {
      shouldStop = true;
    }

    if (shouldStop) {
      digitalWrite(PUMP_PINS[activePump], LOW);
      plants[activePump].isPumping = false;
      activePump = -1;
      cooldownTimer = millis(); // Start czasu stygnięcia prądowego zasilacza
    }
  }

  // 2. URUCHOMIENIE POMPY Z KOLEJKI (Tylko jeśli żadna nie działa i minął cooldown)
  if (activePump == -1 && (millis() - cooldownTimer > COOLDOWN_DELAY)) {
    for (int i=0; i<3; i++) {
      if (plants[i].queueRequest) {
        // Aktywuj tę pompę i zablokuj resztę
        activePump = i;
        plants[i].queueRequest = false; // Ściągnij żądanie z kolejki
        plants[i].isPumping = true;
        plants[i].manualStartTime = millis();
        digitalWrite(PUMP_PINS[i], HIGH);
        break; // Ważne: Wyjdź z pętli od razu, by uruchomić tylko jedną pompę!
      }
    }
  }
}