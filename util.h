#ifndef UTIL_H
#define UTIL_H

// ============================================================
// Funções Auxiliares Gerais
// Redes de Computadores I
// Trabalho 1 - FTP Simplificado
// ============================================================

// ============================================================
// Declaração de Bibliotecas
// ============================================================
#include <stdint.h>
#include <stddef.h>

#include "conexao.h"

// ============================================================
// Prototipos das funcoes 'util.c'
// ============================================================

// Copia os dados da mensagem pra uma string terminada em '\0'.
void copia_texto(char *dest, const uint8_t *dados, int tam);

// Traduz errno pros codigos de erro do protocolo.
int erro_errno(int e);

// Tamanho do arquivo vai em 8 bytes (long), big endian.
void escreve_tamanho(uint8_t *buf, unsigned long long tam);
unsigned long long le_tamanho(const uint8_t *buf);

// Espaco livre (em bytes) no sistema de arquivos de dir.
unsigned long long espaco_livre(const char *dir);

// Devolve -1 se da pra criar/sobrescrever o arquivo; caso
// contrario, o codigo de erro do protocolo.
int pode_escrever(const char *nome);

// So aceita coisas do tipo "-l -a", nada de caminho nem outro
// comando. Devolve 1 se as opcoes sao validas.
int opcoes_validas(const char *opcoes);

// Roda o ls com as opcoes e devolve a saida (malloc).
// tam recebe o tamanho da saida.
char *executa_ls(const char *opcoes, size_t *tam);

// Roda o ls direto no terminal (lls do cliente).
void ls_local(const char *opcoes);

// Comeca a sequencia de envio num valor aleatorio.
void inicia_sequencia(conexao_t *c);

#endif
