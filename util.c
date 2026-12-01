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

#define MAX_ARGS 32

void copia_texto(char *dest, const uint8_t *dados, int tam)
{
    memcpy(dest, dados, tam);
    dest[tam] = '\0';
}

int erro_errno(int e)
{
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

void escreve_tamanho(uint8_t *buf, unsigned long long tam)
{
    int i;
    for (i = 7; i >= 0; i--) {
        buf[i] = tam & 0xff;
        tam >>= 8;
    }
}

unsigned long long le_tamanho(const uint8_t *buf)
{
    unsigned long long tam = 0;
    int i;
    for (i = 0; i < 8; i++)
        tam = (tam << 8) | buf[i];
    return tam;
}

unsigned long long espaco_livre(const char *dir)
{
    struct statvfs s;

    if (statvfs(dir, &s) < 0)
        return 0;
    return (unsigned long long)s.f_bavail * s.f_frsize;
}

int pode_escrever(const char *nome)
{
    struct stat st;

    if (nome[0] == '\0' || strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0)
        return E_NAO_ARQ;

    if (stat(nome, &st) == 0) {
        if (!S_ISREG(st.st_mode))
            return E_NAO_ARQ;
        if (access(nome, W_OK) < 0)
            return E_PERMISSAO;
        return -1;
    }
    if (access(".", W_OK) < 0)
        return E_PERMISSAO;
    return -1;
}

int opcoes_validas(const char *opcoes)
{
    const char *p = opcoes;

    while (*p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;
        if (*p != '-')
            return 0;
        while (*p && *p != ' ' && *p != '\t') {
            if (!isalnum((unsigned char)*p) && *p != '-')
                return 0;
            p++;
        }
    }
    return 1;
}

/* quebra as opcoes em argv pro execvp. argv[0] = "ls" */
static void monta_argv(char *opcoes, char **argv)
{
    int n = 0;
    char *tok;

    argv[n++] = "ls";
    for (tok = strtok(opcoes, " \t"); tok && n < MAX_ARGS - 1; tok = strtok(NULL, " \t"))
        argv[n++] = tok;
    argv[n] = NULL;
}

char *executa_ls(const char *opcoes, size_t *tam)
{
    char copia[256];
    char *argv[MAX_ARGS];
    char *saida, *novo;
    size_t cap = 4096, n = 0;
    ssize_t lidos;
    int fd[2];
    pid_t pid;

    strncpy(copia, opcoes, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    monta_argv(copia, argv);

    if (pipe(fd) < 0) {
        perror("pipe");
        return NULL;
    }

    pid = fork();
    if (pid < 0) {
        perror("fork");
        close(fd[0]);
        close(fd[1]);
        return NULL;
    }
    if (pid == 0) {
        dup2(fd[1], STDOUT_FILENO);
        dup2(fd[1], STDERR_FILENO);
        close(fd[0]);
        close(fd[1]);
        execvp("ls", argv);
        perror("execvp ls");
        _exit(127);
    }

    close(fd[1]);
    saida = malloc(cap);
    if (saida == NULL) {
        close(fd[0]);
        waitpid(pid, NULL, 0);
        return NULL;
    }

    while ((lidos = read(fd[0], saida + n, cap - n)) > 0) {
        n += lidos;
        if (n == cap) {
            cap *= 2;
            novo = realloc(saida, cap);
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

void ls_local(const char *opcoes)
{
    char copia[256];
    char *argv[MAX_ARGS];
    pid_t pid;

    strncpy(copia, opcoes, sizeof(copia) - 1);
    copia[sizeof(copia) - 1] = '\0';
    monta_argv(copia, argv);

    fflush(stdout);
    pid = fork();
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

/*
 * Comeca a sequencia num valor aleatorio. Assim se um dos programas for
 * reiniciado no meio, e bem dificil a primeira mensagem nova ter a mesma
 * sequencia da ultima que o outro lado recebeu (e ser tratada como repetida).
 */
void inicia_sequencia(conexao_t *c)
{
    srand(time(NULL) ^ getpid());
    c->seq_envio = rand() % SEQ_MAX;
}
