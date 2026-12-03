#ifndef LEITURA_H
#define LEITURA_H

#include "ecommerce.h"
#include "arvore_produtos.h"
#include "hash_acessos.h"

/* resultado de uma leitura por um tipo de indice. achou: 1 encontrou ativo,
   0 nao encontrou (ou removido), -1 erro de leitura. ns e o tempo da propria
   leitura, inclusive a leitura do registro no arquivo */
typedef struct {
  int achou;
  long registros_lidos;
  long comparacoes;
  int64_t ns;
} ResultadoLeitura;

/* produto por id */
ResultadoLeitura ler_produto_por_indice_parcial(BaseProdutos *b, int id, Produto *p);
ResultadoLeitura ler_produto_por_busca_binaria(BaseProdutos *b, int id, Produto *p);
ResultadoLeitura ler_produto_por_arvore(BaseProdutos *b, const IndiceArvoreProdutos *arvore, int id,
                                        Produto *p);

/* todos os acessos ativos de um produto. quantidade recebe quantos achou */
ResultadoLeitura ler_acessos_por_hash(BaseAcessos *b, const HashAcessos *hash, int produto,
                                      long *quantidade);
ResultadoLeitura ler_acessos_por_varredura(BaseAcessos *b, int produto, long *quantidade);

#endif
