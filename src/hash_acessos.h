#ifndef HASH_ACESSOS_H
#define HASH_ACESSOS_H

#include "ecommerce.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HashAcessos HashAcessos;

/* Constroi uma tabela hash por Acesso.produto, usando encadeamento separado.
   Apenas registros ativos entram no indice. */
HashAcessos *criar_hash_acessos(BaseAcessos *base,
                                size_t *tempo_us,
                                size_t *quantidade,
                                size_t *quantidade_buckets,
                                size_t *colisoes,
                                size_t *maior_lista);
void destruir_hash_acessos(HashAcessos *hash);

/* Retorna 1 se a consulta foi executada, mesmo quando nao ha resultados.
   refs recebe um vetor alocado que deve ser liberado com liberar_refs_hash. */
int buscar_hash_acessos(const HashAcessos *hash, int id_produto,
                        Referencia **refs, size_t *quantidade,
                        size_t *comparacoes);
void liberar_refs_hash(Referencia *refs);

/* Atualizacao incremental. inserir sempre acrescenta a referencia; remover
   retorna 1 se encontrou a referencia do produto e a retirou, 0 se nao.
   <remarks>O contador de maior lista de colisoes nao diminui nas remocoes.</remarks> */
void inserir_hash_acessos(HashAcessos *hash, int id_produto, Referencia referencia);
int remover_hash_acessos(HashAcessos *hash, int id_produto, Referencia referencia);

#ifdef __cplusplus
}
#endif

#endif
