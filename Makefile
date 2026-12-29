# make         - kompilacja do katalogu bin/
# make test    - pięć testów z opisu projektu
# make clean   - usunięcie plików wynikowych
CC     = gcc
CFLAGS = -std=gnu99 -D_GNU_SOURCE -O2 -g -Wall -Wextra -Wpedantic -Wshadow
LIBS   = -pthread -lrt

WSPOLNE   = obj/wspolne.o obj/blad.o obj/czas.o obj/ipc.o obj/dziennik.o
LOGIKA    = obj/stacja.o obj/kasy.o
NAGLOWKI  = src/config.h src/wspolne.h src/blad.h src/czas.h src/ipc.h \
            src/dziennik.h src/stacja.h src/kasy.h src/scenariusz.h
OBIEKTY   = $(WSPOLNE) $(LOGIKA) obj/scenariusz.o obj/kierownik.o obj/kasjer.o \
            obj/kierowca.o obj/podglad.o
PROGRAMY  = bin/kierownik bin/kasjer bin/kierowca bin/podglad

all: $(PROGRAMY)

bin/kierownik: $(WSPOLNE) $(LOGIKA) obj/scenariusz.o obj/kierownik.o
	@mkdir -p bin
	$(CC) -o $@ $(WSPOLNE) $(LOGIKA) obj/scenariusz.o obj/kierownik.o $(LIBS)

bin/kasjer: $(WSPOLNE) $(LOGIKA) obj/kasjer.o
	@mkdir -p bin
	$(CC) -o $@ $(WSPOLNE) $(LOGIKA) obj/kasjer.o $(LIBS)

bin/kierowca: $(WSPOLNE) $(LOGIKA) obj/kierowca.o
	@mkdir -p bin
	$(CC) -o $@ $(WSPOLNE) $(LOGIKA) obj/kierowca.o $(LIBS)

bin/podglad: $(WSPOLNE) obj/podglad.o
	@mkdir -p bin
	$(CC) -o $@ $(WSPOLNE) obj/podglad.o $(LIBS)

$(OBIEKTY): $(NAGLOWKI)

obj/%.o: src/%.c
	@mkdir -p obj
	$(CC) $(CFLAGS) -pthread -c -o $@ $<

test: all
	sh testy/uruchom_testy.sh

clean:
	rm -rf bin obj wyniki

.PHONY: all test clean
