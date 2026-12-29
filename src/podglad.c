/*
 * podglad.c - kolorowy widok stacji na żywo w terminalu.
 *
 * Uruchamiany opcją -w kierownika albo ręcznie w drugim terminalu (w tym
 * samym katalogu). Tylko czyta stan: kopiuje go w sekcji krytycznej,
 * a rysuje już poza nią. Kończy się razem z symulacją.
 */
#include "blad.h"
#include "czas.h"
#include "ipc.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define ODSWIEZANIE_MS 200
#define ZERUJ   "\033[0m"
#define ZIELONY "\033[32m"
#define ZOLTY   "\033[33m"
#define CZERWONY "\033[31m"
#define SZARY   "\033[90m"
#define DO_KONCA "\033[K\n"       /* czyści resztę wiersza */

static Stacja obraz;              /* kopia stanu; zbyt duża na stos */

static const char *stan_stanowiska(const Stanowisko *st, const char **kolor)
{
    if (st->zajete != -1 && obraz.kierowcy[st->zajete].stan == ST_TANKUJE) {
        *kolor = ZOLTY;
        return "tankuje";
    }
    if (st->nieoplacone) {
        *kolor = CZERWONY;
        return "czeka na zaplate";
    }
    *kolor = st->otwarte ? ZIELONY : SZARY;
    return st->otwarte ? "wolne" : "zamkniete";
}

static void rysuj_kolejke(int n)
{
    for (int i = 0; i < n && i < 30; i++)
        putchar('#');
    if (n > 0)
        printf(" (%d)", n);
}

static void rysuj(void)
{
    char czas[32];
    const char *kolor;

    czas_tekst(&obraz, czas, sizeof(czas));
    printf("\033[H\033[1mSTACJA PALIW  %s  %s" ZERUJ DO_KONCA DO_KONCA, czas,
           obraz.pozar ? CZERWONY "POZAR" : obraz.zamykana ? ZOLTY "ZAMYKANA" : ZIELONY "OTWARTA");

    printf("Stanowisko  Stan              Pojazd        Kolejka" DO_KONCA);
    for (int i = 1; i <= STANOWISKA; i++) {
        const Stanowisko *st = &obraz.stanowiska[i];
        const char *opis = stan_stanowiska(st, &kolor);
        char pojazd[32] = "-";
        if (st->zajete != -1)
            snprintf(pojazd, sizeof(pojazd), "nr %d %s", obraz.kierowcy[st->zajete].nr,
                     NAZWA_PALIWA[obraz.kierowcy[st->zajete].paliwo]);
        printf("%2d %-8s %s%-17s" ZERUJ " %-13s ", i,
               i > DYSTRYBUTORY ? "EV" : i == STANOWISKO_LPG ? "+LPG"
               : i == STANOWISKO_CIEZAR ? "ciezar." : "", kolor, opis, pojazd);
        rysuj_kolejke(st->kolejka.dl);
        printf(DO_KONCA);
    }

    printf(DO_KONCA "Parking     ");
    for (int i = 0; i < MIEJSCA_PARKINGU; i++) {
        if (obraz.miejsca[i] == -1)
            printf(ZIELONY "[    ]" ZERUJ);
        else
            printf(ZOLTY "[%4d]" ZERUJ, obraz.kierowcy[obraz.miejsca[i]].nr);
    }
    printf(DO_KONCA "Czekaja     po tankowaniu: %d, na zakupy: %d" DO_KONCA DO_KONCA,
           obraz.parking_pierwszenstwo.dl, obraz.parking_zwykla.dl);

    for (int i = 0; i < KASY; i++) {
        const Kasa *k = &obraz.kasy[i];
        printf("Kasa %d %-7s %s%-9s" ZERUJ " obsluzonych: %-4d ", i + 1,
               i == KASA_BISTRO ? "bistro" : "", k->czynna ? ZIELONY : SZARY,
               k->czynna ? "czynna" : "zamknieta", k->obsluzeni);
        rysuj_kolejke(k->dlugosc);
        printf(DO_KONCA);
    }
    printf(DO_KONCA "Sygnaly: 1 NR zamknij, 2 NR otworz, 3 zamknij stacje, 4 pozar"
           DO_KONCA "\033[J");
    fflush(stdout);
}

int main(int argc, char *argv[])
{
    (void)argv;
    if (argc != 1)
        blad_danych("podglad: program nie przyjmuje argumentow");
    const Stacja *s = ipc_dolacz();
    const struct timespec przerwa = ms_na_timespec(ODSWIEZANIE_MS);
    pid_t kierownik = s->kierownik;

    printf("\033[2J");
    for (;;) {
        blokuj();                                /* po końcu symulacji: wyjście */
        obraz = *s;
        odblokuj();
        rysuj();
        if (kill(kierownik, 0) == -1 && errno == ESRCH)
            return EXIT_SUCCESS;                 /* kierownik zabity przez kill -9 */
        if (nanosleep(&przerwa, NULL) == -1 && errno != EINTR)
            blad_krytyczny("nanosleep");
    }
}
