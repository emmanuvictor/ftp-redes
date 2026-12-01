# ftp-redes

Trabalho 1 de Redes (UFPR): um sistema de transferência de arquivos (FTP simplificado) no modelo cliente-servidor, escrito em C. A comunicação é por **RAW socket** entre dois computadores ligados diretamente por um cabo de rede.

## Requisitos do trabalho

- Cliente em um computador e servidor em outro, ligados por cabo direto
- Seguir o protocolo de comunicação definido em sala
- Timeout obrigatório
- Controle de fluxo para-e-espera (*stop-and-wait*)
- Comunicação por RAW socket, que precisa ser executado como root

O enunciado completo está em [`ftp_simplificado`](ftp_simplificado) e em [`Definicoes_Trabalho1_Redes.jpg`](Definicoes_Trabalho1_Redes.jpg).

## Compilação

```sh
make            # gera ./cliente e ./servidor
make clean      # remove os .o
make purge      # remove os .o e os executáveis
make entrega GRR=GRR20201234_GRR20205678   # gera o .tgz para entrega
```

## Uso

Os dois programas precisam rodar como root, por causa do RAW socket.

```sh
# no servidor
sudo ./servidor [-v] <interface> [diretorio]

# no cliente
sudo ./cliente [-v] <interface> [mac_do_servidor]
```

- `-v` mostra cada mensagem enviada e recebida.
- Se o MAC do servidor não for informado, o cliente manda a primeira mensagem em broadcast e aprende o endereço pela resposta.

### Comandos do cliente

| Comando         | Descrição                                   |
|-----------------|---------------------------------------------|
| `ls [opcoes]`   | lista o diretório do servidor (ex: `ls -l`) |
| `cd <dir>`      | muda o diretório do servidor                |
| `get <arquivo>` | baixa um arquivo do servidor                |
| `put <arquivo>` | envia um arquivo para o servidor            |
| `lls [opcoes]`  | `ls` local                                  |
| `lcd <dir>`     | `cd` local                                  |
| `ajuda`         | mostra os comandos                          |
| `sair`          | encerra o cliente                           |

## Protocolo

O preâmbulo e o marcador de início são gerados pela placa de rede. Por isso, o buffer enviado pelo socket começa no endereço de destino:

| destino | origem | tamanho | seq   | tipo  | dados       | paridade |
|---------|--------|---------|-------|-------|-------------|----------|
| 6 bytes | 6 bytes| 2 bytes | 4 bits| 4 bits| 45–109 bytes| 4 bytes  |

- Os quadros têm de 64 a 128 bytes. Quando há menos de 45 bytes de dados, o resto é preenchido com zeros e o campo `tamanho` indica quantos bytes são válidos.
- A detecção de erro usa **paridade vertical de 32 bits** (par). Se a paridade não bate, o receptor responde com NACK.
- A sequência tem 4 bits (0–15) e volta a 0 depois do 15.
- O timeout é de 500 ms. A mensagem é retransmitida em caso de timeout ou NACK, até 10 tentativas.

**Tipos de mensagem:** 0 ACK · 1 NACK · 2 erro · 3 cd · 4 ls · 5 get · 6 put · 8 OK · 9 fim · 13 dados · 14 tamanho do arquivo · 15 texto para mostrar na tela

**Códigos de erro:** 0 não existe · 1 sem permissão · 2 sem espaço · 3 não é diretório · 4 não é arquivo regular · 5 outros

## Organização do código

| Arquivo                      | Conteúdo                                                  |
|------------------------------|-----------------------------------------------------------|
| `protocolo.c` / `.h`         | formato do quadro, montagem/desmontagem e paridade        |
| `conexao.c` / `.h`           | RAW socket, timeout, retransmissão e para-e-espera        |
| `util.c` / `.h`              | funções auxiliares                                        |
| `cliente.c`                  | interface de comandos do cliente                          |
| `servidor.c`                 | tratamento dos comandos no servidor                       |
| `relatorio.pdf` / `.html`    | relatório com as escolhas feitas durante o desenvolvimento |

## Testes

Antes de usar o cabo, os testes rodaram em uma única máquina com um par de interfaces virtuais (veth). O `tc netem` simulou perda (10%), corrupção (5%), duplicação (20%) e atraso com reordenação (400 ± 200 ms). Os arquivos transferidos foram comparados com `cmp`.
