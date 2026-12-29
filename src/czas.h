/* czas.h - zegar symulacji. Minuta symulacji trwa skala_ms milisekund. */
#ifndef CZAS_H
#define CZAS_H

#include <stddef.h>
#include <time.h>
#include "wspolne.h"

long long czas_ms(void);                          /* zegar monotoniczny       */
double    czas_minuta(const Stacja *s);           /* minuty od startu         */
int       czas_minuta_doby(const Stacja *s);      /* 0-1439                   */
void      czas_tekst(const Stacja *s, char *bufor, size_t rozmiar);
long long minuty_na_ms(const Stacja *s, double minuty);
struct timespec ms_na_timespec(long long ms);

#endif
