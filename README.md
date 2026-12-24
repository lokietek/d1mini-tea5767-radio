# Radio FM — D1 Mini + TEA5767 + OLED

Radio FM na płytce **D1 Mini (ESP8266)**, tunerze **TEA5767** i
wyświetlaczu OLED SSD1306 I2C z czterema przyciskami.

Status: potwierdzone na sprzęcie 23.12.2026 — radio, wyświetlacz
i przyciski działają.

FM radio built on a **D1 Mini (ESP8266)**, a **TEA5767** tuner and an
SSD1306 I2C OLED display with four buttons. Hardware-verified on
2026-12-23 — the radio, display and buttons work.

Wersja v0.2 (23.12.2026). Tylko FM, zakres **87,5–108,0 MHz**
(europejski standard; dolna granica celowo 87,5 zamiast 88,0, żeby nie
ucinać ewentualnych stacji 87,6–87,9 — do zmiany jedną stałą w kodzie).

## Założenia sprzętowe

- Wyświetlacz to OLED **SSD1306 128×64** I2C (adres 0x3C albo 0x3D —
  program wykrywa oba).
- Cztery przyciski zwierają do GND.
- Kolejność pinów zasilania OLED sprawdzić na płytce przed
  podłączeniem (w OLED-ach bywa GND/VCC albo VCC/GND i pomyłka
  zabija wyświetlacz).

## Podłączenie

| D1 Mini | Do czego |
|---|---|
| D1 (GPIO5) | SCL — OLED i TEA5767 |
| D2 (GPIO4) | SDA — OLED i TEA5767 |
| D5 (GPIO14) | przycisk „−" do GND |
| D6 (GPIO12) | przycisk „+" do GND |
| D7 (GPIO13) | przycisk SEEK do GND |
| D0 (GPIO16) | przycisk MUTE do GND + rezystor 10 kΩ między D0 a 3V3 |
| 3V3 | VCC OLED i TEA5767 |
| GND | GND OLED i TEA5767 |
| GND | **BUS MODE modułu TEA5767 — koniecznie!** |

> ⚠️ **Pin BUS MODE modułu TEA5767 musi być koniecznie połączony
> z GND.** To przełącza moduł w tryb I2C. Bez tego połączenia tuner
> nie odpowiada na magistrali I2C i radio nie zadziała.
>
> ⚠️ **The TEA5767 module's BUS MODE pin must be connected to GND.**
> This selects I2C mode; without it the tuner does not respond on
> the I2C bus and the radio will not work.

D0 wymaga zewnętrznego rezystora podciągającego, bo GPIO16 nie ma
wewnętrznego pull-upu. Bez niego przycisk MUTE może sam się przełączać.

Uwaga: obecna D1 Mini Martina ma diodę RGB na D5/D6/D7 (projekt strobo) —
do radia najlepiej druga D1 Mini.

## Audio

TEA5767 daje tylko sygnał liniowy (~75 mV). Do głośnika potrzebny
wzmacniacz, np. PAM8403 z potencjometrem głośności, zasilany z 5 V
(wspólna masa z D1 Mini). Antena: ok. 75 cm drutu albo antena teleskopowa.

## Obsługa v0.2

- „−" / „+" — strojenie co 0,1 MHz; przytrzymanie — szybkie przestrajanie
- SEEK krótko — szukanie stacji w górę; SEEK długo — w dół;
  dowolny inny przycisk przerywa szukanie
- MUTE krótko — wyciszenie; MUTE długo — przełączenie MONO/STEREO
  (test: czy przesterowanie znika w mono)
- Ekran odświeżany tylko przy zmianie stanu (mniej zakłóceń cyfrowych)
- Ekran: częstotliwość, STEREO/MONO, pasek poziomu sygnału (0–15),
  w prawym dolnym rogu surowe stany przycisków (− + SEEK MUTE) do
  weryfikacji okablowania
- Ostatnia częstotliwość zapisuje się w pamięci i wraca po włączeniu
- Wi-Fi wyłączone w programie (mniej zakłóceń dla FM)
- Na Serial (115200) program wypisuje skan I2C i wykryte moduły

## Wgrywanie

Gotowy firmware znajduje się w zakładce **Releases** jako załącznik
`d1mini-tea5767-radio-firmware-v0.2.0.zip`. Rozpakuj go i wgraj
`D1Mini-TEA5767-Radio-v0.2.bin` web flasherem pod adres **0x0**
(płytka LOLIN(WEMOS) D1 R2 & mini).

SHA-256: `7e8aa9ee8adbd009681dc2a9b193a8b0642be89c32ae0241c73ea7c6dc851bfe`

Kod źródłowy: `d1mini-tea5767-radio.ino` (bez zewnętrznych bibliotek,
sterownik SSD1306 i TEA5767 napisane wprost w szkicu).

## Przesterowany dźwięk — diagnostyka

Sam układ TEA5767 daje tylko 60–90 mV sygnału, ale popularny niebieski
moduł ma na pokładzie wzmacniacz słuchawkowy TDA1308, więc z gniazda
jack wychodzi już wzmocniony sygnał. Podanie go na wejście PAM8403
(wzmocnienie ok. 24 dB) to podwójne wzmocnienie i przesterowanie.

Testy w kolejności:
1. Ścisz wzmacniacz prawie do zera. Czysto, ale cicho = przesterowanie
   na wyjściu wzmacniacza/głośniku. Nadal brudno = przesterowane wejście.
2. Słabsza stacja albo krótsza antena. Czysto = za mocny sygnał RF.
3. Długie MUTE (mono). Dużo czyściej = problem ze stereo/słabym sygnałem.

Lekarstwo na przesterowane wejście wzmacniacza — dzielnik na każdy kanał
między wyjściem modułu a wejściem wzmacniacza:

    wyjście L/R ──[10 kΩ]──┬── wejście wzmacniacza
                           │
                         [1 kΩ]
                           │
                          GND

To ok. −21 dB. Zamiast dzielnika może być potencjometr 10 kΩ jako
regulacja głośności przed wzmacniaczem. Moduł TEA5767 zasilamy z 3,3 V
(bezpieczne poziomy I2C dla ESP8266); nie zasilać go z 5 V przy
bezpośrednim podłączeniu SDA/SCL do D1 Mini.

### Słuchawki prosto z modułu (przypadek Martina, 23.12.2026)

Dwa warianty modułu, dwa różne powody przesterowania:

1. **Duży niebieski moduł z gniazdem jack i TDA1308** — wzmacniacz
   słuchawkowy pracuje bez regulacji głośności, na pełnym poziomie,
   a przy zasilaniu 3,3 V ma mniejszy zapas napięcia niż przy
   projektowych 5 V. Lekarstwo: rezystor szeregowy w każdym kanale
   między modułem a słuchawkami, zacząć od **220 Ω** (dla słuchawek
   32 Ω to ok. −18 dB), masa wspólna bez rezystora.
2. **Mały moduł, słuchawki na surowych pinach L/R** — wyjścia TEA5767
   nie są przeznaczone do bezpośredniego napędzania słuchawek;
   obciążenie 32 Ω przesterowuje stopień wyjściowy. Do testów:
   kondensator sprzęgający 10 µF i rezystor **560 Ω** szeregowo
   w każdym kanale, docelowo wzmacniacz słuchawkowy/głośnikowy.

Dodatkowo sprawdzić: wtyk słuchawek z mikrofonem (TRRS, 4 pola) w
gniazdku modułu potrafi dawać dziwny, przesterowany dźwięk — test na
zwykłych słuchawkach TRS (3 pola) rozstrzyga sprawę. Nie zasilać
modułu z 5 V przy SDA/SCL podłączonych wprost do D1 Mini (poziomy
I2C podciągnięte do 5 V); przy zasilaniu 5 V potrzebny konwerter
poziomów I2C.

### Potwierdzony wariant: mały moduł, słuchawki na pinach L/R

To jest przyczyna przesterowania: surowe wyjścia TEA5767 (60–90 mV)
nie mogą napędzać słuchawek 32 Ω. Test doraźny na każdy kanał:

    pin L/R ──[10 µF +|−]──[560 Ω]── słuchawka
    GND ───────────────────────────── wspólna masa słuchawek

Będzie ciszej, ale czysto. Docelowo potrzebny wzmacniacz:

- **Głośnik:** PAM8403 z potencjometrem, zasilanie 5 V (nie z pinu
  3V3), wspólna masa; L/R modułu na wejścia L/R wzmacniacza przez
  kondensatory sprzęgające modułu wzmacniacza (zwykle już na płytce).
  Surowy poziom TEA5767 dobrze pasuje do wejścia PAM8403, dzielnik
  z wcześniejszej sekcji nie jest potrzebny. Wyjść głośnikowych
  PAM8403 nie wolno łączyć z masą ani ze sobą (wyjścia mostkowe).
- **Słuchawki:** wzmacniacz słuchawkowy, np. moduł TDA1308, z
  potencjometrem 10 kΩ przed wejściem. Nie podłączać słuchawek ze
  wspólną masą do wyjść PAM8403.

## Autor i licencja

Autor: FlyLokietek. Kod powstał przy pomocy AI (Muse); testy na
sprzęcie i decyzje projektowe: FlyLokietek. Projekt na licencji MIT —
patrz plik `LICENSE`.

Author: FlyLokietek. The code was created with the help of AI (Muse);
hardware testing and project decisions: FlyLokietek. MIT license —
see the `LICENSE` file.

Oryginalny pinout małego modułu TEA5767 (nie przestawiać na schematach):
lewa strona od góry SDA, SCL, BUS MODE, W/R, VCC; prawa strona od
góry ANT, MPXO, L OUT, R OUT, GND. **BUS MODE koniecznie do GND (tryb I2C)**,
W/R i MPXO niepodłączone, VCC tylko 3,3 V przy D1 Mini.
