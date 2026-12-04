#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <net/ethernet.h>
#include <linux/if_packet.h>
#include <arpa/inet.h>

#include "conexao.h"

// ============================================================
// Inicialização de Constantes da Conexao
// ============================================================
static const uint8_t BROADCAST[TAM_MAC] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

// ============================================================
// Função de Conversão de Texto para MAC
// ============================================================
int str_para_mac(const char *s, uint8_t *mac) {
    unsigned int b[6];

    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        return -1;
    }
    for (int i = 0; i < 6; i++) {
        if (b[i] > 0xff) {
            return -1;
        }
        mac[i] = b[i];
    }
    return 0;
}

// ============================================================
// Função de Impressão do MAC
// ============================================================
void imprime_mac(const uint8_t *mac, char *saida) {
    sprintf(saida, "%02x:%02x:%02x:%02x:%02x:%02x",
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

// ============================================================
// Função de Abertura da Conexao
// ============================================================
int abre_conexao(conexao_t *c, const char *interface, const char *mac_remoto) {
    // --- 1. Estado Inicial ---
    memset(c, 0, sizeof(*c));
    c->ult_seq_recebida = -1;
    c->ult_tipo_recebido = -1;

    // --- 2. Cria o RAW Socket ---
    c->sock = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (c->sock < 0) {
        perror("socket (precisa rodar como root)");
        return -1;
    }

    c->ifindex = if_nametoindex(interface);
    if (c->ifindex == 0) {
        fprintf(stderr, "interface %s nao encontrada\n", interface);
        close(c->sock);
        return -1;
    }

    // --- 3. Liga o Socket a Interface ---
    struct sockaddr_ll end;
    memset(&end, 0, sizeof(end));
    end.sll_family = AF_PACKET;
    end.sll_protocol = htons(ETH_P_ALL);
    end.sll_ifindex = c->ifindex;
    if (bind(c->sock, (struct sockaddr *)&end, sizeof(end)) < 0) {
        perror("bind");
        close(c->sock);
        return -1;
    }

    // --- 4. Modo Promiscuo ---
    struct packet_mreq mr;
    memset(&mr, 0, sizeof(mr));
    mr.mr_ifindex = c->ifindex;
    mr.mr_type = PACKET_MR_PROMISC;
    if (setsockopt(c->sock, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mr, sizeof(mr)) < 0) {
        perror("setsockopt promiscuo");
        close(c->sock);
        return -1;
    }

    // --- 5. MAC da Propria Interface ---
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, interface, IFNAMSIZ - 1);
    if (ioctl(c->sock, SIOCGIFHWADDR, &ifr) < 0) {
        perror("ioctl SIOCGIFHWADDR");
        close(c->sock);
        return -1;
    }
    memcpy(c->mac_local, ifr.ifr_hwaddr.sa_data, TAM_MAC);

    // --- 6. MAC do Outro Lado (ou broadcast ate descobrir) ---
    if (mac_remoto) {
        if (str_para_mac(mac_remoto, c->mac_remoto) < 0) {
            fprintf(stderr, "endereco MAC invalido: %s\n", mac_remoto);
            close(c->sock);
            return -1;
        }
        c->conhece_remoto = 1;
    } else {
        memcpy(c->mac_remoto, BROADCAST, TAM_MAC);
    }

    return 0;
}

// ============================================================
// Função de Fechamento da Conexao
// ============================================================
void fecha_conexao(conexao_t *c) {
    close(c->sock);
}

// ============================================================
// FUNÇÃO AUXILIAR: Relogio em Milissegundos
// ============================================================
static long agora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

// ============================================================
// FUNÇÃO AUXILIAR: Log de Quadro (modo verbose)
// ============================================================
static void log_quadro(conexao_t *c, const char *dir, const quadro_t *q) {
    if (c->verbose) {
        fprintf(stderr, "  [%s] seq=%2d tipo=%-9s tam=%d\n",
                dir, q->seq, nome_tipo(q->tipo), q->tam);
    }
}

// ============================================================
// FUNÇÃO AUXILIAR: Envio de Bytes pelo Socket
// ============================================================
static int manda_bytes(conexao_t *c, const uint8_t *buf, int n) {
    struct sockaddr_ll end;
    memset(&end, 0, sizeof(end));
    end.sll_family = AF_PACKET;
    end.sll_ifindex = c->ifindex;
    end.sll_halen = TAM_MAC;
    memcpy(end.sll_addr, buf + POS_DESTINO, TAM_MAC);

    if (sendto(c->sock, buf, n, 0, (struct sockaddr *)&end, sizeof(end)) < 0) {
        perror("sendto");
        return -1;
    }
    c->ult_envio_ms = agora_ms();
    return 0;
}

// ============================================================
// FUNÇÃO AUXILIAR: Enderecos de Origem e Destino do Quadro
// ============================================================
static void preenche_enderecos(conexao_t *c, quadro_t *q) {
    memcpy(q->destino, c->mac_remoto, TAM_MAC);
    memcpy(q->origem, c->mac_local, TAM_MAC);
}

// ============================================================
// Função de Envio de Mensagem
// ============================================================
int envia(conexao_t *c, int tipo, const void *dados, int tam) {
    // --- 1. Validação ---
    if (tam < 0 || tam > MAX_DADOS) {
        fprintf(stderr, "envia: tamanho invalido (%d)\n", tam);
        return -1;
    }

    // --- 2. Monta o Quadro ---
    quadro_t q;
    preenche_enderecos(c, &q);
    q.seq = c->seq_envio;
    q.tipo = tipo;
    q.tam = tam;
    if (tam > 0) {
        memcpy(q.dados, dados, tam);
    }

    // --- 3. Guarda pra Retransmitir e Avanca a Sequencia ---
    c->tam_ult_enviado = monta_quadro(&q, c->ult_enviado);
    c->seq_envio = (c->seq_envio + 1) % SEQ_MAX;

    // --- 4. Envia ---
    log_quadro(c, "envia", &q);
    return manda_bytes(c, c->ult_enviado, c->tam_ult_enviado);
}

// ============================================================
// FUNÇÃO AUXILIAR: Retransmissao da Ultima Mensagem
// ============================================================
static void retransmite(conexao_t *c) {
    if (c->tam_ult_enviado == 0) {
        return;
    }
    if (c->verbose) {
        fprintf(stderr, "  [retransmite] seq=%d\n", c->ult_enviado[POS_SEQTIPO] >> 4);
    }
    manda_bytes(c, c->ult_enviado, c->tam_ult_enviado);
}

// ============================================================
// FUNÇÃO AUXILIAR: Envio de NACK
// ============================================================
// O NACK nao gasta numero de sequencia e nao substitui a ultima
// mensagem, senao a gente perde o que tem que retransmitir
static void envia_nack(conexao_t *c) {
    quadro_t q;
    uint8_t buf[MAX_QUADRO];

    preenche_enderecos(c, &q);
    q.seq = (c->ult_seq_recebida + 1) % SEQ_MAX;
    q.tipo = T_NACK;
    q.tam = 0;
    int n = monta_quadro(&q, buf);

    log_quadro(c, "envia", &q);
    manda_bytes(c, buf, n);
}

// ============================================================
// FUNÇÃO AUXILIAR: Leitura de um Quadro do Socket
// ============================================================
// Devolve 1 se e pra gente, 0 se e pra ignorar, -2 se a paridade
// deu errado
static int le_quadro(conexao_t *c, quadro_t *q) {
    uint8_t buf[2048];
    struct sockaddr_ll de;
    socklen_t tam_de = sizeof(de);

    // --- 1. Le do Socket ---
    int n = recvfrom(c->sock, buf, sizeof(buf), 0, (struct sockaddr *)&de, &tam_de);
    if (n < 0) {
        return 0;
    }

    // O proprio quadro que a gente mandou tambem aparece no socket
    if (de.sll_pkttype == PACKET_OUTGOING) {
        return 0;
    }

    // --- 2. Desmonta ---
    int r = desmonta_quadro(buf, n, q);
    if (r == -1) {
        return 0;
    }

    // --- 3. Filtra por Endereco ---
    // 3.1. Quadro enviado por nos mesmos
    if (memcmp(q->origem, c->mac_local, TAM_MAC) == 0) {
        return 0;
    }

    // 3.2. Nao e pra nos nem broadcast
    if (memcmp(q->destino, c->mac_local, TAM_MAC) != 0 &&
        memcmp(q->destino, BROADCAST, TAM_MAC) != 0) {
        return 0;
    }

    // 3.3. Veio de outra maquina que nao a do outro lado
    if (r == 0 && c->conhece_remoto &&
        memcmp(q->origem, c->mac_remoto, TAM_MAC) != 0) {
        return 0;
    }

    return r == -2 ? -2 : 1;
}

// ============================================================
// Função de Recebimento (timeout, retransmissao e para-e-espera)
// ============================================================
int recebe(conexao_t *c, quadro_t *q, int ocioso) {
    struct pollfd pfd;
    long limite = agora_ms() + TIMEOUT_MS;
    int tentativas = 0;
    int r, espera;

    // --- 1. Mensagem Pendente ---
    if (c->tem_pendente) {
        *q = c->pendente;
        c->tem_pendente = 0;
        return 0;
    }

    pfd.fd = c->sock;
    pfd.events = POLLIN;

    for (;;) {
        // --- 2. Espera Chegar Algo (ou o timeout) ---
        if (ocioso) {
            espera = -1;
        } else {
            espera = limite - agora_ms();
            if (espera < 0) {
                espera = 0;
            }
        }

        r = poll(&pfd, 1, espera);
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            return -1;
        }

        // --- 3. Timeout: Retransmite ---
        if (r == 0) {
            if (++tentativas > MAX_TENTATIVAS) {
                return -1;
            }
            if (c->verbose) {
                fprintf(stderr, "  [timeout] tentativa %d\n", tentativas);
            }
            retransmite(c);
            limite = agora_ms() + TIMEOUT_MS;
            continue;
        }

        // --- 4. Le o Quadro ---
        r = le_quadro(c, q);
        if (r == 0) {
            continue;
        }

        // 4.1. Erro de paridade: pede de novo
        if (r == -2) {
            if (c->verbose) {
                fprintf(stderr, "  [erro de paridade]\n");
            }
            envia_nack(c);
            continue;
        }

        log_quadro(c, "recebe", q);

        // 4.2. Muito tempo em silencio: o que chegar agora nao e
        //      retransmissao
        if (agora_ms() - c->ult_quadro_ms > ESQUECE_MS) {
            c->ult_seq_recebida = -1;
            c->ult_tipo_recebido = -1;
        }
        c->ult_quadro_ms = agora_ms();

        // --- 5. NACK: Retransmite ---
        if (q->tipo == T_NACK) {
            if (!ocioso && ++tentativas > MAX_TENTATIVAS) {
                return -1;
            }
            retransmite(c);
            limite = agora_ms() + TIMEOUT_MS;
            continue;
        }

        // --- 6. Copia Atrasada ---
        // Durante uma operacao, sequencia "para tras" da ultima
        // recebida e uma copia velha que chegou atrasada
        // (retransmissao que ficou presa na rede). Se fosse aceita,
        // o mesmo pedaco de arquivo seria gravado duas vezes. Com 4
        // bits, "para tras" = ate 7 posicoes antes.
        if (!ocioso && c->ult_seq_recebida >= 0) {
            int dist = (q->seq - c->ult_seq_recebida + SEQ_MAX) % SEQ_MAX;
            if (dist > SEQ_MAX / 2) {
                if (c->verbose) {
                    fprintf(stderr, "  [atrasada] seq=%d, ignorada\n", q->seq);
                }
                continue;
            }
        }

        // --- 7. Mensagem Duplicada ---
        // Mesma sequencia e mesmo tipo da ultima: o outro lado nao
        // recebeu a nossa resposta e mandou de novo.
        // So reenviamos se nao mandamos nada nos ultimos
        // TIMEOUT_MS/2: o outro lado so retransmite depois do timeout
        // dele, entao uma duplicata que chega logo depois do nosso
        // envio e copia extra (atraso, quadro duplicado na rede).
        // Responder a ela criaria um pingue-pongue de retransmissoes
        // que nunca acaba e entope o enlace.
        if (q->seq == c->ult_seq_recebida && q->tipo == c->ult_tipo_recebido) {
            if (agora_ms() - c->ult_envio_ms >= TIMEOUT_MS / 2) {
                if (c->verbose) {
                    fprintf(stderr, "  [duplicada] seq=%d, reenviando resposta\n", q->seq);
                }
                retransmite(c);
            } else if (c->verbose) {
                fprintf(stderr, "  [duplicada] seq=%d, ignorada (acabamos de enviar)\n", q->seq);
            }
            continue;
        }

        // --- 8. Mensagem Nova ---
        c->ult_seq_recebida = q->seq;
        c->ult_tipo_recebido = q->tipo;

        if (!c->conhece_remoto) {
            memcpy(c->mac_remoto, q->origem, TAM_MAC);
            c->conhece_remoto = 1;
        }
        return 0;
    }
}

// ============================================================
// Função de Limpeza do Buffer do Socket
// ============================================================
void limpa_buffer(conexao_t *c) {
    uint8_t buf[2048];

    while (recv(c->sock, buf, sizeof(buf), MSG_DONTWAIT) > 0) {
        // descarta
    }
}
