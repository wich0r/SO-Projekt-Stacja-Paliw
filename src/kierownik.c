/*
 * kierownik.c - program główny.
 *
 * Kierownik sprawdza parametry, tworzy struktury IPC, uruchamia kasy
 * i kierowców (fork() + exec()), wysyła kasie bistro sygnały 1-4, odbiera
 * zakończone procesy i na końcu usuwa struktury. Nie pośredniczy
 * w obsłudze pojazdów: tym zajmują się kierowcy i kasjerzy.
 *
 * Pętla główna śpi w poll() do najbliższego zdarzenia z planu, polecenia
 * z klawiatury lub łącza FIFO albo sygnału (potok "self-pipe").
 */
#include "blad.h"
#include "czas.h"
#include "dziennik.h"
#include "ipc.h"
#include "kasy.h"
#include "scenariusz.h"
#include "stacja.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

static const char POMOC[] =
"Uzycie: bin/kierownik [opcje]\n"
"  -f PLIK    scenariusz z pliku (np. testy/test1.txt) zamiast losowania\n"
"  -n LICZBA  liczba losowanych pojazdow (1-10000, domyslnie 60)\n"
"  -i MINUTY  sredni odstep miedzy przyjazdami (domyslnie 1.5)\n"
"  -g GG:MM   godzina startu (domyslnie 08:30)\n"
"  -s MS      ile ms trwa minuta symulacji (10-60000, domyslnie 200)\n"
"  -p LICZBA  najwieksza liczba kierowcow jednoczesnie (1-500, domyslnie 150)\n"
"  -r LICZBA  ziarno losowania (domyslnie zalezy od czasu)\n"
"  -l PLIK    plik logu (domyslnie stacja.log)\n"
"  -w         widok stacji na zywo zamiast wypisywania logu\n"
"  -q         nie wypisuj logu na ekran\n"
"  -h         ta pomoc\n"
"Polecenia w trakcie (klawiatura albo: echo \"1 3\" > stacja.fifo):\n"
"  1 NR  zamknij stanowisko      2 NR  otworz stanowisko\n"
"  3     zamknij stacje          4     pozar (takze Ctrl+C)\n";

typedef struct {
    const char *scenariusz, *log;
    int    pojazdow, start_min, skala_ms, limit, widok, cicho;
    double odstep;
    unsigned ziarno;
} Opcje;

/* Wejście tekstowe czytane po kawałku; wiersz może przyjść w częściach. */
typedef struct {
    int  fd;
    int  dl;
    char bufor[128];
} Wejscie;

static Stacja *s;
static Plan    plan;
static char    katalog[512];      /* katalog z programami                      */
static int     potok[2] = { -1, -1 };
static int     fifo_utworzone = 0;
static pid_t   pid_widoku = -1;
static int     zywi_kierowcy = 0;
static int     zywe_kasy = 0;
static int     koniec_pracy = 0;  /* kasy dostały polecenie zakończenia        */
static pid_t   pid_glowny;

/* ---- sygnały odbierane przez kierownika ---- */

/* Procedura obsługi tylko zapisuje bajt do potoku; write() jest w niej
 * dozwolone. Pełny potok nie szkodzi: poll() i tak się obudzi. */
static void obsluga_sygnalu(int sygnal)
{
    int zachowane = errno;
    char c = sygnal == SIGCHLD ? 'd' : 'p';
    if (write(potok[1], &c, 1) == -1) { /* celowo pomijane */ }
    errno = zachowane;
}

static void przygotuj_sygnaly(void)
{
    static const int PRZERWANIA[] = { SIGINT, SIGTERM, SIGHUP };
    struct sigaction sa;

    if (pipe(potok) == -1)
        blad_krytyczny("pipe");
    for (int i = 0; i < 2; i++)
        if (fcntl(potok[i], F_SETFL, O_NONBLOCK) == -1
            || fcntl(potok[i], F_SETFD, FD_CLOEXEC) == -1)
            blad_krytyczny("fcntl (potok)");

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_sygnalu;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGCHLD, &sa, NULL) == -1)
        blad_krytyczny("sigaction");
    for (int i = 0; i < 3; i++)
        if (sigaction(PRZERWANIA[i], &sa, NULL) == -1)
            blad_krytyczny("sigaction");
    sa.sa_handler = SIG_IGN;                     /* zamknięty czytelnik logu */
    if (sigaction(SIGPIPE, &sa, NULL) == -1)
        blad_krytyczny("sigaction");
}

/* ---- tworzenie procesów ---- */

/*
 * fork() + exec(). Przed exec() potomek blokuje sygnały, które obsłuży dopiero
 * po inicjalizacji; bez tego sygnał wysłany za wcześnie zabiłby proces.
 * Zwraca PID albo -1, gdy system odmówił utworzenia procesu.
 */
static pid_t uruchom(const char *program, char *const argv[], const int *blokowane, int ile)
{
    char sciezka[600];
    snprintf(sciezka, sizeof(sciezka), "%s/%s", katalog, program);

    pid_t pid = fork();
    if (pid == -1)
        return -1;
    if (pid == 0) {
        sigset_t z;
        sigemptyset(&z);
        for (int i = 0; i < ile; i++)
            sigaddset(&z, blokowane[i]);
        if (sigprocmask(SIG_BLOCK, &z, NULL) == -1)
            perror("sigprocmask");
        /* Ctrl+C trafia do całej grupy; ewakuację prowadzi kierownik */
        if (signal(SIGINT, SIG_IGN) == SIG_ERR)
            perror("signal");
        execv(sciezka, argv);
        perror(sciezka);
        _exit(127);
    }
    return pid;
}

static void uruchom_kasy(void)
{
    static const int BLOKOWANE[] = { SYG_ZAMKNIJ_STANOWISKO, SYG_OTWORZ_STANOWISKO,
                                     SYG_ZAMKNIJ_STACJE, SYG_POZAR };
    for (int i = 0; i < KASY; i++) {
        char nr[8];
        char *argv[] = { "kasjer", nr, NULL };
        snprintf(nr, sizeof(nr), "%d", i);
        pid_t pid = uruchom("kasjer", argv, BLOKOWANE, 4);
        if (pid == -1)
            blad_krytyczny("fork (kasjer)");
        blokuj();
        s->kasy[i].pid = pid;
        odblokuj();
        zywe_kasy++;
    }
}

/* Zwraca 0, gdy systemowi chwilowo brakuje procesów (spróbujemy później). */
static int uruchom_kierowce(const Pojazd *p)
{
    static const int BLOKOWANE[] = { SYG_POZAR };
    char a[7][32];
    char *argv[] = { "kierowca", a[0], a[1], a[2], a[3], a[4], a[5], a[6], NULL };
    snprintf(a[0], sizeof(a[0]), "%d", p->nr);
    snprintf(a[1], sizeof(a[1]), "%d", p->paliwo);
    snprintf(a[2], sizeof(a[2]), "%d", p->ciezarowy);
    snprintf(a[3], sizeof(a[3]), "%d", p->vip);
    snprintf(a[4], sizeof(a[4]), "%d", p->odjezdza);
    snprintf(a[5], sizeof(a[5]), "%.4f", p->tankowanie);
    snprintf(a[6], sizeof(a[6]), "%.4f", p->zakupy);

    if (uruchom("kierowca", argv, BLOKOWANE, 1) == -1) {
        if (errno != EAGAIN || zywi_kierowcy == 0)
            blad_krytyczny("fork (kierowca)");
        blad_ostrzezenie("fork (kierowca), ponowie po odjezdzie innego");
        return 0;
    }
    zywi_kierowcy++;
    return 1;
}

/* ---- sygnały do kasy ---- */

static void wyslij_sygnal(int numer, int stanowisko)
{
    static const int SYGNAL[] = { 0, SYG_ZAMKNIJ_STANOWISKO, SYG_OTWORZ_STANOWISKO,
                                  SYG_ZAMKNIJ_STACJE, SYG_POZAR };
    Rozkaz r;
    r.typ = numer;
    r.stanowisko = stanowisko;
    if (numer <= 2)
        dziennik("SYGNAL", "numer=%d stanowisko=%d", numer, stanowisko);
    else
        dziennik("SYGNAL", "numer=%d", numer);
    rozkaz_wyslij(&r);                           /* najpierw treść, potem sygnał */
    if (kill(s->kasy[KASA_BISTRO].pid, SYGNAL[numer]) == -1) {
        blad_ostrzezenie("kill (kasa bistro)");
        if (numer == 4)
            stacja_pozar(s);
    }
}

/* ---- koniec pracy i sprzątanie ---- */

static void odbierz_procesy(void)
{
    int status;
    pid_t pid;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        int zle = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
        if (pid == pid_widoku) {
            pid_widoku = -1;
            continue;
        }
        int kasa = -1;
        for (int i = 0; i < KASY; i++)
            if (s->kasy[i].pid == pid)
                kasa = i;
        if (kasa == -1) {
            zywi_kierowcy--;
            if (zle)
                kierowca_awaria(s, pid);
            continue;
        }
        zywe_kasy--;
        s->kasy[kasa].pid = 0;
        if (!koniec_pracy && !s->pozar) {        /* bez kasy nikt nie zapłaci */
            dziennik("AWARIA_KASY", "kasa=%d ewakuacja", kasa + 1);
            stacja_pozar(s);
        }
    }
    if (pid == -1 && errno != ECHILD)
        blad_krytyczny("waitpid");
}

/* Ostatnia deska ratunku: SIGKILL dla wszystkich pozostałych potomków. */
static void zabij_pozostalych(void)
{
    for (int i = 0; i < KASY; i++)
        if (s->kasy[i].pid > 0 && kill(s->kasy[i].pid, SIGKILL) == -1 && errno != ESRCH)
            blad_ostrzezenie("kill");
    for (int k = 0; k < s->limit; k++)
        if (s->kierowcy[k].pid > 0 && kill(s->kierowcy[k].pid, SIGKILL) == -1
            && errno != ESRCH)
            blad_ostrzezenie("kill");
}

/* Wywoływane na końcu oraz przez blad_krytyczny() i blad_danych(). */
static void sprzatnij(void)
{
    if (getpid() != pid_glowny)
        return;
    if (s != NULL && zywi_kierowcy + zywe_kasy > 0)
        zabij_pozostalych();
    ipc_usun();                                  /* budzi śpiących (EIDRM) */
    while (waitpid(-1, NULL, 0) > 0 || errno == EINTR)
        ;
    if (fifo_utworzone && unlink(PLIK_FIFO) == -1)
        blad_ostrzezenie("unlink (" PLIK_FIFO ")");
    fifo_utworzone = 0;
    dziennik_zamknij();
}

/* ---- polecenia użytkownika ---- */

static void wykonaj_polecenie(const char *wiersz)
{
    int numer, stanowisko = 0, n = 0;
    const char *blad;
    int pol = sscanf(wiersz, "%d %n", &numer, &n);
    if (pol == -1)
        return;                                  /* pusty wiersz */
    if (pol == 1 && wiersz[n] != '\0') {
        int m = 0;
        if (sscanf(wiersz + n, "%d %n", &stanowisko, &m) != 1 || wiersz[n + m] != '\0')
            pol = 0;
    }
    blad = pol == 1 ? sprawdz_sygnal(numer, stanowisko) : "oczekiwano: SYGNAL [STANOWISKO]";
    if (blad != NULL)
        fprintf(stderr, "Niepoprawne polecenie \"%s\": %s\n", wiersz, blad);
    else
        wyslij_sygnal(numer, stanowisko);
}

static void czytaj_polecenia(Wejscie *w)
{
    char dane[64];
    ssize_t ile = read(w->fd, dane, sizeof(dane));
    if (ile == -1 && (errno == EINTR || errno == EAGAIN))
        return;
    if (ile <= 0) {                              /* koniec wejścia (Ctrl+D) */
        if (ile == -1)
            blad_ostrzezenie("read (polecenia)");
        w->fd = -1;
        return;
    }
    for (ssize_t i = 0; i < ile; i++) {
        if (dane[i] == '\n') {
            w->bufor[w->dl] = '\0';
            w->dl = 0;
            wykonaj_polecenie(w->bufor);
        } else if (w->dl < (int)sizeof(w->bufor) - 1) {
            w->bufor[w->dl++] = dane[i];
        }
    }
}

/* Klawiatura tylko na pierwszym planie; w tle read() zatrzymałby proces. */
static int klawiatura(void)
{
    return isatty(STDIN_FILENO) && tcgetpgrp(STDIN_FILENO) == getpgrp()
         ? STDIN_FILENO : -1;
}

static int otworz_fifo(void)
{
    if (unlink(PLIK_FIFO) == -1 && errno != ENOENT)
        blad_krytyczny("unlink (" PLIK_FIFO ")");
    if (mkfifo(PLIK_FIFO, 0600) == -1)
        blad_krytyczny("mkfifo");
    fifo_utworzone = 1;
    /* O_RDWR: łącze ma zawsze piszącego, więc poll() nie zgłasza rozłączenia */
    int fd = open(PLIK_FIFO, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd == -1)
        blad_krytyczny("open (" PLIK_FIFO ")");
    return fd;
}

/* ---- pętla główna ---- */

/* Minuta symulacji, w której wypada najbliższa godzina 9.00 lub 18.00. */
static double nastepna_zmiana(double po)
{
    for (int doba = 0;; doba++) {
        double granice[2] = { doba * 1440.0 + DZIEN_OD - s->start_min,
                              doba * 1440.0 + DZIEN_DO - s->start_min };
        for (int i = 0; i < 2; i++)
            if (granice[i] > po)
                return granice[i];
    }
}

/*
 * Pseudokod:
 *     dopóki są kierowcy na stacji albo mają jeszcze przyjechać
 *         wykonaj zdarzenia z planu, których czas nadszedł
 *         śpij w poll() do następnego zdarzenia / polecenia / sygnału
 *         odbierz zakończone procesy
 */
static void prowadz_symulacje(void)
{
    Wejscie klawisze = { klawiatura(), 0, "" };
    Wejscie fifo = { otworz_fifo(), 0, "" };
    int pojazd = 0, sygnal = 0;
    double zmiana = nastepna_zmiana(0);
    long long koniec_ewakuacji = 0;
    int wstrzymano = 0;                          /* przyjazdy czekają na limit */

    for (;;) {
        double teraz = czas_minuta(s);

        if (s->pozar && koniec_ewakuacji == 0)
            koniec_ewakuacji = czas_ms() + EWAKUACJA_MS;
        if (s->pozar && zywe_kasy + zywi_kierowcy == 0)
            break;
        if (s->pozar && czas_ms() >= koniec_ewakuacji) {
            dziennik("EWAKUACJA_WYMUSZONA", "pozostalo_procesow=%d",
                     zywe_kasy + zywi_kierowcy);
            break;                               /* resztę zakończy sprzatnij() */
        }

        while (!s->pozar && sygnal < plan.sygnalow && plan.sygnaly[sygnal].minuta <= teraz) {
            wyslij_sygnal(plan.sygnaly[sygnal].sygnal, plan.sygnaly[sygnal].stanowisko);
            sygnal++;
        }
        if (!s->pozar && zmiana <= teraz) {
            kasy_zmiana_pory(s);
            zmiana = nastepna_zmiana(zmiana);
        }
        while (!s->pozar && pojazd < plan.pojazdow && plan.pojazdy[pojazd].przyjazd <= teraz) {
            if (zywi_kierowcy >= s->limit) {
                if (!wstrzymano)
                    dziennik("LIMIT_PROCESOW", "kierowcow=%d przyjazdy_wstrzymane=1",
                             zywi_kierowcy);
                wstrzymano = 1;
                break;
            }
            if (!uruchom_kierowce(&plan.pojazdy[pojazd])) {
                wstrzymano = 1;
                break;
            }
            wstrzymano = 0;
            pojazd++;
        }
        if (!s->pozar && zywi_kierowcy == 0 && (pojazd == plan.pojazdow || s->zamykana))
            break;

        /* Ile spać? Po pożarze liczy się tylko koniec ewakuacji. */
        long long czekaj;
        if (s->pozar) {
            czekaj = koniec_ewakuacji - czas_ms();
        } else {
            double cel = zmiana;
            if (sygnal < plan.sygnalow && plan.sygnaly[sygnal].minuta < cel)
                cel = plan.sygnaly[sygnal].minuta;
            if (!wstrzymano && pojazd < plan.pojazdow && plan.pojazdy[pojazd].przyjazd < cel)
                cel = plan.pojazdy[pojazd].przyjazd;
            czekaj = s->start_ms + minuty_na_ms(s, cel) + 1 - czas_ms();
        }
        if (czekaj < 0)
            czekaj = 0;
        if (czekaj > 3600000)
            czekaj = 3600000;

        struct pollfd fd[3] = { { potok[0], POLLIN, 0 },
                                { klawisze.fd, POLLIN, 0 },     /* -1 = pomijany */
                                { fifo.fd, POLLIN, 0 } };
        if (poll(fd, 3, (int)czekaj) == -1) {
            if (errno == EINTR)
                continue;
            blad_krytyczny("poll");
        }
        if (fd[0].revents != 0) {
            char c;
            while (read(potok[0], &c, 1) == 1)
                if (c == 'p' && !s->pozar)
                    wyslij_sygnal(4, 0);
            odbierz_procesy();
            wstrzymano = 0;
        }
        if (fd[1].revents != 0)
            czytaj_polecenia(&klawisze);
        if (fd[2].revents != 0)
            czytaj_polecenia(&fifo);
    }

    dziennik("KONIEC_PRZYJAZDOW", "nie_przyjechalo=%d", plan.pojazdow - pojazd);
    if (fifo.fd != -1 && close(fifo.fd) == -1)
        blad_ostrzezenie("close (" PLIK_FIFO ")");
}

/* Kasy kończą pracę po obsłużeniu tego, co mają w kolejkach. */
static void zakoncz_kasy(void)
{
    koniec_pracy = 1;
    if (s->pozar)
        return;                                  /* już zakończone */
    KomunikatKasy k;
    memset(&k, 0, sizeof(k));
    k.typ = KOM_KONIEC;
    for (int i = 0; i < KASY; i++)
        kasa_wyslij(i, &k);
    while (zywe_kasy > 0) {
        int status;
        pid_t pid = waitpid(-1, &status, 0);
        if (pid == -1) {
            if (errno == EINTR)
                continue;
            blad_krytyczny("waitpid");
        }
        if (pid == pid_widoku) {
            pid_widoku = -1;
            continue;
        }
        for (int i = 0; i < KASY; i++)
            if (s->kasy[i].pid == pid) {
                s->kasy[i].pid = 0;
                zywe_kasy--;
            }
    }
}

static void podsumuj(void)
{
    const int *w = s->statystyka;
    dziennik("PODSUMOWANIE", "obsluzeni=%d brak_stanowiska=%d bez_obslugi=%d "
             "nie_wjechali=%d ewakuowani=%d awarie=%d", w[K_OBSLUZONY], w[K_BRAK_PALIWA],
             w[K_BEZ_OBSLUGI], w[K_NIE_WJECHAL], w[K_EWAKUOWANY], w[K_AWARIA]);
    for (int i = 0; i < KASY; i++)
        dziennik("PODSUMOWANIE_KASY", "kasa=%d klientow=%d", i + 1, s->kasy[i].obsluzeni);
    if (!s->log_ekran)
        printf("Obsluzeni: %d, bez zgodnego stanowiska: %d, bez obslugi: %d, "
               "nie wjechali: %d, ewakuowani: %d, awarie: %d\nLog: %s\n",
               w[K_OBSLUZONY], w[K_BRAK_PALIWA], w[K_BEZ_OBSLUGI], w[K_NIE_WJECHAL],
               w[K_EWAKUOWANY], w[K_AWARIA], s->plik_logu);
}

/* ---- parametry ---- */

static Opcje wczytaj_opcje(int argc, char *argv[])
{
    Opcje o = { NULL, DOM_LOG, DOM_POJAZDY, DOM_START, DOM_SKALA_MS, DOM_LIMIT,
                0, 0, DOM_ODSTEP, (unsigned)time(NULL) };
    int c, losowe = 0;
    while ((c = getopt(argc, argv, "f:n:i:g:s:p:r:l:wqh")) != -1) {
        switch (c) {
        case 'f': o.scenariusz = optarg; break;
        case 'n': o.pojazdow = (int)wczytaj_liczbe(optarg, "-n", 1, MAX_PLAN); losowe = 1; break;
        case 'i': o.odstep = wczytaj_ulamek(optarg, "-i", 0, 1440); losowe = 1; break;
        case 'g': o.start_min = wczytaj_godzine(optarg); losowe = 1; break;
        case 's': o.skala_ms = (int)wczytaj_liczbe(optarg, "-s", 10, 60000); losowe = 1; break;
        case 'p': o.limit = (int)wczytaj_liczbe(optarg, "-p", 1, MAX_POJAZDOW); break;
        case 'r': o.ziarno = (unsigned)wczytaj_liczbe(optarg, "-r", 0, 2147483647L); break;
        case 'l': o.log = optarg; break;
        case 'w': o.widok = 1; break;
        case 'q': o.cicho = 1; break;
        case 'h': fputs(POMOC, stdout); exit(EXIT_SUCCESS);
        default:  fputs(POMOC, stderr); exit(2);
        }
    }
    if (optind != argc)
        blad_danych("nieznany argument \"%s\"", argv[optind]);
    if (o.scenariusz != NULL && losowe)
        blad_danych("opcji -n -i -g -s nie mozna laczyc z -f (wartosci podaje scenariusz)");
    if (strlen(o.log) == 0 || strlen(o.log) >= sizeof(((Stacja *)0)->plik_logu))
        blad_danych("nazwa pliku logu jest pusta albo za dluga");
    return o;
}

/* Limit kierowców musi się zmieścić w limicie procesów użytkownika. */
static void sprawdz_limit_procesow(int limit)
{
    struct rlimit r;
    const rlim_t stale = KASY + 2;               /* kasy, kierownik, widok */
    if (getrlimit(RLIMIT_NPROC, &r) == -1)
        blad_krytyczny("getrlimit");
    if (r.rlim_cur != RLIM_INFINITY && (rlim_t)limit + stale > r.rlim_cur)
        blad_danych("limit %d kierowcow przekracza limit procesow uzytkownika (%lu); "
                    "podaj mniejsze -p", limit, (unsigned long)r.rlim_cur);
}

/* Katalog, z którego uruchomiono kierownika: tam są pozostałe programy. */
static void ustal_katalog(const char *argv0)
{
    const char *ukosnik = strrchr(argv0, '/');
    size_t n = ukosnik ? (size_t)(ukosnik - argv0) : 1;
    if (n >= sizeof(katalog))
        blad_danych("za dluga sciezka programu");
    memcpy(katalog, ukosnik ? argv0 : ".", n);
    katalog[n] = '\0';
}

int main(int argc, char *argv[])
{
    Opcje o = wczytaj_opcje(argc, argv);
    ustal_katalog(argv[0]);
    sprawdz_limit_procesow(o.limit);

    unsigned ziarno = o.ziarno;
    plan.start_min = o.start_min;
    plan.skala_ms = o.skala_ms;
    plan.obsluga_min = 1;
    plan.obsluga_max = 3;
    if (o.scenariusz != NULL)
        scenariusz_wczytaj(&plan, o.scenariusz, &ziarno);
    else
        scenariusz_losuj(&plan, o.pojazdow, o.odstep, &ziarno);

    pid_glowny = getpid();
    blad_ustaw_sprzatanie(sprzatnij);
    przygotuj_sygnaly();
    s = ipc_utworz(o.limit);
    s->kierownik = pid_glowny;
    s->skala_ms = plan.skala_ms;
    s->start_min = plan.start_min;
    s->obsluga_min = plan.obsluga_min;
    s->obsluga_max = plan.obsluga_max;
    s->ziarno = o.ziarno;
    s->log_ekran = !o.cicho && !o.widok;
    strcpy(s->plik_logu, o.log);                 /* długość sprawdzona wyżej */
    s->start_ms = czas_ms();
    stacja_inicjuj(s);
    dziennik_otworz(s, R_KIEROWNIK, 0, 1);
    dziennik("START", "pojazdow=%d skala_ms=%d limit=%d ziarno=%u",
             plan.pojazdow, s->skala_ms, s->limit, o.ziarno);
    kasy_inicjuj(s);

    uruchom_kasy();
    if (o.widok) {
        char *av[] = { "podglad", NULL };
        pid_widoku = uruchom("podglad", av, NULL, 0);
        if (pid_widoku == -1)
            blad_krytyczny("fork (podglad)");
    }
    prowadz_symulacje();
    zakoncz_kasy();
    podsumuj();
    sprzatnij();
    return EXIT_SUCCESS;
}
