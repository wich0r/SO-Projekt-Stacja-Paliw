#!/bin/sh
# uruchom_testy.sh - uruchamia testy z opisu projektu i sprawdza ich logi.
# Użycie: sh testy/uruchom_testy.sh [test...]    np. sh testy/uruchom_testy.sh 1 5a
#
# Każdy test działa w osobnym katalogu wyniki/testX (klucze IPC zależą od
# katalogu), dlatego testy mogą działać jednocześnie.

cd "$(dirname "$0")/.." || exit 1
KATALOG=$(pwd)
TESTY=${*:-1 2a 2b 3 4 5a 5b}
JA=$(id -un)

struktury() { ipcs -m -s -q | grep -c " $JA "; }
procesy()   { ps -u "$JA" -o stat=,comm= | grep -cE 'kierownik|kasjer|kierowca'; }

ipc_przed=$(struktury)
procesy_przed=$(procesy)

for t in $TESTY; do
    [ -f "testy/test$t.txt" ] || { echo "Nie ma testu $t"; exit 2; }
    mkdir -p "wyniki/test$t"
    (
        cd "wyniki/test$t" || exit 1
        od=$(date +%s)
        "$KATALOG/bin/kierownik" -q -f "$KATALOG/testy/test$t.txt" < /dev/null > ekran.txt 2>&1
        echo "$? $(($(date +%s) - od))" > kod.txt
    ) &
done
wait

niezaliczone=0
for t in $TESTY; do
    read -r kod czas < "wyniki/test$t/kod.txt"
    if raport=$(awk -v test="$t" -f testy/sprawdz.awk "wyniki/test$t/stacja.log") \
       && [ "$kod" -eq 0 ]; then
        echo "Test $t: ZALICZONY ($czas s)"
    else
        echo "Test $t: NIEZALICZONY (kod $kod, $czas s), log: wyniki/test$t/stacja.log"
        niezaliczone=$((niezaliczone + 1))
    fi
    [ -n "$raport" ] && echo "$raport"
done

if [ "$(struktury)" -gt "$ipc_przed" ] || [ "$(procesy)" -gt "$procesy_przed" ]; then
    echo "Pozostaly struktury IPC lub procesy (sprawdz ipcs i ps)."
    niezaliczone=$((niezaliczone + 1))
else
    echo "Brak pozostalych procesow i struktur IPC."
fi
exit "$((niezaliczone > 0))"
