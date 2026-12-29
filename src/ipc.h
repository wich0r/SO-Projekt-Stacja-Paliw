/*
 * ipc.h - struktury IPC Systemu V: pamięć dzielona, semafory, kolejki
 * komunikatów. Funkcje obsługują EINTR i błędy, więc reszta programu
 * nie sprawdza errno.
 */
#ifndef IPC_H
#define IPC_H

#include "wspolne.h"

/* Typy komunikatów w kolejce kasy. Kasjer odbiera msgrcv() z typem ujemnym,
 * czyli zawsze najpierw komunikat o najniższym typie. Dzięki temu VIP
 * omija kolejkę, a zwykli klienci zachowują porządek FIFO. */
#define KOM_POZAR   1L
#define KOM_VIP     2L
#define KOM_KLIENT  3L
#define KOM_KONIEC  4L

typedef struct {
    long typ;
    int  kierowca;                /* indeks w tablicy kierowców                */
    int  nr;                      /* numer pojazdu                             */
    int  stanowisko;              /* za które płaci; 0 = tylko zakupy          */
} KomunikatKasy;

typedef struct {
    long typ;                     /* numer sygnału kierownika 1-4              */
    int  stanowisko;              /* dla sygnałów 1 i 2                        */
} Rozkaz;

/* Tworzy struktury (kierownik). Pozostałości po zabitej symulacji usuwa. */
Stacja *ipc_utworz(int limit);
/* Dołącza do istniejących struktur (pozostałe programy). */
Stacja *ipc_dolacz(void);
/* Usuwa wszystkie struktury (kierownik). Bezpieczne przy powtórzeniu. */
void ipc_usun(void);

/* Wzajemne wykluczanie w dostępie do pamięci dzielonej. */
void blokuj(void);
void odblokuj(void);

/* Prywatny semafor kierowcy: tu śpi, czekając na swoją kolej. */
void semafor_zeruj(int kierowca);
void semafor_czekaj(int kierowca);
void semafor_podnies(int kierowca);

void kasa_wyslij(int kasa, const KomunikatKasy *k);
void kasa_odbierz(int kasa, KomunikatKasy *k);

void rozkaz_wyslij(const Rozkaz *r);
int  rozkaz_odbierz(Rozkaz *r);   /* nie czeka; 0 = brak rozkazów */

#endif
