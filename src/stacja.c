/*
 * stacja.c - logika placu.
 *
 * Zasada: stan jest w pamięci dzielonej pod jednym semaforem binarnym,
 * a czekanie odbywa się poza sekcją krytyczną, na prywatnym semaforze
 * kierowcy. Kto zwalnia zasób, ten sam wskazuje następcę i go budzi
 * ("przekazanie pałeczki"), więc nie ma procesu zarządzającego kolejkami.
 * Zakleszczenie nie jest możliwe: nikt nie śpi, trzymając semafor główny.
 */
#include "stacja.h"
#include "blad.h"
#include "dziennik.h"
#include "ipc.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* ---- kolejka FIFO w pamięci dzielonej ---- */

static void kolejka_dodaj(Kolejka *q, int k)
{
    q->el[q->dl++] = k;           /* nie przepełni się: limit <= MAX_POJAZDOW */
}

static int kolejka_usun(Kolejka *q, int k)
{
    for (int i = 0; i < q->dl; i++)
        if (q->el[i] == k) {
            q->dl--;
            memmove(&q->el[i], &q->el[i + 1], sizeof(int) * (size_t)(q->dl - i));
            return 1;
        }
    return 0;
}

static int kolejka_pobierz(Kolejka *q)
{
    int k = q->el[0];
    kolejka_usun(q, k);
    return k;
}

/* ---- pomocnicze ---- */

void stacja_inicjuj(Stacja *s)
{
    for (int i = 1; i <= STANOWISKA; i++) {
        s->stanowiska[i].otwarte = 1;
        s->stanowiska[i].zajete = -1;
    }
    for (int i = 0; i < MIEJSCA_PARKINGU; i++)
        s->miejsca[i] = -1;
}

/* Czy na stanowisku nr można obsłużyć pojazd kierowcy k (tabela z tematu). */
static int zgodne(const Kierowca *k, int nr)
{
    int diesel = k->paliwo == P_B7 || k->paliwo == P_B10;
    int benzyna = k->paliwo == P_E5 || k->paliwo == P_E10;

    if (nr > DYSTRYBUTORY)
        return k->paliwo == P_EV;
    if (nr == STANOWISKO_CIEZAR)
        return diesel && k->ciezarowy;
    if (nr == STANOWISKO_LPG && k->paliwo == P_LPG)
        return 1;
    return benzyna || diesel;
}

/* Liczba pojazdów przy stanowisku: oczekujące i stojący przy dystrybutorze. */
static int dlugosc(const Stanowisko *st)
{
    return st->kolejka.dl + (st->zajete != -1);
}

void kierowca_powiadom_w_sekcji(Stacja *s, int k, Decyzja d)
{
    s->kierowcy[k].decyzja = d;
    semafor_podnies(k);
}

/*
 * Pseudokod czekania:
 *     powtarzaj
 *         P(prywatny[k])            -- sen, bez aktywnego czekania
 *         jeżeli pożar: zwróć POZAR
 *         jeżeli jest decyzja: zwróć ją
 * Pętla jest potrzebna, bo semafor mógł zostać podniesiony wcześniej.
 */
Wynik kierowca_czekaj(Stacja *s, int k, Decyzja *d)
{
    for (;;) {
        semafor_czekaj(k);
        blokuj();
        int pozar = s->pozar;
        *d = s->kierowcy[k].decyzja;
        odblokuj();
        if (pozar)
            return W_POZAR;
        if (*d != DEC_CZEKAJ)
            return W_SUKCES;
    }
}

/* ---- stanowiska ---- */

/* Wpuszcza pierwszego z kolejki, jeżeli stanowisko jest otwarte, puste
 * i zwolnione przez kasę (licznik 0.00). */
static void przydziel_stanowisko(Stacja *s, int nr)
{
    Stanowisko *st = &s->stanowiska[nr];
    if (!st->otwarte || st->nieoplacone || st->zajete != -1 || st->kolejka.dl == 0)
        return;
    int k = kolejka_pobierz(&st->kolejka);
    st->zajete = k;
    s->kierowcy[k].stan = ST_PRZYDZIELONY;
    s->kierowcy[k].przy_stanowisku = 1;
    kierowca_powiadom_w_sekcji(s, k, DEC_WJEDZ);
}

/*
 * Ustawia kierowcę w najkrótszej kolejce spośród otwartych i zgodnych
 * stanowisk (przy remisie niższy numer). Zwraca numer albo 0.
 */
static int wybierz_kolejke(Stacja *s, int k)
{
    Kierowca *ja = &s->kierowcy[k];
    char opis[128] = "";
    size_t n = 0;
    int nr = 0;

    for (int i = 1; i <= STANOWISKA; i++) {
        const Stanowisko *st = &s->stanowiska[i];
        if (!st->otwarte || !zgodne(ja, i))
            continue;
        n += (size_t)snprintf(opis + n, sizeof(opis) - n, "%s%d:%d",
                              n ? "," : "", i, dlugosc(st));
        if (nr == 0 || dlugosc(st) < dlugosc(&s->stanowiska[nr]))
            nr = i;
    }
    if (nr == 0)
        return 0;

    ja->stanowisko = nr;
    ja->stan = ST_CZEKA_STANOWISKO;
    ja->decyzja = DEC_CZEKAJ;
    kolejka_dodaj(&s->stanowiska[nr].kolejka, k);
    dziennik("WYBOR_KOLEJKI", "stanowisko=%d kolejki=%s", nr, opis);
    przydziel_stanowisko(s, nr);
    return nr;
}

/*
 * Pseudokod:
 *     powtarzaj
 *         w sekcji: ustaw się w najkrótszej zgodnej kolejce (brak -> odjazd)
 *         czekaj na decyzję
 *         WJEDZ          -> sprawdź, czy stanowisko nadal jest moje; tankuj
 *         ZMIEN_KOLEJKE  -> wybierz ponownie (sygnał 1)
 *         ODJEDZ         -> zamknięto stację (sygnał 3)
 */
Wynik stanowisko_zajmij(Stacja *s, int k)
{
    Kierowca *ja = &s->kierowcy[k];

    for (;;) {
        Decyzja d;
        blokuj();
        if (s->pozar || s->zamykana) {
            Wynik w = s->pozar ? W_POZAR : W_ZAMKNIETE;
            odblokuj();
            return w;
        }
        int nr = wybierz_kolejke(s, k);
        odblokuj();
        if (nr == 0)
            return W_BRAK;

        if (kierowca_czekaj(s, k, &d) == W_POZAR)
            return W_POZAR;

        blokuj();
        /* Między obudzeniem a tym miejscem stanowisko mogło zostać zamknięte,
         * dlatego decyzja jest czytana jeszcze raz. */
        d = ja->decyzja;
        if (d == DEC_WJEDZ && !s->pozar) {
            s->stanowiska[nr].nieoplacone = 1;
            ja->stan = ST_TANKUJE;
            dziennik("TANKOWANIE_START", "stanowisko=%d paliwo=%s ciezarowy=%d",
                     nr, NAZWA_PALIWA[ja->paliwo], ja->ciezarowy);
        }
        odblokuj();
        if (d == DEC_WJEDZ)
            return W_SUKCES;
        if (d == DEC_ODJEDZ)
            return W_ZAMKNIETE;
    }
}

Wynik stanowisko_zatankowane(Stacja *s, int k)
{
    blokuj();
    int pozar = s->pozar;
    if (!pozar)
        dziennik("TANKOWANIE_KONIEC", "stanowisko=%d", s->kierowcy[k].stanowisko);
    odblokuj();
    return pozar ? W_POZAR : W_SUKCES;
}

/* Pojazd odjeżdża od dystrybutora. Następny wjedzie, jeśli kasa już
 * zwolniła stanowisko; jeśli nie, zrobi to stanowisko_zwolnij_w_sekcji(). */
static void opusc_stanowisko(Stacja *s, int k)
{
    Kierowca *ja = &s->kierowcy[k];
    if (!ja->przy_stanowisku)
        return;
    ja->przy_stanowisku = 0;
    s->stanowiska[ja->stanowisko].zajete = -1;
    przydziel_stanowisko(s, ja->stanowisko);
}

void stanowisko_zwolnij_w_sekcji(Stacja *s, int nr)
{
    s->stanowiska[nr].nieoplacone = 0;
    dziennik("ZWOLNIENIE", "stanowisko=%d licznik=0.00", nr);
    przydziel_stanowisko(s, nr);
}

/* ---- parking ---- */

static int zajete_miejsca(const Stacja *s)
{
    int n = 0;
    for (int i = 0; i < MIEJSCA_PARKINGU; i++)
        n += s->miejsca[i] != -1;
    return n;
}

/* Rozdaje wolne miejsca; kierowcy po tankowaniu mają pierwszeństwo. */
static void przydziel_parking(Stacja *s)
{
    for (int i = 0; i < MIEJSCA_PARKINGU; i++) {
        Kolejka *q = s->parking_pierwszenstwo.dl > 0 ? &s->parking_pierwszenstwo
                                                     : &s->parking_zwykla;
        if (q->dl == 0)
            return;
        if (s->miejsca[i] != -1)
            continue;
        int k = kolejka_pobierz(q);
        s->miejsca[i] = k;
        s->kierowcy[k].na_parkingu = 1;
        s->kierowcy[k].stan = ST_PARKUJE;
        dziennik("PARKING_PRZYDZIAL", "pojazd=%d miejsce=%d po_tankowaniu=%d zajete=%d",
                 s->kierowcy[k].nr, i + 1, s->kierowcy[k].stanowisko != 0,
                 zajete_miejsca(s));
        kierowca_powiadom_w_sekcji(s, k, DEC_WJEDZ);
    }
}

static void opusc_parking(Stacja *s, int k)
{
    if (!s->kierowcy[k].na_parkingu)
        return;
    s->kierowcy[k].na_parkingu = 0;
    for (int i = 0; i < MIEJSCA_PARKINGU; i++)
        if (s->miejsca[i] == k)
            s->miejsca[i] = -1;
    przydziel_parking(s);
}

/*
 * Zajmuje miejsce parkingowe. Kierowca po tankowaniu (stanowisko != 0)
 * czeka w kolejce uprzywilejowanej, stojąc przy dystrybutorze, i zwalnia
 * miejsce przy nim dopiero po zaparkowaniu.
 */
Wynik parking_zajmij(Stacja *s, int k)
{
    Kierowca *ja = &s->kierowcy[k];
    Decyzja d;
    int po_tankowaniu = ja->stanowisko != 0;

    blokuj();
    if (s->pozar || s->zamykana) {
        Wynik w = s->pozar ? W_POZAR : W_ZAMKNIETE;
        odblokuj();
        return w;
    }
    ja->stan = ST_CZEKA_PARKING;
    ja->decyzja = DEC_CZEKAJ;
    kolejka_dodaj(po_tankowaniu ? &s->parking_pierwszenstwo : &s->parking_zwykla, k);
    dziennik("PARKING_KOLEJKA", "po_tankowaniu=%d zajete=%d czeka=%d", po_tankowaniu,
             zajete_miejsca(s), s->parking_pierwszenstwo.dl + s->parking_zwykla.dl);
    przydziel_parking(s);
    odblokuj();

    if (kierowca_czekaj(s, k, &d) == W_POZAR)
        return W_POZAR;
    if (d == DEC_ODJEDZ)
        return W_ZAMKNIETE;

    if (po_tankowaniu) {
        blokuj();
        dziennik("ODJAZD_OD_STANOWISKA", "stanowisko=%d przed_zaplata=1", ja->stanowisko);
        opusc_stanowisko(s, k);
        odblokuj();
    }
    return W_SUKCES;
}

/* ---- rejestracja kierowców ---- */

int kierowca_zarejestruj(Stacja *s, const Pojazd *p)
{
    int k = -1;
    blokuj();
    for (int i = 0; i < s->limit && k == -1; i++)
        if (s->kierowcy[i].stan == ST_WOLNY)
            k = i;
    if (k != -1) {
        Kierowca *ja = &s->kierowcy[k];
        memset(ja, 0, sizeof(*ja));
        ja->pid = getpid();
        ja->nr = p->nr;
        ja->paliwo = p->paliwo;
        ja->ciezarowy = p->ciezarowy;
        ja->stan = ST_PRZYJECHAL;
        semafor_zeruj(k);
        dziennik("PRZYJAZD", "paliwo=%s ciezarowy=%d zakupy=%d vip=%d",
                 NAZWA_PALIWA[p->paliwo], p->ciezarowy, p->zakupy > 0, p->vip);
    }
    odblokuj();
    return k;
}

/* Usuwa kierowcę z kolejek, stanowiska i parkingu, po czym zwalnia wpis. */
static void usun_z_terenu(Stacja *s, int k)
{
    Kierowca *ja = &s->kierowcy[k];
    kolejka_usun(&s->parking_pierwszenstwo, k);
    kolejka_usun(&s->parking_zwykla, k);
    for (int i = 1; i <= STANOWISKA; i++)
        kolejka_usun(&s->stanowiska[i].kolejka, k);
    opusc_stanowisko(s, k);
    opusc_parking(s, k);
    ja->stan = ST_WOLNY;
    ja->pid = 0;
}

void kierowca_wyrejestruj(Stacja *s, int k, Koniec powod)
{
    static const char *const OPIS[K_LICZBA] = {
        "obsluzony", "brak_zgodnego_stanowiska", "stacja_zamknieta_bez_obslugi",
        "nie_wjechal_stacja_zamknieta", "ewakuacja", "awaria"
    };
    static const char *const STAN[] = {
        "-", "przyjazd", "kolejka_do_stanowiska", "podjazd", "tankowanie",
        "kolejka_do_parkingu", "parking", "zakupy", "kasa"
    };
    blokuj();
    s->statystyka[powod]++;
    if (powod == K_EWAKUOWANY)
        dziennik("ODJAZD", "wynik=%s przerwano=%s", OPIS[powod],
                 STAN[s->kierowcy[k].stan]);
    else
        dziennik("ODJAZD", "wynik=%s", OPIS[powod]);
    usun_z_terenu(s, k);
    odblokuj();
}

Wynik kierowca_zmien_stan(Stacja *s, int k, Stan stan, const char *zdarzenie)
{
    blokuj();
    int pozar = s->pozar;
    if (!pozar) {
        s->kierowcy[k].stan = stan;
        dziennik(zdarzenie, "%s", "");
    }
    odblokuj();
    return pozar ? W_POZAR : W_SUKCES;
}

/* ---- decyzje kierownictwa ---- */

void stanowisko_zamknij(Stacja *s, int nr)
{
    Stanowisko *st = &s->stanowiska[nr];
    blokuj();
    if (!st->otwarte) {
        dziennik("STANOWISKO_ZAMKNIETE", "stanowisko=%d juz_zamkniete=1", nr);
        odblokuj();
        return;
    }
    st->otwarte = 0;
    /* Kto podjeżdża, ale jeszcze nie tankuje, też jest "oczekujący". */
    int z = st->zajete;
    int podjezdza = z != -1 && s->kierowcy[z].stan == ST_PRZYDZIELONY;
    dziennik("STANOWISKO_ZAMKNIETE", "stanowisko=%d przekierowano=%d",
             nr, st->kolejka.dl + podjezdza);
    if (podjezdza) {
        st->zajete = -1;
        s->kierowcy[z].przy_stanowisku = 0;
        kierowca_powiadom_w_sekcji(s, z, DEC_ZMIEN_KOLEJKE);
    }
    while (st->kolejka.dl > 0)
        kierowca_powiadom_w_sekcji(s, kolejka_pobierz(&st->kolejka), DEC_ZMIEN_KOLEJKE);
    odblokuj();
}

void stanowisko_otworz(Stacja *s, int nr)
{
    Stanowisko *st = &s->stanowiska[nr];
    blokuj();
    if (s->zamykana) {
        dziennik("STANOWISKO_OTWARTE", "stanowisko=%d odmowa=stacja_zamknieta", nr);
    } else if (st->otwarte) {
        dziennik("STANOWISKO_OTWARTE", "stanowisko=%d juz_otwarte=1", nr);
    } else {
        st->otwarte = 1;
        dziennik("STANOWISKO_OTWARTE", "stanowisko=%d", nr);
    }
    odblokuj();
}

static void odpraw_kolejke(Stacja *s, Kolejka *q)
{
    while (q->dl > 0)
        kierowca_powiadom_w_sekcji(s, kolejka_pobierz(q), DEC_ODJEDZ);
}

void stacja_zamknij(Stacja *s)
{
    blokuj();
    if (s->zamykana) {
        dziennik("STACJA_ZAMKNIETA", "juz_zamknieta=1");
        odblokuj();
        return;
    }
    s->zamykana = 1;
    dziennik("STACJA_ZAMKNIETA", "wjazd=zamkniety");
    for (int i = 1; i <= STANOWISKA; i++) {
        Stanowisko *st = &s->stanowiska[i];
        int z = st->zajete;
        st->otwarte = 0;
        if (z != -1 && s->kierowcy[z].stan == ST_PRZYDZIELONY) {
            st->zajete = -1;
            s->kierowcy[z].przy_stanowisku = 0;
            kierowca_powiadom_w_sekcji(s, z, DEC_ODJEDZ);
        }
        odpraw_kolejke(s, &st->kolejka);
    }
    /* Kierowcy po tankowaniu nie zaparkują, więc zapłacą, stojąc
     * przy dystrybutorze; pozostali odjadą. */
    odpraw_kolejke(s, &s->parking_pierwszenstwo);
    odpraw_kolejke(s, &s->parking_zwykla);
    odblokuj();
}

/* Wysyła SYG_POZAR; proces mógł się właśnie zakończyć (ESRCH). */
static void alarmuj(pid_t pid)
{
    if (pid > 0 && pid != getpid() && kill(pid, SYG_POZAR) == -1 && errno != ESRCH)
        blad_ostrzezenie("kill (pozar)");
}

/*
 * Budzi wszystkich bez względu na to, gdzie śpią:
 *   - semafor podnosi czekających w kolejkach,
 *   - sygnał przerywa tankowanie, zakupy i pracę kas.
 */
void stacja_pozar(Stacja *s)
{
    blokuj();
    if (!s->pozar) {
        s->pozar = 1;
        s->zamykana = 1;
        dziennik("POZAR", "ewakuacja calej stacji");
        for (int i = 0; i < KASY; i++)
            alarmuj(s->kasy[i].pid);
        for (int k = 0; k < s->limit; k++)
            if (s->kierowcy[k].stan != ST_WOLNY) {
                alarmuj(s->kierowcy[k].pid);
                semafor_podnies(k);
            }
    }
    odblokuj();
}

void kierowca_awaria(Stacja *s, pid_t pid)
{
    blokuj();
    for (int k = 0; k < s->limit; k++) {
        Kierowca *ja = &s->kierowcy[k];
        if (ja->stan == ST_WOLNY || ja->pid != pid)
            continue;
        int nr = ja->stanowisko;
        int zwolnic = ja->stan >= ST_TANKUJE && nr != 0 && !ja->w_kasie
                      && s->stanowiska[nr].nieoplacone && ja->decyzja != DEC_ZAPLACONO;
        dziennik("AWARIA_KIEROWCY", "pojazd=%d pid=%ld", ja->nr, (long)pid);
        s->statystyka[K_AWARIA]++;
        usun_z_terenu(s, k);
        if (zwolnic)                             /* nikt inny już nie zapłaci */
            stanowisko_zwolnij_w_sekcji(s, nr);
    }
    odblokuj();
}
