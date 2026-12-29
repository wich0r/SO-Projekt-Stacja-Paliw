/* wspolne.c - drobne funkcje używane przez kilka programów. */
#include "wspolne.h"

#include <stdlib.h>
#include <string.h>

const char *const NAZWA_PALIWA[P_LICZBA] = {
    "E5", "E10", "B7", "B10", "LPG", "CNG", "H2", "EV", "BRAK"
};

int paliwo_z_nazwy(const char *nazwa)
{
    if (strcmp(nazwa, "LNG") == 0)               /* w temacie: CNG/LNG */
        return P_CNG;
    for (int i = 0; i < P_LICZBA; i++)
        if (strcmp(nazwa, NAZWA_PALIWA[i]) == 0)
            return i;
    return -1;
}

double losuj(unsigned *ziarno, double a, double b)
{
    return a + (b - a) * (rand_r(ziarno) / (double)RAND_MAX);
}
