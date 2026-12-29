/*
 * kasjer.c - program kasy. Działają trzy procesy, po jednym na kasę.
 *
 * Wątek główny obsługuje klientów z kolejki komunikatów. Kasa zamknięta
 * nie dostaje klientów, więc jej proces śpi w msgrcv().
 *
 * Wątek sygnałów odbiera sygnały funkcją sigwait(). Dzięki temu zmiany
 * stanu stacji nie są wykonywane w procedurze obsługi sygnału, a sygnał
 * nie ginie między sprawdzeniem warunku a zaśnięciem. Rozkazy kierownika
 * trafiają tylko do kasy bistro, bo ta kasa działa zawsze.
 *
 * Wywołanie (przez kierownika): kasjer indeks_kasy
 */
#include "blad.h"
#include "czas.h"
#include "dziennik.h"
#include "ipc.h"
#include "kasy.h"
#include "stacja.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Stacja *s;
static int nr_kasy;

/* Flagi wspólne dla obu wątków tego procesu. */
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  zmiana;
static int przerwij = 0;          /* pożar: natychmiast przerwij pracę         */
static int zakoncz_watek = 0;     /* koniec symulacji: wątek ma się zakończyć  */

/* Funkcje pthread_* zwracają kod błędu, zamiast ustawiać errno. */
static void sprawdz(int kod, const char *gdzie)
{
    if (kod != 0) {
        errno = kod;
        blad_krytyczny(gdzie);
    }
}

/* ---- wątek sygnałów ---- */

static void wykonaj_rozkaz(const Rozkaz *r)
{
    switch (r->typ) {
    case 1: stanowisko_zamknij(s, r->stanowisko); break;
    case 2: stanowisko_otworz(s, r->stanowisko);  break;
    case 3: stacja_zamknij(s);                    break;
    case 4: stacja_pozar(s);                      break;
    }
}

/* Przerywa pracę wątku głównego: budzi go z obsługi klienta i z msgrcv(). */
static void przerwij_prace(void)
{
    KomunikatKasy k;
    sprawdz(pthread_mutex_lock(&mutex), "pthread_mutex_lock");
    int pierwszy = !przerwij;
    przerwij = 1;
    sprawdz(pthread_cond_broadcast(&zmiana), "pthread_cond_broadcast");
    sprawdz(pthread_mutex_unlock(&mutex), "pthread_mutex_unlock");
    if (pierwszy) {
        memset(&k, 0, sizeof(k));
        k.typ = KOM_POZAR;
        kasa_wyslij(nr_kasy, &k);
    }
}

/*
 * Sygnały tego samego rodzaju mogą się skleić, dlatego numer sygnału tylko
 * budzi wątek, a wykonywane są wszystkie rozkazy z kolejki. Rozkaz jest
 * wysyłany przed sygnałem, więc żaden nie zostanie pominięty.
 */
static void *watek_sygnalow(void *arg)
{
    const sigset_t *zbior = arg;
    for (;;) {
        int sygnal, koniec;
        Rozkaz r;

        sprawdz(sigwait(zbior, &sygnal), "sigwait");
        sprawdz(pthread_mutex_lock(&mutex), "pthread_mutex_lock");
        koniec = zakoncz_watek;
        sprawdz(pthread_mutex_unlock(&mutex), "pthread_mutex_unlock");
        if (koniec)
            return NULL;

        if (nr_kasy == KASA_BISTRO) {
            while (rozkaz_odbierz(&r))
                wykonaj_rozkaz(&r);
            /* Sygnały 3 i 4 działają też wysłane ręcznie poleceniem kill. */
            if (sygnal == SYG_ZAMKNIJ_STACJE && !s->zamykana)
                stacja_zamknij(s);
            if (sygnal == SYG_POZAR && !s->pozar)
                stacja_pozar(s);
        }
        blokuj();
        int pozar = s->pozar;
        odblokuj();
        if (pozar)
            przerwij_prace();
    }
}

/* ---- wątek główny ---- */

/* Czeka podany czas symulacji. Zwraca 1, jeżeli pracę przerwał pożar. */
static int obsluguj_klienta(double minuty)
{
    struct timespec t = ms_na_timespec(czas_ms() + minuty_na_ms(s, minuty));
    int kod = 0, wynik;

    sprawdz(pthread_mutex_lock(&mutex), "pthread_mutex_lock");
    while (!przerwij && kod != ETIMEDOUT) {
        kod = pthread_cond_timedwait(&zmiana, &mutex, &t);
        if (kod != 0 && kod != ETIMEDOUT)
            sprawdz(kod, "pthread_cond_timedwait");
    }
    wynik = przerwij;
    sprawdz(pthread_mutex_unlock(&mutex), "pthread_mutex_unlock");
    return wynik;
}

static void pracuj(void)
{
    unsigned ziarno = s->ziarno + 7919u * (unsigned)(nr_kasy + 1);
    KomunikatKasy k;

    for (;;) {
        kasa_odbierz(nr_kasy, &k);
        if (k.typ == KOM_POZAR) {
            dziennik("KASA_PRZERWANA", "pozar");
            return;
        }
        if (k.typ == KOM_KONIEC)
            return;
        kasa_obsluga_start(s, nr_kasy, &k);
        if (!obsluguj_klienta(losuj(&ziarno, s->obsluga_min, s->obsluga_max)))
            kasa_obsluga_koniec(s, nr_kasy, &k);
    }
}

int main(int argc, char *argv[])
{
    static sigset_t zbior;
    pthread_condattr_t atrybuty;
    pthread_t watek;

    if (argc != 2)
        blad_danych("kasjer: program uruchamia kierownik, nie uzytkownik");
    nr_kasy = (int)wczytaj_liczbe(argv[1], "indeks kasy", 0, KASY - 1);

    /* Maska obejmuje oba wątki, bo jest ustawiana przed pthread_create().
     * Kierownik blokuje te sygnały już przed exec(). */
    sigemptyset(&zbior);
    sigaddset(&zbior, SYG_ZAMKNIJ_STANOWISKO);
    sigaddset(&zbior, SYG_OTWORZ_STANOWISKO);
    sigaddset(&zbior, SYG_ZAMKNIJ_STACJE);
    sigaddset(&zbior, SYG_POZAR);
    sprawdz(pthread_sigmask(SIG_BLOCK, &zbior, NULL), "pthread_sigmask");

    /* Limit czasu na zmiennej warunkowej według zegara monotonicznego. */
    sprawdz(pthread_condattr_init(&atrybuty), "pthread_condattr_init");
    sprawdz(pthread_condattr_setclock(&atrybuty, CLOCK_MONOTONIC), "pthread_condattr_setclock");
    sprawdz(pthread_cond_init(&zmiana, &atrybuty), "pthread_cond_init");
    sprawdz(pthread_condattr_destroy(&atrybuty), "pthread_condattr_destroy");

    s = ipc_dolacz();
    dziennik_otworz(s, R_KASJER, nr_kasy + 1, 0);
    sprawdz(pthread_create(&watek, NULL, watek_sygnalow, &zbior), "pthread_create");

    pracuj();

    sprawdz(pthread_mutex_lock(&mutex), "pthread_mutex_lock");
    zakoncz_watek = 1;
    sprawdz(pthread_mutex_unlock(&mutex), "pthread_mutex_unlock");
    sprawdz(pthread_kill(watek, SYG_ZAMKNIJ_STANOWISKO), "pthread_kill");
    sprawdz(pthread_join(watek, NULL), "pthread_join");
    sprawdz(pthread_cond_destroy(&zmiana), "pthread_cond_destroy");
    dziennik_zamknij();
    return EXIT_SUCCESS;
}
