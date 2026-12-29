# sprawdz.awk - sprawdza log jednego testu.
# Użycie: awk -v test=1 -f sprawdz.awk stacja.log     Kod wyjścia 0 = zaliczony.
#
# Pola wiersza: $1 czas, $2 PID, $3 rola, dalej [numer] zdarzenie klucz=wartość...

function blad(tekst) { print "    BLAD (wiersz " NR "): " tekst; bledy++ }
function rowne(co, jest, ma) {
    if (jest + 0 != ma + 0) { print "    BLAD: " co ": jest " jest + 0 ", powinno byc " ma; bledy++ }
}
function minuta(t,  a) { gsub(/[\[\]]/, "", t); split(t, a, ":"); return a[1] * 60 + a[2] + a[3] / 60 }

{
    split("", w)
    for (i = 4; i <= NF; i++)
        if ((p = index($i, "=")) > 0) {
            v = substr($i, p + 1)
            if (v ~ /^[0-9]+$/) v += 0          # liczby porownuj jak liczby
            w[substr($i, 1, p - 1)] = v
        }
    kto = $3 == "KIEROWNIK" ? 0 : $4
    z = $3 == "KIEROWNIK" ? $4 : $5
    st = w["stanowisko"]
    t = minuta($1)
    if (NR == 1) start = t
    t -= start
    ile[z]++
}

# ---- zasady wspólne dla wszystkich testów ----

z == "PRZYJAZD"  { paliwo[kto] = w["paliwo"] }
z == "WYBOR_KOLEJKI" {
    n = split(w["kolejki"], q, ","); min = 9999; moja = -1
    for (i = 1; i <= n; i++) {
        split(q[i], x, ":")
        if (x[2] + 0 < min) min = x[2] + 0
        if (x[1] == st) moja = x[2] + 0
        if (x[1] == 3 && zamkniete3) blad("zamkniete stanowisko 3 wsrod dostepnych")
    }
    if (moja != min) blad("kierowca " kto " nie wybral najkrotszej kolejki")
    if (zamkniete3 && st == 3) blad("wybrano zamkniete stanowisko 3")
    if (!(kto in wybor)) wybor[kto] = st
    wyborow[kto]++
}
z == "TANKOWANIE_START" {
    if (st in tankuje) blad("stanowisko " st " jest zajete przez " tankuje[st])
    if (dluzny[st]) blad("stanowisko " st " nie zostalo zwolnione przez kase")
    if (w["paliwo"] == "LPG" && st != 7) blad("LPG poza stanowiskiem 7")
    if (st == 8 && !w["ciezarowy"]) blad("pojazd osobowy na stanowisku 8")
    if ((w["paliwo"] == "EV") != (st > 8)) blad("zle stanowisko dla paliwa")
    if (zamkniete3 && st == 3) blad("tankowanie na zamknietym stanowisku 3")
    tankuje[st] = kto; dluzny[st] = 1; od[kto] = t; tankowan[kto]++
    naraz = 0; for (i in tankuje) if (i + 0 <= 8) naraz++
    if (naraz > maks) maks = naraz
    if (naraz > 8) blad("tankuje wiecej niz 8 pojazdow")
}
z == "TANKOWANIE_KONIEC" {
    if (tankuje[st] != kto) blad("koniec tankowania bez poczatku")
    delete tankuje[st]; trwalo[kto] = t - od[kto]
}
z == "ZAPLATA" { zaplacil[w["pojazd"]]++; if (st > 0) oplacone[st] = 1 }
z == "ZWOLNIENIE" {
    if (!oplacone[st]) blad("zwolnienie stanowiska " st " bez zaplaty")
    oplacone[st] = 0; dluzny[st] = 0
}
z == "PARKING_PRZYDZIAL" {
    if (w["zajete"] > 10) blad("na parkingu wiecej niz 10 pojazdow")
    przydzial[++przydzialow] = w["po_tankowaniu"]
}
z == "ODJAZD" { wynik[w["wynik"]]++; koniec[kto]++ }
z == "KASA_ZAMKNIETA" {
    if (w["K"] >= 5 * (w["N"] - 1)) blad("kasa zamknieta mimo K/(N-1) >= 5")
    if (w["kasa"] == 1) blad("zamknieto kase bistro")
}
z == "KASA_OTWARTA"   { kasy = kasy " +" w["kasa"] "@" w["K"] }
z == "KASA_ZAMKNIETA" { kasy = kasy " -N" w["N"] "@" w["K"] }
z == "STANOWISKO_ZAMKNIETE" && st == 3 {
    if (w["juz_zamkniete"]) powtorzony++
    else { zamkniete3 = 1; przekierowano = w["przekierowano"] }
}
z == "STANOWISKO_OTWARTE" && st == 3 { zamkniete3 = 0 }
z == "PODSUMOWANIE" { podsumowanie = 1 }

END {
    if (!podsumowanie) blad("symulacja nie doszla do podsumowania")
    for (k in paliwo) if (koniec[k] != 1) blad("kierowca " k " nie zakonczyl wizyty")
    for (k in zaplacil) if (zaplacil[k] != 1) blad("kierowca " k " zaplacil wiecej niz raz")
    rowne("awarie", wynik["awaria"], 0)

    if (test == "1") {
        rowne("obsluzeni", wynik["obsluzony"], 90)
        rowne("odprawieni (CNG, H2)", wynik["brak_zgodnego_stanowiska"], 10)
        print "    najwiecej tankujacych naraz: " maks
    }
    if (test == "2a" || test == "2b") {
        rowne("obsluzeni", wynik["obsluzony"], 17)
        ma = test == "2a" ? " +1@0 +2@6 +3@12 -N3@9 -N2@4" : " +1@0 +2@0 +3@11 -N3@9"
        if (kasy != ma) blad("zmiany kas:" kasy ", powinno byc:" ma)
        print "    zmiany kas (+kasa@K, -N@K):" kasy
    }
    if (test == "3") {
        rowne("obsluzeni", wynik["obsluzony"], 20)
        rowne("miejsca parkingowe", przydzialow, 19)
        for (i = 1; i <= 19; i++)
            if (przydzial[i] != (i >= 11 && i <= 15)) blad("zla kolejnosc na parkingu, miejsce " i)
    }
    if (test == "4") {
        rowne("obsluzeni", wynik["obsluzony"], 21)
        rowne("przekierowani", przekierowano, 1)
        rowne("powtorzony sygnal 1", powtorzony, 1)
        for (k in trwalo) {
            if (trwalo[k] < 9.9) blad("kierowca " k " tankowal za krotko")
            if (tankowan[k] != 1) blad("kierowca " k " tankowal wiecej niz raz")
            if (wyborow[k] == 2) zmienili++
        }
        rowne("zmiany kolejki", zmienili, 1)
        na3 = 0; for (k in wybor) if (k > 14 && wybor[k] == 3) na3++
        if (na3 < 1) blad("po otwarciu nikt nie wybral stanowiska 3")
    }
    if (test == "5a") {
        rowne("obsluzeni", wynik["obsluzony"], 12)
        rowne("bez obslugi", wynik["stacja_zamknieta_bez_obslugi"], 9)
        rowne("nie wjechali", wynik["nie_wjechal_stacja_zamknieta"], 10)
        rowne("zaplaty", ile["ZAPLATA"], 12)
    }
    if (test == "5b") {
        rowne("ewakuowani", wynik["ewakuacja"], 21)
        rowne("zaplaty", ile["ZAPLATA"], 0)
        rowne("przyjazdy", ile["PRZYJAZD"], 21)
        rowne("przerwane kasy", ile["KASA_PRZERWANA"], 3)
        rowne("wymuszona ewakuacja", ile["EWAKUACJA_WYMUSZONA"], 0)
    }
    exit bledy > 0
}
