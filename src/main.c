#include <time.h>

#include "ecommerce.h"
#include "arvore_produtos.h"
#include "hash_acessos.h"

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
  achou = buscar_produto(b, id, 1, &p, &r);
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

/* retorna 1 se a base mudou (e os indices de memoria precisam ser refeitos) */
static int menu_inserir(BaseProdutos *b) {
  Produto p;
  int r, regenerou;

  if (!ler_produto_novo(&p)) {
    printf("  entrada invalida\n");
    return 0;
  }
  r = inserir_produto(b, &p, &regenerou);
  if (regenerou) printf("  extensao cheia: base reorganizada com %d produtos\n", b->total);

  switch (r) {
    case INS_DUPLICADO:
      printf("  o produto %d ja existe\n", p.id);
      return regenerou;
    case INS_RESERVADO:
      printf("  o id %d pertence a um produto removido e continua reservado ate a reorganizacao\n", p.id);
      return regenerou;
    case INS_NA_EXTENSAO:
      printf("  inserido na extensao (%d/%d) e ligado a cadeia\n", b->total_ext, MAX_EXTENSAO);
      return 1;
    case INS_NA_CABECA:
      printf("  id menor que a primeira cabeca: o novo registro ficou na posicao da cabeca e o\n"
             "  antigo foi para a extensao (%d/%d)\n", b->total_ext, MAX_EXTENSAO);
      return 1;
    case INS_BASE_VAZIA:
      printf("  inserido como unico registro da base\n");
      return 1;
    default:
      printf("  erro ao inserir\n");
      return regenerou;
  }
}

static int menu_remover(BaseProdutos *b) {
  int id, r;

  if (!ler_inteiro("id do produto: ", &id)) return 0;
  r = remover_produto(b, id);
  if (r < 0) { printf("  erro ao remover\n"); return 0; }
  if (r == 0) { printf("  o produto %d nao existe ou ja foi removido\n", id); return 0; }
  printf("  produto %d marcado como removido\n", id);
  return 1;
}

/* ---------- busca binaria direto no arquivo ---------- */

static void buscar_produto_binaria(BaseProdutos *b) {
  Produto p;
  Referencia ref;
  int id, achou, leituras;

  if (!ler_inteiro("id do produto: ", &id)) return;
  achou = buscar_binaria_produto(b, id, &p, &ref, &leituras);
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
  achou = buscar_binaria_acesso(b, id, &a, &ref, &leituras);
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
  achou = buscar_acesso(b, id, 1, &a, &r);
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

static int menu_inserir_acesso(BaseProdutos *bp, BaseAcessos *ba) {
  Acesso a;
  int r, regenerou;

  if (!ler_acesso_novo(bp, ba, &a)) {
    printf("  entrada invalida\n");
    return 0;
  }
  r = inserir_acesso(ba, &a, &regenerou);
  if (regenerou) printf("  extensao cheia: base reorganizada com %d acessos\n", ba->total);

  switch (r) {
    case INS_NA_EXTENSAO:
      printf("  acesso %d inserido na extensao (%d/%d) e ligado a cadeia do ultimo bloco\n", a.id,
             ba->total_ext, MAX_EXTENSAO);
      return 1;
    case INS_BASE_VAZIA:
      printf("  acesso %d inserido como unico registro da base\n", a.id);
      return 1;
    default:
      printf("  erro ao inserir\n");
      return regenerou;
  }
}

static int menu_remover_acesso(BaseAcessos *b) {
  int id, r;

  if (!ler_inteiro("id do acesso: ", &id)) return 0;
  r = remover_acesso(b, id);
  if (r < 0) { printf("  erro ao remover\n"); return 0; }
  if (r == 0) { printf("  o acesso %d nao existe ou ja foi removido\n", id); return 0; }
  printf("  acesso %d marcado como removido\n", id);
  return 1;
}

/* ---------- indices de memoria: tempos ---------- */

/* cada consulta e repetida e o tempo mostrado e a media, porque uma execucao
   so leva poucos microssegundos e o relogio nao tem precisao para isso */
#define REPETICOES 100
#define REPETICOES_VARREDURA 3

static long long agora_ns(void) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static double media_us(long long inicio, long long fim, int repeticoes) {
  return (double)(fim - inicio) / 1000.0 / repeticoes;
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
  printf("  tempo de construcao da arvore: %.3f ms\n", tempo_us / 1000.0);
  return 1;
}

static void comparar_indice_arvore(BaseProdutos *b, const IndiceArvoreProdutos *arvore) {
  if (!arvore) {
    printf("  arvore B+ indisponivel\n");
    return;
  }

  printf("\n  informe ate cinco ids de produto; cada busca e repetida %d vezes\n"
         "  e o tempo e a media (as duas leem o registro do arquivo)\n\n", REPETICOES);

  for (int i = 0; i < 5; ++i) {
    int id, achou_esparso = 0, achou_arvore = 0;
    Produto produto_esparso, produto_arvore;
    Percurso percurso = {0};
    Referencia referencia = {AREA_NENHUMA, -1};
    size_t comparacoes_arvore = 0;
    long long inicio, fim;
    double tempo_esparso, tempo_arvore;

    if (!ler_inteiro("  id do produto (entrada vazia para encerrar): ", &id))
      break;

    inicio = agora_ns();
    for (int r = 0; r < REPETICOES; ++r)
      achou_esparso = buscar_produto(b, id, 0, &produto_esparso, &percurso);
    fim = agora_ns();
    tempo_esparso = media_us(inicio, fim, REPETICOES);

    inicio = agora_ns();
    for (int r = 0; r < REPETICOES; ++r) {
      achou_arvore = buscar_arvore_produtos(arvore, id, &referencia, &comparacoes_arvore);
      if (achou_arvore) achou_arvore = ler_registro(b, referencia, &produto_arvore);
    }
    fim = agora_ns();
    tempo_arvore = media_us(inicio, fim, REPETICOES);

    printf("\n  produto %d: %s\n", id, achou_arvore ? "encontrado" : "nao encontrado");
    printf("    indice parcial: %9.3f us, %d comparacoes no indice, %d registros lidos\n",
           tempo_esparso, percurso.comp_indice, percurso.lidos);
    printf("    arvore B+:      %9.3f us, %zu comparacoes, %d registro(s) lido(s)\n",
           tempo_arvore, comparacoes_arvore, achou_arvore ? 1 : 0);
    if ((achou_esparso == 1) != (achou_arvore == 1))
      printf("    AVISO: resultados divergentes (parcial=%d, arvore=%d)\n", achou_esparso, achou_arvore);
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
  printf("  tempo de construcao da hash: %.3f ms\n", tempo_us / 1000.0);
  return 1;
}

/* consulta pela hash e le do arquivo cada acesso encontrado.
   retorna quantos acessos leu, ou -1 em erro */
static long consultar_hash(BaseAcessos *base, const HashAcessos *hash, int produto,
                           size_t *comparacoes) {
  Referencia *refs = NULL;
  size_t quantidade = 0;
  Acesso a;

  if (!buscar_hash_acessos(hash, produto, &refs, &quantidade, comparacoes)) return -1;
  for (size_t i = 0; i < quantidade; ++i) {
    if (!ler_registro_acesso(base, refs[i], &a) || a.produto != produto) {
      liberar_refs_hash(refs);
      return -1;
    }
  }
  liberar_refs_hash(refs);
  return (long)quantidade;
}

/* busca exaustiva: le o principal e a extensao inteiros, em sequencia.
   retorna quantos acessos ativos do produto achou, ou -1 em erro */
static long varrer_acessos(BaseAcessos *base, int produto, long *lidos) {
  FILE *arquivos[2] = {base->dados, base->ext};
  int totais[2] = {base->total, base->total_ext};
  long achados = 0;
  Acesso a;

  *lidos = 0;
  for (int k = 0; k < 2; ++k) {
    if (totais[k] == 0) continue;
    if (fseek(arquivos[k], 0, SEEK_SET) != 0) return -1;
    for (int i = 0; i < totais[k]; ++i) {
      if (fread(&a, sizeof(a), 1, arquivos[k]) != 1) return -1;
      ++*lidos;
      if (a.ativo == '1' && a.produto == produto) ++achados;
    }
  }
  return achados;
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
    size_t comparacoes = 0;
    long achados_hash = 0, achados_varredura = 0, lidos = 0;
    long long inicio, fim;
    double tempo_hash, tempo_varredura;

    if (!ler_inteiro("  id do produto (entrada vazia para encerrar): ", &produto))
      break;

    inicio = agora_ns();
    for (int r = 0; r < REPETICOES && achados_hash >= 0; ++r)
      achados_hash = consultar_hash(base, hash, produto, &comparacoes);
    fim = agora_ns();
    tempo_hash = media_us(inicio, fim, REPETICOES);

    inicio = agora_ns();
    for (int r = 0; r < REPETICOES_VARREDURA && achados_varredura >= 0; ++r)
      achados_varredura = varrer_acessos(base, produto, &lidos);
    fim = agora_ns();
    tempo_varredura = media_us(inicio, fim, REPETICOES_VARREDURA);

    if (achados_hash < 0 || achados_varredura < 0) {
      printf("  erro de leitura\n");
      continue;
    }
    printf("\n  produto %d: %ld acesso(s)\n", produto, achados_hash);
    printf("    hash:             %12.3f us, %zu comparacoes na lista do bucket, %ld registros lidos\n",
           tempo_hash, comparacoes, achados_hash);
    printf("    busca exaustiva:  %12.3f us, %ld registros lidos\n", tempo_varredura, lidos);
    if (achados_hash != achados_varredura)
      printf("    AVISO: resultados divergentes (hash=%ld, exaustiva=%ld)\n",
             achados_hash, achados_varredura);
  }
}

/* ---------- compressao ---------- */

#define CSV_PADRAO "dados/2019-Oct-200k.csv"

/* aceita ~/ no inicio do caminho, que o fopen nao expande */
static void menu_comprimir(void) {
  char entrada[256], caminho[512];
  const char *home = getenv("HOME");

  if (!ler_texto("caminho do CSV (em branco = " CSV_PADRAO "): ", entrada, sizeof(entrada)))
    snprintf(entrada, sizeof(entrada), "%s", CSV_PADRAO);
  if (entrada[0] == '~' && entrada[1] == '/' && home != NULL)
    snprintf(caminho, sizeof(caminho), "%s%s", home, entrada + 1);
  else
    snprintf(caminho, sizeof(caminho), "%s", entrada);
  comprimir_csv(caminho);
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
    "comprimir brand e category_code de um CSV do dataset com Huffman (gera .inho)",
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
  int opcao, id;

  if (!abrir_base_produtos(&b)) return 1;
  if (!abrir_base_acessos(&ba)) {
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
        if (menu_inserir(&b)) reconstruir_arvore(&b, &arvore);
        break;
      case 7:
        if (menu_remover(&b)) reconstruir_arvore(&b, &arvore);
        break;
      case 8:
        if (reorganizar_produtos(&b) < 0) {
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
        if (menu_inserir_acesso(&b, &ba)) reconstruir_hash(&ba, &hash_acessos);
        break;
      case 17:
        if (menu_remover_acesso(&ba)) reconstruir_hash(&ba, &hash_acessos);
        break;
      case 18:
        if (reorganizar_acessos(&ba) < 0) {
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
        menu_comprimir();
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
