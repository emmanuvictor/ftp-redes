#ifndef PROTOCOLO_H
#define PROTOCOLO_H

// ============================================================
// Formato do Quadro, Montagem/Desmontagem e Paridade
// Redes de Computadores I
// Trabalho 1 - FTP Simplificado
//
// Formato do quadro (definido em sala):
//
// | preambulo | marcador | destino | origem | tamanho | seq | tipo | dados    | paridade |
// |  7 bytes  |  1 byte  | 6 bytes | 6 bytes| 2 bytes |4 bit|4 bit| 45 a 109 | 4 bytes  |
//
// Preambulo e marcador de inicio sao gerados pela propria placa
// de rede, entao o buffer que passa pelo raw socket comeca no
// endereco de destino. O campo de paridade e a paridade vertical
// de 32 bits (par) calculada por nos; ela fica antes do FCS que a
// placa coloca no final.
//
//   Menor mensagem: 6+6+2+1+45+4  = 64 bytes
//   Maior mensagem: 6+6+2+1+109+4 = 128 bytes (limite definido em
//   sala, por isso o maximo de dados e 109 e nao 117)
// ============================================================

// ============================================================
// Declaração de Bibliotecas
// ============================================================
#include <stdint.h>
#include <stddef.h>

// ============================================================
// Constantes do Quadro
// ============================================================

// --- 1. Posicoes dos Campos no Buffer ---
#define TAM_MAC        6
#define POS_DESTINO    0
#define POS_ORIGEM     6
#define POS_TAMANHO    12
#define POS_SEQTIPO    14
#define POS_DADOS      15

// --- 2. Tamanhos ---
#define MIN_DADOS      45
#define MAX_DADOS      109
#define TAM_PARIDADE   4

#define TAM_CABECALHO  POS_DADOS
#define MAX_QUADRO     (TAM_CABECALHO + MAX_DADOS + TAM_PARIDADE)

#define SEQ_MAX        16       // 4 bits

// --- 3. Tipos de Mensagem ---
#define T_ACK          0
#define T_NACK         1
#define T_ERRO         2
#define T_CD           3
#define T_LS           4
#define T_GET          5
#define T_PUT          6
#define T_OK           8
#define T_FIM          9
#define T_DADOS        13
#define T_DESCRITOR    14       // tamanho do arquivo
#define T_MOSTRA       15       // texto pra mostrar na tela (saida do ls)

// --- 4. Codigos de Erro (campo de dados de uma mensagem de erro) ---
#define E_INEXISTENTE  0
#define E_PERMISSAO    1
#define E_ESPACO       2
#define E_NAO_DIR      3
#define E_NAO_ARQ      4
#define E_OUTRO        5

// ============================================================
// Estrutura do Quadro
// ============================================================
typedef struct {
    uint8_t  destino[TAM_MAC];
    uint8_t  origem[TAM_MAC];
    uint8_t  seq;
    uint8_t  tipo;
    uint16_t tam;
    uint8_t  dados[MAX_DADOS];
} quadro_t;

// ============================================================
// Prototipos das funcoes 'protocolo.c'
// ============================================================

// Monta o quadro em buf; devolve quantos bytes tem pra mandar.
int monta_quadro(const quadro_t *q, uint8_t *buf);

// Le o quadro que esta em buf (n bytes recebidos).
// Devolve  0 se ok;
//         -1 se nao e um quadro nosso (tamanho invalido, curto demais...);
//         -2 se a paridade nao bate.
int desmonta_quadro(const uint8_t *buf, int n, quadro_t *q);

// Paridade vertical de 32 bits (par) dos n primeiros bytes de buf.
uint32_t paridade_vertical(const uint8_t *buf, int n);

// Nome do tipo de mensagem (para o modo verbose).
const char *nome_tipo(int tipo);

// Mensagem de texto de um codigo de erro do protocolo.
const char *msg_erro(int cod);

#endif
