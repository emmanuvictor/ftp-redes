#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <libgen.h>
#include <sys/stat.h>

#include "conexao.h"
#include "util.h"

static conexao_t con;

static void responde_erro(int cod)
{
    uint8_t c = cod;
    envia(&con, T_ERRO, &c, 1);
}

/*
 * Chegou outra coisa no meio de uma operacao. Se for um comando novo, o
 * cliente ja desistiu desta operacao (perdeu alguma mensagem nossa e deu
 * timeout): guarda o comando pra tratar no laco principal em vez de perder.
 */
static void guarda_se_comando(const quadro_t *q)
{
    if (q->tipo == T_CD || q->tipo == T_LS || q->tipo == T_GET || q->tipo == T_PUT) {
        con.pendente = *q;
        con.tem_pendente = 1;
    }
}

/*
 * Espera o ACK da ultima mensagem de uma operacao. Se o cliente ja mandou um
 * comando novo e porque o ACK se perdeu, entao guarda o comando pra tratar
 * depois no laco principal.
 */
static void espera_ack_final(void)
{
    quadro_t q;

    if (recebe(&con, &q, 0) < 0) {
        fprintf(stderr, "cliente nao confirmou o fim da operacao\n");
        return;
    }
    if (q.tipo != T_ACK) {
        con.pendente = q;
        con.tem_pendente = 1;
    }
}

/* manda um bloco de bytes quebrado em varias mensagens, esperando ACK de
 * cada uma (para-e-espera). Retorna 0 se deu tudo certo */
static int envia_bloco(int tipo, const uint8_t *buf, size_t n)
{
    quadro_t q;
    size_t enviado = 0;
    int pedaco;

    while (enviado < n) {
        pedaco = n - enviado > MAX_DADOS ? MAX_DADOS : n - enviado;
        envia(&con, tipo, buf + enviado, pedaco);
        if (recebe(&con, &q, 0) < 0) {
            fprintf(stderr, "cliente parou de responder\n");
            return -1;
        }
        if (q.tipo != T_ACK) {
            fprintf(stderr, "esperava ACK, chegou %s\n", nome_tipo(q.tipo));
            guarda_se_comando(&q);
            return -1;
        }
        enviado += pedaco;
    }
    return 0;
}

static void trata_cd(quadro_t *q)
{
    char dir[MAX_DADOS + 1];
    struct stat st;

    copia_texto(dir, q->dados, q->tam);
    printf("cd %s\n", dir);

    if (stat(dir, &st) < 0) {
        responde_erro(erro_errno(errno));
        return;
    }
    if (!S_ISDIR(st.st_mode)) {
        responde_erro(E_NAO_DIR);
        return;
    }
    if (chdir(dir) < 0) {
        responde_erro(erro_errno(errno));
        return;
    }
    envia(&con, T_OK, NULL, 0);
}

static void trata_ls(quadro_t *q)
{
    char opcoes[MAX_DADOS + 1];
    char *saida;
    size_t tam;

    copia_texto(opcoes, q->dados, q->tam);
    printf("ls %s\n", opcoes);

    if (!opcoes_validas(opcoes)) {
        responde_erro(E_OUTRO);
        return;
    }

    saida = executa_ls(opcoes, &tam);
    if (saida == NULL) {
        responde_erro(E_OUTRO);
        return;
    }

    if (envia_bloco(T_MOSTRA, (uint8_t *)saida, tam) == 0) {
        envia(&con, T_FIM, NULL, 0);
        espera_ack_final();
    }
    free(saida);
}

static void trata_get(quadro_t *q)
{
    char nome[MAX_DADOS + 1];
    uint8_t buf[MAX_DADOS], tam_bytes[8];
    struct stat st;
    quadro_t resp;
    FILE *arq;
    size_t lidos;

    copia_texto(nome, q->dados, q->tam);
    printf("get %s\n", nome);

    if (stat(nome, &st) < 0) {
        responde_erro(erro_errno(errno));
        return;
    }
    if (!S_ISREG(st.st_mode)) {
        responde_erro(E_NAO_ARQ);
        return;
    }
    arq = fopen(nome, "rb");
    if (arq == NULL) {
        responde_erro(erro_errno(errno));
        return;
    }

    escreve_tamanho(tam_bytes, st.st_size);
    envia(&con, T_DESCRITOR, tam_bytes, 8);

    if (recebe(&con, &resp, 0) < 0) {
        fprintf(stderr, "cliente parou de responder\n");
        fclose(arq);
        return;
    }
    if (resp.tipo == T_ERRO) {
        printf("cliente recusou o arquivo: %s\n",
               msg_erro(resp.tam > 0 ? resp.dados[0] : E_OUTRO));
        fclose(arq);
        return;
    }
    if (resp.tipo != T_OK) {
        fprintf(stderr, "esperava OK, chegou %s\n", nome_tipo(resp.tipo));
        guarda_se_comando(&resp);
        fclose(arq);
        return;
    }

    while ((lidos = fread(buf, 1, sizeof(buf), arq)) > 0) {
        if (envia_bloco(T_DADOS, buf, lidos) < 0) {
            fclose(arq);
            return;
        }
    }
    fclose(arq);

    envia(&con, T_FIM, NULL, 0);
    espera_ack_final();
    printf("enviado %s (%lld bytes)\n", nome, (long long)st.st_size);
}

static void trata_put(quadro_t *q)
{
    char nome_rec[MAX_DADOS + 1], nome[MAX_DADOS + 1];
    quadro_t resp;
    FILE *arq;
    unsigned long long tam, recebidos = 0;
    int erro;

    copia_texto(nome_rec, q->dados, q->tam);
    strcpy(nome, basename(nome_rec));
    printf("put %s\n", nome);

    erro = pode_escrever(nome);
    if (erro >= 0) {
        responde_erro(erro);
        return;
    }
    envia(&con, T_OK, NULL, 0);

    /* agora vem o tamanho */
    if (recebe(&con, &resp, 0) < 0) {
        fprintf(stderr, "cliente parou de responder\n");
        return;
    }
    if (resp.tipo != T_DESCRITOR || resp.tam < 8) {
        fprintf(stderr, "esperava o tamanho do arquivo, chegou %s\n", nome_tipo(resp.tipo));
        guarda_se_comando(&resp);
        return;
    }
    tam = le_tamanho(resp.dados);

    if (espaco_livre(".") < tam) {
        responde_erro(E_ESPACO);
        return;
    }
    arq = fopen(nome, "wb");
    if (arq == NULL) {
        responde_erro(erro_errno(errno));
        return;
    }
    envia(&con, T_OK, NULL, 0);

    for (;;) {
        if (recebe(&con, &resp, 0) < 0) {
            fprintf(stderr, "cliente parou de responder, apagando %s\n", nome);
            fclose(arq);
            unlink(nome);
            return;
        }
        if (resp.tipo == T_DADOS) {
            if (fwrite(resp.dados, 1, resp.tam, arq) != resp.tam) {
                perror("fwrite");
                responde_erro(E_ESPACO);
                fclose(arq);
                unlink(nome);
                return;
            }
            recebidos += resp.tam;
            envia(&con, T_ACK, NULL, 0);
        } else if (resp.tipo == T_FIM) {
            envia(&con, T_ACK, NULL, 0);
            break;
        } else {
            fprintf(stderr, "mensagem inesperada (%s), cancelando\n", nome_tipo(resp.tipo));
            guarda_se_comando(&resp);
            fclose(arq);
            unlink(nome);
            return;
        }
    }
    fclose(arq);

    if (recebidos != tam)
        fprintf(stderr, "aviso: esperava %llu bytes e chegaram %llu\n", tam, recebidos);
    printf("recebido %s (%llu bytes)\n", nome, recebidos);
}

static void uso(const char *prog)
{
    fprintf(stderr, "uso: %s [-v] <interface> [diretorio]\n", prog);
    exit(1);
}

int main(int argc, char **argv)
{
    quadro_t q;
    int verbose = 0, i = 1;
    char cwd[4096];

    if (argc > 1 && strcmp(argv[1], "-v") == 0) {
        verbose = 1;
        i++;
    }
    if (argc - i < 1 || argc - i > 2)
        uso(argv[0]);

    if (argc - i == 2 && chdir(argv[i + 1]) < 0) {
        perror(argv[i + 1]);
        return 1;
    }

    if (abre_conexao(&con, argv[i], NULL) < 0)
        return 1;
    con.verbose = verbose;
    inicia_sequencia(&con);

    setvbuf(stdout, NULL, _IOLBF, 0);
    if (getcwd(cwd, sizeof(cwd)))
        printf("servidor esperando comandos em %s (diretorio %s)\n", argv[i], cwd);

    for (;;) {
        if (recebe(&con, &q, 1) < 0)
            continue;

        switch (q.tipo) {
        case T_CD:
            trata_cd(&q);
            break;
        case T_LS:
            trata_ls(&q);
            break;
        case T_GET:
            trata_get(&q);
            break;
        case T_PUT:
            trata_put(&q);
            break;
        default:
            /* resto de alguma operacao que ja acabou, ignora */
            if (verbose)
                fprintf(stderr, "  ignorando %s fora de operacao\n", nome_tipo(q.tipo));
            break;
        }
    }

    fecha_conexao(&con);
    return 0;
}
