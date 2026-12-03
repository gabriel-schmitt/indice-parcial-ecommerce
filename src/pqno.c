#include "ecommerce.h"

/*
 * Formato .pqno: copia compactada de produtos.bin.
 *
 * Os campos numericos (id, preco) sao gravados como estao. Os campos de texto
 * (marca, categoria) sao codificados com Huffman canonico, em que cada simbolo
 * e o valor inteiro do campo (sem os espacos finais), nao um caractere. Cada
 * campo de texto tem o seu proprio dicionario.
 *
 *   cabecalho : "PQNO", versao, registros, tamanho do registro, span
 *               (uint32 na ordem de bytes da maquina)
 *   dicionario: para marca e depois categoria: quantidade de simbolos e, para
 *               cada um (em ordem alfabetica), tamanho do texto, texto e
 *               tamanho do codigo em bits. Os codigos saem so dos tamanhos.
 *   registros : fluxo de bits; por registro, id (32 bits), preco (32 bits),
 *               codigo da marca e codigo da categoria.
 *
 * Entram so os produtos ativos, em ordem de id. A descompactacao regrava
 * produtos.bin ordenado, com os elos refeitos, e esvazia a extensao.
 */

#define VERSAO_PQNO 1
#define MAX_BITS 32

typedef struct {
  int id;
  int preco;
  char marca[TAM_MARCA + 1];
  char categoria[TAM_CATEGORIA + 1];
} Reg;

typedef struct {
  char texto[TAM_CATEGORIA + 1];
  uint64_t freq;
  uint8_t bits;
  uint32_t codigo;
} Token;

typedef struct {
  int n;
  Token *tokens;
} Campo;

/* ---------- fluxo de bits ---------- */

typedef struct {
  FILE *f;
  uint64_t acc;
  int nbits;
  int erro;
} Escritor;

static void escrever_bits(Escritor *w, uint32_t valor, int n) {
  w->acc = (w->acc << n) | (n == 32 ? valor : (valor & ((1u << n) - 1)));
  w->nbits += n;
  while (w->nbits >= 8) {
    if (fputc((int)((w->acc >> (w->nbits - 8)) & 0xFF), w->f) == EOF) w->erro = 1;
    w->nbits -= 8;
  }
}

static void descarregar_bits(Escritor *w) {
  if (w->nbits > 0) escrever_bits(w, 0, 8 - w->nbits);
}

typedef struct {
  FILE *f;
  int atual;
  int nbits;
  int erro;
} Leitor;

static int ler_bit(Leitor *r) {
  if (r->nbits == 0) {
    r->atual = fgetc(r->f);
    if (r->atual == EOF) {
      r->erro = 1;
      return 0;
    }
    r->nbits = 8;
  }
  return (r->atual >> --r->nbits) & 1;
}

static uint32_t ler_bits(Leitor *r, int n) {
  uint32_t v = 0;

  for (int i = 0; i < n; i++) v = (v << 1) | (uint32_t)ler_bit(r);
  return v;
}

/* ---------- huffman canonico ---------- */

static int cmp_texto(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static int cmp_token(const void *a, const void *b) {
  return strcmp(((const Token *)a)->texto, ((const Token *)b)->texto);
}

static const Token *g_pesos;

static int cmp_peso(const void *a, const void *b) {
  uint64_t x = g_pesos[*(const int *)a].freq, y = g_pesos[*(const int *)b].freq;
  return (x > y) - (x < y);
}

/* tamanho do codigo de cada simbolo: arvore de Huffman montada com duas filas
   (folhas ordenadas por frequencia e nos internos, que saem em ordem crescente) */
static int calcular_tamanhos(Campo *c) {
  int n = c->n, total = 2 * n - 1;
  int *ordem, *pai, *profundidade, proximo_folha = 0, proximo_interno, criados;
  uint64_t *peso;

  if (n == 1) {
    c->tokens[0].bits = 1;
    return 1;
  }
  ordem = malloc((size_t)n * sizeof(int));
  pai = malloc((size_t)total * sizeof(int));
  profundidade = malloc((size_t)total * sizeof(int));
  peso = malloc((size_t)total * sizeof(uint64_t));
  if (!ordem || !pai || !profundidade || !peso) {
    free(ordem); free(pai); free(profundidade); free(peso);
    return 0;
  }
  for (int i = 0; i < n; i++) ordem[i] = i;
  g_pesos = c->tokens;
  qsort(ordem, (size_t)n, sizeof(int), cmp_peso);
  for (int i = 0; i < n; i++) peso[i] = c->tokens[ordem[i]].freq;

  proximo_interno = n;
  criados = n;
  for (int k = 0; k < n - 1; k++) {
    int escolhido[2];

    for (int j = 0; j < 2; j++) {
      if (proximo_folha < n &&
          (proximo_interno >= criados || peso[proximo_folha] <= peso[proximo_interno]))
        escolhido[j] = proximo_folha++;
      else
        escolhido[j] = proximo_interno++;
    }
    pai[escolhido[0]] = pai[escolhido[1]] = criados;
    peso[criados] = peso[escolhido[0]] + peso[escolhido[1]];
    criados++;
  }
  profundidade[total - 1] = 0;
  for (int i = total - 2; i >= 0; i--) profundidade[i] = profundidade[pai[i]] + 1;

  {
    int ok = 1;

    for (int i = 0; i < n; i++) {
      if (profundidade[i] > MAX_BITS) ok = 0;
      c->tokens[ordem[i]].bits = (uint8_t)profundidade[i];
    }
    free(ordem); free(pai); free(profundidade); free(peso);
    return ok;
  }
}

/* codigos canonicos: dentro de cada tamanho, na ordem dos simbolos */
static void atribuir_codigos(Campo *c) {
  uint32_t proximo[MAX_BITS + 2] = {0};
  int quantos[MAX_BITS + 2] = {0};
  uint32_t codigo = 0;

  for (int i = 0; i < c->n; i++) quantos[c->tokens[i].bits]++;
  for (int b = 1; b <= MAX_BITS; b++) {
    codigo = (codigo + (uint32_t)quantos[b - 1]) << 1;
    proximo[b] = codigo;
    quantos[0] = 0;
  }
  for (int i = 0; i < c->n; i++) c->tokens[i].codigo = proximo[c->tokens[i].bits]++;
}

static void aparar(char *texto, int tam) {
  int len = tam;

  while (len > 0 && texto[len - 1] == ' ') len--;
  texto[len] = '\0';
}

static int montar_campo(Campo *c, const Reg *regs, int n, size_t deslocamento) {
  const char **ponteiros = malloc((size_t)(n > 0 ? n : 1) * sizeof(char *));
  int distintos = 0;

  c->n = 0;
  c->tokens = NULL;
  if (!ponteiros) return 0;
  for (int i = 0; i < n; i++) ponteiros[i] = (const char *)regs + (size_t)i * sizeof(Reg) + deslocamento;
  qsort(ponteiros, (size_t)n, sizeof(char *), cmp_texto);
  for (int i = 0; i < n; i++)
    if (i == 0 || strcmp(ponteiros[i], ponteiros[i - 1]) != 0) distintos++;

  c->tokens = calloc((size_t)(distintos > 0 ? distintos : 1), sizeof(Token));
  if (!c->tokens) {
    free(ponteiros);
    return 0;
  }
  for (int i = 0; i < n; i++) {
    if (i == 0 || strcmp(ponteiros[i], ponteiros[i - 1]) != 0) {
      strcpy(c->tokens[c->n].texto, ponteiros[i]);
      c->n++;
    }
    c->tokens[c->n - 1].freq++;
  }
  free(ponteiros);
  if (c->n == 0) return 1;
  if (!calcular_tamanhos(c)) return 0;
  atribuir_codigos(c);
  return 1;
}

/* ---------- compactar ---------- */

typedef struct {
  Reg *regs;
  int n;
  int capacidade;
} Coleta;

static int coletar(const Produto *p, void *ctx) {
  Coleta *c = ctx;
  Reg *r;

  if (c->n == c->capacidade) {
    int nova = c->capacidade ? c->capacidade * 2 : 4096;
    Reg *novo = realloc(c->regs, (size_t)nova * sizeof(Reg));

    if (!novo) return 0;
    c->regs = novo;
    c->capacidade = nova;
  }
  r = &c->regs[c->n++];
  r->id = p->id;
  r->preco = p->preco;
  memcpy(r->marca, p->marca, TAM_MARCA);
  aparar(r->marca, TAM_MARCA);
  memcpy(r->categoria, p->categoria, TAM_CATEGORIA);
  aparar(r->categoria, TAM_CATEGORIA);
  return 1;
}

static void escrever_campo(FILE *f, const Campo *c) {
  uint32_t n = (uint32_t)c->n;

  fwrite(&n, sizeof n, 1, f);
  for (int i = 0; i < c->n; i++) {
    uint8_t len = (uint8_t)strlen(c->tokens[i].texto);

    fwrite(&len, 1, 1, f);
    fwrite(c->tokens[i].texto, 1, len, f);
    fwrite(&c->tokens[i].bits, 1, 1, f);
  }
}

static const Token *procurar(const Campo *c, const char *texto) {
  Token chave;

  strcpy(chave.texto, texto);
  return bsearch(&chave, c->tokens, (size_t)c->n, sizeof(Token), cmp_token);
}

int compactar_produtos(BaseProdutos *b, const char *arq, EstatisticaPqno *est) {
  Coleta coleta = {0};
  Campo marca = {0}, categoria = {0};
  FILE *f = NULL;
  Escritor w = {0};
  uint32_t cab[4];
  int ok = 0;

  if (!percorrer_ativos_produtos(b, coletar, &coleta)) goto fim;
  if (!montar_campo(&marca, coleta.regs, coleta.n, offsetof(Reg, marca)) ||
      !montar_campo(&categoria, coleta.regs, coleta.n, offsetof(Reg, categoria))) {
    fprintf(stderr, "compactacao: sem memoria ou codigo maior que %d bits\n", MAX_BITS);
    goto fim;
  }

  f = fopen(arq, "wb");
  if (!f) {
    perror(arq);
    goto fim;
  }
  fwrite("PQNO", 1, 4, f);
  cab[0] = VERSAO_PQNO;
  cab[1] = (uint32_t)coleta.n;
  cab[2] = (uint32_t)sizeof(Produto);
  cab[3] = (uint32_t)SPAN_PRODUTOS;
  fwrite(cab, sizeof(uint32_t), 4, f);
  escrever_campo(f, &marca);
  escrever_campo(f, &categoria);

  w.f = f;
  for (int i = 0; i < coleta.n; i++) {
    const Reg *r = &coleta.regs[i];
    const Token *tm = procurar(&marca, r->marca);
    const Token *tc = procurar(&categoria, r->categoria);

    escrever_bits(&w, (uint32_t)r->id, 32);
    escrever_bits(&w, (uint32_t)r->preco, 32);
    escrever_bits(&w, tm->codigo, tm->bits);
    escrever_bits(&w, tc->codigo, tc->bits);
  }
  descarregar_bits(&w);
  if (w.erro || ferror(f)) {
    perror(arq);
    goto fim;
  }
  if (est) {
    est->registros = coleta.n;
    est->bytes_originais = (int64_t)coleta.n * (int64_t)sizeof(Produto);
    est->tokens_marca = marca.n;
    est->tokens_categoria = categoria.n;
    est->bytes_compactados = tell64(f);
  }
  ok = 1;

fim:
  if (f && fclose(f) != 0) ok = 0;
  if (!ok && f) remove(arq);
  free(coleta.regs);
  free(marca.tokens);
  free(categoria.tokens);
  return ok;
}

/* ---------- descompactar ---------- */

typedef struct {
  int n;
  Token *tokens;
  int quantos[MAX_BITS + 2];
  uint32_t primeiro[MAX_BITS + 2];
  int inicio[MAX_BITS + 2];
  int *ordenados;
} Dicionario;

static int ler_campo(FILE *f, Dicionario *d, int tam_max) {
  uint32_t n;
  uint32_t codigo = 0;
  int posicao = 0;

  memset(d, 0, sizeof *d);
  if (fread(&n, sizeof n, 1, f) != 1 || n == 0 || n > 100000000u) return 0;
  d->n = (int)n;
  d->tokens = calloc(n, sizeof(Token));
  d->ordenados = malloc(n * sizeof(int));
  if (!d->tokens || !d->ordenados) return 0;
  for (int i = 0; i < d->n; i++) {
    uint8_t len, bits;

    if (fread(&len, 1, 1, f) != 1 || len > tam_max) return 0;
    if (fread(d->tokens[i].texto, 1, len, f) != len) return 0;
    d->tokens[i].texto[len] = '\0';
    if (fread(&bits, 1, 1, f) != 1 || bits < 1 || bits > MAX_BITS) return 0;
    d->tokens[i].bits = bits;
    d->quantos[bits]++;
  }
  for (int b = 1; b <= MAX_BITS; b++) {
    codigo = (codigo + (uint32_t)d->quantos[b - 1]) << 1;
    d->primeiro[b] = codigo;
    d->inicio[b] = posicao;
    for (int i = 0; i < d->n; i++)
      if (d->tokens[i].bits == b) d->ordenados[posicao++] = i;
    d->quantos[0] = 0;
  }
  return 1;
}

static const Token *decodificar(const Dicionario *d, Leitor *r) {
  uint32_t codigo = 0;

  for (int b = 1; b <= MAX_BITS; b++) {
    codigo = (codigo << 1) | (uint32_t)ler_bit(r);
    if (r->erro) return NULL;
    if (d->quantos[b] > 0 && codigo >= d->primeiro[b] && codigo - d->primeiro[b] < (uint32_t)d->quantos[b])
      return &d->tokens[d->ordenados[d->inicio[b] + (int)(codigo - d->primeiro[b])]];
  }
  return NULL;
}

int descompactar_produtos(BaseProdutos *b, const char *arq, EstatisticaPqno *est) {
  FILE *f = fopen(arq, "rb"), *tmp = NULL;
  Dicionario marca = {0}, categoria = {0};
  Leitor r = {0};
  char magia[4];
  uint32_t cab[4];
  int total = 0, ok = 0, ultimo_id = INT_MIN;

  if (!f) {
    perror(arq);
    return 0;
  }
  if (fread(magia, 1, 4, f) != 4 || memcmp(magia, "PQNO", 4) != 0 ||
      fread(cab, sizeof(uint32_t), 4, f) != 4 || cab[0] != VERSAO_PQNO ||
      cab[2] != (uint32_t)sizeof(Produto) || cab[3] != (uint32_t)SPAN_PRODUTOS || cab[1] == 0 ||
      cab[1] > (uint32_t)INT_MAX) {
    fprintf(stderr, "%s nao e um .pqno compativel com este programa\n", arq);
    goto fim;
  }
  total = (int)cab[1];
  if (!ler_campo(f, &marca, TAM_MARCA) || !ler_campo(f, &categoria, TAM_CATEGORIA)) {
    fprintf(stderr, "%s: dicionario invalido\n", arq);
    goto fim;
  }
  tmp = fopen(TMP_PRODUTOS, "wb");
  if (!tmp) {
    perror(TMP_PRODUTOS);
    goto fim;
  }

  r.f = f;
  for (int i = 0; i < total; i++) {
    Produto p;
    const Token *tm, *tc;
    int fim_bloco = (i / SPAN_PRODUTOS + 1) * SPAN_PRODUTOS;

    memset(&p, 0, sizeof p);
    p.id = (int)ler_bits(&r, 32);
    p.preco = (int)ler_bits(&r, 32);
    tm = decodificar(&marca, &r);
    tc = tm ? decodificar(&categoria, &r) : NULL;
    if (r.erro || !tm || !tc || p.id <= ultimo_id) {
      fprintf(stderr, "%s: registro %d corrompido\n", arq, i);
      goto fim;
    }
    ultimo_id = p.id;
    if (fim_bloco > total) fim_bloco = total;
    preencher_texto(p.marca, TAM_MARCA, tm->texto);
    preencher_texto(p.categoria, TAM_CATEGORIA, tc->texto);
    p.ativo = '1';
    p.fim = '\n';
    p.elo = i + 1 < fim_bloco ? ref_principal(i + 1) : ref_fim();
    if (fwrite(&p, sizeof p, 1, tmp) != 1) {
      perror(TMP_PRODUTOS);
      goto fim;
    }
  }
  ok = 1;

fim:
  if (f) {
    if (ok && est) {
      est->registros = total;
      est->bytes_originais = (int64_t)total * (int64_t)sizeof(Produto);
      est->tokens_marca = marca.n;
      est->tokens_categoria = categoria.n;
      est->bytes_compactados = (seek64(f, 0, SEEK_END), tell64(f));
    }
    fclose(f);
  }
  if (tmp && fclose(tmp) != 0) ok = 0;
  free(marca.tokens); free(marca.ordenados);
  free(categoria.tokens); free(categoria.ordenados);
  if (!ok) {
    if (tmp) remove(TMP_PRODUTOS);
    return 0;
  }
  return adotar_produtos_tmp(b, total) >= 0;
}
