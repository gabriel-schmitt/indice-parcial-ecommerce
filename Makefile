CC = gcc
CXX = g++
CFLAGS = -Wall -Wextra -O2 -g
CXXFLAGS = -Wall -Wextra -O2 -g -std=c++17

SRCS = src/produtos.c src/acessos.c src/consultas.c src/pqno.c src/timer.c src/leitura.c src/main.c
CXXSRCS = src/arvore_produtos.cpp src/hash_acessos.cpp
OBJS = $(SRCS:.c=.o) $(CXXSRCS:.cpp=.o)

# a ligacao e feita pelo g++ por causa da biblioteca padrao do C++
ecommerce: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

src/%.o: src/%.c src/ecommerce.h src/arvore_produtos.h src/hash_acessos.h
	$(CC) $(CFLAGS) -c $< -o $@

src/arvore_produtos.o: src/arvore_produtos.cpp src/arvore_produtos.h src/bptree.hpp src/ecommerce.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

src/hash_acessos.o: src/hash_acessos.cpp src/hash_acessos.h src/ecommerce.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f ecommerce ecommerce.exe $(OBJS)
