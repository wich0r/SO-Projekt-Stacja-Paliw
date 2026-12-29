/*
 * config.h - stałe symulacji i przyjęte interpretacje tematu.
 *
 * Wszystko, co prowadzący może kazać zmienić, jest zebrane w tym pliku
 * (oraz w funkcjach kasy_minimum() i czy_zamknac_kase() w kasy.c).
 */
#ifndef CONFIG_H
#define CONFIG_H

#include <signal.h>

/* --- Budowa stacji ------------------------------------------------------ */
#define DYSTRYBUTORY      8                      /* stanowiska 1-8            */
#define LADOWARKI         2                      /* stanowiska 9-10           */
#define STANOWISKA        (DYSTRYBUTORY + LADOWARKI)
#define STANOWISKO_LPG    7
#define STANOWISKO_CIEZAR 8
#define MIEJSCA_PARKINGU  10
#define KASY              3
#define KASA_BISTRO       0                      /* indeks kasy działającej zawsze */

/* --- Zasady działania kas ------------------------------------------------ */
#define DZIEN_OD          (9 * 60)               /* 9.00, w minutach doby     */
#define DZIEN_DO          (18 * 60)              /* 18.00                     */
#define KASY_MIN_DZIEN    2
#define KASY_MIN_NOC      1
#define PROG_KOLEJKI      5                      /* >5 osób: otwórz kolejną kasę */

/* --- Sygnały kierownika -> kasa bistro ------------------------------------
 * W temacie "sygnał3" oznacza zarówno zamknięcie wjazdu, jak i pożar.
 * Przyjęto, że pożar to osobny sygnał 4.                                     */
#define SYG_ZAMKNIJ_STANOWISKO SIGUSR1           /* sygnał 1 */
#define SYG_OTWORZ_STANOWISKO  SIGUSR2           /* sygnał 2 */
#define SYG_ZAMKNIJ_STACJE     SIGTERM           /* sygnał 3 */
#define SYG_POZAR              SIGQUIT           /* sygnał 4 */

/* --- Prawdopodobieństwa w trybie losowym (w promilach) ------------------- */
#define PROMIL_TYLKO_ZAKUPY 20                   /* ok. 2%                    */
#define PROMIL_ZAKUPY       200                  /* ok. 20%                   */
#define PROMIL_ODJEZDZA     20                   /* ok. 2% odjeżdża przed zapłatą */
#define PROMIL_VIP          2                    /* mniej niż 0,3%            */

/* --- Wartości domyślne i granice parametrów ------------------------------ */
#define MAX_POJAZDOW      500                    /* jednocześnie na terenie   */
#define MAX_PLAN          10000                  /* w całej symulacji         */
#define MAX_SYGNALOW      100
#define DOM_POJAZDY       60
#define DOM_SKALA_MS      200                    /* 1 min symulacji = 200 ms  */
#define DOM_LIMIT         150
#define DOM_START         (8 * 60 + 30)
#define DOM_ODSTEP        1.5                    /* średnio co tyle minut     */
#define DOM_LOG           "stacja.log"
#define PLIK_FIFO         "stacja.fifo"

/* Po pożarze procesy mają tyle czasu rzeczywistego na wyjście,
 * potem kierownik kończy je przez SIGKILL (zabezpieczenie awaryjne). */
#define EWAKUACJA_MS      3000

#endif
