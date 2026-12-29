/* ipc.c - tworzenie, użycie i usuwanie struktur IPC Systemu V. */
#include "ipc.h"
#include "blad.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>

#define PRAWA     0600            /* tylko właściciel, tylko zapis i odczyt    */
#define GOTOWA    0x57ac1a
#define KOLEJKI   (KASY + 1)      /* po jednej na kasę i jedna na rozkazy      */
#define Q_ROZKAZY KASY

#if defined(__linux__)
union semun { int val; struct semid_ds *buf; unsigned short *array; };
#endif

static int shm_id = -1;
static int mutex_id = -1;         /* zbiór z jednym semaforem binarnym         */
static int prywatne_id = -1;      /* po jednym semaforze na kierowcę           */
static int msg_id[KOLEJKI] = { -1, -1, -1, -1 };

/* Klucz zależy od bieżącego katalogu, więc każdy katalog ma własną stację. */
static key_t klucz(int projekt)
{
    key_t k = ftok(".", projekt);
    if (k == (key_t)-1)
        blad_krytyczny("ftok");
    return k;
}

/* Struktura zniknęła, bo kierownik już nie istnieje: nie ma po co działać. */
static void sprawdz_usuniecie(void)
{
    if (errno == EIDRM || errno == EINVAL)
        _exit(EXIT_FAILURE);
}

/* ---- tworzenie i usuwanie ---- */

static void otworz_pozostale(int limit, int flagi)
{
    mutex_id = semget(klucz('M'), 1, flagi);
    if (mutex_id == -1)
        blad_krytyczny("semget (mutex)");
    prywatne_id = semget(klucz('P'), limit, flagi);
    if (prywatne_id == -1)
        blad_krytyczny("semget (semafory kierowcow)");
    for (int i = 0; i < KOLEJKI; i++) {
        msg_id[i] = msgget(klucz('a' + i), flagi);
        if (msg_id[i] == -1)
            blad_krytyczny("msgget");
    }
}

/*
 * Usuwa struktury po symulacji, której kierownik został zabity (kill -9).
 * Jeżeli tamten kierownik żyje, kończy program z komunikatem.
 */
static void usun_pozostalosci(void)
{
    int id = shmget(klucz('S'), 0, 0);
    if (id != -1) {
        Stacja *s = shmat(id, NULL, SHM_RDONLY);
        if (s == (void *)-1)
            blad_krytyczny("shmat (sprawdzanie poprzedniej symulacji)");
        pid_t pid = s->kierownik;
        int zyje = s->gotowa == GOTOWA && (kill(pid, 0) == 0 || errno == EPERM);
        if (shmdt(s) == -1)
            blad_ostrzezenie("shmdt");
        if (zyje)
            blad_danych("w tym katalogu dziala juz symulacja (kierownik PID %ld)",
                        (long)pid);
        fprintf(stderr, "Usuwam struktury IPC po przerwanej symulacji.\n");
        if (shmctl(id, IPC_RMID, NULL) == -1)
            blad_krytyczny("shmctl (IPC_RMID)");
    }
    int sem[2] = { semget(klucz('M'), 0, 0), semget(klucz('P'), 0, 0) };
    for (int i = 0; i < 2; i++)
        if (sem[i] != -1 && semctl(sem[i], 0, IPC_RMID) == -1)
            blad_krytyczny("semctl (IPC_RMID)");
    for (int i = 0; i < KOLEJKI; i++) {
        int q = msgget(klucz('a' + i), 0);
        if (q != -1 && msgctl(q, IPC_RMID, NULL) == -1)
            blad_krytyczny("msgctl (IPC_RMID)");
    }
}

/*
 * Komunikaty są wysyłane bez czekania (IPC_NOWAIT) w sekcji krytycznej,
 * dlatego kolejka musi pomieścić wszystkich kierowców naraz.
 */
static void sprawdz_pojemnosc(int limit)
{
    struct msqid_ds info;
    if (msgctl(msg_id[0], IPC_STAT, &info) == -1)
        blad_krytyczny("msgctl (IPC_STAT)");
    size_t jeden = sizeof(KomunikatKasy) - sizeof(long);
    long miejsc = (long)(info.msg_qbytes / jeden) - 2;    /* zapas: POZAR, KONIEC */
    if (miejsc < limit)
        blad_danych("limit kierowcow %d jest za duzy dla kolejki komunikatow, "
                    "na tym serwerze najwyzej %ld", limit, miejsc);
}

Stacja *ipc_utworz(int limit)
{
    union semun arg;
    const int flagi = IPC_CREAT | IPC_EXCL | PRAWA;

    usun_pozostalosci();
    shm_id = shmget(klucz('S'), sizeof(Stacja), flagi);
    if (shm_id == -1)
        blad_krytyczny("shmget");
    Stacja *s = shmat(shm_id, NULL, 0);
    if (s == (void *)-1)
        blad_krytyczny("shmat");
    memset(s, 0, sizeof(*s));

    otworz_pozostale(limit, flagi);
    sprawdz_pojemnosc(limit);
    arg.val = 1;
    if (semctl(mutex_id, 0, SETVAL, arg) == -1)
        blad_krytyczny("semctl (SETVAL)");
    s->limit = limit;
    s->gotowa = GOTOWA;
    return s;
}

Stacja *ipc_dolacz(void)
{
    shm_id = shmget(klucz('S'), sizeof(Stacja), 0);
    if (shm_id == -1)
        blad_krytyczny("shmget (czy kierownik dziala w tym katalogu?)");
    Stacja *s = shmat(shm_id, NULL, 0);
    if (s == (void *)-1)
        blad_krytyczny("shmat");
    if (s->gotowa != GOTOWA)
        blad_danych("pamiec dzielona nie jest zainicjowana");
    otworz_pozostale(s->limit, 0);
    return s;
}

void ipc_usun(void)
{
    if (shm_id != -1 && shmctl(shm_id, IPC_RMID, NULL) == -1)
        blad_ostrzezenie("shmctl (IPC_RMID)");
    if (mutex_id != -1 && semctl(mutex_id, 0, IPC_RMID) == -1)
        blad_ostrzezenie("semctl (IPC_RMID)");
    if (prywatne_id != -1 && semctl(prywatne_id, 0, IPC_RMID) == -1)
        blad_ostrzezenie("semctl (IPC_RMID)");
    for (int i = 0; i < KOLEJKI; i++) {
        if (msg_id[i] != -1 && msgctl(msg_id[i], IPC_RMID, NULL) == -1)
            blad_ostrzezenie("msgctl (IPC_RMID)");
        msg_id[i] = -1;
    }
    shm_id = mutex_id = prywatne_id = -1;
}

/* ---- semafory ---- */

static void operacja(int zbior, int numer, int zmiana, int flagi)
{
    struct sembuf op;
    op.sem_num = (unsigned short)numer;
    op.sem_op = (short)zmiana;
    op.sem_flg = (short)flagi;
    while (semop(zbior, &op, 1) == -1) {
        if (errno == EINTR)
            continue;
        sprawdz_usuniecie();
        blad_krytyczny("semop");
    }
}

/* SEM_UNDO: śmierć procesu w sekcji krytycznej nie blokuje pozostałych. */
void blokuj(void)   { operacja(mutex_id, 0, -1, SEM_UNDO); }
void odblokuj(void) { operacja(mutex_id, 0, 1, SEM_UNDO); }

void semafor_zeruj(int kierowca)
{
    union semun arg;
    arg.val = 0;
    if (semctl(prywatne_id, kierowca, SETVAL, arg) == -1)
        blad_krytyczny("semctl (SETVAL)");
}

void semafor_czekaj(int kierowca)  { operacja(prywatne_id, kierowca, -1, 0); }
void semafor_podnies(int kierowca) { operacja(prywatne_id, kierowca, 1, 0); }

/* ---- kolejki komunikatów ---- */

void kasa_wyslij(int kasa, const KomunikatKasy *k)
{
    while (msgsnd(msg_id[kasa], k, sizeof(*k) - sizeof(long), IPC_NOWAIT) == -1) {
        if (errno == EINTR)
            continue;
        sprawdz_usuniecie();
        blad_krytyczny("msgsnd (kasa)");
    }
}

void kasa_odbierz(int kasa, KomunikatKasy *k)
{
    while (msgrcv(msg_id[kasa], k, sizeof(*k) - sizeof(long), -KOM_KONIEC, 0) == -1) {
        if (errno == EINTR)
            continue;
        sprawdz_usuniecie();
        blad_krytyczny("msgrcv (kasa)");
    }
}

void rozkaz_wyslij(const Rozkaz *r)
{
    while (msgsnd(msg_id[Q_ROZKAZY], r, sizeof(*r) - sizeof(long), IPC_NOWAIT) == -1) {
        if (errno == EINTR)
            continue;
        blad_ostrzezenie("msgsnd (rozkaz)");
        return;
    }
}

int rozkaz_odbierz(Rozkaz *r)
{
    while (msgrcv(msg_id[Q_ROZKAZY], r, sizeof(*r) - sizeof(long), 0, IPC_NOWAIT) == -1) {
        if (errno == EINTR)
            continue;
        if (errno == ENOMSG)
            return 0;
        sprawdz_usuniecie();
        blad_krytyczny("msgrcv (rozkaz)");
    }
    return 1;
}
