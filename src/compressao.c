#include <time.h>

#include "ecommerce.h"

/* comprime as colunas brand e category_code de um CSV do dataset com Huffman.
   As duas tem poucos valores distintos, que se repetem muito: cada valor
   distinto e um simbolo, e cada linha do CSV vira so os dois codigos.

   O CSV e lido linha a linha, varias vezes; so os dicionarios de valores
   ficam em memoria.

   arquivo .inho:
     "INH1", quantidade de registros (int)
     dicionario de brand, dicionario de category_code
     codigos de brand e category_code de cada registro, bit a bit */

#define MAGICO "INH1"
#define EXTENSAO ".inho"
#define TAM_LINHA 4096
#define MAX_BITS 64
#define PROGRESSO 2000000

typedef struct {
  int quantidade;
  int capacidade;
  char **textos; /* em ordem crescente */
  int *tamanhos;
  int *freq;
  /* arvore de Huffman: os nos 0 a quantidade-1 sao as folhas, na ordem dos
     textos, e os internos vem depois */
  int *esq;
  int *dir;
  int raiz;
  unsigned long long *codigo;
  int *bits;
} Dicionario;

typedef struct {
  FILE *f;
  int byte;
  int usados;
} FluxoBits;

typedef struct {
  FILE *f;
  const char *etapa;
  char linha[TAM_LINHA];
  int col_marca;
  int col_categoria;
  int registros;
  long long bytes;
} LeitorCsv;

typedef struct {
  int registros;
  long long bytes_csv;
  long long bytes_colunas;
  long cabecalho;
  long codigos;
  long comprimido;
  double ms_compressao;
  double ms_decodificacao;
} Metricas;

static long long agora_ns(void) {
  struct timespec ts;
  timespec_get(&ts, TIME_UTC);
  return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* ---------- dicionario ---------- */

static void dic_iniciar(Dicionario *d) {
  memset(d, 0, sizeof(*d));
  d->raiz = -1;
}

static void dic_liberar(Dicionario *d) {
  for (int i = 0; i < d->quantidade; i++) free(d->textos[i]);
  free(d->textos);
  free(d->tamanhos);
  free(d->freq);
  free(d->esq);
  free(d->dir);
  free(d->codigo);
  free(d->bits);
  dic_iniciar(d);
}

static int comparar_texto(const char *a, int la, const char *b, int lb) {
  int c = memcmp(a, b, (size_t)(la < lb ? la : lb));

  return c != 0 ? c : la - lb;
}

/* pesquisa binaria; sem achar, *pos e onde o texto entraria */
static int dic_buscar(const Dicionario *d, const char *texto, int len, int *pos) {
  int ini = 0, fim = d->quantidade - 1;

  while (ini <= fim) {
    int meio = (ini + fim) / 2;
    int c = comparar_texto(texto, len, d->textos[meio], d->tamanhos[meio]);

    if (c == 0) {
      *pos = meio;
      return 1;
    }
    if (c < 0) fim = meio - 1;
    else ini = meio + 1;
  }
  *pos = ini;
  return 0;
}

static int dic_reservar(Dicionario *d, int capacidade) {
  char **textos;
  int *tamanhos, *freq;

  if (capacidade <= d->capacidade) return 1;
  textos = realloc(d->textos, (size_t)capacidade * sizeof(char *));
  if (textos == NULL) return 0;
  d->textos = textos;
  tamanhos = realloc(d->tamanhos, (size_t)capacidade * sizeof(int));
  if (tamanhos == NULL) return 0;
  d->tamanhos = tamanhos;
  freq = realloc(d->freq, (size_t)capacidade * sizeof(int));
  if (freq == NULL) return 0;
  d->freq = freq;
  d->capacidade = capacidade;
  return 1;
}

static char *copiar_texto(const char *texto, int len) {
  char *copia = malloc((size_t)len + 1);

  if (copia == NULL) return NULL;
  memcpy(copia, texto, (size_t)len);
  copia[len] = '\0';
  return copia;
}

/* insere o texto na posicao pos, mantendo a ordem */
static int dic_inserir(Dicionario *d, int pos, const char *texto, int len, int freq) {
  char *copia;
  int depois;

  if (d->quantidade == d->capacidade && !dic_reservar(d, d->capacidade > 0 ? 2 * d->capacidade : 64))
    return 0;
  copia = copiar_texto(texto, len);
  if (copia == NULL) return 0;
  depois = d->quantidade - pos;
  memmove(d->textos + pos + 1, d->textos + pos, (size_t)depois * sizeof(char *));
  memmove(d->tamanhos + pos + 1, d->tamanhos + pos, (size_t)depois * sizeof(int));
  memmove(d->freq + pos + 1, d->freq + pos, (size_t)depois * sizeof(int));
  d->textos[pos] = copia;
  d->tamanhos[pos] = len;
  d->freq[pos] = freq;
  d->quantidade++;
  return 1;
}

static int dic_contar(Dicionario *d, const char *texto, int len) {
  int pos;

  if (dic_buscar(d, texto, len, &pos)) {
    d->freq[pos]++;
    return 1;
  }
  return dic_inserir(d, pos, texto, len, 1);
}

/* cada valor: tamanho, caracteres e frequencia */
static int dic_gravar(const Dicionario *d, FILE *f) {
  if (fwrite(&d->quantidade, sizeof(int), 1, f) != 1) return 0;
  for (int i = 0; i < d->quantidade; i++) {
    if (fwrite(&d->tamanhos[i], sizeof(int), 1, f) != 1 ||
        fwrite(d->textos[i], 1, (size_t)d->tamanhos[i], f) != (size_t)d->tamanhos[i] ||
        fwrite(&d->freq[i], sizeof(int), 1, f) != 1)
      return 0;
  }
  return 1;
}

/* os valores foram gravados em ordem, entao cada um entra no fim */
static int dic_ler(Dicionario *d, FILE *f) {
  char texto[TAM_LINHA];
  int quantidade, len, freq;

  if (fread(&quantidade, sizeof(int), 1, f) != 1 || quantidade < 0) return 0;
  for (int i = 0; i < quantidade; i++) {
    if (fread(&len, sizeof(int), 1, f) != 1 || len < 0 || len >= TAM_LINHA ||
        fread(texto, 1, (size_t)len, f) != (size_t)len || fread(&freq, sizeof(int), 1, f) != 1 ||
        !dic_inserir(d, d->quantidade, texto, len, freq))
      return 0;
  }
  return 1;
}

/* ---------- arvore e codigos ---------- */

static int menor_livre(const long long *peso, const char *livre, int n) {
  int menor = -1;

  for (int i = 0; i < n; i++)
    if (livre[i] && (menor < 0 || peso[i] < peso[menor])) menor = i;
  return menor;
}

static int gerar_codigos(Dicionario *d, int no, unsigned long long codigo, int bits) {
  if (no < d->quantidade) {
    /* com um valor so, a raiz e a propria folha e o codigo ainda precisa de 1 bit */
    if (bits == 0) bits = 1;
    if (bits > MAX_BITS) return 0;
    d->codigo[no] = codigo;
    d->bits[no] = bits;
    return 1;
  }
  return gerar_codigos(d, d->esq[no], codigo << 1, bits + 1) &&
         gerar_codigos(d, d->dir[no], (codigo << 1) | 1ULL, bits + 1);
}

/* junta sempre os dois nos livres de menor peso e, no empate, o de menor
   indice: assim a descompressao monta a mesma arvore a partir do dicionario */
static int dic_montar_arvore(Dicionario *d) {
  int q = d->quantidade, nos = 2 * q - 1;
  long long *peso;
  char *livre;
  int ok;

  if (q == 0) return 1;
  peso = malloc((size_t)nos * sizeof(long long));
  livre = malloc((size_t)nos);
  d->esq = malloc((size_t)nos * sizeof(int));
  d->dir = malloc((size_t)nos * sizeof(int));
  d->codigo = malloc((size_t)q * sizeof(unsigned long long));
  d->bits = malloc((size_t)q * sizeof(int));
  ok = peso && livre && d->esq && d->dir && d->codigo && d->bits;

  if (ok) {
    for (int i = 0; i < q; i++) {
      peso[i] = d->freq[i];
      livre[i] = 1;
      d->esq[i] = d->dir[i] = -1;
    }
    for (int novo = q; ok && novo < nos; novo++) {
      int a, b;

      a = menor_livre(peso, livre, novo);
      if (a >= 0) livre[a] = 0;
      b = menor_livre(peso, livre, novo);
      if (a < 0 || b < 0) {
        ok = 0;
        break;
      }
      livre[b] = 0;
      peso[novo] = peso[a] + peso[b];
      livre[novo] = 1;
      d->esq[novo] = a;
      d->dir[novo] = b;
    }
    d->raiz = nos - 1;
    ok = ok && gerar_codigos(d, d->raiz, 0, 0);
  }
  free(peso);
  free(livre);
  return ok;
}

/* ---------- fluxo de bits ---------- */

static int bits_escrever(FluxoBits *s, unsigned long long codigo, int n) {
  for (int i = n - 1; i >= 0; i--) {
    s->byte = (s->byte << 1) | (int)((codigo >> i) & 1ULL);
    if (++s->usados == 8) {
      if (fputc(s->byte, s->f) == EOF) return 0;
      s->byte = 0;
      s->usados = 0;
    }
  }
  return 1;
}

/* completa o ultimo byte com zeros */
static int bits_fechar(FluxoBits *s) {
  if (s->usados == 0) return 1;
  s->byte <<= 8 - s->usados;
  s->usados = 0;
  return fputc(s->byte, s->f) != EOF;
}

static int bits_ler(FluxoBits *s) {
  if (s->usados == 0) {
    int c = fgetc(s->f);

    if (c == EOF) return -1;
    s->byte = c;
    s->usados = 8;
  }
  s->usados--;
  return (s->byte >> s->usados) & 1;
}

/* desce da raiz ate uma folha; retorna o indice do valor, ou -1 se o arquivo acabou */
static int decodificar(const Dicionario *d, FluxoBits *s) {
  int no = d->raiz;

  if (no < 0) return -1;
  if (no < d->quantidade) return bits_ler(s) < 0 ? -1 : no;
  while (no >= d->quantidade) {
    int bit = bits_ler(s);

    if (bit < 0) return -1;
    no = bit ? d->dir[no] : d->esq[no];
  }
  return no;
}

/* ---------- leitura do CSV ---------- */

/* os campos do dataset nao tem aspas nem virgula dentro, entao basta contar virgulas */
static int campo_csv(const char *linha, int coluna, const char **inicio, int *len) {
  const char *p = linha, *fim;

  for (int i = 0; i < coluna; i++) {
    p = strchr(p, ',');
    if (p == NULL) return 0;
    p++;
  }
  fim = strchr(p, ',');
  *inicio = p;
  *len = fim ? (int)(fim - p) : (int)strlen(p);
  return 1;
}

/* le uma linha sem o \r\n. Retorna 1, 0 no fim do arquivo ou -1 se a linha nao cabe */
static int ler_linha(LeitorCsv *l) {
  size_t n;

  if (fgets(l->linha, TAM_LINHA, l->f) == NULL) return 0;
  n = strlen(l->linha);
  if (n == TAM_LINHA - 1 && l->linha[n - 1] != '\n' && !feof(l->f)) return -1;
  l->bytes += (long long)n;
  while (n > 0 && (l->linha[n - 1] == '\n' || l->linha[n - 1] == '\r')) l->linha[--n] = '\0';
  return 1;
}

static int coluna_csv(const char *cabecalho, const char *nome) {
  const char *inicio;
  int len;

  for (int i = 0; campo_csv(cabecalho, i, &inicio, &len); i++)
    if (comparar_texto(inicio, len, nome, (int)strlen(nome)) == 0) return i;
  return -1;
}

static int abrir_csv(LeitorCsv *l, const char *caminho, const char *etapa) {
  memset(l, 0, sizeof(*l));
  l->etapa = etapa;
  l->f = fopen(caminho, "rb");
  if (l->f == NULL) {
    perror(caminho);
    return 0;
  }
  if (ler_linha(l) != 1) {
    printf("  %s: arquivo vazio ou linha longa demais\n", caminho);
    fclose(l->f);
    return 0;
  }
  l->col_marca = coluna_csv(l->linha, "brand");
  l->col_categoria = coluna_csv(l->linha, "category_code");
  if (l->col_marca < 0 || l->col_categoria < 0) {
    printf("  %s: o cabecalho nao tem as colunas brand e category_code\n", caminho);
    fclose(l->f);
    return 0;
  }
  return 1;
}

/* proximo registro, pulando linhas em branco. Retorna 1, 0 no fim ou -1 em erro */
static int proximo_registro(LeitorCsv *l, const char **marca, int *len_marca, const char **categoria,
                            int *len_categoria) {
  int r;

  while ((r = ler_linha(l)) == 1 && l->linha[0] == '\0') {}
  if (r != 1) return r;
  if (!campo_csv(l->linha, l->col_marca, marca, len_marca) ||
      !campo_csv(l->linha, l->col_categoria, categoria, len_categoria)) {
    printf("\n  linha %d do CSV com colunas faltando\n", l->registros + 2);
    return -1;
  }
  if (++l->registros % PROGRESSO == 0) {
    printf("\r  %s: %d registros", l->etapa, l->registros);
    fflush(stdout);
  }
  return 1;
}

static void fechar_csv(LeitorCsv *l) {
  if (l->registros >= PROGRESSO) printf("\r  %s: %d registros\n", l->etapa, l->registros);
  fclose(l->f);
}

/* ---------- compressao, decodificacao e conferencia ---------- */

/* le o CSV duas vezes: a primeira conta as frequencias, a segunda grava os codigos */
static int comprimir(const char *csv, const char *saida, Dicionario *marca, Dicionario *categoria,
                     Metricas *m) {
  LeitorCsv l;
  FluxoBits s = {NULL, 0, 0};
  const char *tm, *tc;
  int lm, lc, r, ok;

  if (!abrir_csv(&l, csv, "contando valores")) return 0;
  while ((r = proximo_registro(&l, &tm, &lm, &tc, &lc)) == 1) {
    m->bytes_colunas += lm + lc;
    if (!dic_contar(marca, tm, lm) || !dic_contar(categoria, tc, lc)) {
      r = -1;
      break;
    }
  }
  fechar_csv(&l);
  m->registros = l.registros;
  m->bytes_csv = l.bytes;
  if (r < 0 || !dic_montar_arvore(marca) || !dic_montar_arvore(categoria)) return 0;

  s.f = fopen(saida, "wb");
  if (s.f == NULL) {
    perror(saida);
    return 0;
  }
  ok = fwrite(MAGICO, 1, 4, s.f) == 4 && fwrite(&m->registros, sizeof(int), 1, s.f) == 1 &&
       dic_gravar(marca, s.f) && dic_gravar(categoria, s.f);
  m->cabecalho = ftell(s.f);

  ok = ok && abrir_csv(&l, csv, "gravando codigos");
  if (ok) {
    while (ok && (r = proximo_registro(&l, &tm, &lm, &tc, &lc)) == 1) {
      int im, ic;

      ok = dic_buscar(marca, tm, lm, &im) && dic_buscar(categoria, tc, lc, &ic) &&
           bits_escrever(&s, marca->codigo[im], marca->bits[im]) &&
           bits_escrever(&s, categoria->codigo[ic], categoria->bits[ic]);
    }
    fechar_csv(&l);
    ok = ok && r == 0 && l.registros == m->registros;
  }
  ok = ok && bits_fechar(&s);
  m->comprimido = ftell(s.f);
  m->codigos = m->comprimido - m->cabecalho;
  if (fclose(s.f) != 0) ok = 0;
  return ok;
}

/* le o cabecalho e os dicionarios do .inho e monta as arvores de novo */
static FILE *abrir_inho(const char *caminho, Dicionario *marca, Dicionario *categoria, int *registros) {
  FILE *f = fopen(caminho, "rb");
  char magico[4];

  if (f == NULL) {
    perror(caminho);
    return NULL;
  }
  if (fread(magico, 1, 4, f) != 4 || memcmp(magico, MAGICO, 4) != 0 ||
      fread(registros, sizeof(int), 1, f) != 1 || *registros < 0 || !dic_ler(marca, f) ||
      !dic_ler(categoria, f) || !dic_montar_arvore(marca) || !dic_montar_arvore(categoria)) {
    printf("  %s nao e um arquivo .inho valido\n", caminho);
    fclose(f);
    return NULL;
  }
  return f;
}

/* decodifica todos os codigos so com o .inho, sem o CSV */
static int decodificar_tudo(const char *inho) {
  Dicionario marca, categoria;
  FluxoBits s = {NULL, 0, 0};
  int registros, ok;

  dic_iniciar(&marca);
  dic_iniciar(&categoria);
  s.f = abrir_inho(inho, &marca, &categoria, &registros);
  ok = s.f != NULL;
  for (int i = 0; ok && i < registros; i++)
    ok = decodificar(&marca, &s) >= 0 && decodificar(&categoria, &s) >= 0;
  if (s.f) fclose(s.f);
  dic_liberar(&marca);
  dic_liberar(&categoria);
  return ok;
}

/* le o CSV e o .inho juntos e compara cada valor decodificado com o original.
   Retorna quantos registros batem; *diferente recebe a linha do primeiro que nao bate, ou -1 */
static int conferir(const char *csv, const char *inho, int *diferente) {
  Dicionario marca, categoria;
  FluxoBits s = {NULL, 0, 0};
  LeitorCsv l;
  const char *tm, *tc;
  int lm, lc, registros, iguais = 0;

  *diferente = -1;
  dic_iniciar(&marca);
  dic_iniciar(&categoria);
  s.f = abrir_inho(inho, &marca, &categoria, &registros);
  if (s.f != NULL && abrir_csv(&l, csv, "conferindo")) {
    while (proximo_registro(&l, &tm, &lm, &tc, &lc) == 1) {
      int im = decodificar(&marca, &s);
      int ic = im < 0 ? -1 : decodificar(&categoria, &s);

      if (ic >= 0 && comparar_texto(tm, lm, marca.textos[im], marca.tamanhos[im]) == 0 &&
          comparar_texto(tc, lc, categoria.textos[ic], categoria.tamanhos[ic]) == 0) {
        iguais++;
      } else if (*diferente < 0) {
        *diferente = l.registros + 1;
      }
    }
    fechar_csv(&l);
    if (l.registros != registros && *diferente < 0) *diferente = l.registros + 1;
  } else if (*diferente < 0) {
    *diferente = 0;
  }
  if (s.f) fclose(s.f);
  dic_liberar(&marca);
  dic_liberar(&categoria);
  return iguais;
}

/* ---------- metricas ---------- */

/* numeros no formato brasileiro, para a tabela de resultados */
static const char *milhar(long long v, char buf[32]) {
  char digitos[32];
  int n = snprintf(digitos, sizeof(digitos), "%lld", v), j = 0;

  for (int i = 0; i < n; i++) {
    if (i > 0 && digitos[i - 1] != '-' && (n - i) % 3 == 0) buf[j++] = '.';
    buf[j++] = digitos[i];
  }
  buf[j] = '\0';
  return buf;
}

static const char *decimal(double v, int casas, char buf[32]) {
  char *ponto;

  snprintf(buf, 32, "%.*f", casas, v);
  ponto = strchr(buf, '.');
  if (ponto) *ponto = ',';
  return buf;
}

static void imprimir_coluna(const char *nome, const Dicionario *d, int registros) {
  char valores[32], media[32], freq[32], faixa[32];
  long long soma = 0;
  int menor = MAX_BITS, maior = 0, mais = 0;

  if (d->quantidade == 0) return;
  for (int i = 0; i < d->quantidade; i++) {
    soma += (long long)d->freq[i] * d->bits[i];
    if (d->bits[i] < menor) menor = d->bits[i];
    if (d->bits[i] > maior) maior = d->bits[i];
    if (d->freq[i] > d->freq[mais]) mais = i;
  }
  snprintf(faixa, sizeof(faixa), "%d a %d", menor, maior);
  printf("  %-14s %8s %9s %14s   %s, %sx, %d bits\n", nome, milhar(d->quantidade, valores),
         decimal((double)soma / registros, 2, media), faixa, d->tamanhos[mais] > 0 ? d->textos[mais] : "(vazio)",
         milhar(d->freq[mais], freq), d->bits[mais]);
}

static void imprimir_tamanho(const char *nome, long long bytes, long long comprimido) {
  char b[32], pct[32], vezes[32];

  if (comprimido <= 0) {
    printf("  %-26s %14s\n", nome, milhar(bytes, b));
    return;
  }
  printf("  %-26s %14s   %s%% menor (%sx)\n", nome, milhar(bytes, b),
         decimal(100.0 * (double)(bytes - comprimido) / (double)bytes, 1, pct),
         decimal((double)bytes / (double)comprimido, 1, vezes));
}

static void imprimir_metricas(const char *csv, const char *inho, const Dicionario *marca,
                              const Dicionario *categoria, const Metricas *m) {
  char r[32], seg[32], mbs[32];
  long long fixo = (long long)m->registros * (TAM_MARCA + TAM_CATEGORIA);
  double s_comp = m->ms_compressao / 1000.0;

  printf("\n  %s -> %s, %s registros\n\n", csv, inho, milhar(m->registros, r));

  printf("  %-14s %8s %9s %14s   %s\n", "coluna", "valores", "bits/reg", "codigo (bits)", "mais frequente");
  imprimir_coluna("brand", marca, m->registros);
  imprimir_coluna("category_code", categoria, m->registros);

  printf("\n  %-26s %14s   %s\n", "tamanho", "bytes", "o .inho e");
  imprimir_tamanho("CSV inteiro", m->bytes_csv, 0);
  imprimir_tamanho("as 2 colunas no CSV", m->bytes_colunas, m->comprimido);
  imprimir_tamanho("em campos fixos (20+42)", fixo, m->comprimido);
  imprimir_tamanho(EXTENSAO, m->comprimido, 0);
  imprimir_tamanho("  cabecalho e dicionarios", m->cabecalho, 0);
  imprimir_tamanho("  codigos", m->codigos, 0);

  printf("\n  %-14s %9s s   (2 leituras do CSV, %s MB/s)\n", "compressao", decimal(s_comp, 3, seg),
         decimal(2.0 * (double)m->bytes_csv / 1e6 / s_comp, 0, mbs));
  printf("  %-14s %9s s   (so o %s)\n", "decodificacao", decimal(m->ms_decodificacao / 1000.0, 3, seg), EXTENSAO);
}

/* troca a extensao .csv por .inho, ou acrescenta .inho */
static char *nome_saida(const char *csv) {
  size_t len = strlen(csv);
  char *saida = malloc(len + sizeof(EXTENSAO));

  if (saida == NULL) return NULL;
  memcpy(saida, csv, len + 1);
  if (len > 4 && strcmp(csv + len - 4, ".csv") == 0) saida[len - 4] = '\0';
  strcat(saida, EXTENSAO);
  return saida;
}

void comprimir_csv(const char *csv) {
  Dicionario marca, categoria;
  Metricas m;
  long long inicio;
  char *inho = nome_saida(csv);
  char a[32], b[32];
  int ok, iguais, diferente;

  if (inho == NULL) return;
  dic_iniciar(&marca);
  dic_iniciar(&categoria);
  memset(&m, 0, sizeof(m));

  inicio = agora_ns();
  ok = comprimir(csv, inho, &marca, &categoria, &m);
  m.ms_compressao = (double)(agora_ns() - inicio) / 1e6;
  if (!ok) {
    printf("  erro ao comprimir %s\n", csv);
  } else if (m.registros == 0) {
    printf("  %s nao tem registros\n", csv);
    ok = 0;
  }

  if (ok) {
    inicio = agora_ns();
    ok = decodificar_tudo(inho);
    m.ms_decodificacao = (double)(agora_ns() - inicio) / 1e6;
    if (!ok) printf("  erro ao decodificar %s\n", inho);
  }

  if (ok) {
    imprimir_metricas(csv, inho, &marca, &categoria, &m);
    iguais = conferir(csv, inho, &diferente);
    printf("  %-14s %s, %s de %s registros iguais ao CSV", "conferencia", diferente < 0 ? "ok" : "FALHOU",
           milhar(iguais, a), milhar(m.registros, b));
    if (diferente >= 0) printf(" (primeira diferenca na linha %d)", diferente);
    printf("\n");
  }

  dic_liberar(&marca);
  dic_liberar(&categoria);
  free(inho);
}
