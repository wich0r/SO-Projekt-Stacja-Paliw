/* kasy.c - zasady działania kas z tematu. */
#include "kasy.h"
#include "czas.h"
#include "dziennik.h"
#include "stacja.h"

#include <stdio.h>

static int kasy_minimum(const Stacja *s)
{
    int m = czas_minuta_doby(s);
    return m >= DZIEN_OD && m < DZIEN_DO ? KASY_MIN_DZIEN : KASY_MIN_NOC;
}

static int liczba_czynnych(const Stacja *s)
{
    int n = 0;
    for (int i = 0; i < KASY; i++)
        n += s->kasy[i].czynna;
    return n;
}

/* K z tematu: klienci we wszystkich kolejkach (także w kasie zamykanej). */
static int liczba_klientow(const Stacja *s)
{
    int n = 0;
    for (int i = 0; i < KASY; i++)
        n += s->kasy[i].dlugosc;
    return n;
}

static const char *opis_kolejek(const Stacja *s, char *b, size_t rozmiar)
{
    size_t n = 0;
    for (int i = 0; i < KASY; i++)
        n += (size_t)snprintf(b + n, rozmiar - n, "%s%d:%d%s", i ? "," : "", i + 1,
                              s->kasy[i].dlugosc, s->kasy[i].czynna ? "" : "x");
    return b;
}

static void otworz_kase(Stacja *s, const char *powod)
{
    char b[64];
    for (int i = 0; i < KASY; i++)
        if (!s->kasy[i].czynna) {
            s->kasy[i].czynna = 1;
            dziennik("KASA_OTWARTA", "kasa=%d powod=%s K=%d N=%d kolejki=%s", i + 1,
                     powod, liczba_klientow(s), liczba_czynnych(s),
                     opis_kolejek(s, b, sizeof(b)));
            return;
        }
}

/*
 * Warunek z tematu: K / (N - 1) < 5, liczony bez dzielenia.
 * Sprawdzany tylko powyżej minimum dla danej pory (dla N = 1 wzór nie ma
 * sensu) i tylko wtedy, gdy żadna kolejka nie przekracza progu otwarcia,
 * żeby kasa nie otwierała się i zamykała na przemian.
 */
static int czy_zamknac_kase(const Stacja *s)
{
    int n = liczba_czynnych(s);
    if (n <= kasy_minimum(s))
        return 0;
    for (int i = 0; i < KASY; i++)
        if (s->kasy[i].czynna && s->kasy[i].dlugosc > PROG_KOLEJKI)
            return 0;
    return liczba_klientow(s) < PROG_KOLEJKI * (n - 1);
}

/* Zamyka czynną kasę o najkrótszej kolejce, nigdy kasę bistro. Klienci,
 * którzy już w niej stoją, zostaną obsłużeni. */
static void zamknij_kase(Stacja *s)
{
    char b[64];
    int n = liczba_czynnych(s), wybrana = -1;
    for (int i = 0; i < KASY; i++)
        if (i != KASA_BISTRO && s->kasy[i].czynna
            && (wybrana == -1 || s->kasy[i].dlugosc < s->kasy[wybrana].dlugosc))
            wybrana = i;
    if (wybrana == -1)
        return;
    opis_kolejek(s, b, sizeof(b));
    s->kasy[wybrana].czynna = 0;
    /* N to liczba czynnych kas w chwili podejmowania decyzji */
    dziennik("KASA_ZAMKNIETA", "kasa=%d K=%d N=%d kolejki=%s", wybrana + 1,
             liczba_klientow(s), n, b);
}

void kasy_inicjuj(Stacja *s)
{
    s->kasy[KASA_BISTRO].czynna = 1;
    dziennik("KASA_OTWARTA", "kasa=%d powod=bistro K=0 N=1", KASA_BISTRO + 1);
    while (liczba_czynnych(s) < kasy_minimum(s))
        otworz_kase(s, "minimum");
}

void kasy_zmiana_pory(Stacja *s)
{
    blokuj();
    if (!s->pozar) {
        while (liczba_czynnych(s) < kasy_minimum(s))
            otworz_kase(s, "minimum");
        while (czy_zamknac_kase(s))
            zamknij_kase(s);
    }
    odblokuj();
}

/*
 * Pseudokod:
 *     w sekcji: wybierz najkrótszą czynną kolejkę, dopisz się,
 *               wyślij komunikat do kasy (VIP ma niższy typ = pierwszeństwo),
 *               jeżeli kolejka > 5 osób: otwórz kolejną kasę
 *     czekaj na prywatnym semaforze na paragon
 */
Wynik kasa_zaplac(Stacja *s, int k, int vip)
{
    Kierowca *ja = &s->kierowcy[k];
    KomunikatKasy m;
    Decyzja d;
    char b[64];
    int wybrana = -1;

    blokuj();
    if (s->pozar) {
        odblokuj();
        return W_POZAR;
    }
    for (int i = 0; i < KASY; i++)
        if (s->kasy[i].czynna
            && (wybrana == -1 || s->kasy[i].dlugosc < s->kasy[wybrana].dlugosc))
            wybrana = i;
    ja->stan = ST_KASA;
    ja->decyzja = DEC_CZEKAJ;
    ja->w_kasie = 1;
    dziennik("KASA_KOLEJKA", "kasa=%d vip=%d kolejki=%s", wybrana + 1, vip,
             opis_kolejek(s, b, sizeof(b)));

    m.typ = vip ? KOM_VIP : KOM_KLIENT;
    m.kierowca = k;
    m.nr = ja->nr;
    m.stanowisko = ja->stanowisko;
    kasa_wyslij(wybrana, &m);
    if (++s->kasy[wybrana].dlugosc > PROG_KOLEJKI)
        otworz_kase(s, "kolejka");
    odblokuj();

    return kierowca_czekaj(s, k, &d);
}

void kasa_obsluga_start(Stacja *s, int kasa, const KomunikatKasy *m)
{
    blokuj();
    s->kasy[kasa].obsluguje = m->nr;
    dziennik("OBSLUGA_START", "pojazd=%d vip=%d", m->nr, m->typ == KOM_VIP);
    odblokuj();
}

void kasa_obsluga_koniec(Stacja *s, int kasa, const KomunikatKasy *m)
{
    blokuj();
    if (s->pozar) {                              /* zapłata już nie dojdzie do skutku */
        odblokuj();
        return;
    }
    s->kasy[kasa].obsluguje = 0;
    s->kasy[kasa].obsluzeni++;
    s->kasy[kasa].dlugosc--;
    dziennik("ZAPLATA", "pojazd=%d stanowisko=%d", m->nr, m->stanowisko);
    if (m->stanowisko != 0)
        stanowisko_zwolnij_w_sekcji(s, m->stanowisko);

    /* Proces kierowcy mógł zginąć, a wpis przejąć kto inny. */
    Kierowca *klient = &s->kierowcy[m->kierowca];
    if (klient->stan == ST_KASA && klient->nr == m->nr) {
        klient->w_kasie = 0;
        kierowca_powiadom_w_sekcji(s, m->kierowca, DEC_ZAPLACONO);
    }
    if (czy_zamknac_kase(s))
        zamknij_kase(s);
    odblokuj();
}
