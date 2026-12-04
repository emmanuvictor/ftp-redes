#include <string.h>

#include "protocolo.h"

// ============================================================
// Função de Paridade Vertical
// ============================================================
// Divide a mensagem em palavras de 4 bytes e faz o xor de todas
// (o ultimo pedaco e completado com zero). Como e paridade par, o
// xor de todas as palavras junto com a paridade tem que dar zero.
uint32_t paridade_vertical(const uint8_t *buf, int n) {
    uint8_t p[4] = {0, 0, 0, 0};

    for (int i = 0; i < n; i++) {
        p[i % 4] ^= buf[i];
    }

    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// ============================================================
// FUNÇÃO AUXILIAR: Tamanho dos Dados com Preenchimento
// ============================================================
// Quadros com menos de MIN_DADOS bytes de dados sao completados
// com zeros
static int dados_com_pad(int tam) {
    return tam < MIN_DADOS ? MIN_DADOS : tam;
}

// ============================================================
// Função de Montagem do Quadro
// ============================================================
int monta_quadro(const quadro_t *q, uint8_t *buf) {
    int n_dados = dados_com_pad(q->tam);
    int fim = POS_DADOS + n_dados;

    // --- 1. Cabecalho ---
    memcpy(buf + POS_DESTINO, q->destino, TAM_MAC);
    memcpy(buf + POS_ORIGEM, q->origem, TAM_MAC);
    buf[POS_TAMANHO] = (q->tam >> 8) & 0xff;
    buf[POS_TAMANHO + 1] = q->tam & 0xff;
    buf[POS_SEQTIPO] = ((q->seq & 0x0f) << 4) | (q->tipo & 0x0f);

    // --- 2. Dados (com preenchimento de zeros) ---
    memset(buf + POS_DADOS, 0, n_dados);
    if (q->tam > 0) {
        memcpy(buf + POS_DADOS, q->dados, q->tam);
    }

    // --- 3. Paridade ---
    uint32_t par = paridade_vertical(buf, fim);
    buf[fim]     = (par >> 24) & 0xff;
    buf[fim + 1] = (par >> 16) & 0xff;
    buf[fim + 2] = (par >> 8) & 0xff;
    buf[fim + 3] = par & 0xff;

    return fim + TAM_PARIDADE;
}

// ============================================================
// Função de Desmontagem do Quadro
// ============================================================
int desmonta_quadro(const uint8_t *buf, int n, quadro_t *q) {
    // --- 1. Validação do Tamanho ---
    if (n < TAM_CABECALHO + MIN_DADOS + TAM_PARIDADE) {
        return -1;
    }

    int tam = (buf[POS_TAMANHO] << 8) | buf[POS_TAMANHO + 1];
    if (tam > MAX_DADOS) {      // aqui cai todo o trafego normal (ipv4, ipv6, arp...)
        return -1;
    }

    int fim = POS_DADOS + dados_com_pad(tam);
    if (n < fim + TAM_PARIDADE) {
        return -1;
    }

    // --- 2. Paridade ---
    uint32_t par = paridade_vertical(buf, fim);
    uint32_t recebida = ((uint32_t)buf[fim] << 24) | ((uint32_t)buf[fim + 1] << 16) |
                        ((uint32_t)buf[fim + 2] << 8) | (uint32_t)buf[fim + 3];

    // --- 3. Campos ---
    memcpy(q->destino, buf + POS_DESTINO, TAM_MAC);
    memcpy(q->origem, buf + POS_ORIGEM, TAM_MAC);
    q->tam = tam;
    q->seq = buf[POS_SEQTIPO] >> 4;
    q->tipo = buf[POS_SEQTIPO] & 0x0f;
    memcpy(q->dados, buf + POS_DADOS, tam);

    if (par != recebida) {
        return -2;
    }
    return 0;
}

// ============================================================
// Função de Nome do Tipo de Mensagem
// ============================================================
const char *nome_tipo(int tipo) {
    switch (tipo) {
        case T_ACK:
            return "ACK";
        case T_NACK:
            return "NACK";
        case T_ERRO:
            return "ERRO";
        case T_CD:
            return "CD";
        case T_LS:
            return "LS";
        case T_GET:
            return "GET";
        case T_PUT:
            return "PUT";
        case T_OK:
            return "OK";
        case T_FIM:
            return "FIM";
        case T_DADOS:
            return "DADOS";
        case T_DESCRITOR:
            return "DESCRITOR";
        case T_MOSTRA:
            return "MOSTRA";
    }
    return "?";
}

// ============================================================
// Função de Mensagem de Erro
// ============================================================
const char *msg_erro(int cod) {
    switch (cod) {
        case E_INEXISTENTE:
            return "arquivo ou diretorio nao existe";
        case E_PERMISSAO:
            return "sem permissao de acesso";
        case E_ESPACO:
            return "espaco insuficiente";
        case E_NAO_DIR:
            return "nao e um diretorio";
        case E_NAO_ARQ:
            return "nao e um arquivo regular";
    }
    return "erro desconhecido";
}
