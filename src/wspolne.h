/* wspolne.h - typy i struktura pamięci dzielonej wspólne dla programów. */
#ifndef WSPOLNE_H
#define WSPOLNE_H

#include <sys/types.h>
#include "config.h"

/* Rodzaj napędu. P_BRAK oznacza kierowcę, który przyjechał tylko na zakupy. */
typedef enum {
    P_E5, P_E10, P_B7, P_B10, P_LPG, P_CNG, P_H2, P_EV, P_BRAK, P_LICZBA
} Paliwo;

/* Opis pojazdu przekazywany kierowcy w argumentach exec(). Czasy w minutach. */
typedef struct {
    int    nr;
    double przyjazd;              /* minuta symulacji                          */
    int    paliwo;
    int    ciezarowy;
    int    vip;
    int    odjezdza;              /* odjeżdża od dystrybutora przed zapłatą    */
    double tankowanie;
    double zakupy;                /* 0 = nie robi zakupów                      */
} Pojazd;

typedef enum {
    ST_WOLNY,                     /* wpis w tablicy nieużywany                 */
    ST_PRZYJECHAL,
    ST_CZEKA_STANOWISKO,
    ST_PRZYDZIELONY,              /* może podjechać, jeszcze nie tankuje       */
    ST_TANKUJE,
    ST_CZEKA_PARKING,
    ST_PARKUJE,
    ST_ZAKUPY,
    ST_KASA
} Stan;

/* Wiadomość dla czekającego kierowcy, wpisywana przed podniesieniem
 * jego prywatnego semafora. */
typedef enum {
    DEC_CZEKAJ, DEC_WJEDZ, DEC_ZMIEN_KOLEJKE, DEC_ODJEDZ, DEC_ZAPLACONO
} Decyzja;

/* Sposób zakończenia wizyty (statystyka). */
typedef enum {
    K_OBSLUZONY,
    K_BRAK_PALIWA,                /* stacja nie sprzedaje tego paliwa / zamknięte */
    K_BEZ_OBSLUGI,                /* czekał, gdy zamknięto stację              */
    K_NIE_WJECHAL,                /* przyjechał po zamknięciu                  */
    K_EWAKUOWANY,
    K_AWARIA,                     /* proces kierowcy zginął                    */
    K_LICZBA
} Koniec;

/* Wynik operacji, na którą kierowca mógł czekać. */
typedef enum { W_SUKCES, W_BRAK, W_ZAMKNIETE, W_POZAR } Wynik;

typedef struct {
    pid_t pid;
    int   nr;
    int   paliwo;
    int   ciezarowy;
    int   stan;
    int   decyzja;
    int   stanowisko;             /* gdzie tankował, 0 = nigdzie               */
    int   przy_stanowisku;
    int   na_parkingu;
    int   w_kasie;                /* wiadomość o zapłacie jest u kasjera       */
} Kierowca;

typedef struct {
    int dl;
    int el[MAX_POJAZDOW];
} Kolejka;

typedef struct {
    int     otwarte;
    int     nieoplacone;          /* licznik wskazuje kwotę inną niż 0.00      */
    int     zajete;               /* indeks kierowcy albo -1                   */
    Kolejka kolejka;
} Stanowisko;

typedef struct {
    pid_t pid;
    int   czynna;
    int   dlugosc;                /* klienci razem z obsługiwanym              */
    int   obsluguje;              /* nr pojazdu albo 0                         */
    int   obsluzeni;
} Kasa;

typedef struct {
    int        gotowa;            /* znacznik poprawnej inicjalizacji          */
    pid_t      kierownik;
    long long  start_ms;          /* zegar monotoniczny w chwili startu        */
    int        skala_ms;          /* ile ms trwa minuta symulacji              */
    int        start_min;         /* godzina startu w minutach doby            */
    int        limit;             /* maks. liczba kierowców jednocześnie       */
    double     obsluga_min, obsluga_max;
    unsigned   ziarno;
    int        log_ekran;
    char       plik_logu[256];

    int        zamykana;          /* po sygnale 3                              */
    int        pozar;             /* po sygnale 4                              */

    Stanowisko stanowiska[STANOWISKA + 1];       /* indeksy 1..STANOWISKA      */
    int        miejsca[MIEJSCA_PARKINGU];        /* indeks kierowcy albo -1    */
    Kolejka    parking_pierwszenstwo;            /* po tankowaniu              */
    Kolejka    parking_zwykla;                   /* tylko zakupy               */
    Kasa       kasy[KASY];
    Kierowca   kierowcy[MAX_POJAZDOW];
    int        statystyka[K_LICZBA];
} Stacja;

extern const char *const NAZWA_PALIWA[P_LICZBA];

/* Zwraca numer paliwa o podanej nazwie albo -1. */
int paliwo_z_nazwy(const char *nazwa);

/* Losuje liczbę z przedziału [a, b]; stan generatora należy do wywołującego. */
double losuj(unsigned *ziarno, double a, double b);

#endif
