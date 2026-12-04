// ============================================================
// Cliente do FTP Simplificado (programa principal)
// Redes de Computadores I
// Trabalho 1 - FTP Simplificado
//
// Comunicacao por RAW socket entre dois computadores ligados
// diretamente por um cabo de rede (precisa rodar como root).
//
// Modulos:
//   protocolo.h   formato do quadro, montagem/desmontagem e paridade
//   conexao.h     raw socket, timeout, retransmissao e para-e-espera
//   util.h        funcoes auxiliares (tamanho, erros, ls)
//
// Opcoes:
//   -v  mostra cada mensagem enviada e recebida
//
// Comandos: ls, cd, get, put, lls, lcd, ajuda, sair
// ============================================================

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <libgen.h>
#include <sys/stat.h>

#include "conexao.h"
#include "util.h"

// ============================================================
// Inicialização de Variaveis do Cliente
// ============================================================
static conexao_t con;

// ============================================================
// FUNÇÃO AUXILIAR: Mostra Erro Vindo do Servidor
// ============================================================
static void erro_servidor(quadro_t *q) {
    printf("erro: %s\n", msg_erro(q->tam > 0 ? q->dados[0] : E_OUTRO));
}

// ============================================================
// FUNÇÃO AUXILIAR: Servidor Nao Respondeu
// ============================================================
static void sem_resposta(void) {
    printf("servidor nao respondeu (timeout)\n");
}

// ============================================================
// FUNÇÃO AUXILIAR: Barra de Progresso
// ============================================================
// So reimprime quando a porcentagem muda
static void mostra_progresso(unsigned long long feito, unsigned long long total, int *ultimo) {
    int pct = total ? (int)(feito * 100 / total) : 100;

    if (pct != *ultimo) {
        printf("\r  %3d%% (%llu/%llu bytes)", pct, feito, total);
        fflush(stdout);
        *ultimo = pct;
    }
}

// ============================================================
// Função do Comando cd
// ============================================================
static void cmd_cd(const char *dir) {
    quadro_t q;

    envia(&con, T_CD, dir, strlen(dir));
    if (recebe(&con, &q, 0) < 0) {
        sem_resposta();
        return;
    }
    if (q.tipo == T_ERRO) {
        erro_servidor(&q);
    } else if (q.tipo != T_OK) {
        printf("resposta inesperada: %s\n", nome_tipo(q.tipo));
    }
}

// ============================================================
// Função do Comando ls
// ============================================================
static void cmd_ls(const char *opcoes) {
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

// ============================================================
// Função do Comando get
// ============================================================
static void cmd_get(const char *nome_remoto) {
    // --- 1. Nome Local (sem o caminho) ---
    char copia[MAX_DADOS + 1];
    char nome[MAX_DADOS + 1];
    strcpy(copia, nome_remoto);
    strcpy(nome, basename(copia));

    // --- 2. Pede o Arquivo e Recebe o Tamanho ---
    quadro_t q;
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
    unsigned long long tam = le_tamanho(q.dados);

    // --- 3. Confere se Cabe e se Da pra Criar o Arquivo ---
    FILE *arq = NULL;
    int erro = pode_escrever(nome);
    if (erro < 0 && espaco_livre(".") < tam) {
        erro = E_ESPACO;
    }
    if (erro < 0) {
        arq = fopen(nome, "wb");
        if (arq == NULL) {
            erro = erro_errno(errno);
        }
    }
    if (erro >= 0) {
        uint8_t cod = erro;
        envia(&con, T_ERRO, &cod, 1);
        printf("erro local: %s\n", msg_erro(erro));
        return;
    }
    envia(&con, T_OK, NULL, 0);

    // --- 4. Recebe os Dados (para-e-espera) ---
    unsigned long long recebidos = 0;
    int pct = -1;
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

    // --- 5. Resultado ---
    mostra_progresso(recebidos, tam, &pct);
    printf("\n");
    if (recebidos != tam) {
        printf("aviso: esperava %llu bytes e chegaram %llu\n", tam, recebidos);
    } else {
        printf("%s recebido\n", nome);
    }
}

// ============================================================
// FUNÇÃO AUXILIAR: Espera OK do Servidor
// ============================================================
// Devolve 0 se chegou OK, -1 caso contrario (mensagem na tela)
static int espera_ok(void) {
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

// ============================================================
// Função do Comando put
// ============================================================
static void cmd_put(const char *caminho) {
    // --- 1. Abre o Arquivo Local ---
    struct stat st;
    if (stat(caminho, &st) < 0) {
        perror(caminho);
        return;
    }
    if (!S_ISREG(st.st_mode)) {
        printf("%s nao e um arquivo regular\n", caminho);
        return;
    }
    FILE *arq = fopen(caminho, "rb");
    if (arq == NULL) {
        perror(caminho);
        return;
    }

    // --- 2. Nome Remoto (sem o caminho) ---
    char copia[4096];
    strncpy(copia, caminho, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    char *nome = basename(copia);
    if (strlen(nome) > MAX_DADOS) {
        printf("nome de arquivo muito grande (max %d)\n", MAX_DADOS);
        fclose(arq);
        return;
    }

    // --- 3. Pede pra Enviar e Manda o Tamanho ---
    envia(&con, T_PUT, nome, strlen(nome));
    if (espera_ok() < 0) {
        fclose(arq);
        return;
    }

    uint8_t tam_bytes[8];
    escreve_tamanho(tam_bytes, st.st_size);
    envia(&con, T_DESCRITOR, tam_bytes, 8);
    if (espera_ok() < 0) {
        fclose(arq);
        return;
    }

    // --- 4. Envia os Dados (para-e-espera) ---
    uint8_t buf[MAX_DADOS];
    unsigned long long enviados = 0;
    int pct = -1;
    quadro_t q;
    size_t lidos;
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

    // --- 5. Fim da Transferencia ---
    envia(&con, T_FIM, NULL, 0);
    if (recebe(&con, &q, 0) < 0) {
        printf("\n");
        sem_resposta();
        return;
    }
    mostra_progresso(enviados, st.st_size, &pct);
    printf("\n%s enviado\n", nome);
}

// ============================================================
// Função de Ajuda (lista de comandos)
// ============================================================
static void ajuda(void) {
    printf("comandos:\n"
           "  ls [opcoes]    lista o diretorio do servidor (ex: ls -l -a)\n"
           "  cd <dir>       muda o diretorio do servidor\n"
           "  get <arquivo>  baixa um arquivo do servidor\n"
           "  put <arquivo>  manda um arquivo pro servidor\n"
           "  lls [opcoes]   ls local\n"
           "  lcd <dir>      cd local\n"
           "  sair\n");
}

// ============================================================
// FUNÇÃO AUXILIAR: Remove Espacos das Pontas
// ============================================================
// Tira espaco do comeco e do fim (inclusive o '\n' do fgets)
static char *apara(char *s) {
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    char *fim = s + strlen(s);
    while (fim > s && (fim[-1] == ' ' || fim[-1] == '\t' || fim[-1] == '\n' || fim[-1] == '\r')) {
        *--fim = '\0';
    }
    return s;
}

// ============================================================
// Função de Uso do Programa
// ============================================================
static void uso(const char *prog) {
    fprintf(stderr, "uso: %s [-v] <interface> [mac do servidor]\n", prog);
    exit(1);
}

// ============================================================
// FUNÇÃO PRINCIPAL
// ============================================================
int main(int argc, char **argv) {

    // 1. Le as Opções da Linha de Comando
    int verbose = 0;
    int i = 1;
    if (argc > 1 && strcmp(argv[1], "-v") == 0) {
        verbose = 1;
        i++;
    }
    if (argc - i < 1 || argc - i > 2) {
        uso(argv[0]);
    }

    // 2. Abre a Conexao
    if (abre_conexao(&con, argv[i], argc - i == 2 ? argv[i + 1] : NULL) < 0) {
        return 1;
    }
    con.verbose = verbose;
    inicia_sequencia(&con);

    printf("conectado pela interface %s. digite 'ajuda' para ver os comandos\n", argv[i]);

    // 3. Laco de Comandos
    char linha[1024];
    for (;;) {
        // 3.1. Le a linha
        printf("ftp> ");
        fflush(stdout);
        if (fgets(linha, sizeof(linha), stdin) == NULL) {
            break;
        }

        char *cmd = apara(linha);
        if (*cmd == '\0') {
            continue;
        }

        // 3.2. Separa comando e argumento
        char *arg;
        char *p = cmd;
        while (*p && *p != ' ' && *p != '\t') {
            p++;
        }
        if (*p) {
            *p = '\0';
            arg = apara(p + 1);
        } else {
            arg = p;
        }

        // 3.3. Comandos locais
        if (strcmp(cmd, "sair") == 0 || strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0) {
            break;
        }
        if (strcmp(cmd, "ajuda") == 0 || strcmp(cmd, "help") == 0) {
            ajuda();
            continue;
        }
        if (strcmp(cmd, "lls") == 0) {
            if (opcoes_validas(arg)) {
                ls_local(arg);
            } else {
                printf("opcoes invalidas\n");
            }
            continue;
        }
        if (strcmp(cmd, "lcd") == 0) {
            if (*arg == '\0') {
                printf("uso: lcd <diretorio>\n");
            } else if (chdir(arg) < 0) {
                perror(arg);
            }
            continue;
        }

        // 3.4. Validação dos comandos remotos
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

        // 3.5. Descarta mensagem velha que tenha ficado no socket
        limpa_buffer(&con);

        // 3.6. Comandos remotos
        if (strcmp(cmd, "ls") == 0) {
            if (opcoes_validas(arg)) {
                cmd_ls(arg);
            } else {
                printf("opcoes invalidas\n");
            }
        } else if (strcmp(cmd, "cd") == 0) {
            cmd_cd(arg);
        } else if (strcmp(cmd, "get") == 0) {
            cmd_get(arg);
        } else {
            cmd_put(arg);
        }
    }

    // 4. Encerra
    fecha_conexao(&con);
    return 0;
}
