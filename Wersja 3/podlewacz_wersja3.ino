#include <WiFi.h> // biblioteka umozliwiajaca laczenie sie z siecia / tworzenie swojej wlasnej sieci
#include <WebServer.h> // biblioteka do tworzenia web serwera - strony internetowej na ktora moze wejsc uzytkownik po polaczniu sie z ta sama siecia co mikrokontroler
#include <time.h> // biblioteka do obslugi czasu i operacji na nim

const char* ssid = "TP-Link_6354"; // zmienna nazwy sieci wifi z ktora mikrokontroler ma sie laczyc
const char* password = "49099447"; // zmienna hasla sieci wifi z ktora mikrokontroler ma sie polaczyc

WebServer server(80); // stworzenie zmiennej serwer na porcie 80, ktory jest standardowym dla nieszyfrowanego HTTP

// ustawienie pinow dla czujnikow wilgotnosci i pomp
const int sensorsPins[3] = {3,5,7};
const int pumpPins[3] = {9,11,12};

const int dry = 8190; // zmienna dla wartosci w ktorej czujnik jest w powietrzu
const int wet = 3500; // zmienna dla wartosci w ktorej czujnik jest w wodzie

// struktura rosliny - wszystkie zwiazane z nimi zmienne znajduja sie w tej samej strukturze danych
struct Plant {
  int mode = 3; // ustawienie domyslnego trybu pracy po wlaczeniu urzadzenia, gdzie 1 = automatyczny w zaleznosci od wartosci, 2 = czasowy o ktorych godzinach ma podlewac, 3 = wylaczone
  int moisture = 0; // zmienna aktualnej wilgotnosci, ktora bedzie nadpisywana przez czujnik

  // tryb 1 = automatyczny w zaleznosci od wilgotnosci gleby rosliny
  int minMoisture = 30;
  int maxMoisture = 80;

  // tryb 2 = czasowy o danych godzinach
  String wateringTimes = "08:00, 20:00"; // biblioteka time.h pozwala na operacje na czasie w sytuacjach gdy ten jest napisem
  int wateringDurationSec = 5; // gdy wybije dana godzina ma podlewac sie przez tyle czasu ile jest ustawione tu

  // flagi
  bool queueRequest = false; // dwie pompy nie moga podlewac jednoczesnie, wiec gdy jedna podlewa, kolejna wstawiana jest do kolejki zglaszajac chec podlewania
  bool isPumping = false; // sprawdzenie czy ktoras z pomp podlewa
  unsigned long lastWateringTime = 0; // chwila czasowa w ktorej rozpoczelo sie podlewanie, potrzebne do sprawdzania jak dlugo juz jest podlewane
  int lastWateredMin = -1; // zabezpieczenie zeby nie podlewalo kilka razy o tej samej minucie czasu
};

Plant plants[3]; // zmienna tablicowa o trzech wartosciach nazwana plants, ktora ma wszystkie atrybuty ze struktury Plants

int activePump = -1; // zmienna mowiaca ktora pompa aktualnie dziala, jesli = -1 to nie dziala zadna
unsigned long cooldownTime = 0; // chwila czasowa w ktorej zakonczylo sie podlewanie, potrzebna do sprawdzania czy mozna rozpoczac kolejne podlewanie
const unsigned long cooldownDelay = 4000; // 4 sekundy odczekiwania miedzy dzialaniem pomp zeby sie schlodzilo wszystko
const unsigned long maxWateringTime = 30000; // jedna pompa moze podlewac maksymalnie 30 sekund zeby nie wyjebala mikrokontrolera

// postawienie strony i jej wyglad
// zmienna htmlPage przechowuje strone. po niej nastepuje PROGMEM ktory oznacza Program Memory, czyli przechowanie zmiennej strony w pamieci programu na stale (w pamieci Flash), 
// w ten sposob zmienna ta nie bedzie resetowana i czyszczona po kazdym resecie urzadzenia tylko bedzie stala tak, jakby wpisac  w mikrokontroler caly kod w setupie. W innym przypadku zapisalo by sie w
// SRAM-ie czyli RAM (ulotna, usuwalna pamiec po resecie urzadzenia)
// jesli chodz o to R"rawliteral to R"...() powoduje ze wszystko co bedzie miedzy nawiasami sprawi ze ciable bedzie tekstem, dalo by sie () czy "" czy // czy cokolwiek a to wciaz bedzie teskt
// a HTML jest caly w tekscie. Jest to czesto stosowane do dlugich stringow - takich jak strony takie jak ta. W ... mozna wpisac co sie chce
const char htmlPage[] PROGMEM = R"rawtext(
  <!DOCTYPE HTML><html>
  <head>
    <meta name="viewport" content="width=device-width, initial-scale=1" charset="UTF-8">
    <title>System Nawadniania</title>
    <style>
      body{
        font-family: 'Segoe UI', Arial, sans-serif;
        background-color: #121212;
        color: #e0e0e0;
        text-align: center;
        margin: 0;
        padding: 20px;
      }
      .container{
        display: flex;
        flex-wrap: wrap;
        justify-content: center;
        gap: 20px;
      }
      .card{
        background: #1e1e1e;
        padding: 20px;
        border-radius: 12px;
        width: 300px;
        box-shadow: 0 4px 15px rgba(0,0,0,0.5);
      }
      h2{
        margin-top: 0;
        color: #4CAF50;
      }
      /* Stylizacja fiolki */
      .flask-container{
        width: 60px;
        height: 120px;
        border: 4px solid #fff;
        border-radius: 0 0 30px 30px;
        position: relative;
        overflow: hidden;
        margin: 15px auto;
        background: #333;
      }
      .flask-liquid{
        position: absolute;
        bottom: 0;
        width: 100%;
        background: #2196F3;
        transition: height 0.5s ease-in-out;
      }
      .flask-glass{
        position: absolute;
        top: -10px;
        left: 15px;
        width: 22px;
        height: 130px;
        background: rgba(255,255,255,0.1);
        transform: rotate(15deg);
      }
      .moisture-text{
        font-size: 24px;
        font-weight: bold;
        margin-bottom: 15px;
      }

      input, select, button{
        width: 90%;
        padding: 8px;
        margin: 5px 0;
        border-radius: 6px;
        border: none;
        font-size: 14px;
      }
      input, select{
        background: #333;
        color: white;
        border: 1px solid #555;
      }
      button{
        background: #4CAF50;
        color: white;
        border: 1px solid #555;
        cursor: pointer;
        font-weight: bold;
        transition: 0.3s;
      }
      button:hover{
        background: #45A049;
      }
      .btn-water{
        background: #E91E63;
        margin-top: 15px;
        padding: 12px;
      }
      .btn-water:hover{
        background: #D81B60;
      }
      .active-pump{
        color: #E91E63;
        animation: blink 1s infinite;
      }
      @keyframes blink{
        50% {
          opacity: 0;
        }
      }
    </style>
  </head>
  <body>
    <h1>Panel Sterowania Pomidorami</h1>
    <div class="container" id="plants-container"></div>
    <script>
      function renderPlants(){
        let html = '';
        for(let i=0; i<3; i++){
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
              <option value="2">2. Czasowe</option>
              <option value="3">3. Wyłączone (odczyt)</option>
            </select>
            <div style="display:flex; gap:10px;">
              <input type="number" id="min-${i}" placeholder="Min %" onchange="save(${i})">
              <input type="number" id="max-${i}" placeholder="Max %" onchange="save(${i})">
            </div>
            <input type="text" id="times-${i}" placeholder="np. 08:00, 20:00" onchange="save(${i})">
            <input type="number" id="dur-${i}" placeholder="Czas lania (sek)" onchange="save(${i})">
            <button class="btn-water" onclick="waterNow(${i})">💦 PODLEJ</button>
          </div>`;
        }
        document.getElementById('plants-container').innerHTML=html;
      }
      function updateData(){
        fetch('/data').then(r => r.json()).then(data => {
          for(let i=0;i<3;i++){
            let m = data[i].moisture;
            document.getElementById(`moist-${i}`).innerText = m;
            document.getElementById(`liquid-${i}`).style.height = m + '%';
            document.getElementById(`status-${i}`).innerText = data[i].isPumping ? "(POMPUJE)" : "";
            document.getElementById(`status-${i}`).className = data[i].isPumping ? "active-pump" : "";

            if(document.activeElement.tagName !== "INPUT" && document.activeElement.tagName !== "SELECT"){
              document.getElementById(`mode-${i}`).value = data[i].mode;
              document.getElementById(`min-${i}`).value = data[i].minMoisture;
              document.getElementById(`max-${i}`).value = data[i].maxMoisture;
              document.getElementById(`times-${i}`).value = data[i].wateringTimes;
              document.getElementById(`dur-${i}`).value = data[i].wateringDurationSec;
            }
          }
        });
      }
      function save(id){
        let mode = document.getElementById(`mode-${id}`).value;
        let min = document.getElementById(`min-${id}`).value;
        let max = document.getElementById(`max-${id}`).value;
        let times = document.getElementById(`times-${id}`).value;
        let dur = document.getElementById(`dur-${id}`).value;
        fetch(`/save?id=${id}&mode=${mode}&min=${min}&max=${max}&times=${times}&dur=${dur}`);
      }
      function waterNow(id){
        fetch(`/waterNow?id=${id}`);
        alert(`Wysłano żądanie wymuszenia pompy nr ${id+1}. Rozpocznie pracę jak tylko minie blokada prądowa.`);
      }
      renderPlants();
      setInterval(updateData,2000);
    </script>
  </body>
</html>)rawtext";

// ustawienia wstepne mikrokontrolera
void setup(){
  Serial.begin(115200); // wlaczenie serial monitora do wskazania na jakim ip bedzie strona
  
  pinMode(pumpPins[0], OUTPUT); // podlaczenie pierwszej pompy
  digitalWrite(pumpPins[0], LOW); // wylaczenie pierwszej pompy
  pinMode(pumpPins[1], OUTPUT); // podlaczenie drugiej pompy
  digitalWrite(pumpPins[1], LOW); // wylaczenie drugiej pompy
  pinMode(pumpPins[2], OUTPUT); // podlaczenie trzeciej pompy
  digitalWrite(pumpPins[2], LOW); // wylaczenie trzeciej pompy

  WiFi.begin(ssid, password); // polaczenie z siecia wifi

  // konfiguracja serwera i podstron
  server.on("/", []() { // zmienna server (ktora stworzona zostala na samym poczatku) .on oznacza "na" lub "pod" bo chodzi o "/".
  // "pod linkiem z koncowka /" bedzie sie dziala funkcja []() - w tym miejscu mozna wstawic pojedyncza funkcje ktora zostala wczesniej rozpisana.
  // jednak pod "/" zawsze robi sie podstawowa strone czyli calego htmla i css'a. dlatego to wszystko co jest wyzej z html mozna po prostu wkleic tu miedzy nawiasy lub zrobic tak jak jestr zrobione
  server.send(200, "text/html", htmlPage); // tak jak sa errory 404 - brak strony, tak tutaj jest 200. to 200 odpowiada za OK - wszystko wyszlo w porzadku i nie ma zadnych errorow.
  // "text/html" oznacza ze caly ten tekst ktory jest w R"rawtext() ma zostac przekonwertowany na html a nie byc zwyklym textem. jakbym chcial zeby byl zwyklym textem bylo by text/plain.
  // na koncu podaje sie zmienna pod ktora ukrywa sie cala strona.
  });
  server.on("/data", [](){ // na podstronie /data znajduja sie wszystkie dane ktore program potrzebuje do operacji na roslinach - podlewanie, sprawdzanie wilgotnosci itd
    String json = "["; // stworzenie zmiennej json. jest to JavaScript Object Notation sluzaca do przesylania danych miedzy serwerem a strona internetowa.
    // wyglada ona: [{"dana1":"dana2"}, {"dana3":"dana4"}]. w ten sposob przypisywane sa zmienne miedzy strona a serwerem
      for(int i=0;i<3;i++){ // sa trzy czujniki i trzy pompy, wiec zamiast pisac 3 razy to samo tylko zamieniajac 0,1,2 to po prostu zrobi sie to wszystko razem w petli
        json+="{\"moisture\":"+String(plants[i].moisture)+",\"mode\":"+String(plants[i].mode)+",\"minMoisture\":"+String(plants[i].minMoisture)+",\"maxMoisture\":"+String(plants[i].maxMoisture)+",\"wateringTimes\":\""+plants[i].wateringTimes+"\""+",\"wateringDurationSec\":"+String(plants[i].wateringDurationSec)+",\"isPumping\":"+String(plants[i].isPumping)+"}";
        // wateringTimes jest Stringiem (tekstem), wiec w JSON-ie musi byc otoczony cudzyslowami \" \", inaczej wygenerowany json bylby niepoprawny i js by go nie sparsowal
        if(i<2) // jesli robi pierwszy i drugi plant to na koncu musi dodawac "," zeby dodawalo kolejne wartosci. na ostatniej juz nie moze tak robic bo nie ma nic wiecej
          json += ",";
      }
      json+="]"; // zamkniecie zmiennej json w ten sam sposob co sie zaczela
      server.send(200, "application/json", json); // wyslanie do servera bez bledu (200 - OK), aplikacji w formie zmiennej json, oraz wyslanie zmiennej json ze wszystkimi danymi
  });
  server.on("/save", []() { // na podstronie save zapisywane sa dane do zmiennych programu zeby sprawdzac logicznie co pokazane jesr
    int id = server.arg("id").toInt(); // znalezienie zmiennej id na stronie. kazda zmieniana na stronie przez uzytkownika roslina ma swoje id. zapisuj
    plants[id].mode=server.arg("mode").toInt(); // w momencie gdy uzytkownik zmienia tryb dla danej rosliny na stronie, to serwer przyjmuje ta wiadomosc, zmienia na inta i zapisuje zeby zmienic tryb
    plants[id].minMoisture=server.arg("min").toInt(); // to samo z ta i kazda kolejna wartoscia
    plants[id].maxMoisture=server.arg("max").toInt();
    plants[id].wateringTimes=server.arg("times"); // wateringTimes to String (np. "08:00, 20:00"), wiec nie moze byc konwertowane przez .toInt() - zapisujemy je wprost jako tekst
    plants[id].wateringDurationSec=server.arg("dur").toInt();
    server.send(200,"text/plain","OK"); // wyslanie na serwer ze wszystko dobrze zostalo zapisane do wartosci zmiennych programu
  });
  server.on("/waterNow", []() { // wyslanie na podstrone / funkcje waterNow ponizszych linijek
    int id = server.arg("id").toInt();
    plants[id].queueRequest=true; // zgloszenie do kolejki kolejnej rosliny do podlewania
    server.send(200,"text/plain","Zgłoszono wyzwolenie ręczne");
  });
}

bool serverStarted = false; // zmienna sprawdzajaca czy serwer sie wlaczyl. jest to po to, ze jak nagle wywali wifi, albo rozpocznie prace bez wifi, to w miedzy czasie bedzie moglo sie polaczyc z powrotem
void loop(){
  if(!serverStarted && WiFi.status() == WL_CONNECTED){ // jesli serwer wystartowal (!false = true) oraz wifi sie polaczylo to
    serverStarted = true; // zmienna mowiaca o tym czy serwer wystartowal jest juz prawdziwa
    Serial.println("\nPołączono! IP: "+WiFi.localIP().toString()); // jesli polaczylo sie z wifi to niech wysle do serial monitora:
    // \n (znak nowej linii zeby nie wyslalo sie w tej samej linii co kropki) i ip (ktore poczatkowo jest liczba) ale .toString() zmienia je w slowo
    configTime(0,0,"pool.ntp.org"); // funkcja do ustawienia aktualnego czasu. pierwsza wartosc (0) okresla w jakim timezonie znajduje sie urzadzenie.
    // druga wartosc (0) okresla jak dlugi jest dzien i jak dlugo jest slonce. ostatnia wartosc (link) laczy sie z Time Serverem - komputerem ktory stale updatuje przez internet aktualny czas
    // zamiast dwoch pierwszych 0 mozna by bylo wstawic timezoney. ale co jak nagle z dnia na dzien wysle do ameryki? bede musial zmieniac. bez sensu.
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); // set environment - ustawienie srodowiska. sluzy do ustawiania timezoneu wykorzystujac time server z poprzedniego linku.
    // najpierw mowie ze chce ustawic "TZ" czyli time zone. potem mowie jaki chce time zone ustawic i wybiera sie to z linku: https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv. 
    // na koncu jest 1 tak po prostu
    tzset(); // na koncu zawsze trzeba zrobic tzset() czyli utawienie timezoneu ktory sie wybralo
    server.begin(); // rozpoczecie serwera i stworzenie strony internetowej
  }else if(WiFi.status()!=WL_CONNECTED){ // jesli w miedzy czasie utracono polaczenie z siecia i nie ma polaczenia z wifi, to flaga serwera zmieni sie na false
    serverStarted = false; // po to, zeby nie robilo handleClient i oczekiwalo w poprzednim ifie na polacznie i stworzenie serwera
  }
  if(serverStarted){ // jesli serwer sie zrobil to moze odbierac polecenia ze strony
    server.handleClient(); // odbiera polecenia od uzytkownika, ktory klika na stronie swoje opcje. dlatego te wczesniejsze server.on() sa w setupie, 
    // bo handleClient() odpowiada za wykonywanie ich w kolko w loopie
  }
  updateSensors(); // funkcja do sprawdzania czujnikow
  manageModes(); // funkcja do wybierania trybow i logiczne dzialanie tych trybow
  managePumps(); // funkcja do sprawdzania zeby pompy nie dzialaly jednoczesnie i do zakolejkowywania ich dzialania
}

// funkcje ktore sa wywolywane w loopie
void updateSensors(){ // funkcja do sprawdzania wartosci pojemnosciowych czujnikow gleby
  for(int i=0;i<3;i++){ // zamiast pisac linijek kodu dla trzech czujnikow (0,1,2) po prostu robie for'a zmieniajac i
  int readoutMoisture = analogRead(sensorsPins[i]); // odczytanie wartosci z czujnikow
  int mappedMoisture = map(readoutMoisture, dry, wet, 0, 100); // podaje wartosc (readouutMoisture) ktora powinna miescic sie w zakresie dry - wet.
  // w zaleznosci w ktorym miejscu w tym zakresie sie miesci, wartosci mappedMoisture przypisywana jest wartosc z zakresu 0 do 100. 
  // jesli readoutMoisutre nie miesci sie w zakresie, to tez dostaje jakas wartosc, dlatego musze zrobic jeszcze:
  plants[i].moisture = constrain(mappedMoisture, 0, 100); // jesli mappedMoisture miesci sie w zakresie 0 - 100 to jest ona przypisywana do plants[i].moisture.
  // jesli jest mniejsza niz zero, to przypisywane jest 0. jesli jest wieksze niz 100 to przypisywane jest 100.
  }
}

void manageModes(){
  struct tm timeInfo; // struktura tm to struktura przechowujaca dane o aktualnym czasie ktory w chwili wywolania jest
  if (!getLocalTime(&timeInfo)) // jesli nie ma internetu i nie da sie zczytac czasu to wyjdzie z funkcji
    return;
  char currentTime[6]; // aktualny czas w postaci xx:xx:xx (6 znakow)
  strftime(currentTime, sizeof(currentTime), "%H:%M", &timeInfo); // przeksztalcenie zmiennej czasowej na napis jako:
  // strftime(zmienna docelowa, maksymalna dlugosc czasu, format https://cpp0x.pl/dokumentacja/standard-C/strftime/114, wskaznik zmiennej struktury tm)
  int currentMin = timeInfo.tm_min; // zmienna pomocnicza do zabezpieczenia przed podlaniem kilka razy o tej samej minucie

  for(int i=0; i<3; i++){
    // tryb 1. automatyczne podlewanie gdy wilgotnosc spadnie ponizej danej wartosci procentowej do momentu osiagniecia innej wartosci
    if(plants[i].mode == 1 && !plants[i].isPumping){ // jesli na ktorejs z roslin ustawiony jest tryb pierwszy i nic w danej chwili sie nie pompuje
      if(plants[i].moisture <= plants[i].minMoisture){ // to sprawdz czy aktualna wilgotnosc gleby spadla ponizej minimalnej wybranej przez uzytkownika
        plants[i].queueRequest = true; // jesli tak to ustaw pompe danej rosliny do kolejki
      }
    }

    // tryb 2. podlewanie o godzinach wybranych przez uzytkownika 
    if(plants[i].mode == 2 && !plants[i].isPumping){// jesli na ktorejs z roslin ustawiony jest tryb pierwszy i nic w danej chwili sie nie pompuje to sprawdza dalej
      if(plants[i].wateringTimes.indexOf(String(currentTime)) != -1){ // indexOf() zwraca index gdzie znajduje sie napis z pomiedzy nawiasow.
      // wiec w wateringTimes danej rosliny szukam currentTime i jesli on jest, to zwrocony zostanie jakikolwiek index (rozny od -1). jesli go nie ma to zwrocone zostanie -1
        if(plants[i].lastWateredMin != currentMin){ // sprawdzenie, czy w danej minucie nie zostalo juz podlane.
          plants[i].queueRequest = true; // dodanie pompy dla danej rosliny do kolejki podlewania
          plants[i].lastWateredMin = currentMin; // jesli wtybila dana godzina i roslina zostala podlana, to jako ostania podlana minuta zostanie ustawiona aktualna.
          // wtedy nie podleje sie drugi raz o tej wlasnie minucie
        }
      }
    }
  }
}

// zarzadznie pompami, blokowanie pompowania przez kilka pomp jednoczesnie, ustawianie kolejki
void managePumps(){
  // zatrzymywanie pomp
  if(activePump!=-1){ // jesli jest -1 to znaczy ze zadna pompa w danej chwili nie pompuje
    bool shouldStop = false; // poczatkowe ustalenie, nie powinno sie zatrzymywac dopoki ktorys z warunkow nie zostanie spelniony
    
    if(millis() - plants[activePump].lastWateringTime > (plants[activePump].wateringDurationSec * 1000)){ // millis() zwraca czas od rozpoczecia dzialania programu mikrokontrolera
    // zatem dziala to tak, ze pozniej lastWateringTime dla danej pompy ustawiany jest na millis, wiec jesli troche czasu minie, to roznica millis aktualne - millis ustalone bedzie caly czas sie zwiekszac
    // bedzie sie zwiekszac tak dlugo na ile ma byc podlewana roslina. wateringDurationSec podane jest jako np. 5 sekund, ale w c++ sekunda nie trwa 5, a 5000. np delay(500) opoznia dzialanie o 0,5 sek.
      shouldStop = true; // jesli pompuje (czyli roznica miedzy aktualnym czasem a momentem w ktorym zaczelo sie pompowac) przez dluzej niz czas przez jaki mialo sie pompowac, to ma sie zatrzymac
    }
    if(plants[activePump].mode == 1 && plants[activePump].moisture >= plants[activePump].maxMoisture){ // jesli ustawiony jest tryb 1. oraz aktualna wilgotnosc jest juz wieksza niz taka jaka ma byc to
      shouldStop = true; // powinno sie zatrzymac
    }
    if(millis() - plants[activePump].lastWateringTime>maxWateringTime){ // jesli roznica miedzy aktualnym czasem a ostatnia podlana minuta (czyli czas ile sie juz podlewa i pompuje)
    // jest dluzszy niz maksymalny dozwolony czas
      shouldStop = true; // to powinno zatrzymac pompowac
    }
    if(shouldStop){ // jesli ktorykolwiek z tych warunkow zostal spelniony to
      digitalWrite(pumpPins[activePump], LOW); // powinno wylaczyc aktualnie dzialajaca pompe
      plants[activePump].isPumping = false; // ustawic ze juz sie nic nie pompuje na tej danej pompie
      activePump = -1; // ustawic na ogolnej zmiennej ze nic sie nie pompuje
      cooldownTime = millis(); // ustawienie czasu, w ktorym zakonczylo sie pompowanie jako cooldown, do pozniejszego sprawdzania czy mozna juz wlaczac pompe po tym, jak wczesniejsza sie wylaczyla
    }
  }
  // uruchamianie pomp
  if(activePump == -1 && (millis()-cooldownTime>cooldownDelay)){ // jesli zadna z pomp nie pompuje (-1) oraz minelo juz odpowiednio duzo czasu od ostatniego pompowania
    for(int i=0; i<3;i++){ // przechodzenie przez kazda z roslin zeby sprawdzic 
      if(plants[i].queueRequest){ // czy ktoras z nich czeka w kolejce na podlewanie
        activePump = i; // ustawienie pompy z -1 na wartosc tej ktora sie wlaczy i ma zostac wylaczona w poprzedniej czesci kodu
        plants[i].queueRequest = false; // jako ze pompa sie wlaczyla to nie jest juz w kolejce
        plants[i].isPumping = true; // przelaczenie ze dla danej rosliny pompowana jest woda
        plants[i].lastWateringTime = millis(); // ustawienie momentu w ktorym rozpoczelo sie pompowanie, potrzebne do sprawdzania warunkow dlugosci pompowania
        digitalWrite(pumpPins[i], HIGH); // wlaczenie danej pompy
        break; // tylko jedna pompa z kolejki (pierwsza ktora nastapi) zostanie wlaczona. jesli byloby wiecej w kolejce i by sie nie wyszlo z petli, to nastepna z niej by sie wlaczyla
      }
    }
  }
}
