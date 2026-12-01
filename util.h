#ifndef UTIL_H
#define UTIL_H

#include <stdint.h>
#include <stddef.h>
#include "conexao.h"

/* copia os dados da mensagem pra uma string terminada em \0 */
void copia_texto(char *dest, const uint8_t *dados, int tam);

/* traduz errno pros codigos de erro do protocolo */
int erro_errno(int e);

/* tamanho do arquivo vai em 8 bytes (long), big endian */
void escreve_tamanho(uint8_t *buf, unsigned long long tam);
unsigned long long le_tamanho(const uint8_t *buf);

unsigned long long espaco_livre(const char *dir);

/* retorna -1 se da pra criar/sobrescrever o arquivo, senao o codigo de erro */
int pode_escrever(const char *nome);

/* so aceita coisas do tipo "-l -a", nada de caminho nem outro comando */
int opcoes_validas(const char *opcoes);

/* roda o ls com as opcoes e devolve a saida (malloc). tam recebe o tamanho */
char *executa_ls(const char *opcoes, size_t *tam);

/* roda o ls direto no terminal (lls do cliente) */
void ls_local(const char *opcoes);

void inicia_sequencia(conexao_t *c);

#endif
