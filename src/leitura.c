#include "leitura.h"
#include "timer.h"

ResultadoLeitura ler_produto_por_indice_parcial(BaseProdutos *b, int id, Produto *p) {
  ResultadoLeitura res = {0};
  Percurso percurso = {0};
  Cronometro c;

  cronometro_iniciar(&c);
  res.achou = buscar_produto(b, id, 0, p, &percurso);
  res.ns = cronometro_ns(&c);
  res.registros_lidos = percurso.lidos;
  res.comparacoes = percurso.comp_indice;
  return res;
}

ResultadoLeitura ler_produto_por_busca_binaria(BaseProdutos *b, int id, Produto *p) {
  ResultadoLeitura res = {0};
  Referencia ref;
  int leituras = 0;
  Cronometro c;

  cronometro_iniciar(&c);
  res.achou = buscar_binaria_produto(b, id, p, &ref, &leituras);
  res.ns = cronometro_ns(&c);
  if (res.achou == 1 && p->ativo != '1') res.achou = 0;
  res.registros_lidos = leituras;
  return res;
}

ResultadoLeitura ler_produto_por_arvore(BaseProdutos *b, const IndiceArvoreProdutos *arvore, int id,
                                        Produto *p) {
  ResultadoLeitura res = {0};
  Referencia ref;
  size_t comparacoes = 0;
  Cronometro c;

  cronometro_iniciar(&c);
  if (buscar_arvore_produtos(arvore, id, &ref, &comparacoes)) {
    res.achou = ler_registro(b, ref, p) ? 1 : -1;
    res.registros_lidos = 1;
  }
  res.ns = cronometro_ns(&c);
  res.comparacoes = (long)comparacoes;
  return res;
}

ResultadoLeitura ler_acessos_por_hash(BaseAcessos *b, const HashAcessos *hash, int produto,
                                      long *quantidade) {
  ResultadoLeitura res = {0};
  Referencia *refs = NULL;
  size_t n = 0, comparacoes = 0;
  Acesso a;
  Cronometro c;

  *quantidade = 0;
  cronometro_iniciar(&c);
  if (!buscar_hash_acessos(hash, produto, &refs, &n, &comparacoes)) {
    res.achou = -1;
  } else {
    for (size_t i = 0; i < n; i++) {
      if (!ler_registro_acesso(b, refs[i], &a) || a.produto != produto) {
        res.achou = -1;
        break;
      }
      res.registros_lidos++;
    }
    if (res.achou == 0 && n > 0) res.achou = 1;
    liberar_refs_hash(refs);
  }
  res.ns = cronometro_ns(&c);
  res.comparacoes = (long)comparacoes;
  if (res.achou >= 0) *quantidade = (long)n;
  return res;
}

/* le o principal e a extensao inteiros, em sequencia */
ResultadoLeitura ler_acessos_por_varredura(BaseAcessos *b, int produto, long *quantidade) {
  ResultadoLeitura res = {0};
  FILE *arquivos[2] = {b->dados, b->ext};
  int totais[2] = {b->total, b->total_ext};
  Acesso a;
  Cronometro c;

  *quantidade = 0;
  cronometro_iniciar(&c);
  for (int k = 0; k < 2 && res.achou >= 0; k++) {
    if (totais[k] == 0) continue;
    if (seek64(arquivos[k], 0, SEEK_SET) != 0) {
      res.achou = -1;
      break;
    }
    for (int i = 0; i < totais[k]; i++) {
      if (fread(&a, sizeof a, 1, arquivos[k]) != 1) {
        res.achou = -1;
        break;
      }
      res.registros_lidos++;
      if (a.ativo == '1' && a.produto == produto) ++*quantidade;
    }
  }
  res.ns = cronometro_ns(&c);
  if (res.achou == 0 && *quantidade > 0) res.achou = 1;
  return res;
}
