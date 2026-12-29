/*
 * scenariusz.c - wczytywanie i losowanie planu symulacji.
 *
 * Format pliku (# zaczyna komentarz, czasy w minutach symulacji):
 *   start 10:00
 *   skala 200                          ile ms trwa minuta symulacji
 *   obsluga 1 2                        czas obsługi w kasie od-do
 *   pojazd <minuta> <liczba> <paliwo> [tankowanie=od-do] [zakupy=od-do]
 *                                     [ciezarowy] [odjezdza] [vip]
 *   sygnal <minuta> <1-4> [stanowisko]
 */
#include "scenariusz.h"
#include "blad.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEPARATORY " \t\r\n"

int wczytaj_godzine(const char *tekst)
{
    int g, m, n = 0;
    if (sscanf(tekst, "%2d:%2d%n", &g, &m, &n) != 2 || tekst[n] != '\0'
        || g < 0 || g > 23 || m < 0 || m > 59)
        blad_danych("godzina \"%s\", oczekiwano GG:MM", tekst);
    return g * 60 + m;
}

const char *sprawdz_sygnal(int sygnal, int stanowisko)
{
    if (sygnal < 1 || sygnal > 4)
        return "numer sygnalu musi byc z zakresu 1-4";
    if (sygnal <= 2 && (stanowisko < 1 || stanowisko > STANOWISKA))
        return "sygnaly 1 i 2 wymagaja numeru stanowiska 1-10 (9 i 10 to ladowarki)";
    return NULL;
}

/* Następne słowo w wierszu; jego brak to błąd danych. */
static const char *slowo(int wiersz, const char *nazwa)
{
    const char *t = strtok(NULL, SEPARATORY);
    if (t == NULL)
        blad_danych("wiersz %d: brakuje pola \"%s\"", wiersz, nazwa);
    return t;
}

static void wczytaj_zakres(int wiersz, const char *tekst, double *a, double *b)
{
    int n = 0;
    if (sscanf(tekst, "%lf-%lf%n", a, b, &n) != 2 || tekst[n] != '\0') {
        n = 0;
        if (sscanf(tekst, "%lf%n", a, &n) != 1 || tekst[n] != '\0')
            blad_danych("wiersz %d: niepoprawny zakres \"%s\"", wiersz, tekst);
        *b = *a;
    }
    if (!(*a >= 0 && *b >= *a && *b <= 1440))
        blad_danych("wiersz %d: zakres \"%s\" musi rosnac i miescic sie w 0-1440",
                    wiersz, tekst);
}

static void wczytaj_pojazd(Plan *p, int wiersz, unsigned *ziarno)
{
    Pojazd wzor;
    double t1 = 0, t2 = 0, z1 = 0, z2 = 0;
    const char *t;

    memset(&wzor, 0, sizeof(wzor));
    wzor.przyjazd = wczytaj_ulamek(slowo(wiersz, "minuta"), "minuta przyjazdu", 0, 100000);
    int ile = (int)wczytaj_liczbe(slowo(wiersz, "liczba"), "liczba pojazdow", 1, MAX_PLAN);
    t = slowo(wiersz, "paliwo");
    wzor.paliwo = paliwo_z_nazwy(t);
    if (wzor.paliwo == -1)
        blad_danych("wiersz %d: nieznane paliwo \"%s\"", wiersz, t);

    while ((t = strtok(NULL, SEPARATORY)) != NULL) {
        if (strncmp(t, "tankowanie=", 11) == 0)
            wczytaj_zakres(wiersz, t + 11, &t1, &t2);
        else if (strncmp(t, "zakupy=", 7) == 0)
            wczytaj_zakres(wiersz, t + 7, &z1, &z2);
        else if (strcmp(t, "ciezarowy") == 0)
            wzor.ciezarowy = 1;
        else if (strcmp(t, "odjezdza") == 0)
            wzor.odjezdza = 1;
        else if (strcmp(t, "vip") == 0)
            wzor.vip = 1;
        else
            blad_danych("wiersz %d: nieznana opcja \"%s\"", wiersz, t);
    }
    if (wzor.paliwo == P_BRAK && z2 <= 0)
        blad_danych("wiersz %d: pojazd BRAK musi miec zakupy=od-do", wiersz);
    if (wzor.paliwo != P_BRAK && t2 <= 0)
        blad_danych("wiersz %d: pojazd musi miec tankowanie=od-do", wiersz);
    if (p->pojazdow + ile > MAX_PLAN)
        blad_danych("wiersz %d: za duzo pojazdow (najwyzej %d)", wiersz, MAX_PLAN);

    for (int i = 0; i < ile; i++) {
        Pojazd *nowy = &p->pojazdy[p->pojazdow++];
        *nowy = wzor;
        nowy->tankowanie = losuj(ziarno, t1, t2);
        nowy->zakupy = losuj(ziarno, z1, z2);
    }
}

static void wczytaj_sygnal(Plan *p, int wiersz)
{
    PlanSygnalu n = { 0, 0, 0 };
    n.minuta = wczytaj_ulamek(slowo(wiersz, "minuta"), "minuta sygnalu", 0, 100000);
    n.sygnal = (int)wczytaj_liczbe(slowo(wiersz, "sygnal"), "numer sygnalu", 1, 4);
    if (n.sygnal <= 2)
        n.stanowisko = (int)wczytaj_liczbe(slowo(wiersz, "stanowisko"), "stanowisko",
                                           1, STANOWISKA);
    if (p->sygnalow == MAX_SYGNALOW)
        blad_danych("wiersz %d: za duzo sygnalow (najwyzej %d)", wiersz, MAX_SYGNALOW);
    p->sygnaly[p->sygnalow++] = n;
}

static int wg_przyjazdu(const void *a, const void *b)
{
    const Pojazd *x = a, *y = b;
    if (x->przyjazd != y->przyjazd)
        return x->przyjazd < y->przyjazd ? -1 : 1;
    return x->nr - y->nr;                        /* kolejność z pliku */
}

static int wg_minuty(const void *a, const void *b)
{
    double x = ((const PlanSygnalu *)a)->minuta, y = ((const PlanSygnalu *)b)->minuta;
    return (x > y) - (x < y);
}

void scenariusz_wczytaj(Plan *p, const char *plik, unsigned *ziarno)
{
    char wiersz[512];
    int nr = 0;
    FILE *f = fopen(plik, "r");
    if (f == NULL)
        blad_krytyczny(plik);

    while (fgets(wiersz, sizeof(wiersz), f) != NULL) {
        nr++;
        char *komentarz = strchr(wiersz, '#');
        if (komentarz != NULL)
            *komentarz = '\0';
        const char *klucz = strtok(wiersz, SEPARATORY);
        if (klucz == NULL)
            continue;
        if (strcmp(klucz, "start") == 0) {
            p->start_min = wczytaj_godzine(slowo(nr, "godzina"));
        } else if (strcmp(klucz, "skala") == 0) {
            p->skala_ms = (int)wczytaj_liczbe(slowo(nr, "skala"), "skala", 10, 60000);
        } else if (strcmp(klucz, "obsluga") == 0) {
            p->obsluga_min = wczytaj_ulamek(slowo(nr, "od"), "obsluga od", 0, 1440);
            p->obsluga_max = wczytaj_ulamek(slowo(nr, "do"), "obsluga do",
                                            p->obsluga_min, 1440);
        } else if (strcmp(klucz, "pojazd") == 0) {
            wczytaj_pojazd(p, nr, ziarno);
            continue;                            /* opcje już przeczytane */
        } else if (strcmp(klucz, "sygnal") == 0) {
            wczytaj_sygnal(p, nr);
        } else {
            blad_danych("wiersz %d: nieznane polecenie \"%s\"", nr, klucz);
        }
        if (strtok(NULL, SEPARATORY) != NULL)
            blad_danych("wiersz %d: zbedny tekst na koncu", nr);
    }
    if (ferror(f))
        blad_krytyczny("fgets (scenariusz)");
    if (fclose(f) != 0)
        blad_ostrzezenie("fclose (scenariusz)");
    if (p->pojazdow == 0)
        blad_danych("scenariusz %s nie zawiera pojazdow", plik);

    for (int i = 0; i < p->pojazdow; i++)
        p->pojazdy[i].nr = i + 1;
    qsort(p->pojazdy, (size_t)p->pojazdow, sizeof(Pojazd), wg_przyjazdu);
    qsort(p->sygnaly, (size_t)p->sygnalow, sizeof(PlanSygnalu), wg_minuty);
}

static int zdarzylo_sie(unsigned *ziarno, int promile)
{
    return losuj(ziarno, 0, 1000) < promile;
}

void scenariusz_losuj(Plan *p, int ile, double sredni_odstep, unsigned *ziarno)
{
    /* udział rodzajów napędu w procentach, w kolejności typu Paliwo */
    static const int UDZIAL[P_BRAK] = { 28, 22, 16, 10, 9, 3, 2, 10 };
    double minuta = 0;

    for (int i = 0; i < ile; i++) {
        Pojazd *n = &p->pojazdy[p->pojazdow++];
        memset(n, 0, sizeof(*n));
        n->nr = i + 1;
        n->przyjazd = minuta;
        minuta += losuj(ziarno, 0, 2 * sredni_odstep);
        n->vip = zdarzylo_sie(ziarno, PROMIL_VIP);

        if (zdarzylo_sie(ziarno, PROMIL_TYLKO_ZAKUPY)) {
            n->paliwo = P_BRAK;
            n->zakupy = losuj(ziarno, 5, 15);
            continue;
        }
        double los = losuj(ziarno, 0, 100);
        while (n->paliwo < P_EV && los >= UDZIAL[n->paliwo])
            los -= UDZIAL[n->paliwo++];
        if (n->paliwo == P_B7 || n->paliwo == P_B10)
            n->ciezarowy = zdarzylo_sie(ziarno, 350);
        n->tankowanie = n->paliwo == P_EV ? losuj(ziarno, 40, 60)
                      : n->ciezarowy      ? losuj(ziarno, 8, 15)
                                          : losuj(ziarno, 3, 7);
        if (zdarzylo_sie(ziarno, PROMIL_ZAKUPY))
            n->zakupy = losuj(ziarno, 3, 10);
        n->odjezdza = zdarzylo_sie(ziarno, PROMIL_ODJEZDZA);
    }
}
