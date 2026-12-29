/* scenariusz.h - plan symulacji: z pliku albo wylosowany. */
#ifndef SCENARIUSZ_H
#define SCENARIUSZ_H

#include "wspolne.h"

typedef struct {
    double minuta;
    int    sygnal;                /* 1-4                                       */
    int    stanowisko;            /* dla sygnałów 1 i 2                        */
} PlanSygnalu;

typedef struct {
    int         start_min;
    int         skala_ms;
    double      obsluga_min, obsluga_max;
    int         pojazdow;
    Pojazd      pojazdy[MAX_PLAN];
    int         sygnalow;
    PlanSygnalu sygnaly[MAX_SYGNALOW];
} Plan;

/* Zamienia "GG:MM" na minuty doby; niepoprawny tekst kończy program. */
int  wczytaj_godzine(const char *tekst);
/* Sprawdza numer sygnału i stanowiska. Zwraca opis błędu albo NULL. */
const char *sprawdz_sygnal(int sygnal, int stanowisko);

void scenariusz_wczytaj(Plan *p, const char *plik, unsigned *ziarno);
void scenariusz_losuj(Plan *p, int ile, double sredni_odstep, unsigned *ziarno);

#endif
