/*
  Radio FM: D1 Mini (ESP8266) + TEA5767 + OLED SSD1306 I2C + 4 przyciski
  Kod powstal przy pomocy AI (Muse); testy na sprzecie
  i decyzje projektowe: FlyLokietek.
  Wersja testowa v0.2 (23.12.2026)
  v0.2: dlugie nacisniecie MUTE przelacza MONO/STEREO (test
  przesterowania), ekran odswiezany tylko przy zmianie stanu
  (mniej zaklocen cyfrowych w audio).

  Zakres: 87,5-108,0 MHz (europejski standard; dolna granica 87,5,
  zeby nie ucinac stacji 87,6-87,9 - jedna stala FREQ_MIN_X10 nizej).

  Podlaczenie:
    D1 (GPIO5)  = SCL  (OLED + TEA5767)
    D2 (GPIO4)  = SDA  (OLED + TEA5767)
    D5 (GPIO14) = przycisk "-"    do GND
    D6 (GPIO12) = przycisk "+"    do GND
    D7 (GPIO13) = przycisk SEEK   do GND (krotkie: szukaj w gore,
                                          dlugie: szukaj w dol)
    D0 (GPIO16) = przycisk MUTE   do GND, WYMAGA zewnetrznego
                  rezystora 10k miedzy D0 a 3V3 (GPIO16 nie ma
                  wewnetrznego pull-upu)
    3V3 -> VCC OLED i TEA5767, GND -> GND obu modulow
    UWAGA: pin BUS MODE modulu TEA5767 MUSI byc koniecznie
    polaczony z GND - to wlacza tryb I2C, bez tego tuner
    nie odpowiada i radio nie zadziala.
  Wi-Fi jest wylaczone w programie (mniej zaklocen dla FM).
*/

#include <Wire.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>

// ---------- Konfiguracja ----------
static const uint16_t FREQ_MIN_X10 = 875;    // 87,5 MHz
static const uint16_t FREQ_MAX_X10 = 1080;   // 108,0 MHz
static const uint16_t FREQ_DEF_X10 = 980;    // start, gdy brak zapisu

static const uint8_t PIN_SCL = D1;
static const uint8_t PIN_SDA = D2;
static const uint8_t PIN_BTN_DOWN = D5;
static const uint8_t PIN_BTN_UP   = D6;
static const uint8_t PIN_BTN_SEEK = D7;
static const uint8_t PIN_BTN_MUTE = D0;

static const uint8_t TEA_ADDR = 0x60;

// ---------- Stan ----------
uint16_t freqX10 = FREQ_DEF_X10;
bool muted = false;
bool monoForce = false;   // wymuszone mono (dlugie MUTE)
bool teaPresent = false;
bool oledPresent = false;
uint8_t oledAddr = 0x3C;
uint8_t sigLevel = 0;      // 0-15 z TEA5767
bool stereo = false;
uint32_t freqChangedAt = 0;
bool freqDirty = false;

// ============================================================
//  Minimalny sterownik OLED SSD1306 128x64 (bez bibliotek)
// ============================================================
static uint8_t fb[1024];

static void oledCmd(uint8_t c) {
  Wire.beginTransmission(oledAddr);
  Wire.write(0x00);
  Wire.write(c);
  Wire.endTransmission();
}

static bool oledInit(uint8_t addr) {
  oledAddr = addr;
  Wire.beginTransmission(addr);
  if (Wire.endTransmission() != 0) return false;
  static const uint8_t initSeq[] = {
    0xAE,             // display off
    0xD5, 0x80,       // clock divide
    0xA8, 0x3F,       // multiplex 64
    0xD3, 0x00,       // display offset
    0x40,             // start line 0
    0x8D, 0x14,       // charge pump on
    0x20, 0x00,       // horizontal addressing
    0xA1,             // segment remap
    0xC8,             // COM scan descending
    0xDA, 0x12,       // COM pins
    0x81, 0xCF,       // contrast
    0xD9, 0xF1,       // pre-charge
    0xDB, 0x40,       // VCOMH
    0xA4,             // display from RAM
    0xA6,             // normal (not inverted)
    0xAF              // display on
  };
  for (uint8_t c : initSeq) oledCmd(c);
  return true;
}

static void fbClear() { memset(fb, 0, sizeof(fb)); }

static void fbPixel(int x, int y) {
  if (x < 0 || x > 127 || y < 0 || y > 63) return;
  fb[x + (y / 8) * 128] |= (1 << (y % 8));
}

static void fbRect(int x, int y, int w, int h) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) fbPixel(i, j);
}

static void oledFlush() {
  if (!oledPresent) return;
  oledCmd(0x21); oledCmd(0); oledCmd(127);   // kolumny
  oledCmd(0x22); oledCmd(0); oledCmd(7);     // strony
  for (int i = 0; i < 1024; i += 32) {
    Wire.beginTransmission(oledAddr);
    Wire.write(0x40);
    for (int j = 0; j < 32; j++) Wire.write(fb[i + j]);
    Wire.endTransmission();
  }
}

// ---------- Font 3x5 ----------
struct Glyph { char c; uint8_t r[5]; };
static const Glyph FONT[] = {
  {'0',{7,5,5,5,7}}, {'1',{2,6,2,2,7}}, {'2',{7,1,7,4,7}},
  {'3',{7,1,7,1,7}}, {'4',{5,5,7,1,1}}, {'5',{7,4,7,1,7}},
  {'6',{7,4,7,5,7}}, {'7',{7,1,2,2,2}}, {'8',{7,5,7,5,7}},
  {'9',{7,5,7,1,7}},
  {'A',{2,5,7,5,5}}, {'B',{6,5,6,5,6}}, {'C',{3,4,4,4,3}},
  {'D',{6,5,5,5,6}}, {'E',{7,4,6,4,7}}, {'F',{7,4,6,4,4}},
  {'G',{3,4,5,5,3}}, {'H',{5,5,7,5,5}}, {'I',{7,2,2,2,7}},
  {'J',{1,1,1,5,2}}, {'K',{5,5,6,5,5}}, {'L',{4,4,4,4,7}},
  {'M',{5,7,5,5,5}}, {'N',{5,7,7,7,5}}, {'O',{2,5,5,5,2}},
  {'P',{6,5,6,4,4}}, {'Q',{2,5,5,6,3}}, {'R',{6,5,6,5,5}},
  {'S',{3,4,2,1,6}}, {'T',{7,2,2,2,2}}, {'U',{5,5,5,5,7}},
  {'V',{5,5,5,5,2}}, {'W',{5,5,5,7,5}}, {'X',{5,5,2,5,5}},
  {'Y',{5,5,2,2,2}}, {'Z',{7,1,2,4,7}},
  {'.',{0,0,0,0,2}}, {':',{0,2,0,2,0}}, {'-',{0,0,7,0,0}},
  {'+',{0,2,7,2,0}}, {'/',{1,1,2,4,4}}, {'<',{1,2,4,2,1}},
  {'>',{4,2,1,2,4}}, {'%',{5,1,2,4,5}}, {' ',{0,0,0,0,0}},
};

static void drawChar(int x, int y, char c, int scale) {
  if (c >= 'a' && c <= 'z') c -= 32;
  const Glyph* g = nullptr;
  for (const Glyph& it : FONT) if (it.c == c) { g = &it; break; }
  if (!g) return;
  for (int row = 0; row < 5; row++)
    for (int col = 0; col < 3; col++)
      if (g->r[row] & (1 << (2 - col)))
        fbRect(x + col * scale, y + row * scale, scale, scale);
}

static int textWidth(const char* s, int scale) {
  return (int)strlen(s) * 4 * scale - scale;
}

static void drawText(int x, int y, const char* s, int scale) {
  for (int i = 0; s[i]; i++) drawChar(x + i * 4 * scale, y, s[i], scale);
}

static void drawTextCentered(int y, const char* s, int scale) {
  drawText((128 - textWidth(s, scale)) / 2, y, s, scale);
}

// ============================================================
//  TEA5767
// ============================================================
static void teaWrite(uint16_t fX10, bool mute) {
  if (!teaPresent) return;
  // PLL = 4 * (f + 225 kHz) / 32,768 kHz
  uint32_t pll = (uint32_t)(4.0 * ((double)fX10 * 100000.0 + 225000.0) / 32768.0 + 0.5);
  uint8_t b[5];
  b[0] = (uint8_t)((pll >> 8) & 0x3F) | (mute ? 0x80 : 0x00);
  b[1] = (uint8_t)(pll & 0xFF);
  b[2] = 0xB0 | (monoForce ? 0x08 : 0x00);  // HLSI=1, bit MS = mono
  b[3] = 0x1E;  // XTAL=32,768kHz, pasmo EU, soft mute+HCC+SNC wl.
  b[4] = 0x00;  // deemfaza 50 us (Europa)
  Wire.beginTransmission(TEA_ADDR);
  Wire.write(b, 5);
  Wire.endTransmission();
}

static bool teaRead(uint8_t& level, bool& st, uint8_t& ifCounter) {
  if (!teaPresent) return false;
  if (Wire.requestFrom((int)TEA_ADDR, 5) != 5) return false;
  uint8_t b[5];
  for (int i = 0; i < 5; i++) b[i] = Wire.read();
  st = (b[2] & 0x80) != 0;
  ifCounter = b[2] & 0x7F;
  level = (b[3] >> 4) & 0x0F;
  return true;
}

static void setFreq(uint16_t fX10) {
  if (fX10 < FREQ_MIN_X10) fX10 = FREQ_MIN_X10;
  if (fX10 > FREQ_MAX_X10) fX10 = FREQ_MAX_X10;
  freqX10 = fX10;
  teaWrite(freqX10, muted);
  freqChangedAt = millis();
  freqDirty = true;
}

// Szukanie stacji krokami co 0,1 MHz; stacja = poziom >= 7
// i licznik IF blisko 0x37 (55), czyli dokladnie na czestotliwosci.
static void seek(int dir) {
  uint16_t start = freqX10;
  for (int i = 0; i < 210; i++) {
    int32_t f = (int32_t)freqX10 + dir;
    if (f > FREQ_MAX_X10) f = FREQ_MIN_X10;
    if (f < FREQ_MIN_X10) f = FREQ_MAX_X10;
    freqX10 = (uint16_t)f;
    teaWrite(freqX10, true);          // wyciszenie na czas szukania
    drawScreen(true);
    delay(45);
    uint8_t level, ifc; bool st;
    if (teaRead(level, st, ifc)) {
      sigLevel = level; stereo = st;
      if (level >= 7 && ifc >= 50 && ifc <= 60) {
        teaWrite(freqX10, muted);
        freqChangedAt = millis(); freqDirty = true;
        return;
      }
    }
    if (freqX10 == start) break;
    // dowolny przycisk przerywa szukanie
    if (digitalRead(PIN_BTN_DOWN) == LOW || digitalRead(PIN_BTN_UP) == LOW ||
        digitalRead(PIN_BTN_MUTE) == LOW) break;
  }
  teaWrite(freqX10, muted);
  freqChangedAt = millis(); freqDirty = true;
}

// ============================================================
//  Ekran
// ============================================================
static void drawScreen(bool seeking) {
  if (!oledPresent) return;
  // Nie odswiezaj ekranu, gdy nic sie nie zmienilo: kazdy zapis
  // 1 KB po I2C to paczka zaklocen cyfrowych w torze audio.
  static uint32_t lastSig = 0xFFFFFFFF;
  uint32_t sig = freqX10 | ((uint32_t)sigLevel << 12) |
                 (stereo ? 1UL << 16 : 0) | (muted ? 1UL << 17 : 0) |
                 (monoForce ? 1UL << 18 : 0) | (teaPresent ? 1UL << 19 : 0) |
                 ((uint32_t)(digitalRead(PIN_BTN_DOWN) == LOW) << 20) |
                 ((uint32_t)(digitalRead(PIN_BTN_UP) == LOW) << 21) |
                 ((uint32_t)(digitalRead(PIN_BTN_SEEK) == LOW) << 22) |
                 ((uint32_t)(digitalRead(PIN_BTN_MUTE) == LOW) << 23);
  if (!seeking && sig == lastSig) return;
  lastSig = sig;
  fbClear();
  drawText(0, 0, "FM RADIO", 1);
  const char* mode = muted ? "MUTE" : (monoForce ? "MONO" : (stereo ? "STEREO" : "MONO"));
  drawText(128 - textWidth(mode, 1), 0, mode, 1);

  char buf[16];
  if (!teaPresent) {
    drawTextCentered(22, "BRAK TEA5767", 2);
  } else if (seeking) {
    snprintf(buf, sizeof(buf), "%u.%u", freqX10 / 10, freqX10 % 10);
    drawTextCentered(14, buf, 5);
    drawTextCentered(44, "SEEK...", 1);
  } else {
    snprintf(buf, sizeof(buf), "%u.%u", freqX10 / 10, freqX10 % 10);
    drawTextCentered(12, buf, 5);
    drawTextCentered(40, "MHZ", 1);
  }

  // Pasek sygnalu
  fbRect(0, 50, 128, 1);
  int barW = (int)sigLevel * 128 / 15;
  if (barW > 0) fbRect(0, 52, barW, 5);
  snprintf(buf, sizeof(buf), "POZIOM %u/15", sigLevel);
  drawText(0, 58, buf, 1);

  // Surowe stany przyciskow (pomoc przy testowaniu okablowania):
  // 1 = wcisniety. Kolejnosc: - + SEEK MUTE
  char btns[8];
  btns[0] = digitalRead(PIN_BTN_DOWN) == LOW ? '1' : '0';
  btns[1] = digitalRead(PIN_BTN_UP)   == LOW ? '1' : '0';
  btns[2] = digitalRead(PIN_BTN_SEEK) == LOW ? '1' : '0';
  btns[3] = digitalRead(PIN_BTN_MUTE) == LOW ? '1' : '0';
  btns[4] = 0;
  drawText(128 - textWidth(btns, 1), 58, btns, 1);

  oledFlush();
}

// ============================================================
//  Przyciski z debouncingiem i dlugim nacisnieciem
// ============================================================
struct Button {
  uint8_t pin;
  bool lastRaw = HIGH;
  bool stable = HIGH;
  uint32_t changedAt = 0;
  uint32_t pressedAt = 0;
  bool longFired = false;
  // zwraca: 0 = nic, 1 = krotkie (przy puszczeniu), 2 = dlugie (w trakcie)
  int update() {
    bool raw = digitalRead(pin);
    uint32_t now = millis();
    if (raw != lastRaw) { lastRaw = raw; changedAt = now; }
    if (raw != stable && now - changedAt > 30) {
      stable = raw;
      if (stable == LOW) { pressedAt = now; longFired = false; }
      else if (!longFired) return 1;
    }
    if (stable == LOW && !longFired && now - pressedAt > 700) {
      longFired = true;
      return 2;
    }
    return 0;
  }
  bool held() const { return stable == LOW; }
};

Button btnDown{PIN_BTN_DOWN}, btnUp{PIN_BTN_UP},
       btnSeek{PIN_BTN_SEEK}, btnMute{PIN_BTN_MUTE};

// ============================================================
void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();
  delay(10);

  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
  pinMode(PIN_BTN_UP,   INPUT_PULLUP);
  pinMode(PIN_BTN_SEEK, INPUT_PULLUP);
  pinMode(PIN_BTN_MUTE, INPUT);        // zewnetrzny pull-up 10k do 3V3
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(100000);

  Serial.println("\nSkan I2C:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf("  znaleziono 0x%02X\n", a);
  }

  oledPresent = oledInit(0x3C) || oledInit(0x3D);
  Serial.printf("OLED: %s (0x%02X)\n", oledPresent ? "OK" : "BRAK", oledAddr);

  Wire.beginTransmission(TEA_ADDR);
  teaPresent = (Wire.endTransmission() == 0);
  Serial.printf("TEA5767: %s\n", teaPresent ? "OK" : "BRAK");

  EEPROM.begin(16);
  uint16_t saved = EEPROM.read(0) | (EEPROM.read(1) << 8);
  if (saved >= FREQ_MIN_X10 && saved <= FREQ_MAX_X10) freqX10 = saved;
  teaWrite(freqX10, muted);
  drawScreen(false);
}

void loop() {
  static uint32_t lastStatus = 0;
  static uint32_t lastRepeat = 0;

  int evDown = btnDown.update();
  int evUp   = btnUp.update();
  int evSeek = btnSeek.update();
  int evMute = btnMute.update();

  if (evDown == 1) setFreq(freqX10 - 1);
  if (evUp == 1)   setFreq(freqX10 + 1);

  // Przytrzymanie -/+ : szybkie przestrajanie co 0,1 MHz
  if ((btnDown.held() || btnUp.held()) && millis() - lastRepeat > 130 &&
      (btnDown.longFired || btnUp.longFired)) {
    lastRepeat = millis();
    setFreq(freqX10 + (btnUp.held() ? 1 : -1));
  }

  if (evSeek == 1) seek(+1);        // krotkie: szukaj w gore
  if (evSeek == 2) seek(-1);        // dlugie: szukaj w dol

  if (evMute == 1) {
    muted = !muted;
    teaWrite(freqX10, muted);
  }
  if (evMute == 2) {          // dlugie MUTE: mono/stereo
    monoForce = !monoForce;
    teaWrite(freqX10, muted);
  }

  if (millis() - lastStatus > 250) {
    lastStatus = millis();
    uint8_t level, ifc; bool st;
    if (teaRead(level, st, ifc)) { sigLevel = level; stereo = st; }
    drawScreen(false);
  }

  // Zapis czestotliwosci po 2 s bez zmian
  if (freqDirty && millis() - freqChangedAt > 2000) {
    freqDirty = false;
    EEPROM.write(0, freqX10 & 0xFF);
    EEPROM.write(1, freqX10 >> 8);
    EEPROM.commit();
  }
}
