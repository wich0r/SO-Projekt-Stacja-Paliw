# Stacja paliw

Współbieżna symulacja stacji paliw w C (procesy, IPC Systemu V, sygnały, wątki).
Projekt z Systemów Operacyjnych, temat 1.

## Uruchomienie

```sh
make                                   # kompilacja do bin/
bin/kierownik                          # 60 losowych pojazdów, log na ekranie
bin/kierownik -w -n 100                # widok stacji na żywo
bin/kierownik -f testy/test1.txt       # scenariusz z pliku
bin/kierownik -h                       # wszystkie opcje
make test                              # pięć testów z opisu, ok. 25 s
```

W trakcie symulacji sygnały wpisuje się z klawiatury albo z drugiego terminala
(w tym samym katalogu) przez łącze nazwane:

```sh
echo "1 3" > stacja.fifo    # sygnał 1: zamknij stanowisko 3
echo "2 3" > stacja.fifo    # sygnał 2: otwórz stanowisko 3
echo 3 > stacja.fifo        # sygnał 3: zamknij stację
echo 4 > stacja.fifo        # sygnał 4: pożar (także Ctrl+C)
bin/podglad                 # widok na żywo w drugim terminalu
```

Stanowiska 1-8 to dystrybutory, 9-10 to ładowarki. Raport trafia do `stacja.log`.

## Procesy

| Program | Liczba | Zadanie |
|---|---|---|
| `kierownik` | 1 | sprawdza parametry, tworzy i usuwa IPC, uruchamia procesy, wysyła sygnały kasie bistro |
| `kasjer` | 3 | obsługuje kolejkę swojej kasy; kasa 1 (bistro) wykonuje też sygnały 1-4 |
| `kierowca` | 1 na pojazd | sam wybiera kolejki, tankuje, parkuje, robi zakupy i płaci |
| `podglad` | 0-1 | rysuje stan stacji |

Kierownik nie pośredniczy w obsłudze pojazdów. Kto zwalnia zasób (kierowca lub
kasjer), ten wskazuje następcę z kolejki i go budzi.

## Komunikacja i synchronizacja

| Mechanizm | Zastosowanie |
|---|---|
| pamięć dzielona | stan stanowisk, parkingu, kas i kierowców |
| semafor binarny (`SEM_UNDO`) | wyłączny dostęp do pamięci dzielonej |
| semafor na kierowcę | kierowca śpi, dopóki ktoś go nie obudzi |
| kolejka komunikatów na kasę | klienci czekający na zapłatę; VIP ma niższy typ, więc jest odbierany pierwszy |
| kolejka komunikatów rozkazów | numer stanowiska dla sygnałów 1 i 2 |
| sygnały | `SIGUSR1`, `SIGUSR2`, `SIGTERM`, `SIGQUIT` = sygnały 1-4; `SIGCHLD`, `SIGINT` w kierowniku |
| wątek, muteks, zmienna warunkowa | w kasjerze: `sigwait()` obok obsługi klientów |
| potok i FIFO | budzenie `poll()` w kierowniku; polecenia z drugiego terminala |

Wszystkie struktury mają prawa `0600`. Klucze `ftok()` zależą od bieżącego
katalogu, więc w dwóch katalogach mogą działać dwie niezależne symulacje.

### Tankowanie

```
wejdź do sekcji krytycznej
    wybierz najkrótszą kolejkę wśród otwartych i zgodnych stanowisk
    dopisz się; jeśli stanowisko wolne i licznik = 0.00, przydziel je
wyjdź z sekcji
śpij na własnym semaforze
decyzja: WJEDŹ         -> tankuj
         ZMIEŃ KOLEJKĘ -> zacznij od początku   (sygnał 1)
         ODJEDŹ        -> opuść stację          (sygnał 3)
         pożar         -> opuść stację          (sygnał 4)
```

### Zwolnienie stanowiska

Następny pojazd wjeżdża dopiero, gdy spełnione są oba warunki: poprzedni odjechał
i kasa po zapłacie wyzerowała licznik. Oba zdarzenia mogą nastąpić w dowolnej
kolejności; po każdym wywoływana jest funkcja `przydziel_stanowisko()`.

### Dlaczego nie ma zakleszczenia i zgubionych pobudek

- Żaden proces nie śpi, trzymając semafor główny.
- Pobudka to podniesienie semafora, więc nie ginie, nawet gdy kierowca jeszcze nie zasnął.
- Kierowca czekający na parking blokuje dystrybutor, ale kierowcy na parkingu
  potrzebują już tylko kasy, więc miejsce w końcu się zwolni.
- Pożar budzi semaforem czekających, a sygnałem tankujących i kupujących
  (`pselect()` odblokowuje sygnał atomowo z zaśnięciem).

### Kasy

```
po dołączeniu klienta:  jeśli jego kolejka > 5 osób, otwórz kolejną kasę
po obsłużeniu klienta:  jeśli N > minimum dla pory dnia
                        i żadna kolejka nie przekracza 5
                        i K < 5 * (N - 1), zamknij kasę z najkrótszą kolejką
```

## Awarie

- Zabity proces kierowcy: kierownik usuwa go z kolejek i zwalnia stanowisko.
- Zabity proces kasy: ewakuacja i koniec symulacji.
- Zabity kierownik (`kill -9`): następne uruchomienie w tym katalogu usuwa pozostałe IPC.
- Brak wolnych procesów lub osiągnięty limit `-p`: przyjazdy są wstrzymywane.

## Założenia do potwierdzenia

Temat używa nazwy „sygnał3” dwa razy i nie określa zamykania kas dla N = 1.
Przyjęte rozwiązania są w `src/config.h` oraz w funkcjach `kasy_minimum()`
i `czy_zamknac_kase()` w `src/kasy.c`. W trybie losowym udział rodzajów paliwa
i czasy tankowania są wartościami przyjętymi (`scenariusz_losuj()`).

## Pliki

| Plik | Zawartość |
|---|---|
| `src/config.h` | stałe i przyjęte założenia |
| `src/kierownik.c`, `kasjer.c`, `kierowca.c`, `podglad.c` | programy |
| `src/stacja.c` | stanowiska, parking, sygnały 1-4 |
| `src/kasy.c` | kolejki do kas, otwieranie i zamykanie |
| `src/ipc.c` | pamięć dzielona, semafory, kolejki komunikatów |
| `src/scenariusz.c` | wczytywanie i losowanie planu |
| `src/dziennik.c`, `czas.c`, `blad.c`, `wspolne.c` | log, zegar, błędy, typy |
| `testy/` | scenariusze, skrypt uruchamiający i sprawdzanie logów |
