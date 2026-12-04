CC     = gcc
CFLAGS = -O2 -Wall -Wextra

SRC  = protocolo.c conexao.c util.c
OBJ  = $(SRC:.c=.o)
DEPS = protocolo.h conexao.h util.h

all: cliente servidor

cliente: cliente.o $(OBJ)
	$(CC) $(CFLAGS) -o $@ cliente.o $(OBJ)

servidor: servidor.o $(OBJ)
	$(CC) $(CFLAGS) -o $@ servidor.o $(OBJ)

%.o: %.c $(DEPS)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f *.o

purge: clean
	rm -f cliente servidor

.PHONY: all clean purge
