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

static void erro_servidor(quadro_t *q)
{
    printf("erro: %s\n", msg_erro(q->tam > 0 ? q->dados[0] : E_OUTRO));
}

static void sem_resposta(void)
{
    printf("servidor nao respondeu (timeout)\n");
}

static void mostra_progresso(unsigned long long feito, unsigned long long total, int *ultimo)
{
    int pct = total ? (int)(feito * 100 / total) : 100;

    if (pct != *ultimo) {
        printf("\r  %3d%% (%llu/%llu bytes)", pct, feito, total);
        fflush(stdout);
        *ultimo = pct;
    }
}

static void cmd_cd(const char *dir)
{
    quadro_t q;

    envia(&con, T_CD, dir, strlen(dir));
    if (recebe(&con, &q, 0) < 0) {
        sem_resposta();
        return;
    }
    if (q.tipo == T_ERRO)
        erro_servidor(&q);
    else if (q.tipo != T_OK)
        printf("resposta inesperada: %s\n", nome_tipo(q.tipo));
}

static void cmd_ls(const char *opcoes)
{
    quadro_t q;

    envia(&con, T_LS, opcoes, strlen(opcoes));
    for (;;) {
        if (recebe(&con, &q, 0) < 0) {
            sem_resposta();
            return;
        }
        if (q.tipo == T_MOSTRA) {
            fwrite(q.dados, 1, q.tam, stdout);
            envia(&con, T_ACK, NULL, 0);
        } else if (q.tipo == T_FIM) {
            envia(&con, T_ACK, NULL, 0);
            break;
        } else if (q.tipo == T_ERRO) {
            erro_servidor(&q);
            return;
        } else {
            printf("resposta inesperada: %s\n", nome_tipo(q.tipo));
            return;
        }
    }
    fflush(stdout);
}

static void cmd_get(const char *nome_remoto)
{
    char copia[MAX_DADOS + 1], nome[MAX_DADOS + 1];
    unsigned long long tam, recebidos = 0;
    quadro_t q;
    FILE *arq = NULL;
    uint8_t cod;
    int pct = -1, erro;

    strcpy(copia, nome_remoto);
    strcpy(nome, basename(copia));

    envia(&con, T_GET, nome_remoto, strlen(nome_remoto));
    if (recebe(&con, &q, 0) < 0) {
        sem_resposta();
        return;
    }
    if (q.tipo == T_ERRO) {
        erro_servidor(&q);
        return;
    }
    if (q.tipo != T_DESCRITOR || q.tam < 8) {
        printf("resposta inesperada: %s\n", nome_tipo(q.tipo));
        return;
    }
    tam = le_tamanho(q.dados);

    /* confere se cabe e se da pra criar o arquivo antes de aceitar */
    erro = pode_escrever(nome);
    if (erro < 0 && espaco_livre(".") < tam)
        erro = E_ESPACO;
    if (erro < 0) {
        arq = fopen(nome, "wb");
        if (arq == NULL)
            erro = erro_errno(errno);
    }
    if (erro >= 0) {
        cod = erro;
        envia(&con, T_ERRO, &cod, 1);
        printf("erro local: %s\n", msg_erro(erro));
        return;
    }
    envia(&con, T_OK, NULL, 0);

    for (;;) {
        if (recebe(&con, &q, 0) < 0) {
            printf("\n");
            sem_resposta();
            fclose(arq);
            unlink(nome);
            return;
        }
        if (q.tipo == T_DADOS) {
            if (fwrite(q.dados, 1, q.tam, arq) != q.tam) {
                perror("\nfwrite");
                fclose(arq);
                unlink(nome);
                return;
            }
            recebidos += q.tam;
            envia(&con, T_ACK, NULL, 0);
            mostra_progresso(recebidos, tam, &pct);
        } else if (q.tipo == T_FIM) {
            envia(&con, T_ACK, NULL, 0);
            break;
        } else {
            printf("\nresposta inesperada: %s\n", nome_tipo(q.tipo));
            fclose(arq);
            unlink(nome);
            return;
        }
    }
    fclose(arq);

    mostra_progresso(recebidos, tam, &pct);
    printf("\n");
    if (recebidos != tam)
        printf("aviso: esperava %llu bytes e chegaram %llu\n", tam, recebidos);
    else
        printf("%s recebido\n", nome);
}

static int espera_ok(void)
{
    quadro_t q;

    if (recebe(&con, &q, 0) < 0) {
        sem_resposta();
        return -1;
    }
    if (q.tipo == T_ERRO) {
        erro_servidor(&q);
        return -1;
    }
    if (q.tipo != T_OK) {
        printf("resposta inesperada: %s\n", nome_tipo(q.tipo));
        return -1;
    }
    return 0;
}

static void cmd_put(const char *caminho)
{
    char copia[4096], *nome;
    uint8_t buf[MAX_DADOS], tam_bytes[8];
    unsigned long long enviados = 0;
    struct stat st;
    quadro_t q;
    FILE *arq;
    size_t lidos;
    int pct = -1;

    if (stat(caminho, &st) < 0) {
        perror(caminho);
        return;
    }
    if (!S_ISREG(st.st_mode)) {
        printf("%s nao e um arquivo regular\n", caminho);
        return;
    }
    arq = fopen(caminho, "rb");
    if (arq == NULL) {
        perror(caminho);
        return;
    }

    strncpy(copia, caminho, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    nome = basename(copia);
    if (strlen(nome) > MAX_DADOS) {
        printf("nome de arquivo muito grande (max %d)\n", MAX_DADOS);
        fclose(arq);
        return;
    }

    envia(&con, T_PUT, nome, strlen(nome));
    if (espera_ok() < 0) {
        fclose(arq);
        return;
    }

    escreve_tamanho(tam_bytes, st.st_size);
    envia(&con, T_DESCRITOR, tam_bytes, 8);
    if (espera_ok() < 0) {
        fclose(arq);
        return;
    }

    while ((lidos = fread(buf, 1, sizeof(buf), arq)) > 0) {
        envia(&con, T_DADOS, buf, lidos);
        if (recebe(&con, &q, 0) < 0) {
            printf("\n");
            sem_resposta();
            fclose(arq);
            return;
        }
        if (q.tipo == T_ERRO) {
            printf("\n");
            erro_servidor(&q);
            fclose(arq);
            return;
        }
        if (q.tipo != T_ACK) {
            printf("\nresposta inesperada: %s\n", nome_tipo(q.tipo));
            fclose(arq);
            return;
        }
        enviados += lidos;
        mostra_progresso(enviados, st.st_size, &pct);
    }
    fclose(arq);

    envia(&con, T_FIM, NULL, 0);
    if (recebe(&con, &q, 0) < 0) {
        printf("\n");
        sem_resposta();
        return;
    }
    mostra_progresso(enviados, st.st_size, &pct);
    printf("\n%s enviado\n", nome);
}

static void ajuda(void)
{
    printf("comandos:\n"
           "  ls [opcoes]    lista o diretorio do servidor (ex: ls -l -a)\n"
           "  cd <dir>       muda o diretorio do servidor\n"
           "  get <arquivo>  baixa um arquivo do servidor\n"
           "  put <arquivo>  manda um arquivo pro servidor\n"
           "  lls [opcoes]   ls local\n"
           "  lcd <dir>      cd local\n"
           "  sair\n");
}

/* tira espaco do comeco e do fim */
static char *apara(char *s)
{
    char *fim;

    while (*s == ' ' || *s == '\t')
        s++;
    fim = s + strlen(s);
    while (fim > s && (fim[-1] == ' ' || fim[-1] == '\t' || fim[-1] == '\n' || fim[-1] == '\r'))
        *--fim = '\0';
    return s;
}

static void uso(const char *prog)
{
    fprintf(stderr, "uso: %s [-v] <interface> [mac do servidor]\n", prog);
    exit(1);
}

int main(int argc, char **argv)
{
    char linha[1024], *cmd, *arg, *p;
    int verbose = 0, i = 1;

    if (argc > 1 && strcmp(argv[1], "-v") == 0) {
        verbose = 1;
        i++;
    }
    if (argc - i < 1 || argc - i > 2)
        uso(argv[0]);

    if (abre_conexao(&con, argv[i], argc - i == 2 ? argv[i + 1] : NULL) < 0)
        return 1;
    con.verbose = verbose;
    inicia_sequencia(&con);

    printf("conectado pela interface %s. digite 'ajuda' para ver os comandos\n", argv[i]);

    for (;;) {
        printf("ftp> ");
        fflush(stdout);
        if (fgets(linha, sizeof(linha), stdin) == NULL)
            break;

        cmd = apara(linha);
        if (*cmd == '\0')
            continue;

        p = cmd;
        while (*p && *p != ' ' && *p != '\t')
            p++;
        if (*p) {
            *p = '\0';
            arg = apara(p + 1);
        } else {
            arg = p;
        }

        if (strcmp(cmd, "sair") == 0 || strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0)
            break;
        if (strcmp(cmd, "ajuda") == 0 || strcmp(cmd, "help") == 0) {
            ajuda();
            continue;
        }
        if (strcmp(cmd, "lls") == 0) {
            if (opcoes_validas(arg))
                ls_local(arg);
            else
                printf("opcoes invalidas\n");
            continue;
        }
        if (strcmp(cmd, "lcd") == 0) {
            if (*arg == '\0')
                printf("uso: lcd <diretorio>\n");
            else if (chdir(arg) < 0)
                perror(arg);
            continue;
        }

        if (strcmp(cmd, "ls") != 0 && strcmp(cmd, "cd") != 0 &&
            strcmp(cmd, "get") != 0 && strcmp(cmd, "put") != 0) {
            printf("comando desconhecido: %s\n", cmd);
            continue;
        }
        if (strcmp(cmd, "ls") != 0 && *arg == '\0') {
            printf("uso: %s <nome>\n", cmd);
            continue;
        }
        if (strlen(arg) > MAX_DADOS) {
            printf("argumento muito grande (max %d bytes)\n", MAX_DADOS);
            continue;
        }

        /* descarta mensagem velha que tenha ficado no socket */
        limpa_buffer(&con);

        if (strcmp(cmd, "ls") == 0) {
            if (opcoes_validas(arg))
                cmd_ls(arg);
            else
                printf("opcoes invalidas\n");
        } else if (strcmp(cmd, "cd") == 0) {
            cmd_cd(arg);
        } else if (strcmp(cmd, "get") == 0) {
            cmd_get(arg);
        } else {
            cmd_put(arg);
        }
    }

    fecha_conexao(&con);
    return 0;
}
