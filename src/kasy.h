/* kasy.h - kolejki do kas oraz otwieranie i zamykanie kas. */
#ifndef KASY_H
#define KASY_H

#include "ipc.h"
#include "wspolne.h"

/* Otwiera na starcie tyle kas, ile wymaga pora dnia. */
void  kasy_inicjuj(Stacja *s);
/* Kierowca: staje w najkrótszej kolejce i czeka na paragon. */
Wynik kasa_zaplac(Stacja *s, int k, int vip);
/* Kasjer: początek i koniec obsługi klienta. */
void  kasa_obsluga_start(Stacja *s, int kasa, const KomunikatKasy *m);
void  kasa_obsluga_koniec(Stacja *s, int kasa, const KomunikatKasy *m);
/* Wywoływane o 9.00 i 18.00. */
void  kasy_zmiana_pory(Stacja *s);

#endif
