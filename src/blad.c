/* blad.c - zgłaszanie i obsługa błędów oraz walidacja liczb. */
#include "blad.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static FunkcjaSprzatajaca sprzatanie = NULL;

void blad_ustaw_sprzatanie(FunkcjaSprzatajaca f)
{
    sprzatanie = f;
}

/* Sprząta najwyżej raz: błąd w trakcie sprzątania nie może go zapętlić. */
static void zakoncz(int kod)
{
    FunkcjaSprzatajaca f = sprzatanie;
    sprzatanie = NULL;
    if (f != NULL)
        f();
    exit(kod);
}

void blad_krytyczny(const char *gdzie)
{
    perror(gdzie);
    zakoncz(EXIT_FAILURE);
}

void blad_ostrzezenie(const char *gdzie)
{
    int zachowane = errno;
    perror(gdzie);
    errno = zachowane;
}

void blad_danych(const char *format, ...)
{
    va_list arg;
    fprintf(stderr, "Niepoprawne dane: ");
    va_start(arg, format);
    vfprintf(stderr, format, arg);
    va_end(arg);
    fprintf(stderr, "\n");
    zakoncz(2);
}

long wczytaj_liczbe(const char *tekst, const char *nazwa, long min, long max)
{
    char *koniec;
    errno = 0;
    long w = strtol(tekst, &koniec, 10);
    if (errno != 0 || koniec == tekst || *koniec != '\0')
        blad_danych("%s: \"%s\" nie jest liczba calkowita", nazwa, tekst);
    if (w < min || w > max)
        blad_danych("%s: %ld poza zakresem %ld-%ld", nazwa, w, min, max);
    return w;
}

double wczytaj_ulamek(const char *tekst, const char *nazwa, double min, double max)
{
    char *koniec;
    errno = 0;
    double w = strtod(tekst, &koniec);
    if (errno != 0 || koniec == tekst || *koniec != '\0')
        blad_danych("%s: \"%s\" nie jest liczba", nazwa, tekst);
    if (!(w >= min && w <= max))                 /* odrzuca też NaN */
        blad_danych("%s: %g poza zakresem %g-%g", nazwa, w, min, max);
    return w;
}
