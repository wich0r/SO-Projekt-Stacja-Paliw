/* blad.h - zgłaszanie i obsługa błędów. */
#ifndef BLAD_H
#define BLAD_H

typedef void (*FunkcjaSprzatajaca)(void);

/* Rejestruje funkcję wywoływaną przed zakończeniem programu z powodu błędu. */
void blad_ustaw_sprzatanie(FunkcjaSprzatajaca f);

/* Błąd funkcji systemowej, po którym nie można kontynuować:
 * perror(), sprzątanie i exit(EXIT_FAILURE). */
void blad_krytyczny(const char *gdzie);

/* Błąd funkcji systemowej, po którym program działa dalej. */
void blad_ostrzezenie(const char *gdzie);

/* Niepoprawne dane od użytkownika: komunikat, sprzątanie i exit(2). */
void blad_danych(const char *format, ...);

/* Zamienia tekst na liczbę całkowitą z przedziału [min, max].
 * Niepoprawna wartość kończy program komunikatem z nazwą parametru. */
long wczytaj_liczbe(const char *tekst, const char *nazwa, long min, long max);

/* To samo dla liczby rzeczywistej. */
double wczytaj_ulamek(const char *tekst, const char *nazwa, double min, double max);

#endif
