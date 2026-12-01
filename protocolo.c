#include <string.h>
#include "protocolo.h"

/*
 * Paridade vertical de 32 bits: divide a mensagem em palavras de 4 bytes e
 * faz o xor de todas (o ultimo pedaco e completado com zero). Como e paridade
 * par, o xor de todas as palavras junto com a paridade tem que dar zero.
 */
uint32_t paridade_vertical(const uint8_t *buf, int n)
{
    uint8_t p[4] = {0, 0, 0, 0};
    int i;

    for (i = 0; i < n; i++)
        p[i % 4] ^= buf[i];

    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int dados_com_pad(int tam)
{
    return tam < MIN_DADOS ? MIN_DADOS : tam;
}

int monta_quadro(const quadro_t *q, uint8_t *buf)
{
    int n_dados = dados_com_pad(q->tam);
    int fim = POS_DADOS + n_dados;
    uint32_t par;

    memcpy(buf + POS_DESTINO, q->destino, TAM_MAC);
    memcpy(buf + POS_ORIGEM, q->origem, TAM_MAC);
    buf[POS_TAMANHO] = (q->tam >> 8) & 0xff;
    buf[POS_TAMANHO + 1] = q->tam & 0xff;
    buf[POS_SEQTIPO] = ((q->seq & 0x0f) << 4) | (q->tipo & 0x0f);

    memset(buf + POS_DADOS, 0, n_dados);
    if (q->tam > 0)
        memcpy(buf + POS_DADOS, q->dados, q->tam);

    par = paridade_vertical(buf, fim);
    buf[fim]     = (par >> 24) & 0xff;
    buf[fim + 1] = (par >> 16) & 0xff;
    buf[fim + 2] = (par >> 8) & 0xff;
    buf[fim + 3] = par & 0xff;

    return fim + TAM_PARIDADE;
}

int desmonta_quadro(const uint8_t *buf, int n, quadro_t *q)
{
    int tam, fim;
    uint32_t par, recebida;

    if (n < TAM_CABECALHO + MIN_DADOS + TAM_PARIDADE)
        return -1;

    tam = (buf[POS_TAMANHO] << 8) | buf[POS_TAMANHO + 1];
    if (tam > MAX_DADOS)   /* aqui cai todo o trafego normal (ipv4, ipv6, arp...) */
        return -1;

    fim = POS_DADOS + dados_com_pad(tam);
    if (n < fim + TAM_PARIDADE)
        return -1;

    par = paridade_vertical(buf, fim);
    recebida = ((uint32_t)buf[fim] << 24) | ((uint32_t)buf[fim + 1] << 16) |
               ((uint32_t)buf[fim + 2] << 8) | (uint32_t)buf[fim + 3];

    memcpy(q->destino, buf + POS_DESTINO, TAM_MAC);
    memcpy(q->origem, buf + POS_ORIGEM, TAM_MAC);
    q->tam = tam;
    q->seq = buf[POS_SEQTIPO] >> 4;
    q->tipo = buf[POS_SEQTIPO] & 0x0f;
    memcpy(q->dados, buf + POS_DADOS, tam);

    if (par != recebida)
        return -2;

    return 0;
}

const char *nome_tipo(int tipo)
{
    switch (tipo) {
    case T_ACK:       return "ACK";
    case T_NACK:      return "NACK";
    case T_ERRO:      return "ERRO";
    case T_CD:        return "CD";
    case T_LS:        return "LS";
    case T_GET:       return "GET";
    case T_PUT:       return "PUT";
    case T_OK:        return "OK";
    case T_FIM:       return "FIM";
    case T_DADOS:     return "DADOS";
    case T_DESCRITOR: return "DESCRITOR";
    case T_MOSTRA:    return "MOSTRA";
    }
    return "?";
}

const char *msg_erro(int cod)
{
    switch (cod) {
    case E_INEXISTENTE: return "arquivo ou diretorio nao existe";
    case E_PERMISSAO:   return "sem permissao de acesso";
    case E_ESPACO:      return "espaco insuficiente";
    case E_NAO_DIR:     return "nao e um diretorio";
    case E_NAO_ARQ:     return "nao e um arquivo regular";
    }
    return "erro desconhecido";
}
