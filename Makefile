CC      = gcc
CFLAGS  = -Wall -Wextra -O2
OBJS    = protocolo.o conexao.o util.o
GRR     = GRRxxxxxxxx_GRRyyyyyyyy

all: cliente servidor

cliente: cliente.o $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

servidor: servidor.o $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c $<

cliente.o: cliente.c conexao.h protocolo.h util.h
servidor.o: servidor.c conexao.h protocolo.h util.h
conexao.o: conexao.c conexao.h protocolo.h
protocolo.o: protocolo.c protocolo.h
util.o: util.c util.h conexao.h protocolo.h

clean:
	rm -f *.o

purge: clean
	rm -f cliente servidor

# make entrega GRR=GRR20201234_GRR20205678
entrega: all
	mkdir -p $(GRR)
	cp *.c *.h Makefile cliente servidor $(GRR)/
	tar czf $(GRR).tgz $(GRR)
	rm -rf $(GRR)

.PHONY: all clean purge entrega
