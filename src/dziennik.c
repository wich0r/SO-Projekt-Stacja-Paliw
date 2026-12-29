/* dziennik.c - zapis logu funkcjami open()/write()/close(). */
#include "dziennik.h"
#include "blad.h"
#include "czas.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const Stacja *stacja;
static int  plik = -1;
static int  kolory;
static char podpis[32];
static const char *kolor;

void dziennik_otworz(const Stacja *s, Rola rola, int numer, int nowy)
{
    static const char *const KOLORY[] = { "\033[1;33m", "\033[36m", "\033[32m" };

    stacja = s;
    kolor = KOLORY[rola];
    kolory = isatty(STDOUT_FILENO);
    if (rola == R_KIEROWNIK)
        snprintf(podpis, sizeof(podpis), "KIEROWNIK");
    else
        snprintf(podpis, sizeof(podpis), "%s %d",
                 rola == R_KASJER ? "KASJER" : "KIEROWCA", numer);

    /* O_APPEND: jeden write() to jeden cały wiersz, także przy wielu procesach */
    int flagi = O_WRONLY | O_APPEND | O_CLOEXEC | (nowy ? O_CREAT | O_TRUNC : 0);
    plik = open(s->plik_logu, flagi, 0600);
    if (plik == -1)
        blad_krytyczny(s->plik_logu);
}

void dziennik_zamknij(void)
{
    if (plik != -1 && close(plik) == -1)
        blad_ostrzezenie("close (log)");
    plik = -1;
}

static void zapisz(int fd, const char *tekst, size_t ile)
{
    while (ile > 0) {
        ssize_t n = write(fd, tekst, ile);
        if (n == -1) {
            if (errno == EINTR)
                continue;
            if (fd != STDOUT_FILENO)             /* zamknięty terminal nie szkodzi */
                blad_ostrzezenie("write (log)");
            return;
        }
        tekst += n;
        ile -= (size_t)n;
    }
}

void dziennik(const char *zdarzenie, const char *format, ...)
{
    char czas[32], opis[400], wiersz[512], ekran[560];
    va_list arg;

    if (plik == -1)
        return;
    va_start(arg, format);
    vsnprintf(opis, sizeof(opis), format, arg);
    va_end(arg);
    czas_tekst(stacja, czas, sizeof(czas));
    snprintf(wiersz, sizeof(wiersz), "[%s] %-7ld %-13s %-22s %s\n",
             czas, (long)getpid(), podpis, zdarzenie, opis);
    zapisz(plik, wiersz, strlen(wiersz));

    if (stacja->log_ekran) {
        if (kolory)
            snprintf(ekran, sizeof(ekran), "%s%s\033[0m", kolor, wiersz);
        else
            snprintf(ekran, sizeof(ekran), "%s", wiersz);
        zapisz(STDOUT_FILENO, ekran, strlen(ekran));
    }
}
