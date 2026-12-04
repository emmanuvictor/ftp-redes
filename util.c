#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>

#include "util.h"

// ============================================================
// Inicialização de Constantes Auxiliares
// ============================================================
#define MAX_ARGS 32             // maximo de argumentos passados ao ls

// ============================================================
// Função de Cópia de Texto
// ============================================================
void copia_texto(char *dest, const uint8_t *dados, int tam) {
    memcpy(dest, dados, tam);
    dest[tam] = '\0';
}

// ============================================================
// Função de Tradução de errno
// ============================================================
int erro_errno(int e) {
    switch (e) {
        case ENOENT:
            return E_INEXISTENTE;
        case EACCES:
        case EPERM:
        case EROFS:
            return E_PERMISSAO;
        case ENOSPC:
        case EDQUOT:
            return E_ESPACO;
        case ENOTDIR:
            return E_NAO_DIR;
        case EISDIR:
            return E_NAO_ARQ;
    }
    return E_OUTRO;
}

// ============================================================
// Função de Escrita do Tamanho (8 bytes, big endian)
// ============================================================
void escreve_tamanho(uint8_t *buf, unsigned long long tam) {
    for (int i = 7; i >= 0; i--) {
        buf[i] = tam & 0xff;
        tam >>= 8;
    }
}

// ============================================================
// Função de Leitura do Tamanho (8 bytes, big endian)
// ============================================================
unsigned long long le_tamanho(const uint8_t *buf) {
    unsigned long long tam = 0;
    for (int i = 0; i < 8; i++) {
        tam = (tam << 8) | buf[i];
    }
    return tam;
}

// ============================================================
// Função de Espaço Livre em Disco
// ============================================================
unsigned long long espaco_livre(const char *dir) {
    struct statvfs s;

    if (statvfs(dir, &s) < 0) {
        return 0;
    }
    return (unsigned long long)s.f_bavail * s.f_frsize;
}

// ============================================================
// Função de Verificação de Escrita
// ============================================================
int pode_escrever(const char *nome) {
    // --- 1. Nomes Invalidos ---
    if (nome[0] == '\0' || strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0) {
        return E_NAO_ARQ;
    }

    // --- 2. Arquivo Ja Existe: Precisa Ser Regular e Gravavel ---
    struct stat st;
    if (stat(nome, &st) == 0) {
        if (!S_ISREG(st.st_mode)) {
            return E_NAO_ARQ;
        }
        if (access(nome, W_OK) < 0) {
            return E_PERMISSAO;
        }
        return -1;
    }

    // --- 3. Arquivo Novo: Diretorio Precisa Ser Gravavel ---
    if (access(".", W_OK) < 0) {
        return E_PERMISSAO;
    }
    return -1;
}

// ============================================================
// Função de Validação das Opções do ls
// ============================================================
int opcoes_validas(const char *opcoes) {
    const char *p = opcoes;

    while (*p) {
        // Pula espacos
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        // Cada palavra tem que comecar com '-' e ter so letras,
        // numeros e '-'
        if (*p != '-') {
            return 0;
        }
        while (*p && *p != ' ' && *p != '\t') {
            if (!isalnum((unsigned char)*p) && *p != '-') {
                return 0;
            }
            p++;
        }
    }
    return 1;
}

// ============================================================
// FUNÇÃO AUXILIAR: Montagem do argv do ls
// ============================================================
// Quebra as opcoes em argv pro execvp. argv[0] = "ls"
static void monta_argv(char *opcoes, char **argv) {
    int n = 0;

    argv[n++] = "ls";
    for (char *tok = strtok(opcoes, " \t"); tok && n < MAX_ARGS - 1; tok = strtok(NULL, " \t")) {
        argv[n++] = tok;
    }
    argv[n] = NULL;
}

// ============================================================
// Função de Execução do ls (saida capturada)
// ============================================================
char *executa_ls(const char *opcoes, size_t *tam) {
    // --- 1. Monta os Argumentos ---
    char copia[256];
    char *argv[MAX_ARGS];
    strncpy(copia, opcoes, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    monta_argv(copia, argv);

    // --- 2. Cria o Pipe e o Processo Filho ---
    int fd[2];
    if (pipe(fd) < 0) {
        perror("pipe");
        return NULL;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        close(fd[0]);
        close(fd[1]);
        return NULL;
    }

    // 2.1. Filho: roda o ls com a saida no pipe
    if (pid == 0) {
        dup2(fd[1], STDOUT_FILENO);
        dup2(fd[1], STDERR_FILENO);
        close(fd[0]);
        close(fd[1]);
        execvp("ls", argv);
        perror("execvp ls");
        _exit(127);
    }

    // --- 3. Pai: Le Toda a Saida do Pipe ---
    close(fd[1]);
    size_t cap = 4096;
    size_t n = 0;
    char *saida = malloc(cap);
    if (saida == NULL) {
        close(fd[0]);
        waitpid(pid, NULL, 0);
        return NULL;
    }

    ssize_t lidos;
    while ((lidos = read(fd[0], saida + n, cap - n)) > 0) {
        n += lidos;

        // 3.1. Buffer cheio: dobra a capacidade
        if (n == cap) {
            cap *= 2;
            char *novo = realloc(saida, cap);
            if (novo == NULL) {
                free(saida);
                close(fd[0]);
                waitpid(pid, NULL, 0);
                return NULL;
            }
            saida = novo;
        }
    }
    close(fd[0]);
    waitpid(pid, NULL, 0);

    *tam = n;
    return saida;
}

// ============================================================
// Função de ls Local (lls)
// ============================================================
void ls_local(const char *opcoes) {
    // --- 1. Monta os Argumentos ---
    char copia[256];
    char *argv[MAX_ARGS];
    strncpy(copia, opcoes, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    monta_argv(copia, argv);

    // --- 2. Roda o ls no Terminal ---
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        execvp("ls", argv);
        perror("execvp ls");
        _exit(127);
    }
    waitpid(pid, NULL, 0);
}

// ============================================================
// Função de Inicialização da Sequencia
// ============================================================
// Comeca a sequencia num valor aleatorio. Assim, se um dos
// programas for reiniciado no meio, e bem dificil a primeira
// mensagem nova ter a mesma sequencia da ultima que o outro lado
// recebeu (e ser tratada como repetida).
void inicia_sequencia(conexao_t *c) {
    srand(time(NULL) ^ getpid());
    c->seq_envio = rand() % SEQ_MAX;
}
