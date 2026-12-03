#include <time.h>

#include "ecommerce.h"
#include "arvore_produtos.h"
#include "hash_acessos.h"
#include "leitura.h"
#include "timer.h"

/* o que uma insercao ou remocao pede dos indices de memoria */
typedef enum {
  ATU_NENHUMA,
  ATU_RECRIAR,
  ATU_INSERIR,
  ATU_REMOVER
} TipoAtualizacao;

/* chave: id do produto (arvore) ou produto do acesso (hash); ref: onde o
   registro esta */
typedef struct {
  TipoAtualizacao tipo;
  int chave;
  Referencia ref;
} Atualizacao;

static Atualizacao atualizacao(TipoAtualizacao tipo, int chave, Referencia ref) {
  Atualizacao u = {tipo, chave, ref};
  return u;
}

/* ---------- entrada do usuario ---------- */

static int ler_texto(const char *rotulo, char *destino, int tam) {
  char buffer[256];
  size_t len;

  printf("%s", rotulo);
  fflush(stdout);
  if (fgets(buffer, sizeof(buffer), stdin) == NULL) return 0;

  /* o PowerShell poe um BOM UTF-8 no inicio da entrada redirecionada */
  if ((unsigned char)buffer[0] == 0xEF && (unsigned char)buffer[1] == 0xBB &&
      (unsigned char)buffer[2] == 0xBF)
    memmove(buffer, buffer + 3, strlen(buffer + 3) + 1);

  buffer[strcspn(buffer, "\r\n")] = '\0';
  if (buffer[0] == '\0') return 0;

  len = strlen(buffer);
  if (len > (size_t)tam - 1) len = (size_t)tam - 1;
  memcpy(destino, buffer, len);
  destino[len] = '\0';
  return 1;
}

static int ler_inteiro(const char *rotulo, int *v) {
  char entrada[32];
  char *fim;
  long x;

  if (!ler_texto(rotulo, entrada, sizeof(entrada))) return 0;
  x = strtol(entrada, &fim, 10);
  if (fim == entrada || *fim != '\0') return 0;
  *v = (int)x;
  return 1;
}

/* ---------- listagem ---------- */

static void listar_produtos(FILE *f, int total) {
  Produto p;
  int inicio, quantos;

  if (!ler_inteiro("registro inicial: ", &inicio)) return;
  if (!ler_inteiro("quantos: ", &quantos)) return;

  if (inicio < 0) inicio = 0;
  if (inicio + quantos > total) quantos = total - inicio;

  for (int i = inicio; i < inicio + quantos; i++) {
    if (!ler_produto(f, i, &p)) return;
    imprimir_em(ref_principal(i), &p);
  }
}

static void listar_extensao(BaseProdutos *b) {
  Produto p;

  printf("  %d de %d slots usados na extensao\n", b->total_ext, MAX_EXTENSAO);
  for (int i = 0; i < b->total_ext; i++) {
    if (!ler_produto(b->ext, i, &p)) return;
    imprimir_em(ref_extensao(i), &p);
  }
}

/* ---------- consulta ---------- */

static void buscar_pelo_indice(BaseProdutos *b) {
  Produto p;
  Percurso r;
  int id, achou;

  if (!ler_inteiro("id do produto: ", &id)) return;
  MEDIR("busca pelo indice parcial", achou = buscar_produto(b, id, 1, &p, &r));
  if (achou < 0) {
    printf("  cadeia invalida\n");
    return;
  }
  if (r.bloco < 0) {
    printf("  %d comparacoes no indice: o id e menor que a primeira cabeca, nao existe\n", r.comp_indice);
    return;
  }
  printf("  indice: %d comparacoes, bloco %d; cadeia: %d registros lidos\n", r.comp_indice, r.bloco, r.lidos);
  if (!achou) {
    printf("  nao esta na cadeia\n");
    return;
  }
  if (p.ativo != '1') printf("  mas o produto foi removido\n");
  imprimir_em(r.atual, &p);
}

static void imprimir_cadeia(BaseProdutos *b) {
  Produto p;
  Referencia atual;
  int bloco, passos = 0, limite = b->total + b->total_ext;

  if (!ler_inteiro("bloco (entrada do indice): ", &bloco)) return;
  if (bloco < 0 || bloco >= b->ind.quantidade_entradas) {
    printf("  bloco invalido\n");
    return;
  }
  atual = ref_principal_offset(b->ind.entradas[bloco].offset);
  while (!ref_eh_fim(atual)) {
    if (passos++ >= limite || !ler_registro(b, atual, &p)) {
      printf("  cadeia invalida\n");
      return;
    }
    imprimir_em(atual, &p);
    atual = p.elo;
  }
}

/* ---------- insercao e remocao ---------- */

static int ler_produto_novo(Produto *p) {
  char entrada[TAM_CATEGORIA + 1];
  int id;

  if (!ler_inteiro("id do produto: ", &id) || id <= 0) return 0;
  memset(p, 0, sizeof(*p));
  p->id = id;
  if (!ler_texto("preco (ex. 129.90): ", entrada, sizeof(entrada))) return 0;
  p->preco = (int)(strtod(entrada, NULL) * 100.0 + 0.5);
  if (!ler_texto("marca: ", entrada, TAM_MARCA + 1)) entrada[0] = '\0';
  preencher_texto(p->marca, TAM_MARCA, entrada);
  if (!ler_texto("categoria: ", entrada, sizeof(entrada))) entrada[0] = '\0';
  preencher_texto(p->categoria, TAM_CATEGORIA, entrada);
  p->elo = ref_fim();
  p->ativo = '1';
  p->fim = '\n';
  return 1;
}

/* a insercao na extensao atualiza o indice de memoria sem recria-lo; nos demais
   casos que mudam a base (cabeca, base vazia, regeneracao) ele e recriado */
static Atualizacao menu_inserir(BaseProdutos *b) {
  Produto p;
  int r, regenerou;
  Atualizacao nenhuma = atualizacao(ATU_NENHUMA, 0, ref_fim());
  Atualizacao recriar = atualizacao(ATU_RECRIAR, 0, ref_fim());

  if (!ler_produto_novo(&p)) {
    printf("  entrada invalida\n");
    return nenhuma;
  }
  MEDIR("inserir produto", r = inserir_produto(b, &p, &regenerou));
  if (regenerou) printf("  extensao cheia: base reorganizada com %d produtos\n", b->total);

  switch (r) {
    case INS_DUPLICADO:
      printf("  o produto %d ja existe\n", p.id);
      return regenerou ? recriar : nenhuma;
    case INS_RESERVADO:
      printf("  o id %d pertence a um produto removido e continua reservado ate a reorganizacao\n", p.id);
      return regenerou ? recriar : nenhuma;
    case INS_NA_EXTENSAO:
      printf("  inserido na extensao (%d/%d) e ligado a cadeia\n", b->total_ext, MAX_EXTENSAO);
      return regenerou ? recriar : atualizacao(ATU_INSERIR, p.id, ref_extensao(b->total_ext - 1));
    case INS_NA_CABECA:
      printf("  id menor que a primeira cabeca: o novo registro ficou na posicao da cabeca e o\n"
             "  antigo foi para a extensao (%d/%d)\n", b->total_ext, MAX_EXTENSAO);
      return recriar;
    case INS_BASE_VAZIA:
      printf("  inserido como unico registro da base\n");
      return recriar;
    default:
      printf("  erro ao inserir\n");
      return regenerou ? recriar : nenhuma;
  }
}

static Atualizacao menu_remover(BaseProdutos *b) {
  int id, r;

  if (!ler_inteiro("id do produto: ", &id)) return atualizacao(ATU_NENHUMA, 0, ref_fim());
  MEDIR("remover produto", r = remover_produto(b, id));
  if (r < 0) { printf("  erro ao remover\n"); return atualizacao(ATU_NENHUMA, 0, ref_fim()); }
  if (r == 0) {
    printf("  o produto %d nao existe ou ja foi removido\n", id);
    return atualizacao(ATU_NENHUMA, 0, ref_fim());
  }
  printf("  produto %d marcado como removido\n", id);
  return atualizacao(ATU_REMOVER, id, ref_fim());
}

/* ---------- busca binaria direto no arquivo ---------- */

static void buscar_produto_binaria(BaseProdutos *b) {
  Produto p;
  Referencia ref;
  int id, achou, leituras;

  if (!ler_inteiro("id do produto: ", &id)) return;
  MEDIR("pesquisa binaria no arquivo", achou = buscar_binaria_produto(b, id, &p, &ref, &leituras));
  if (achou < 0) {
    printf("  erro de leitura\n");
    return;
  }
  printf("  %d registros lidos (binaria no principal + extensao em sequencia)\n", leituras);
  if (!achou) {
    printf("  nao encontrado\n");
    return;
  }
  if (p.ativo != '1') printf("  mas o produto foi removido\n");
  imprimir_em(ref, &p);
}

static void buscar_acesso_binaria(BaseAcessos *b) {
  Acesso a;
  Referencia ref;
  int id, achou, leituras;

  if (!ler_inteiro("id do acesso: ", &id)) return;
  MEDIR("pesquisa binaria no arquivo", achou = buscar_binaria_acesso(b, id, &a, &ref, &leituras));
  if (achou < 0) {
    printf("  erro de leitura\n");
    return;
  }
  printf("  %d registros lidos (binaria no principal + extensao em sequencia)\n", leituras);
  if (!achou) {
    printf("  nao encontrado\n");
    return;
  }
  if (a.ativo != '1') printf("  mas o acesso foi removido\n");
  imprimir_acesso_em(ref, &a);
}

/* ---------- acessos ---------- */

static void listar_acessos(FILE *f, int total) {
  Acesso a;
  int inicio, quantos;

  if (!ler_inteiro("registro inicial: ", &inicio)) return;
  if (!ler_inteiro("quantos: ", &quantos)) return;

  if (inicio < 0) inicio = 0;
  if (inicio + quantos > total) quantos = total - inicio;

  for (int i = inicio; i < inicio + quantos; i++) {
    if (!ler_acesso(f, i, &a)) return;
    imprimir_acesso_em(ref_acesso(i), &a);
  }
}

static void listar_extensao_acessos(BaseAcessos *b) {
  Acesso a;

  printf("  %d de %d slots usados na extensao\n", b->total_ext, MAX_EXTENSAO);
  for (int i = 0; i < b->total_ext; i++) {
    if (!ler_acesso(b->ext, i, &a)) return;
    imprimir_acesso_em(ref_acesso_ext(i), &a);
  }
}

static void buscar_acesso_pelo_indice(BaseAcessos *b) {
  Acesso a;
  Percurso r;
  int id, achou;

  if (!ler_inteiro("id do acesso: ", &id)) return;
  MEDIR("busca pelo indice parcial", achou = buscar_acesso(b, id, 1, &a, &r));
  if (achou < 0) {
    printf("  cadeia invalida\n");
    return;
  }
  if (r.bloco < 0) {
    printf("  %d comparacoes no indice: o id e menor que a primeira cabeca, nao existe\n", r.comp_indice);
    return;
  }
  printf("  indice: %d comparacoes, bloco %d; cadeia: %d registros lidos\n", r.comp_indice, r.bloco, r.lidos);
  if (!achou) {
    printf("  nao esta na cadeia\n");
    return;
  }
  if (a.ativo != '1') printf("  mas o acesso foi removido\n");
  imprimir_acesso_em(r.atual, &a);
}

static void imprimir_cadeia_acessos(BaseAcessos *b) {
  Acesso a;
  Referencia atual;
  int bloco, passos = 0, limite = b->total + b->total_ext;

  if (!ler_inteiro("bloco (entrada do indice): ", &bloco)) return;
  if (bloco < 0 || bloco >= b->ind.quantidade_entradas) {
    printf("  bloco invalido\n");
    return;
  }
  atual = ref_principal_offset(b->ind.entradas[bloco].offset);
  while (!ref_eh_fim(atual)) {
    if (passos++ >= limite || !ler_registro_acesso(b, atual, &a)) {
      printf("  cadeia invalida\n");
      return;
    }
    imprimir_acesso_em(atual, &a);
    atual = a.elo;
  }
}

/* o produto tem de existir; preco e hora em branco viram o preco atual do
   produto e a hora de agora */
static int ler_acesso_novo(BaseProdutos *bp, BaseAcessos *ba, Acesso *a) {
  char entrada[TAM_HORA + 1];
  Produto p;
  Percurso r;
  time_t agora;
  int id;

  memset(a, 0, sizeof(*a));
  a->id = proximo_id_acesso(ba);
  if (a->id < 0) return 0;

  if (!ler_inteiro("id do produto: ", &a->produto)) return 0;
  if (buscar_produto(bp, a->produto, 0, &p, &r) != 1) {
    printf("  o produto %d nao existe\n", a->produto);
    return 0;
  }
  if (!ler_inteiro("id do usuario: ", &id) || id <= 0) return 0;
  a->usuario = id;

  if (!ler_texto("tipo (view, cart, purchase): ", entrada, sizeof(entrada))) return 0;
  if (strcmp(entrada, "view") != 0 && strcmp(entrada, "cart") != 0 && strcmp(entrada, "purchase") != 0)
    return 0;
  preencher_texto(a->tipo, TAM_TIPO, entrada);

  if (ler_texto("preco (em branco = preco do produto): ", entrada, sizeof(entrada)))
    a->preco = (int)(strtod(entrada, NULL) * 100.0 + 0.5);
  else
    a->preco = p.preco;

  if (!ler_texto("hora aaaa-mm-dd hh:mm:ss (em branco = agora): ", entrada, sizeof(entrada))) {
    agora = time(NULL);
    strftime(entrada, sizeof(entrada), "%Y-%m-%d %H:%M:%S", localtime(&agora));
  }
  preencher_texto(a->hora, TAM_HORA, entrada);

  a->elo = ref_fim();
  a->ativo = '1';
  a->fim = '\n';
  return 1;
}

static Atualizacao menu_inserir_acesso(BaseProdutos *bp, BaseAcessos *ba) {
  Acesso a;
  int r, regenerou;
  Atualizacao nenhuma = atualizacao(ATU_NENHUMA, 0, ref_fim());
  Atualizacao recriar = atualizacao(ATU_RECRIAR, 0, ref_fim());

  if (!ler_acesso_novo(bp, ba, &a)) {
    printf("  entrada invalida\n");
    return nenhuma;
  }
  MEDIR("inserir acesso", r = inserir_acesso(ba, &a, &regenerou));
  if (regenerou) printf("  extensao cheia: base reorganizada com %d acessos\n", ba->total);

  switch (r) {
    case INS_NA_EXTENSAO:
      printf("  acesso %d inserido na extensao (%d/%d) e ligado a cadeia do ultimo bloco\n", a.id,
             ba->total_ext, MAX_EXTENSAO);
      return regenerou ? recriar : atualizacao(ATU_INSERIR, a.produto, ref_acesso_ext(ba->total_ext - 1));
    case INS_BASE_VAZIA:
      printf("  acesso %d inserido como unico registro da base\n", a.id);
      return recriar;
    default:
      printf("  erro ao inserir\n");
      return regenerou ? recriar : nenhuma;
  }
}

static Atualizacao menu_remover_acesso(BaseAcessos *b) {
  Acesso a;
  Percurso percurso;
  int id, r, achou;

  if (!ler_inteiro("id do acesso: ", &id)) return atualizacao(ATU_NENHUMA, 0, ref_fim());
  /* a hash guarda o produto e o endereco do acesso: guarda antes de remover */
  achou = buscar_acesso(b, id, 0, &a, &percurso) == 1;
  MEDIR("remover acesso", r = remover_acesso(b, id));
  if (r < 0) { printf("  erro ao remover\n"); return atualizacao(ATU_NENHUMA, 0, ref_fim()); }
  if (r == 0) {
    printf("  o acesso %d nao existe ou ja foi removido\n", id);
    return atualizacao(ATU_NENHUMA, 0, ref_fim());
  }
  printf("  acesso %d marcado como removido\n", id);
  return achou ? atualizacao(ATU_REMOVER, a.produto, percurso.atual)
               : atualizacao(ATU_RECRIAR, 0, ref_fim());
}

/* ---------- indices de memoria: tempos ---------- */

/* cada consulta e repetida e o tempo mostrado e a media, porque uma execucao
   so leva poucos microssegundos */
#define REPETICOES 100
#define REPETICOES_VARREDURA 3

static void mostrar_duracao(const char *rotulo, int64_t ns) {
  char texto[32];

  formatar_duracao(ns, texto, sizeof texto);
  printf("    %-18s %10s", rotulo, texto);
}

/* ---------- arvore B+ de produtos ---------- */

static int reconstruir_arvore(BaseProdutos *b, IndiceArvoreProdutos **atual) {
  size_t tempo_us = 0, quantidade = 0, ordem;
  IndiceArvoreProdutos *nova = criar_arvore_produtos(b, &tempo_us, &quantidade);

  if (!nova) {
    printf("  falha ao construir a arvore B+ de produtos\n");
    return 0;
  }
  destruir_arvore_produtos(*atual);
  *atual = nova;
  ordem = ordem_arvore_produtos(nova);
  printf("  arvore B+ construida: %zu produtos ativos, ordem %zu (ate %zu chaves por no), altura %zu\n",
         quantidade, ordem, 2 * ordem - 1, altura_arvore_produtos(nova));
  imprimir_tempo("construir arvore B+", (int64_t)tempo_us * 1000);
  return 1;
}

/* le o mesmo produto pelo indice parcial, pela pesquisa binaria e pela B+ */
static void comparar_indice_arvore(BaseProdutos *b, const IndiceArvoreProdutos *arvore) {
  if (!arvore) {
    printf("  arvore B+ indisponivel\n");
    return;
  }

  printf("\n  informe ate cinco ids de produto; cada leitura e repetida %d vezes\n"
         "  e o tempo e a media (todas leem o registro do arquivo)\n\n", REPETICOES);

  for (int i = 0; i < 5; ++i) {
    int id;
    Produto p;
    ResultadoLeitura parcial = {0}, binaria = {0}, da_arvore = {0};
    int64_t soma_parcial = 0, soma_binaria = 0, soma_arvore = 0;

    if (!ler_inteiro("  id do produto (entrada vazia para encerrar): ", &id))
      break;

    for (int r = 0; r < REPETICOES; ++r) {
      parcial = ler_produto_por_indice_parcial(b, id, &p);
      soma_parcial += parcial.ns;
      binaria = ler_produto_por_busca_binaria(b, id, &p);
      soma_binaria += binaria.ns;
      da_arvore = ler_produto_por_arvore(b, arvore, id, &p);
      soma_arvore += da_arvore.ns;
    }

    printf("\n  produto %d: %s\n", id, da_arvore.achou == 1 ? "encontrado" : "nao encontrado");
    mostrar_duracao("indice parcial:", soma_parcial / REPETICOES);
    printf("  %ld comparacoes no indice, %ld registros lidos\n", parcial.comparacoes,
           parcial.registros_lidos);
    mostrar_duracao("pesquisa binaria:", soma_binaria / REPETICOES);
    printf("  %ld registros lidos\n", binaria.registros_lidos);
    mostrar_duracao("arvore B+:", soma_arvore / REPETICOES);
    printf("  %ld comparacoes, %ld registro(s) lido(s)\n", da_arvore.comparacoes,
           da_arvore.registros_lidos);
    if (parcial.achou != da_arvore.achou || binaria.achou != da_arvore.achou)
      printf("    AVISO: resultados divergentes (parcial=%d, binaria=%d, arvore=%d)\n", parcial.achou,
             binaria.achou, da_arvore.achou);
  }
}

/* ---------- hash de acessos por produto ---------- */

static int reconstruir_hash(BaseAcessos *base, HashAcessos **hash_atual) {
  size_t tempo_us = 0, quantidade = 0, buckets = 0;
  size_t colisoes = 0, maior_lista = 0;
  HashAcessos *novo = criar_hash_acessos(base, &tempo_us, &quantidade,
                                         &buckets, &colisoes, &maior_lista);
  if (!novo) {
    printf("  falha ao construir o indice hash de acessos\n");
    return 0;
  }

  destruir_hash_acessos(*hash_atual);
  *hash_atual = novo;
  printf("  hash construida: %zu acessos ativos, %zu buckets, %zu colisoes, maior lista %zu\n",
         quantidade, buckets, colisoes, maior_lista);
  imprimir_tempo("construir hash", (int64_t)tempo_us * 1000);
  return 1;
}

static void atualizar_arvore(BaseProdutos *b, IndiceArvoreProdutos **arvore, Atualizacao u) {
  int ok = 1;

  switch (u.tipo) {
    case ATU_NENHUMA:
      return;
    case ATU_INSERIR:
      MEDIR("atualizar arvore B+ (insercao incremental)", ok = inserir_arvore_produtos(*arvore, u.chave, u.ref));
      break;
    case ATU_REMOVER:
      MEDIR("atualizar arvore B+ (remocao incremental)", ok = remover_arvore_produtos(*arvore, u.chave));
      break;
    case ATU_RECRIAR:
      ok = 0;
      break;
  }
  if (!ok) reconstruir_arvore(b, arvore);
}

static void atualizar_hash(BaseAcessos *b, HashAcessos **hash, Atualizacao u) {
  int ok = 1;

  switch (u.tipo) {
    case ATU_NENHUMA:
      return;
    case ATU_INSERIR:
      MEDIR("atualizar hash (insercao incremental)", inserir_hash_acessos(*hash, u.chave, u.ref));
      break;
    case ATU_REMOVER:
      MEDIR("atualizar hash (remocao incremental)", ok = remover_hash_acessos(*hash, u.chave, u.ref));
      break;
    case ATU_RECRIAR:
      ok = 0;
      break;
  }
  if (!ok) reconstruir_hash(b, hash);
}

static void comparar_hash_com_varredura(BaseAcessos *base, const HashAcessos *hash) {
  if (!hash) {
    printf("  indice hash indisponivel\n");
    return;
  }

  printf("\n  informe ate cinco ids de produto; a hash e repetida %d vezes e a busca\n"
         "  exaustiva %d vezes, e o tempo e a media (as duas leem os acessos do arquivo)\n\n",
         REPETICOES, REPETICOES_VARREDURA);

  for (int consulta = 0; consulta < 5; ++consulta) {
    int produto;
    long achados_hash = 0, achados_varredura = 0;
    ResultadoLeitura por_hash = {0}, por_varredura = {0};
    int64_t soma_hash = 0, soma_varredura = 0;

    if (!ler_inteiro("  id do produto (entrada vazia para encerrar): ", &produto))
      break;

    for (int r = 0; r < REPETICOES && por_hash.achou >= 0; ++r) {
      por_hash = ler_acessos_por_hash(base, hash, produto, &achados_hash);
      soma_hash += por_hash.ns;
    }
    for (int r = 0; r < REPETICOES_VARREDURA && por_varredura.achou >= 0; ++r) {
      por_varredura = ler_acessos_por_varredura(base, produto, &achados_varredura);
      soma_varredura += por_varredura.ns;
    }

    if (por_hash.achou < 0 || por_varredura.achou < 0) {
      printf("  erro de leitura\n");
      continue;
    }
    printf("\n  produto %d: %ld acesso(s)\n", produto, achados_hash);
    mostrar_duracao("hash:", soma_hash / REPETICOES);
    printf("  %ld comparacoes na lista do bucket, %ld registros lidos\n", por_hash.comparacoes,
           por_hash.registros_lidos);
    mostrar_duracao("busca exaustiva:", soma_varredura / REPETICOES_VARREDURA);
    printf("  %ld registros lidos\n", por_varredura.registros_lidos);
    if (achados_hash != achados_varredura)
      printf("    AVISO: resultados divergentes (hash=%ld, exaustiva=%ld)\n", achados_hash,
             achados_varredura);
  }
}

/* ---------- compactacao ---------- */

static void mostrar_estatistica(const EstatisticaPqno *e) {
  printf("  %d produtos, %d marcas e %d categorias no dicionario\n", e->registros, e->tokens_marca,
         e->tokens_categoria);
  printf("  produtos.bin: %" PRId64 " bytes  |  %s: %" PRId64 " bytes  |  razao %.1f%%\n",
         e->bytes_originais, ARQ_PQNO, e->bytes_compactados,
         e->bytes_originais ? 100.0 * (double)e->bytes_compactados / (double)e->bytes_originais : 0.0);
}

static void menu_compactar(BaseProdutos *b) {
  EstatisticaPqno est = {0};
  Cronometro c;
  int ok;

  cronometro_iniciar(&c);
  ok = compactar_produtos(b, ARQ_PQNO, &est);
  if (!ok) {
    printf("  erro ao compactar\n");
    return;
  }
  imprimir_tempo("compactar produtos", cronometro_ns(&c));
  mostrar_estatistica(&est);
}

/* devolve 1 se produtos.bin foi sobrescrito */
static int menu_descompactar(BaseProdutos *b) {
  EstatisticaPqno est = {0};
  Cronometro c;
  int ok;

  cronometro_iniciar(&c);
  ok = descompactar_produtos(b, ARQ_PQNO, &est);
  if (!ok) {
    printf("  erro ao descompactar, produtos.bin foi mantido\n");
    return 0;
  }
  imprimir_tempo("descompactar e sobrescrever produtos.bin", cronometro_ns(&c));
  mostrar_estatistica(&est);
  return 1;
}

/* ---------- menu ---------- */

static const char *OPCOES[] = {
    "sair",
    "listar faixa de produtos do arquivo principal",
    "listar area de extensao",
    "buscar produto pelo indice esparso",
    "imprimir indice esparso",
    "imprimir cadeia de um bloco",
    "inserir produto",
    "remover produto",
    "regenerar (percorre as cadeias, descarta removidos, refaz elos e indice)",
    "pesquisa binaria direto no arquivo de produtos",
    "listar faixa de acessos do arquivo principal",
    "listar area de extensao de acessos",
    "buscar acesso pelo indice esparso",
    "pesquisa binaria direto no arquivo de acessos",
    "imprimir indice esparso de acessos",
    "imprimir cadeia de um bloco de acessos",
    "inserir acesso",
    "remover acesso",
    "regenerar acessos",
    "consulta: marca mais vendida",
    "consulta: taxa de conversao de um produto",
    "consulta: faturamento por categoria",
    "comparar indice parcial com arvore B+ (ate 5 buscas por id)",
    "comparar hash com busca exaustiva (ate 5 buscas por produto de acessos)",
    "recriar arvore B+ e hash e mostrar os tempos",
    "compactar produtos (Huffman por campo) em produtos.pqno",
    "descompactar produtos.pqno e sobrescrever produtos.bin",
};
#define N_OPCOES (int)(sizeof(OPCOES) / sizeof(OPCOES[0]))

static void menu(void) {
  printf("\n");
  for (int i = 1; i < N_OPCOES; i++) printf("%d - %s\n", i, OPCOES[i]);
  printf("0 - %s\n", OPCOES[0]);
}

static int ler_opcao(void) {
  char linha[32];
  char *fim;
  long opcao;

  if (!ler_texto("opcao: ", linha, sizeof(linha))) return 0;
  opcao = strtol(linha, &fim, 10);
  if (fim == linha || *fim != '\0' || opcao < 0 || opcao >= N_OPCOES) return -1;
  return (int)opcao;
}

static void resumir(const BaseProdutos *b) {
  printf("%s: %d produtos de %d bytes, %d/%d na extensao\n", ARQ_PRODUTOS, b->total,
         (int)sizeof(Produto), b->total_ext, MAX_EXTENSAO);
  printf("%s: %d entradas, uma a cada %d registros\n", IDX_PRODUTOS, b->ind.quantidade_entradas,
         b->ind.span);
}

static void resumir_acessos(const BaseAcessos *b) {
  printf("%s: %d acessos de %d bytes, %d/%d na extensao\n", ARQ_ACESSOS, b->total,
         (int)sizeof(Acesso), b->total_ext, MAX_EXTENSAO);
  printf("%s: %d entradas, uma a cada %d registros\n", IDX_ACESSOS, b->ind.quantidade_entradas,
         b->ind.span);
}

int main(void) {
  BaseProdutos b = {0};
  BaseAcessos ba = {0};
  HashAcessos *hash_acessos = NULL;
  IndiceArvoreProdutos *arvore = NULL;
  int opcao, id, resultado;

  MEDIR("abrir produtos (inclui o indice parcial)", resultado = abrir_base_produtos(&b));
  if (!resultado) return 1;
  MEDIR("abrir acessos (inclui o indice parcial)", resultado = abrir_base_acessos(&ba));
  if (!resultado) {
    fechar_base_produtos(&b);
    return 1;
  }
  resumir(&b);
  resumir_acessos(&ba);
  reconstruir_arvore(&b, &arvore);
  reconstruir_hash(&ba, &hash_acessos);

  while (menu(), (opcao = ler_opcao()) != 0) {
    switch (opcao) {
      case 1:
        listar_produtos(b.dados, b.total);
        break;
      case 2:
        listar_extensao(&b);
        break;
      case 3:
        buscar_pelo_indice(&b);
        break;
      case 4:
        imprimir_indice_produtos(&b.ind);
        break;
      case 5:
        imprimir_cadeia(&b);
        break;
      case 6:
        atualizar_arvore(&b, &arvore, menu_inserir(&b));
        break;
      case 7:
        atualizar_arvore(&b, &arvore, menu_remover(&b));
        break;
      case 8:
        MEDIR("regenerar produtos", resultado = reorganizar_produtos(&b));
        if (resultado < 0) {
          printf("  erro ao regenerar, os arquivos antigos foram mantidos\n");
        } else {
          resumir(&b);
          reconstruir_arvore(&b, &arvore);
        }
        break;
      case 9:
        buscar_produto_binaria(&b);
        break;
      case 10:
        listar_acessos(ba.dados, ba.total);
        break;
      case 11:
        listar_extensao_acessos(&ba);
        break;
      case 12:
        buscar_acesso_pelo_indice(&ba);
        break;
      case 13:
        buscar_acesso_binaria(&ba);
        break;
      case 14:
        imprimir_indice_acessos(&ba.ind);
        break;
      case 15:
        imprimir_cadeia_acessos(&ba);
        break;
      case 16:
        atualizar_hash(&ba, &hash_acessos, menu_inserir_acesso(&b, &ba));
        break;
      case 17:
        atualizar_hash(&ba, &hash_acessos, menu_remover_acesso(&ba));
        break;
      case 18:
        MEDIR("regenerar acessos", resultado = reorganizar_acessos(&ba));
        if (resultado < 0) {
          printf("  erro ao regenerar, os arquivos antigos foram mantidos\n");
        } else {
          resumir_acessos(&ba);
          reconstruir_hash(&ba, &hash_acessos);
        }
        break;
      case 19:
        marca_mais_vendida(&b, &ba);
        break;
      case 20:
        if (ler_inteiro("id do produto: ", &id)) conversao_produto(&b, &ba, id);
        break;
      case 21:
        faturamento_por_categoria(&b, &ba);
        break;
      case 22:
        comparar_indice_arvore(&b, arvore);
        break;
      case 23:
        comparar_hash_com_varredura(&ba, hash_acessos);
        break;
      case 24:
        reconstruir_arvore(&b, &arvore);
        reconstruir_hash(&ba, &hash_acessos);
        break;
      case 25:
        menu_compactar(&b);
        break;
      case 26:
        if (menu_descompactar(&b)) {
          resumir(&b);
          reconstruir_arvore(&b, &arvore);
        }
        break;
      default:
        printf("  opcao invalida\n");
    }
  }

  destruir_arvore_produtos(arvore);
  destruir_hash_acessos(hash_acessos);
  fechar_base_acessos(&ba);
  fechar_base_produtos(&b);
  return 0;
}
