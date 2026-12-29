/*
 * stacja.h - logika placu: dystrybutory, ładowarki, parking i zamykanie.
 *
 * Funkcje z grupy "kierowca" i "kierownictwo" same wchodzą do sekcji
 * krytycznej. Funkcje z dopiskiem _w_sekcji wymagają, żeby wywołujący już
 * w niej był (blokuj()).
 */
#ifndef STACJA_H
#define STACJA_H

#include "wspolne.h"

void stacja_inicjuj(Stacja *s);

/* ---- kierowca ---- */
int   kierowca_zarejestruj(Stacja *s, const Pojazd *p);     /* indeks albo -1 */
void  kierowca_wyrejestruj(Stacja *s, int k, Koniec powod);
Wynik stanowisko_zajmij(Stacja *s, int k);        /* czeka w kolejce          */
Wynik stanowisko_zatankowane(Stacja *s, int k);
Wynik parking_zajmij(Stacja *s, int k);           /* czeka na miejsce         */
Wynik kierowca_zmien_stan(Stacja *s, int k, Stan stan, const char *zdarzenie);

/* Śpi na prywatnym semaforze do nadejścia decyzji albo pożaru. */
Wynik kierowca_czekaj(Stacja *s, int k, Decyzja *d);
void  kierowca_powiadom_w_sekcji(Stacja *s, int k, Decyzja d);

/* ---- kasa ---- */
void stanowisko_zwolnij_w_sekcji(Stacja *s, int nr);

/* ---- kierownictwo (sygnały 1-4 i awarie) ---- */
void stanowisko_zamknij(Stacja *s, int nr);
void stanowisko_otworz(Stacja *s, int nr);
void stacja_zamknij(Stacja *s);
void stacja_pozar(Stacja *s);
/* Sprząta po kierowcy, którego proces zginął; pid nieznany = brak działania. */
void kierowca_awaria(Stacja *s, pid_t pid);

#endif
