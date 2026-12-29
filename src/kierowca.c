/*
 * kierowca.c - program kierowcy. Jeden proces to jeden pojazd.
 *
 * Wywołanie (przez kierownika, fork() + exec()):
 *   kierowca nr paliwo ciezarowy vip odjezdza tankowanie zakupy
 *
 * Przebieg wizyty:
 *   tylko zakupy:  parking -> zakupy -> kasa -> odjazd
 *   tankowanie:    kolejka -> tankowanie -> [parking] -> [zakupy] -> kasa -> odjazd
 * W każdej chwili pożar przerywa wizytę i kierowca od razu odjeżdża.
 */
#include "blad.h"
#include "czas.h"
#include "dziennik.h"
#include "ipc.h"
#include "kasy.h"
#include "stacja.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>

static volatile sig_atomic_t alarm_pozarowy = 0;
static sigset_t maska_snu;        /* maska z odblokowanym SYG_POZAR           */

static void obsluga_pozaru(int sygnal)
{
    (void)sygnal;
    alarm_pozarowy = 1;
}

/*
 * SYG_POZAR jest zablokowany wszędzie poza pselect(). pselect() odblokowuje
 * go atomowo z zaśnięciem, więc sygnał nie może "wpaść" między sprawdzenie
 * flagi a sen.
 */
static void przygotuj_sygnaly(void)
{
    struct sigaction sa;
    sigset_t blokowane;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_pozaru;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SYG_POZAR, &sa, NULL) == -1)
        blad_krytyczny("sigaction");
    sigemptyset(&blokowane);
    sigaddset(&blokowane, SYG_POZAR);
    if (sigprocmask(SIG_BLOCK, &blokowane, &maska_snu) == -1)
        blad_krytyczny("sigprocmask");
    sigdelset(&maska_snu, SYG_POZAR);
}

/* Czynność trwająca podany czas symulacji; pożar ją przerywa. */
static Wynik zajmij_sie(const Stacja *s, double minuty)
{
    long long koniec = czas_ms() + minuty_na_ms(s, minuty);
    while (!alarm_pozarowy) {
        long long zostalo = koniec - czas_ms();
        if (zostalo <= 0)
            return W_SUKCES;
        struct timespec t = ms_na_timespec(zostalo);
        if (pselect(0, NULL, NULL, NULL, &t, &maska_snu) == -1 && errno != EINTR)
            blad_krytyczny("pselect");
    }
    return W_POZAR;
}

/* Zakupy i zapłata: wspólne dla obu rodzajów wizyt. */
static Koniec sklep_i_kasa(Stacja *s, int k, const Pojazd *p)
{
    if (p->zakupy > 0) {
        if (kierowca_zmien_stan(s, k, ST_ZAKUPY, "ZAKUPY_START") == W_POZAR
            || zajmij_sie(s, p->zakupy) == W_POZAR)
            return K_EWAKUOWANY;
    }
    return kasa_zaplac(s, k, p->vip) == W_SUKCES ? K_OBSLUZONY : K_EWAKUOWANY;
}

static Koniec wizyta_zakupy(Stacja *s, int k, const Pojazd *p)
{
    switch (parking_zajmij(s, k)) {
    case W_POZAR:     return K_EWAKUOWANY;
    case W_ZAMKNIETE: return K_BEZ_OBSLUGI;
    default:          return sklep_i_kasa(s, k, p);
    }
}

static Koniec wizyta_tankowanie(Stacja *s, int k, const Pojazd *p)
{
    switch (stanowisko_zajmij(s, k)) {
    case W_POZAR:     return K_EWAKUOWANY;
    case W_ZAMKNIETE: return K_BEZ_OBSLUGI;
    case W_BRAK:      return K_BRAK_PALIWA;
    default:          break;
    }
    if (zajmij_sie(s, p->tankowanie) == W_POZAR
        || stanowisko_zatankowane(s, k) == W_POZAR)
        return K_EWAKUOWANY;

    /* Po sygnale 3 parking jest zamknięty (W_ZAMKNIETE): kierowca zostaje
     * przy dystrybutorze i normalnie płaci. */
    if (p->odjezdza && parking_zajmij(s, k) == W_POZAR)
        return K_EWAKUOWANY;
    return sklep_i_kasa(s, k, p);
}

static Pojazd wczytaj_argumenty(int argc, char *argv[])
{
    Pojazd p;
    if (argc != 8)
        blad_danych("kierowca: program uruchamia kierownik, nie uzytkownik");
    memset(&p, 0, sizeof(p));
    p.nr = (int)wczytaj_liczbe(argv[1], "nr", 1, MAX_PLAN);
    p.paliwo = (int)wczytaj_liczbe(argv[2], "paliwo", 0, P_LICZBA - 1);
    p.ciezarowy = (int)wczytaj_liczbe(argv[3], "ciezarowy", 0, 1);
    p.vip = (int)wczytaj_liczbe(argv[4], "vip", 0, 1);
    p.odjezdza = (int)wczytaj_liczbe(argv[5], "odjezdza", 0, 1);
    p.tankowanie = wczytaj_ulamek(argv[6], "tankowanie", 0, 1440);
    p.zakupy = wczytaj_ulamek(argv[7], "zakupy", 0, 1440);
    return p;
}

int main(int argc, char *argv[])
{
    Pojazd p = wczytaj_argumenty(argc, argv);
    przygotuj_sygnaly();
    Stacja *s = ipc_dolacz();
    dziennik_otworz(s, R_KIEROWCA, p.nr, 0);

    int k = kierowca_zarejestruj(s, &p);
    if (k == -1)
        blad_danych("kierowca %d: brak wolnego wpisu w tablicy", p.nr);

    blokuj();
    int zamknieta = s->zamykana, pozar = s->pozar;
    odblokuj();

    Koniec wynik;
    if (pozar)
        wynik = K_EWAKUOWANY;
    else if (zamknieta)
        wynik = K_NIE_WJECHAL;
    else if (p.paliwo == P_BRAK)
        wynik = wizyta_zakupy(s, k, &p);
    else
        wynik = wizyta_tankowanie(s, k, &p);

    kierowca_wyrejestruj(s, k, wynik);
    dziennik_zamknij();
    return EXIT_SUCCESS;
}
