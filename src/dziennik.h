/* dziennik.h - raport z przebiegu symulacji (plik i kolorowany terminal). */
#ifndef DZIENNIK_H
#define DZIENNIK_H

#include "wspolne.h"

typedef enum { R_KIEROWNIK, R_KASJER, R_KIEROWCA } Rola;

/* Otwiera plik logu. nowy != 0 zaczyna pusty plik (robi to kierownik). */
void dziennik_otworz(const Stacja *s, Rola rola, int numer, int nowy);
void dziennik_zamknij(void);

/*
 * Dopisuje wiersz: [czas] PID rola zdarzenie szczegóły.
 * Zmiany stanu stacji należy zapisywać wewnątrz sekcji krytycznej:
 * wtedy kolejność wierszy odpowiada kolejności zdarzeń.
 */
void dziennik(const char *zdarzenie, const char *format, ...);

#endif
