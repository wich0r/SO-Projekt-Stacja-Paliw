/* czas.c - zegar symulacji. */
#include "czas.h"
#include "blad.h"

#include <stdio.h>

long long czas_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) == -1)
        blad_krytyczny("clock_gettime");
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

double czas_minuta(const Stacja *s)
{
    return (double)(czas_ms() - s->start_ms) / s->skala_ms;
}

int czas_minuta_doby(const Stacja *s)
{
    return (s->start_min + (int)czas_minuta(s)) % (24 * 60);
}

/* Format "GG:MM:SS", a od drugiej doby "+D GG:MM:SS" bez zmiany kolumn. */
void czas_tekst(const Stacja *s, char *bufor, size_t rozmiar)
{
    long sek = (long)((s->start_min + czas_minuta(s)) * 60.0);
    long doba = sek / 86400;
    sek %= 86400;
    if (doba > 0)
        snprintf(bufor, rozmiar, "+%ld/%02ld:%02ld:%02ld",
                 doba, sek / 3600, sek / 60 % 60, sek % 60);
    else
        snprintf(bufor, rozmiar, "%02ld:%02ld:%02ld",
                 sek / 3600, sek / 60 % 60, sek % 60);
}

long long minuty_na_ms(const Stacja *s, double minuty)
{
    return (long long)(minuty * s->skala_ms + 0.5);
}

struct timespec ms_na_timespec(long long ms)
{
    struct timespec t;
    if (ms < 0)
        ms = 0;
    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    return t;
}
