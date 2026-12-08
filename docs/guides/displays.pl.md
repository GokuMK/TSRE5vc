# Wyświetlacze: tablice odjazdów, ekrany peronowe i wyświetlacze w pociągach

*English version: [Displays](displays.md).*

**Wyświetlacz** pokazuje na kształcie żywy dokument: tablicę odjazdów na
stacji, ekran peronowy z najbliższym pociągiem i zegarem, wyświetlacz
kierunkowy pociągu, panel LED przy drzwiach wagonu. TSRE rysuje dokument do
tekstury, a kształt ją pokazuje, w dzień i w nocy: w widoku 3D edytora tras,
podczas symulacji i w przeglądarce modeli 3D (Shape Viewer).

Dokument to plik [RmlUi](https://mikke89.github.io/RmlUiDoc/) (`.rml`):
znaczniki podobne do HTML ze stylami podobnymi do CSS. TSRE wypełnia go
danymi (zegar, odjazdy i przyjazdy stacji, dane pociągu) i rysuje go ponownie
tak często, jak chce tego wyświetlacz.

Przykłady są częścią TSRE (rozdział 10); warto otworzyć ich dokumenty
obok tego poradnika.

## 1. Dwa rodzaje wyświetlaczy

| Rodzaj | Co to jest | Kiedy go użyć |
| --- | --- | --- |
| **Podmiana tekstury** | Jeden z obrazów tekstur kształtu (wskazany nazwą pliku) zostaje w całości zastąpiony dokumentem. Każda część kształtu, która używa tego obrazu, pokazuje dokument. | Wyświetlacz ma własną teksturę: lico tablicy, tekstura wyświetlacza kierunkowego pociągu. |
| **Prostokąt** | Płaski prostokąt, który TSRE dodaje do kształtu, zawieszony na jednej z jego macierzy, z położeniem, obrotem i rozmiarem. Porusza się razem z tą macierzą (drzwi, pantografy). | Wyświetlacz jest namalowany na wspólnej teksturze (atlasie) albo ma się znaleźć tam, gdzie kształt go nie ma. |

Podmiana tekstury rysuje dokument na **całej teksturze**: rozmieść treść
dokumentu tak, jak kształt mapuje teksturę. Fragmenty tekstury (prostokąty
UV) nie są obsługiwane.

![Tablica odjazdów, jej tekstura zastąpiona dokumentem, Surface Paper: w cieniu dachu peronu](images/displays-board.jpg)

![Ta sama tablica z Surface Glass: własne kolory dokumentu (rozdział 8)](images/displays-board-glass.jpg)

## 2. Wyświetlacz na kształcie stacyjnym

Tablica odjazdów `ORB_Tpo4` ma na swoje lico osobną teksturę,
`ORB_Tpo_ODJAZDY.ACE`.

1. Umieść dokument w folderze `DISPLAYS` trasy:
   `ROUTES/<route>/DISPLAYS/odjazdy.rml`.
2. Dodaj blok do pliku `.sd` kształtu (`ROUTES/<route>/SHAPES/ORB_Tpo4.sd`),
   wewnątrz jego bloku `shape ( … )`:

   ```
   ESD_TSREDisplay (
       Document ( "odjazdy.rml" )
       Image ( "ORB_Tpo_ODJAZDY.ACE" )
       Resolution ( 512 1024 )
       Surface ( Paper )
       RefreshRate ( 5 )
       Input ( Station )
   )
   ```
3. Otwórz trasę. Tam, gdzie stoi tablica, TSRE znajduje najbliższy peron i
   jego stację, a tablica pokazuje pociągi tej stacji. Uruchom symulację
   (albo rozkład jazdy Open Rails), żeby ją wypełnić.

Ekran na wiszącym zegarze, którego wyświetlacz LCD jest namalowany na
wspólnej teksturze, dostaje zamiast tego prostokąty, jeden na ekran i jeden
na zegar obok:

```
ESD_TSREDisplay (
    Document ( "peron_lcd.rml" )
    ShapeHierarchy ( "MAIN" )
    Position ( -0.207 0.414 0.228 )
    Rotation ( 8.4 -90 0 )
    Size ( 0.935 0.670 0 )
    Resolution ( 700 500 )
    Surface ( Glass )
    RefreshRate ( 5 )
    Input ( Platform )
)
ESD_TSREDisplay (
    Document ( "zegar.rml" )
    ShapeHierarchy ( "MAIN" )
    Position ( -0.207 0.414 -0.4665 )
    Rotation ( 8.4 -90 0 )
    Size ( 0.454 0.670 0 )
    Resolution ( 340 500 )
    Surface ( Glass )
    RefreshRate ( 1 )
    Input ( Clock )
)
```

Zegar zmienia się co sekundę, ekran co kilka sekund: osobno co sekundę
rysowany jest tylko mały zegar, a wszystkie zegary trasy dzielą jeden
dokument (`Input ( Clock )` nie ma peronu, który by je rozróżniał).

![Ekran peronowy: jeden z dwóch prostokątów na wyświetlaczu LCD zegara; najbliższy pociąg, IC 108, i jego wagony](images/displays-platform.jpg)

## 3. Wyświetlacz w pociągu

Wyświetlacze wagonu definiuje się tak samo, w pliku `.sd` jego kształtu, a
dokumenty leżą w folderze `DISPLAYS` zestawu taboru
(`TRAINS/TRAINSET/<folder>/DISPLAYS`). Z `Input ( Train )` dokument dostaje
pociąg, w którym jedzie wagon: symulacja przekazuje każdemu wagonowi jego
pociąg. Z `Input ( Car )` dostaje także sam wagon, przede wszystkim jego
numer, a każdy wagon ma własny dokument (rozdział 6).

Wagon Z2B (`PKP_Z2B-OR/PKPIC_B11mnouz-70082.sd`) ma cztery prostokąty: dwa
na pudle, na namalowanych panelach LED, i dwa na skrzydłach drzwi, które
przesuwają się razem z drzwiami:

```
ESD_TSREDisplay (
    Document ( "z2_drzwi.rml" )
    ShapeHierarchy ( "DOOR_B" )
    Position ( 0.076 -0.625 0 )
    Rotation ( 0 90 0 )
    Size ( 0.5 0.135 0 )
    Resolution ( 624 168 )
    Surface ( Glass )
    RefreshRate ( 1 )
    Input ( Car )
)
```

`Position` podaje się w układzie współrzędnych macierzy: tutaj 7,6 cm na
zewnątrz od początku układu skrzydła drzwi i 62,5 cm poniżej niego.

![Panele wagonu z jego numerem i klasą (21, 2; Input Car): na pudle i na otwartym skrzydle drzwi](images/displays-coach.jpg)

EN75 (`KS_EN75`) ma teksturę, na której są tylko jego wyświetlacze
kierunkowe, `EN75_wyswietlacz.ace`: to podmiana tekstury, a dokument rysuje
pasy czołowe i boczne tam, gdzie mapuje je kształt.

![Wyświetlacz kierunkowy EZT (przykładowy pociąg przeglądarki modeli 3D)](images/displays-emu.jpg)

## 4. Blok w pliku `.sd`

Jeden blok `ESD_TSREDisplay ( … )` na wyświetlacz, wewnątrz bloku
`shape ( … )` pliku `.sd`; każda wartość to nazwany wpis. Wielkość liter w
nazwach nie ma znaczenia. Plik `.sd` musi być plikiem tekstowym (Unicode).

| Wpis | Wartości | Znaczenie |
| --- | --- | --- |
| `Document` | `"plik.rml"` | Dokument, w folderze `DISPLAYS` trasy albo zestawu taboru; może leżeć w podfolderze (`"tablice/odjazdy.rml"`), a ścieżka może zaczynać się od korzenia (`"[[Trainset]]/PKP_COMMON/DISPLAYS/ic.rml"`: jeden dokument dla wielu zestawów taboru; rozdział 5, Ścieżki). Sama nazwa, której nie ma w folderze, to dokument wspólny (rozdział 5, Dokumenty wspólne). Wymagany. |
| `Image` | `"nazwa.ace"` | Podmiana tekstury: obraz tekstury, tak jak nazywa go lista `images` kształtu (bez folderu). |
| `ShapeHierarchy` | `"MACIERZ"` | Prostokąt: macierz, na której wisi. Opcjonalny: domyślnie korzeń kształtu. |
| `Position` | `x y z` | Prostokąt: jego środek, w metrach, w układzie tej macierzy. |
| `Rotation` | `x y z` | Prostokąt: stopnie wokół x, potem y, potem z. Bez obrotu prostokąt leży w płaszczyźnie x–y, zwrócony w stronę +z. Opcjonalny. |
| `Size` | `szer wys 0` | Prostokąt: szerokość i wysokość w metrach (trzecia wartość to zawsze 0). |
| `Resolution` | `szer wys` | Rozmiar dokumentu w pikselach. Opcjonalny dla `Image` (rozmiar tekstury); dla prostokąta domyślnie 512 × 256. Zachowaj proporcje prostokąta. |
| `Surface` | `Glass` albo `Paper` | `Glass` świeci tak, jak go narysowano, o każdej porze (ekran, panel LED); `Paper` oświetla scena, w nocy jest ciemny, chyba że dosięga go lampa. Opcjonalny: podmieniona tekstura zachowuje materiał swoich części, prostokąt jest `Glass`. |
| `RefreshRate` | `n` | Sekundy między odświeżeniami: `5` rysuje dokument co 5 sekund, `0.5` dwa razy na sekundę. `0` rysuje go raz. |
| `Input` | `Platform`, `Station`, `Train`, `Car` | Co dokument dostaje oprócz zegara (rozdział 6). Opcjonalny: wtedy tylko zegar. `Clock` znaczy to samo. `Eng` jest zarezerwowany na własne dane pojazdu, później: na razie tylko zegar i komunikat. |
| `Share` | `Object`, `Station`, `Platform`, `Train`, `Car`, `Route` | Jak daleko sięga jeden dokument (rozdział 5, Współdzielenie): osobny dla każdego postawionego obiektu (wyświetlacz wagonu: każdego wagonu), stacji, linii peronu, pociągu albo wagonu; `Route` jak bez tego wpisu. Tylko rozdziela: tablica stacji nigdy nie pokaże odjazdów innej stacji. Opcjonalny: według `Input`. |

Blok potrzebuje wpisu `Document` oraz albo `Image`, albo `Position` i
`Size`; w przeciwnym razie jest pomijany (i zgłaszany, rozdział 9).

Pozycje są w osiach pliku S (+x to prawa strona kształtu) dla każdego
modelu, obok którego leży `.sd`, także `.e3d`, więc wyświetlacz zostaje
na miejscu, gdy model zostanie zastąpiony. Wartości wzięte z Blendera
albo z glTF (+x to lewa strona modelu) można wpisać bez zmian, z jedną
linią `ESD_TSREAxes ( glTF )` w bloku `shape ( … )` pliku `.sd`.

## 5. Pisanie dokumentów

- **Model danych:** `body` dokumentu wiąże model danych `display`:
  `<body data-model="display">`. Teksty to `{{station}}`, listy
  `data-for="row, i : departures"`, warunki `data-if="…"`, a powiązać można
  każdy atrybut i styl (`data-attr-src`, `data-style-…`). Szczegóły w
  dokumentacji wiązania danych (data bindings) RmlUi.
- **Czcionki:** dokument wskazuje jedną z rodzin TSRE
  (`font-family: "Liberation Sans"`); własne czcionki (plik czcionki,
  `@font-face`) nie są jeszcze czytane.
  - `Noto Sans` (zwykła, pogrubiona, kursywa, pogrubiona kursywa):
    czcionka interfejsu TSRE.
  - `Noto Sans Mono` (zwykła, pogrubiona): każdy znak ma 0,6 em szerokości
    (w całych pikselach: 32 px przy `font-size: 53px`), do tekstu w siatce,
    jak na modułach wyświetlacza LCD (przykład tablicy świetlnej).
  - `Liberation Sans`, `Liberation Serif` (zwykła, pogrubiona): szerokości
    Ariala i Times New Roman (ekrany MaSzyny); papierowe rozkłady.
  - `DejaVu Sans` (zwykła, pogrubiona): zamiennik Verdany; strzałki i
    symbole.
  - `DINish`, `DINish Condensed` (zwykła, pogrubiona): pismo DIN 1451;
    wąskie pola.
  - `DSEG7 Classic` (zwykła, pogrubiona), `DSEG14 Classic`: wyświetlacze
    segmentowe. `8` (DSEG7) i `~` (DSEG14) zapalają wszystkie segmenty, a
    `!` to pusta cyfra: przygaszony wiersz takich znaków pod świecącym
    pokazuje zgaszone segmenty.
  - `Doto` (czarna, najgrubsza): matryca punktów 5 × 7, do tablic LED.
  - `PxPlus IBM VGA 8x16`: ekrany VGA i DOS.
  - `Pixellari`: pismo pikselowe (ekrany MaSzyny).
  - `Noto Emoji`: piktogramy (♿ ⚠ 🚲 🚻 🛗 🅿 🧳 🚆).

  Tekst ma kerning (`font-kerning: none` go wyłącza). Znak, którego rodzina
  nie ma, jest rysowany z DejaVu Sans, a potem z Noto Emoji: strzałki,
  symbole i piktogramy działają w tekście Noto Sans. Kursywa w rodzinie bez
  kroju kursywy to jej krój prosty, pochylony.
- **Obrazy:** `<img src="…">` i `decorator: image(…)` są czytane z
  **folderu tekstur** zasobu, tak jak tekstury jego kształtów: z `TEXTURES`
  trasy dla dokumentu trasy, z własnego folderu zestawu taboru dla dokumentu
  pociągu. Formaty: ACE, DDS, PNG, JPG, BMP, TGA. Obrazy wczytują się w tle;
  wyświetlacz narysowany, zanim dotrą, jest rysowany ponownie, gdy tylko
  będą gotowe. Obraz jest rysowany tak, jak zapisuje go plik, od górnego
  wiersza; obrazy DDS MaSzyny są zapisane od dolnego wiersza, więc dokument
  je odwraca: `transform: scale(1, -1)`.
- **Gradienty i przycinanie:** `decorator: linear-gradient(…)`,
  `radial-gradient(…)`, `conic-gradient(…)` i ich odmiany `repeating-` są
  rysowane jak w CSS (kąt albo `to right`, `circle at 50% 60%`,
  `from 225deg`; do 16 punktów koloru), tak jak własne `vertical-gradient`
  i `horizontal-gradient` RmlUi. `overflow: hidden` elementu przycina jego
  zawartość także wtedy, gdy element jest obrócony (`transform`) albo
  zaokrąglony (`border-radius`). Jeszcze nierysowane: `box-shadow`;
  `filter`, `backdrop-filter` i `mask-image` są pomijane (element jest
  rysowany tak, jakby ich nie miał).
- **Arkusze stylów i skrypty** (`.rcss`, `.lua`) są czytane z folderu
  dokumentu.
- **Ścieżki:** ścieżka w dokumencie (arkusz stylów, skrypt, obraz) i
  `Document` w `.sd` prowadzą w dół od swojego folderu (dokumentu, folderu
  tekstur dla obrazu, folderu `DISPLAYS`) albo zaczynają się od korzenia,
  tak jak include'y plików pojazdów: `[[Game]]` (folder gry), `[[Trains]]`,
  `[[Trainset]]` (`TRAINS/TRAINSET`), `[[Global]]`, `[[Sound]]`,
  `[[Route]]` (trasa uruchomiona albo edytowana), `[[Vehicle]]` (dla
  pociągu: folder jego zestawu taboru) i `[[Here]]` (to samo co bez
  korzenia). Na przykład
  `<link type="text/rcss" href="[[Trainset]]/PKP_COMMON/DISPLAYS/ic.rcss"/>`.
  Nie używaj `..` ani ścieżek bezwzględnych: `..` jest odrzucane, a
  dokument nie czyta niczego poza folderem gry, folderem interfejsu TSRE i
  folderem wspólnym, w którym leży.
- **Dokumenty wspólne:** samą nazwę w `Document` (`"timetable.rml"`: bez
  folderu i korzenia), której nie ma w folderze `DISPLAYS` trasy albo
  zestawu taboru, TSRE szuka w swoim folderze `assets/displays` (Twoim:
  dokumenty pobrane albo napisane dla wszystkich folderów gry; TSRE go nie
  dostarcza), a potem we własnym `appdata/<wersja>/ui/displays`: książka
  rozkładu jazdy, `timetable.rml`; Nebula, `nebula.rml`, ekran, który się
  zawiesił i uruchomił ponownie na pulpicie do dotykania (1280 × 800,
  `RefreshRate ( 0.05 )`; test wyświetlaczy, dotyku i klawiszy); i panel
  radiotelefonu w kabinie,
  `koliber.rml` (`Input ( Eng )`, 512 × 128: przełącznik radia `cabRadio`,
  jego kanał i głośność; kwadrat 4:1 albo tekstura ekranu, na przykład
  `Document ( "koliber.rml" ) Image ( "radio.ace" ) Resolution ( 512 128 )
  Surface ( Glass ) Input ( Eng )`). Kształt spoza trasy i zestawu taboru
  (`GLOBAL`) też z nich korzysta, a własny dokument w `DISPLAYS` zawsze ma
  pierwszeństwo. W dokumencie wspólnym ścieżki prowadzą w dół od jego
  folderu (obrazy też), korzenie wskazują uruchomioną grę (`[[Textures]]`,
  `[[Game]]`, `[[Route]]`…), a `[[Vehicle]]` jest odrzucany: nie ma jednego
  pojazdu.
- **Z bliska:** gracz przygląda się wyświetlaczowi klawiszem E: w kabinie
  temu pod myszą, w czasie chodzenia prostokątowi w odległości do 10 m, w
  który celuje środek widoku. Kamera staje przed nim, wyświetlacz zajmuje
  60 % szerokości widoku (85 % wysokości dla wysokiego); za mały na to z
  0,25 m jest przybliżany. Przytrzymany E oddala kamerę: puszczony przed
  30 % drogi wraca do wyświetlacza, później oddala ją do końca (jak Esc);
  Esc ją cofa. Gdy
  gracz mu się przygląda, dokument dostaje klawisze jako pierwszy:
  zdarzenia RmlUi `keydown` i `keyup` na swoim body (`onkeydown`,
  porównując `event.parameters.key_identifier` z
  `rmlui.key_identifier.X`) oraz tekst wpisany w aktywne pole tekstowe.
  Klawisz zatrzymany przez obsługę (`event:StopPropagation()`) nie idzie
  dalej; każdy inny działa jak dotąd (klawisze jazdy). Krótko naciśnięty E
  też trafia do dokumentu (wpisany w pole); przytrzymany oddala kamerę. Esc
  nigdy nie trafia do dokumentu.
- **Dotyk:** mysz obsługuje wyświetlacz jak ekran dotykowy: w kabinie ten
  pod myszą, w czasie chodzenia ten, któremu gracz się przygląda (wskaźnik
  jest wtedy zwalniany, a potem przechwytywany znowu). Zdarzenia myszy
  RmlUi: `onmousedown`, `onmouseup`, `onclick`, `onmousemove`, najechanie
  (`:hover`), kółko.
- **Współdzielenie:** wyświetlacze, które pokazują ten sam dokument z tymi
  samymi danymi wejściowymi (ten sam peron, stacja albo pociąg) w tej samej
  rozdzielczości, dzielą jedną teksturę: tablice jednej stacji, wagony
  jednego pociągu. Dzielą też dokument: jeden obraz, jeden stan Lua.
  Wyświetlacz bez własnych danych wejściowych (zegar, ekran biletomatu) jest
  jednym dokumentem dla wszystkich swoich ustawień, chyba że blok w `.sd`
  podaje `Share`: `Share ( Object )` osobny dla każdego postawionego
  obiektu (dwa biletomaty, dwa pulpity), `Station` dla każdej stacji,
  `Platform` dla każdej linii peronu, `Train` dla każdego pociągu, `Car`
  dla każdego wagonu. `Train` i `Car` rozdzielają tylko wyświetlacze
  wagonów, `Station` i `Platform` tylko postawionych obiektów.
- **Odświeżanie:** wyświetlacz jest rysowany ponownie tak, jak podaje
  `RefreshRate`, gdy jest w polu widzenia. W jednej klatce rysuje się
  najwyżej tyle dokumentów, ile podaje ustawienie
  `Odświeżenia wyświetlaczy na klatkę` (`core.rendering.displayRedraws`,
  Ustawienia, domyślnie 2), w tym najwyżej jeden wczytywany: najpierw te,
  które czekają najdłużej, bliższe przed dalszymi. Odświeżenie zajmuje
  procesor na 1 do 2,5 ms z QRhi i 2,5 do 3 ms z OpenGL (Steam Deck,
  2026-11-03): to, co zmienia się co sekundę (zegar), trzymaj małe i w
  osobnym dokumencie, a reszcie daj wolniejszy `RefreshRate`.
- **Poza widokiem:** tekstura dokumentu jest zwalniana, gdy żaden z jego
  wyświetlaczy nie był rysowany przez czas z ustawienia
  `Tekstury wyświetlaczy poza widokiem` (`core.rendering.displayKeepUnseen`,
  Ustawienia, domyślnie 60 sekund; 0 je zachowuje), i rysowana ponownie,
  gdy któryś wróci. W tej pierwszej klatce kształt pokazuje własną teksturę
  (prostokąt: nic), tak jak wtedy, gdy wyświetlacz pojawia się pierwszy raz.

### Funkcje TSRE

TSRE dodaje do wyrażeń dokumentów funkcje do tego, czego samo wiązanie
danych nie potrafi: formatowania czasu i daty, odliczania, przełączania
języków. Pisz `{{ wartość | funkcja(argumenty) }}` albo
`funkcja(argumenty)`; potoki można łączyć. Pusta wartość (dane, których
pociąg nie ma) daje pusty tekst, z wyjątkiem `default`.

| Funkcja | Działanie | Przykład |
| --- | --- | --- |
| `format_time(wzorzec)` | Czas (`HH:mm`) według wzorca czasu Qt. | `{{ row.time \| format_time('h:mm AP') }}` → `2:25 PM` |
| `format_date(wzorzec, język)` | `date` według wzorca daty Qt; nazwy dni i miesięcy w danym języku, bez niego po angielsku. | `{{ date \| format_date('dd.MM.yyyy') }}` → `02.11.2026`; `format_date('dddd', 'pl')` → `poniedziałek` |
| `pad(szerokość, znak)` | Uzupełnia z lewej (zerami, chyba że podano `znak`). | `{{ day \| pad(2) }}` → `02` |
| `default(tekst)` | `tekst`, gdy wartość jest pusta. | `{{ row.platform \| default('-') }}` |
| `add_minutes(n)` | Czas o `n` minut późniejszy. | `{{ row.time \| add_minutes(row.delay) }}`: czas rzeczywisty |
| `minutes_until(clock)`, `minutes_until(clock, 'up')` | Minuty od zegara do danego czasu, ujemne, gdy minął; zaokrąglone w dół albo w górę z `'up'` (terminale MaSzyny: 30 s to 1 minuta). | `{{ row.time \| add_minutes(row.delay) \| minutes_until(clock) }} min` |
| `bit(mask)` | Czy liczba ma którykolwiek bit maski. | `data-if="eng.lamps1 \| bit(4)"` |
| `countdown(clock)` | Czas pozostały od zegara do danego czasu jako `H:MM:SS`, pusty, gdy minął. | `{{ train.departs \| countdown(clock) }}` → `0:07:20` |
| `cycle(sekundy, a, b, …)` | Po kolei jedna z wartości według zegara, każda przez tyle sekund. | `{{ clock \| cycle(4, 'Odjazdy', 'Departures') }}`; `data-if="clock \| cycle(4, true, false)"` |
| `has(słowo)` | Słowa rozdzielone spacjami zawierają to słowo: znaczniki wagonu. | `data-if="car.tags \| has('bike')"` |
| `seven_segment(miejsce, miejsca)` | Zapalone segmenty jednego miejsca wyświetlacza siedmiosegmentowego jako nazwy klas `seg-a` do `seg-g` (`seg-dp`: kropka): wartość wyrównana do prawej na `miejsca` miejscach, `miejsce` od 0 z lewej; liczba bez części ułamkowej i bez zer na początku, tekst tak, jak jest (cyfry, `-`, litery takie jak `E`, `r`). Cyfry rysowane w CSS bez czcionki: każde miejsce to element z siedmioma segmentami, jedna reguła na segment go pokazuje (`.seg-a .a { display: block; }`). | `data-attr-class="'digit ' + (speed \| seven_segment(0, 3))"` |

Zegar trafia do `cycle` i `minutes_until` jako `clock`: RmlUi oblicza
wyrażenie ponownie tylko wtedy, gdy zmienią się dane w nim użyte. Są też
funkcje samego RmlUi: `to_upper`, `to_lower`, `format(miejsca)`, `round`.
Wyświetlacz, który zmienia się co kilka sekund (`cycle`, odliczanie),
potrzebuje odpowiedniego `RefreshRate`.

### Lua

Do większości dokumentów wystarczy wiązanie danych i funkcje TSRE; gdy
wystarczają, używaj ich zamiast Lua. Wiązanie jest obliczane ponownie tylko
wtedy, gdy zmieni się wartość, od której zależy, a Lua działa przy każdym
odświeżeniu, w wątku, który rysuje klatkę, i wszystkie dokumenty dzielą
jeden stan Lua. Lua zostaw na to, czego one nie potrafią, np. na
bezpośrednie zmienianie elementów. Dokument może też uruchamiać Lua
(wtyczka Lua do RmlUi): `<script src="plik.lua"></script>` w
nagłówku i procedury obsługi zdarzeń w elementach. Przy każdym odświeżeniu
TSRE wysyła do dokumentu zdarzenie `displayupdate`, a
`event.parameters.time` to liczba sekund zegara od północy, a
`event.parameters.real` sekundy czasu rzeczywistego (zegar animacji RmlUi,
który idzie dalej, gdy zegar świata stoi: w edytorze, podczas pauzy; do
własnych animacji dokumentu):

```
<body data-model="display" ondisplayupdate="z2DrzwiUpdate(event, document)">
```

```
function z2DrzwiUpdate(event, document)
    local english = math.floor(event.parameters.time / 4) % 2 == 1
    document:GetElementById("pl"):SetClass("hidden", english)
    document:GetElementById("en"):SetClass("hidden", not english)
end
```

Lua każdego dokumentu działa we własnym środowisku: jego globalne funkcje i
wartości są jego własne, więc dwa dokumenty mogą używać tych samych nazw, a
dwie kopie dokumentu zachowują osobny stan. Czego nie zdefiniuje, czyta ze
wspólnych zmiennych globalnych (biblioteki Lua, `display`, `rmlui`).
Dokumenty dzielą się czymś celowo przez `_G` (`_G.nazwa = wartość`,
czytane jako `nazwa`) albo moduł (`require`). Lua działa z limitem czasu.
(Ten przykład, z2_drzwi_lua.rml, jest też w wersji bez Lua:
z2_drzwi.rml robi to samo funkcją `cycle`.)

Co Lua czyta i wywołuje:

- **`display`**: dane dokumentu (rozdział 6) jako tabele Lua, pod tymi
  samymi nazwami, listy od 1: `display.train.stops[1].station`,
  `display.eng.speed`, `display.train.cars[2].eng.doorsLeft`,
  `display.params.tex`, `display.device.on`, `display.clock`. Ustawiane
  przed uruchomieniem Lua dokumentu (jego aktualizacja, dotyk, klawisze),
  więc ukryte elementy powiązane z danymi nie są potrzebne. Wartość
  nieopublikowana to `nil`.
- **Funkcje TSRE** (tabela wyżej) jako funkcje Lua:
  `local f = require "tsre.document"`, potem
  `f.minutes_until(stop.departs, display.clock, "up")`, `f.pad(day, 2)`,
  `f.cycle(display.clock, 3, true, false)`; najpierw wartość, potem
  argumenty, jak w wyrażeniu.
- **Wspólne Lua**: `require "displays.common"` (tekst do RML, czasy jako
  minuty, wartość liczona jako włączona, strony jako klasy) i
  `require "displays.maszyna_table"` (tabela rozkładu jazdy maszynisty z
  MaSzyny: z `train.book` każdy punkt drogi z kilometrem, zmianami
  prędkości szlakowej i obsługą trakcyjną) z TSRE; własne moduły paczki w folderze `assets` użytkownika
  (`assets/displays/x.lua` to `require "displays.x"`), najpierw własne
  moduły TSRE.

## 6. Co dokument może odczytać

Każdy dokument:

| Nazwa | Wartość |
| --- | --- |
| `time` | Zegar, `HH:mm` (symulacji, gdy działa, w przeciwnym razie trasy). |
| `clock` | Zegar w sekundach od północy, dla `cycle` i `minutes_until`. |
| `date` | `yyyy-MM-dd`. |
| `hours`, `minutes`, `seconds` | Liczby, do wskazówek zegara (`data-style-transform`). |
| `year`, `month`, `day` | Liczby, do daty w innym porządku (albo `format_date`). |
| `sun` | Wysokość słońca w stopniach, ujemna pod horyzontem: `data-if="sun &lt; 0"` dla wyglądu nocnego. |

Z `Input ( Station )` (wszystkie perony stacji), tablice stacji:

| Nazwa | Wartość |
| --- | --- |
| `station` | Nazwa stacji. |
| `departures`, `arrivals` | Listy wierszy, każda według swojego czasu; postój, który już minął, jest pomijany. Pociąg przejeżdżający jest w obu. |

Z `Input ( Platform )` (najbliższa krawędź peronu w promieniu 300 m; dla
prostokąta liczona od miejsca 3 m przed nim, gdzie stoi patrzący),
wyświetlacz peronowy:

| Nazwa | Wartość |
| --- | --- |
| `station`, `platform` | Nazwa stacji; nazwa peronu. |
| `trains` | Pociągi peronu, lista wierszy: każdy pociąg raz, w kolejności przyjazdu na peron (według przyjazdu, dopóki nie przyjedzie, potem według odjazdu), dopóki nie odjedzie (albo nie przyjedzie, gdy tu kończy bieg). |
| `row.cars` | Wagony dwóch pierwszych pociągów od czoła, jak w `train.cars`; pozostałe ich nie mają. |

Wiersz, w obu przypadkach:

| Nazwa | Wartość |
| --- | --- |
| `row.time` | Czas według rozkładu: odjazdu, przyjazdu; dla pociągu peronu jego najbliższy tutaj. |
| `row.arrives`, `row.departs` | Jego przyjazd i odjazd tutaj według rozkładu; puste, gdy tu zaczyna albo kończy bieg. |
| `row.id` | Nazwa pociągu w rozkładzie. |
| `row.category`, `row.number`, `row.name`, `row.operator`, `row.line` | Pola pociągu (rozdział 7), puste, gdy ich nie ma. |
| `row.origin`, `row.destination` | Jego własne (rozdział 7), w przeciwnym razie stacje jego pierwszego i ostatniego postoju na trasie (puste, gdy pociąg w tym miejscu wjeżdża na trasę albo z niej zjeżdża). |
| `row.platform` | Peron, przy którym się zatrzymuje. |
| `row.delay` | Minuty opóźnienia; puste, gdy pociąg jedzie punktualnie. |
| `row.extra.<klucz>` | Własne dane użytkownika (rozdział 7); pusty tekst dla klucza, którego pociąg nie ma. |

Z `Input ( Train )` (wyświetlacz wagonu):

| Nazwa | Wartość |
| --- | --- |
| `train.id` | Jego nazwa w rozkładzie. |
| `train.category`, `train.number`, `train.name`, `train.operator`, `train.line` | Jego pola (rozdział 7). |
| `train.origin`, `train.destination` | Jego własne, w przeciwnym razie stacje jego pierwszego i ostatniego postoju. |
| `train.state` | `waiting` (jeszcze nie wyruszył), `standing` (stoi na stacji), `held` (zatrzymany gdzie indziej), `running` (w drodze), `approaching` (do najbliższego postoju zostało najwyżej 500 m), `finished` (zakończył bieg); puste bez symulacji. |
| `train.at` | Stacja, na której stoi. |
| `train.next` | Następny postój, do którego dojedzie (gdy stoi: kolejny po tym). |
| `train.previous` | Ostatnia stacja, z której odjechał. |
| `train.platform` | Peron, przy którym stoi, w przeciwnym razie peron następnego postoju. |
| `train.departs`, `train.arrives` | Odjazd według rozkładu z miejsca, w którym stoi (przed wyruszeniem: z pierwszego postoju); przyjazd według rozkładu do `next`. |
| `train.distance` | Metry do następnego postoju, jeśli są znane. |
| `train.delay` | Minuty opóźnienia. |
| `train.stops` | Jego postoje na trasie, lista: `station`, `platform`, `arrives`, `departs` (według rozkładu), `passed` (już odjechał); na wyświetlaczu kabiny (`Input ( Eng )`) także `km`, `km_text`, `speed` (prędkość szlakowa od tego miejsca, m/s; -1 nieznana) i `speed_text` z `train.book`. |
| `train.extra.<klucz>` | Własne dane użytkownika (rozdział 7). |
| `train.cars` | Jego wagony od czoła, takie, jakie są teraz (po doczepieniu lub odczepieniu wagonów), lista: `index` (od 0), `number`, `tags` (rozdział 7), `kind` (`engine`, `carriage`, `freight`, `tender`), `name` (nazwa pliku pojazdu; pojazdu MaSzyny to jego wiersz w składzie, `<typ>\|<skóra>`, `218ma_a_p4\|sa132-006a`), `length` (długość pudła w m; 0, gdy nieznana), `doors` (drzwi z modelu wagonu, puste, dopóki model nie zostanie wczytany: każde `position`, odległość ich środka w m od końca wagonu, który jedzie przodem; `width` (m); `side`, `left` lub `right` tak, jak widzi to maszynista, jak `doorsLeft` i `doorsRight` pojazdu), `maxSpeed` (jego prędkość maksymalna, m/s; 0, gdy nieznana: `MaxVelocity` z jego pliku, `Vmax` z `.fiz` wagonu MaSzyny), `flipped` (stoi w składzie odwrócony: przodem do końca składu; razem z `train.reversed` patrzy w stronę jazdy, gdy oba są równe). |
| `train.reversed` | Jedzie w stronę ostatniego wagonu (maszynista w tylnej kabinie, nieparzysta liczba zmian kierunku); `train.cars` są nadal wymienione od czoła składu. |
| `train.ahead` | Tor przed prowadzonym pociągiem, tak jak pokazuje go monitor toru trybu eksploracji; `train.ahead.known` jest fałszywe dla każdego innego pociągu. `speed`, `projected`, `limit` (m/s) oraz `speed_text`, `projected_text`, `limit_text` (w jednostkach użytkownika); `control` (`Auto Signal`, `Node : End Path`) i `why`; `gradient` (%, + pod górę); `direction` (1 naprzód, 0, -1 wstecz); `milepost` i `has_milepost` (odczyt kilometrażu przy czole); `metric_route`; `items` według odległości, lista: `kind` (`signal`, `speed_signal`, `speed_post`, `milepost`, `station`, `reversal`, `switch`, `authority`), `distance` (m) i `distance_text`, `speed` (m/s, -1 brak) i `speed_text` (oba teksty w jednostkach trasy, jak na jej tablicach), `speed_kind` (`standard`, `warning`, `zone_start`, `zone_end`), `aspect` (od `clear_2` do `stop`, `permission`, `none`), `side` (`left` lub `right` rozjazdu), `text` (wartość słupka kilometrowego), `exact` (fałsz dla słupka powtarzającego swoją wartość poza miejscem, gdzie jest ona dokładna, jak słupki hektometrowe z numerem kilometra; monitor toru podpisuje tylko dokładne), `length` (peron stacji), `enabled` (zmiana kierunku w zasięgu), `authority`. |
| `train.book` | Na wyświetlaczu kabiny (`Input ( Eng )`) wewnętrzny rozkład jazdy pociągu na całej jego drodze, tak jak pokazuje go drugi tryb monitora toru trybu eksploracji; na innych wyświetlaczach w Lua `nil` (`known` fałszywe). `metric` (km, inaczej mile), `at` (jego czoło, m od startu; -1 nieznane), `current` (pierwszy wiersz jeszcze nie miniony, od 1); `rows` w kolejności drogi: `kind` (`start`, `station`, `stop`, `marker`: nazwany punkt, `speed`: sama zmiana prędkości szlakowej, `train`: dane pociągu od tego miejsca), `name`, `distance` (m od startu pociągu), `km` i `km_text` (odczyt kilometrażu, trzy miejsca po przecinku; `km_from_posts` fałszywe: liczone od startu), `speed` (prędkość szlakowa od tego miejsca, m/s) i `speed_text` (w jednostkach trasy), `speed_changes`, `stop` (jego miejsce w `train.stops`, od 1; 0 brak), `arrives`, `departs`, `passes` (GG:MM) oraz `arrival`, `departure`, `passing` (sekundy po północy, -1 brak) i `arrives_half`, `departs_half`, `passes_half` (pół minuty więcej), `estimated` (czas wyliczony, nie z rozkładu), `passed`; w wierszu `train` `locos`, `mass` (t), `length` (m), `top_speed` (m/s) i `top_speed_text`. |

Z `Input ( Car )` to wszystko oraz wagon, na którym jest wyświetlacz; każdy
wagon ma własny dokument:

| Nazwa | Wartość |
| --- | --- |
| `car.number` | Numer wagonu: z `#tsre.cars` rozkładu, w przeciwnym razie z jego składu (rozdział 7). |
| `car.tags` | Jego znaczniki, słowa rozdzielone spacjami: `B bike`. |
| `car.index`, `car.kind`, `car.name` | Jak w `train.cars`; `train.cars[car.index]` to ten sam wagon. |

Wagon stojący bez pociągu (luźny skład scenariusza, odczepione wagony) ma
tylko `car`. `train.cars` jest takie samo we wszystkich dokumentach
pociągu; dawaj wyświetlaczom wagonu `Input ( Car )` tylko wtedy, gdy
pokazują jego własne dane, bo dokument każdego wagonu jest rysowany
osobno.

Pociąg bez pól: pokaż je, gdy są, a gdy ich nie ma, nazwę z rozkładu:

```
<span data-if="row.category != ''">{{row.category}} {{row.number}} {{row.name}}</span>
<span data-if="row.category == ''">{{row.id}}</span>
```

Postoje, które pociąg ma jeszcze przed sobą:

```
<span data-for="stop : train.stops">
    <span data-if="!stop.passed">{{stop.station}}</span>
</span>
```

Numer i klasa wagonu:

```
<div data-if="car.number != ''">{{car.number}}</div>
<div data-if="car.tags | has('A')">1</div>
<div data-if="car.tags | has('B')">2</div>
```

## 7. Dane pociągów w rozkładzie jazdy

Rozkład jazdy Open Rails nazywa każdy pociąg raz, nagłówkiem jego kolumny;
nie ma pola na numer, kategorię ani przewoźnika, więc autorzy często
upychają je w nazwie (`0846_IR46140SZYNDZIELNIA_KK-O`). Żeby pokazać je
osobno, zapisz je w osobnych wierszach.

Open Rails czyta taki rozkład: każdy z tych wierszy daje w jego dzienniku
jedną linię „Invalid row definition”, a sam wiersz jest pomijany. Używaj
wierszy, nigdy kolumn. Okno rozkładu jazdy TSRE edytuje je wszystkie
w sekcji **Dane pociągu** panelu pociągu i zapisuje je z powrotem przy
zapisie.

### Pola pociągu TSRE

Każde opcjonalne: wpisz te, których potrzebuje twoja trasa.

| Wiersz | Pole |
| --- | --- |
| `#tsre.category` | Kategoria: `IC`, `TLK`, `R`. |
| `#tsre.number` | Numer pociągu. |
| `#tsre.name` | Jego nazwa własna: `PIAST`. |
| `#tsre.operator` | Przewoźnik: `PKP IC`, `POLREGIO`. |
| `#tsre.line` | Linia: `S1`. |
| `#tsre.origin` | Skąd przyjeżdża, spoza trasy. |
| `#tsre.destination` | Dokąd jedzie, poza trasę. |

```
#tsre.category;;IR;TLK;…
#tsre.number;;61120;62102;…
#tsre.name;;PIAST;SZTYGAR;…
```

### Własne dane

Wiersze `#tsre.extra.<klucz>`, z dowolnym kluczem; dokumenty czytają je
jako `row.extra.<klucz>` i `train.extra.<klucz>`:

```
#tsre.extra.kind;;regional;regional;…
```

- Komórka pociągu to jego wartość; pusta komórka: brak wartości.
- Klucze pisz małymi literami (Open Rails zamienia pierwszą komórkę wiersza
  na małe litery), tylko z liter a–z, cyfr i `_`.

Przykłady używają siedmiu pól oraz klucza `kind` (`fast`, `regional`,
`aglo`) dla piktogramów rodzaju pociągu na tablicach
(`rodzaj_pociagu_<kind>.png` w `TEXTURES` trasy).

### Numery i znaczniki wagonów

Każdy wagon ma numer, ten, którego podróżni szukają z miejscówką, oraz
znaczniki; dokumenty czytają je jako `car.number`, `car.tags` i w
`train.cars` (rozdział 6). Numer pochodzi ze składu wagonu; rozkład jazdy
może dać pociągowi inne.

**W składzie:** numer wagonu to jego `UiD` w pliku składu.

| W edytorze składów TSRE | Działanie |
| --- | --- |
| **Numer**, przy każdym wagonie na liście | Pokazuje i ustawia numer wybranego wagonu. Numer, który ma też inny wagon, jest pokazany na czerwono: zlecenia w scenariuszach rozpoznają wagony po nim. |
| Przestawianie, obracanie, odwracanie wagonów | Zachowuje ich numery. |
| **Skład > Przenumeruj wagony** | Numeruje je 0, 1, 2… od czoła. |
| **Skład > Przenumeruj wagony od...** | Od podanego numeru: 21 dla 21, 22, 23… (licząc też lokomotywę). |

**W rozkładzie jazdy:** wiersz `#tsre.cars` daje pociągowi własne numery
i znaczniki, jeden nawias na pojazd, razem z lokomotywą, w kolejności
pociągu od czoła, tak jak składa go rozkład (jego składy po kolei, skład
z `$reverse` odwrócony):

```
#tsre.cars;;[-] [272 A] [271 WR] [270 B wheelchair] [269 B] [268 B] [267 B bike];…
```

- Pierwsze słowo to numer, jaki widzą podróżni: `-` brak (lokomotywa),
  `*` numer ze składu. Litery też działają (`[A]`).
- Pozostałe słowa to znaczniki, przekazywane dokumentom bez zmian.
  Zalecane: litery UIC dla klasy i rodzaju (`A`, `B`, `AB`, `WR`, `WL`,
  `BC`, `D`), słowa dla wyposażenia (`bike`, `wheelchair`, `quiet`,
  `family`, `conductor`).
- Nawiasów musi być tyle, ile pojazdów. Przy innej liczbie albo tekście
  poza nawiasami pokazywane są numery ze składów; okno rozkładu jazdy
  mówi dlaczego, a po przejeździe także Sprawdź scenariusz.

**W oknie rozkładu jazdy:** tabela **Wagony** w panelu pociągu ma wiersz na
każdy pojazd i zapisuje wiersz rozkładu dla wszystkich.

- Wpisz numer (`-` brak); wyczyść go, a znów będzie numer ze składu,
  wyszarzony.
- Wpisz znaczniki, we własnej kolejności, albo wybierz je przyciskiem
  **…** na końcu komórki znaczników: pokazuje zalecane znaczniki z ich
  znaczeniem oraz twoje własne (te, które mają inne wagony rozkładu, albo
  dodany przez ciebie). OK zapisuje najpierw zalecane, potem własne.

## 8. Szkło, papier i noc

- `Glass`: kolory dokumentu takie, jak je narysowano, o każdej porze, jak
  podświetlony ekran. Prostokąt jest szkłem, chyba że blok mówi inaczej.
- `Paper`: oświetlony tak, jak oświetla go scena: jasny w dzień, w nocy
  ciemny, chyba że dosięga go lampa. Drukowana tablica.
- Bez `Surface` części podmienionej tekstury zachowują własny materiał
  kształtu, łącznie z PBR.
- Dokument może to określić sam na swoim body, `<body surface="paper">`
  (albo `"glass"`): liczy się to tam, gdzie jego blok nie podaje `Surface`
  (prostokąt, podmieniona tekstura, papierowy rozkład jazdy tam, gdzie
  powiązanie robi z ekranów szkło). Własne `Surface` bloku ma pierwszeństwo:
  autor kształtu zna tę część.

Tablica odjazdów z rozdziału 1 jest pokazana na oba sposoby, w dzień pod
dachem peronu.

## 9. Komunikaty i rozwiązywanie problemów

Problemy pojawiają się w **Okno > Błędy i komunikaty**, każdy jeden raz:

- pominięty blok (brak `Document`; ani `Image`, ani `Position` i `Size`);
- nie znaleziono dokumentu albo jego `Document` został odrzucony (`..`,
  ścieżka bezwzględna, nieznany korzeń);
- odrzucona ścieżka w dokumencie (`..`, poza folderem gry, plik czcionki);
- `Image`, którego kształt nie ma (nic nie pokazuje dokumentu);
- `ShapeHierarchy`, której kształt nie ma (prostokąt wisi na korzeniu
  kształtu);
- nie znaleziono obrazu;
- dokument się nie wczytał, a także błędy i ostrzeżenia RmlUi w dokumencie
  (szczegóły są w dzienniku).

W przeglądarce modeli 3D wyświetlacze kształtu pokazują przykładowe dane:
stację z odjazdami i przyjazdami, peron z najbliższymi pociągami i ich
wagonami oraz pociąg (IC 108 ADRIATIC).

## 10. Przykłady

Dokumentacja TSRE zawiera przykładowe dokumenty w
[docs/examples/displays](../examples/displays/README.md), ułożone jak w
folderze gry, z obrazami, których używają, i plikiem README z blokami `.sd`
każdego dokumentu. Każdy dokument zaczyna się od komentarza (po angielsku)
o tym, co pokazuje i jak.

| Przykład | Rodzaj | Pokazuje | Używa |
| --- | --- | --- | --- |
| `ROUTES/PRUDNIK/DISPLAYS/odjazdy.rml`, `przyjazdy.rml` | Tekstura, papier; Station | Tablice odjazdów i przyjazdów stacji. | List; pól pociągu, a gdy ich nie ma, nazwy z rozkładu; piktogramu wybranego przez `row.extra.kind`; opóźnienia. |
| `ROUTES/PRUDNIK/DISPLAYS/peron_lcd.rml`, `zegar.rml` | Prostokąty, szkło; Platform, Clock | Ekran peronowy: najbliższy pociąg (odjeżdżający albo kończący tu bieg), jego wagony jako piktogramy z numerami (powyżej 10 w dwóch rzędach, do 20), rysowany co 5 sekund; obok zegar wskazówkowy i data, rysowane co sekundę, jeden dokument dla wszystkich zegarów trasy. | `trains[0]`; `add_minutes` i `minutes_until` (minuty do odjazdu albo przyjazdu), `format_date`; `row.cars` kolorowane przez `has`; wskazówki powiązane z `hours`, `minutes`, `seconds`. |
| `TRAINS/TRAINSET/KS_EN75/DISPLAYS/en75_wyswietlacze.rml` | Tekstura, szkło; Train | Czołowe i boczne wyświetlacze kierunkowe EZT. | Stanu pociągu; `train.stops` (postoje przed nim). |
| `TRAINS/TRAINSET/PKP_Z2B-OR/DISPLAYS/z2_drzwi.rml` | Prostokąty, szkło; Car | Panele wagonu na pudle i na skrzydłach drzwi, przesuwające się z drzwiami, z numerem i klasą wagonu. | `car.number`, `car.tags \| has`; `cycle`: po polsku, potem po angielsku. |
| `TRAINS/TRAINSET/PKP_Z2B-OR/DISPLAYS/z2_drzwi_lua.rml`, `z2_drzwi.lua` | Prostokąty, szkło; Train | Te same panele, bez numeru. | Lua przy `displayupdate`. |

Powstały dla kształtów trasy Prudnik z OR_PSK, stąd `ROUTES/PRUDNIK`;
README wymienia kształty. Dla innego kształtu ułóż dokument według jego tekstury albo
jego prostokąta, a resztę zostaw.

## 11. Znane ograniczenia

- Wyświetlacze na obiektach statycznych i na wagonach; jeszcze nie na
  sygnalizatorach, przejazdach kolejowych ani innych obiektach z kształtami.
- Na razie tylko kształty MSTS (kształty glTF później); tylko tekstowy plik
  `.sd`.
- Odświeżanie wyświetlacza liczy czas rzeczywisty: podczas pauzy
  wyświetlacz zegara wciąż jest rysowany ponownie (ten sam obraz).
- Jeszcze nie: ekrany kabiny CVF. W czasie chodzenia można się przyglądać
  i dotykać tylko prostokątów (wyświetlacz na podmienionej teksturze
  później).

## 12. Kamery i lusterka

Pojazd może mieć kamery i lusterka, bloki w `.sd` jego modelu obok
wyświetlaczy:

- **Kamera** (`ESD_TSRECamera`): miejsce i kierunek patrzenia na
  pojeździe. Monitory pokazują jej obraz: blok wyświetlacza z `View`
  zamiast `Document` albo obraz w dokumencie.
- **Lusterko** (`ESD_TSREMirror`): szyba, kwadrat na pojeździe. Pokazuje
  scenę odbitą w nim tak, jak oko widzi ją z miejsca, w którym jest.

```
ESD_TSRECamera (
    Name ( "rear-left" )
    ShapeHierarchy ( "LUSTERKO_L" )
    Position ( -1.62 2.9 0.4 )
    Rotation ( 0 180 0 )
    Fov ( 60 )
    Resolution ( 512 384 )
    RefreshRate ( 0.066 )
    Far ( 300 )
)
ESD_TSREMirror (
    Name ( "left" )
    ShapeHierarchy ( "lusterko1" )
    Position ( 0 0 0.002 )
    Size ( 0.18 0.36 0 )
    Outline ( -0.5 -0.5  0.5 -0.5  0.5 0.5  -0.38 0.5 )
)
ESD_TSREDisplay (
    View ( "rear-left" )
    Image ( "monitor.ace" )
)
```

| Pole | Kamera | Lusterko | Znaczenie |
| --- | --- | --- | --- |
| `Name` | Wymagane | Wymagane | Nazwa: po niej `View` i obrazy `view:` znajdują kamerę. |
| `ShapeHierarchy`, `Position`, `Rotation` | `Position` wymagane | `Position` wymagane | Jak w kwadracie (rozdział 4). Kamera patrzy tam, gdzie zwrócony jest kwadrat (+z po obrocie), jej góra to +y. Szyba lusterka to kwadrat, odbijający po stronie, w którą jest zwrócony. Oba poruszają się ze swoją macierzą: składane ramię zabiera je ze sobą. |
| `Size` | | Wymagane | Szerokość i wysokość szyby w metrach (trzecia wartość 0). |
| `Outline` | | Opcjonalne | Kształt szyby, gdy nie jest całym kwadratem (zaokrąglone albo ścięte rogi lusterka): kolejne narożniki jej krawędzi, pary `x y` we własnych jednostkach kwadratu, od -0.5 do 0.5 (+x to lewa strona obrazu, jak tekstura kwadratu; +y jego góra), w dowolnym kierunku, co najmniej trzy. Lusterko jest rysowane w tym kształcie, a jego widok nadal jest widokiem kwadratu. |
| `Aim` | | Opcjonalne | Szyba obrócona w obudowie, `x y` w stopniach: wokół własnej osi x kwadratu, potem jego osi y, tak jak obraca go `Rotation`. Kwadrat zostaje na modelu; obraca się tylko to, co lusterko odbija, o dwukrotność kąta. Dla modelu, którego ramię lusterka nie ustawia szyby w stronę maszynisty: kilka stopni. |
| `Fov` | Opcjonalne, 60 | | Pionowy kąt widzenia kamery w stopniach. |
| `Resolution` | Opcjonalne, 512 × 384 | Opcjonalne, 256 pikseli wzdłuż dłuższego boku szyby | Obraz w pikselach. |
| `RefreshRate` | Opcjonalne | | Sekundy między obrazami kamery (`0.066`: 15 na sekundę); bez niego: tak często, jak pozwala budżet klatki. |
| `Far` | Opcjonalne | Opcjonalne | Jak daleko widzi, w metrach; bez niego: 500. |

Pokazywanie kamery:

- `View ( "nazwa" )` w bloku wyświetlacza, z `Image` albo kwadratem
  (rozdział 4) i bez `Document`: obraz kamery go wypełnia.
- W dokumencie: `<img src="view:nazwa"/>`, o rozmiarze ze stylu. Własny
  układ monitora (dwie kamery obok siebie z podpisami) to dokument z
  takimi obrazami, rysowany ponownie, gdy kamera ma nowy obraz.
- Nazwa znajduje najpierw kamerę tego samego pojazdu, potem najbliższego
  wagonu w jego pociągu: monitor w kabinie pokazuje kamery na innych
  członach jednostki.

Lusterka idą za Ustawienia → Renderowanie → Odbicia → Renderuj mapę
otoczenia: gdy jest wyłączona, lusterko pokazuje własną szybę modelu.

Oba renderery rysują widoki: niebo, teren i obiekty tak, jak pokazuje je
główny widok (a z QRhi także chmury, tak jak ma je mapa otoczenia). Każda
klatka rysuje jeden widok, lusterka i kamery razem, najdłużej czekający
najpierw: lusterko w promieniu 40 m, którego szyba jest zwrócona do oka,
kamerę, gdy obraz, który ją pokazuje, jest na ekranie i minął jej
`RefreshRate`. Na razie widoki biorą wartości mapy otoczenia: rozmiar jej
ściany wzdłuż dłuższego boku widoku, jej odległość obiektów i jej
ograniczenia; `Resolution` (zachowane proporcje) i `Far` to zalecenia na
później.

Przed pierwszym widokiem kamery albo lusterka nic nie jest pokazywane:
szyba lusterka jest szybą modelu, a monitor pokazuje własny obraz. Do
ustawiania kamer i lusterek `TSRE_VIEW_SURFACES=placeholder` pokazuje
obrazy zastępcze zamiast widoków: paski kolorów, nazwę, `camera` albo
`mirror`. `TSRE_VIEW_SURFACES=off` pomija kamery i lusterka.

Jeszcze nie: blask lamp w widokach, kamery na trasie (monitory na
peronach), bliższe spojrzenie (E) na monitor i dotyk, lusterka
znalezione w modelu bez `.sd` (MaSzyny).
