#ifndef CONEXAO_H
#define CONEXAO_H

#include "protocolo.h"

#define TIMEOUT_MS      500
#define MAX_TENTATIVAS  10

/* Uma retransmissao sempre chega antes de TIMEOUT_MS * (MAX_TENTATIVAS + 1),
 * que e quando o outro lado desiste. Se ficamos mais tempo que isso sem
 * ouvir nada, a proxima mensagem com certeza e nova, entao esquecemos a
 * ultima sequencia recebida (evita confundir o primeiro comando de um
 * cliente reaberto com uma repeticao do anterior). */
#define ESQUECE_MS      (TIMEOUT_MS * (MAX_TENTATIVAS + 2))

typedef struct {
    int sock;
    int ifindex;
    uint8_t mac_local[TAM_MAC];
    uint8_t mac_remoto[TAM_MAC];
    int conhece_remoto;

    uint8_t seq_envio;         /* sequencia da proxima mensagem que eu mandar */
    int ult_seq_recebida;      /* -1 enquanto nao recebeu nada */
    int ult_tipo_recebido;
    long ult_quadro_ms;        /* quando chegou o ultimo quadro do outro lado */
    long ult_envio_ms;         /* quando mandamos alguma coisa pela ultima vez */

    uint8_t ult_enviado[MAX_QUADRO];   /* guardado pra retransmitir */
    int tam_ult_enviado;

    quadro_t pendente;         /* mensagem nova que chegou fora de hora */
    int tem_pendente;

    int verbose;
} conexao_t;

/* abre o raw socket na interface. mac_remoto pode ser NULL (usa broadcast
 * ate descobrir o endereco do outro lado) */
int abre_conexao(conexao_t *c, const char *interface, const char *mac_remoto);
void fecha_conexao(conexao_t *c);

/* manda uma mensagem nova (com sequencia nova) */
int envia(conexao_t *c, int tipo, const void *dados, int tam);

/*
 * espera a proxima mensagem nova do outro lado.
 * Se der timeout retransmite a ultima mensagem enviada, ate MAX_TENTATIVAS.
 * Com ocioso != 0 espera para sempre sem retransmitir (servidor parado
 * esperando comando).
 * Retorna 0 quando chega algo, -1 se o outro lado nao respondeu.
 */
int recebe(conexao_t *c, quadro_t *q, int ocioso);

/* joga fora o que estiver parado no buffer do socket */
void limpa_buffer(conexao_t *c);

int str_para_mac(const char *s, uint8_t *mac);
void imprime_mac(const uint8_t *mac, char *saida);

#endif
