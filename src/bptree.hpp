#pragma once

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>

/*
 * Arvore B+ generica.
 * T deve oferecer operator< e operator==.
 *
 * order representa a ocupacao minima (metade da capacidade):
 * folhas e nos internos comportam ate 2 * order elementos/ponteiros.
 */
template <typename T>
struct BPNode {
    bool m_is_leaf;
    std::size_t m_count;
    std::size_t m_order;
    T *m_values;
    BPNode<T> *m_next;
    BPNode<T> **m_nodes;

    BPNode(std::size_t order, bool is_leaf)
        : m_is_leaf(is_leaf), m_count(0), m_order(order),
          m_values(nullptr), m_next(nullptr), m_nodes(nullptr) {
        const std::size_t max_values = 2 * m_order + 1; // inclui overflow temporario
        m_values = new T[max_values];
        m_nodes = new BPNode<T> *[max_values + 1];
        std::fill(m_nodes, m_nodes + max_values + 1, nullptr);
    }

    ~BPNode() {
        if (!m_is_leaf) {
            for (std::size_t i = 0; i < m_count; ++i)
                delete m_nodes[i];
        }
        delete[] m_values;
        delete[] m_nodes;
    }

    template <typename Visitor>
    void visit(Visitor visitor) const {
        if (!m_is_leaf) {
            if (m_count != 0)
                m_nodes[0]->visit(visitor);
            return;
        }
        for (const BPNode<T> *node = this; node; node = node->m_next)
            for (std::size_t i = 0; i < node->m_count; ++i)
                visitor(node->m_values[i]);
    }

    void insert(const T &value) {
        if (m_is_leaf) {
            _push_value(value);
            return;
        }

        const std::size_t child_index = _find_appropriate_index(value);
        BPNode<T> *child = m_nodes[child_index];
        child->insert(value);

        if (child->is_overflowing()) {
            BPNode<T> *right = child->split();
            _insert_pointer_at(child_index + 1, right);
        }
    }

    /*
     * Remove value. Retorna false se a chave nao existe. Nos que ficam com
     * menos de m_order elementos pegam emprestado de um irmao ou se fundem
     * com ele (a raiz nao tem minimo).
     */
    bool erase(const T &value) {
        if (m_is_leaf)
            return _remove_value(value);

        const std::size_t child_index = _find_appropriate_index(value);
        if (!m_nodes[child_index]->erase(value))
            return false;
        if (m_nodes[child_index]->m_count < m_order)
            _rebalance_child(child_index);
        return true;
    }

    const T *search(const T &value, std::size_t *comparisons = nullptr) const {
        if (!m_is_leaf) {
            if (m_count == 0)
                return nullptr;
            return m_nodes[_find_appropriate_index(value, comparisons)]->search(value, comparisons);
        }

        std::size_t left = 0, right = m_count;
        while (left < right) {
            const std::size_t middle = left + (right - left) / 2;
            if (comparisons) ++(*comparisons);
            if (m_values[middle] < value)
                left = middle + 1;
            else
                right = middle;
        }
        if (left < m_count) {
            if (comparisons) ++(*comparisons);
            if (m_values[left] == value)
                return &m_values[left];
        }
        return nullptr;
    }

    BPNode<T> *split() {
        BPNode<T> *right = new BPNode<T>(m_order, m_is_leaf);

        if (m_is_leaf) {
            for (std::size_t i = m_order; i < m_count; ++i)
                right->_push_value(m_values[i]);
            m_count = m_order;
            right->m_next = m_next;
            m_next = right;
        } else {
            const std::size_t old_count = m_count;
            for (std::size_t i = m_order; i < old_count; ++i) {
                right->m_nodes[right->m_count++] = m_nodes[i];
                m_nodes[i] = nullptr;
            }
            m_count = m_order;
            _refresh_separators();
            right->_refresh_separators();
        }
        return right;
    }

    std::size_t height() const {
        if (m_is_leaf)
            return 0;
        if (m_count == 0 || !m_nodes[0])
            throw std::runtime_error("No pointers in non-leaf node");
        return m_nodes[0]->height() + 1;
    }

    bool is_overflowing() const {
        return m_count == 2 * m_order;
    }

    /*
     * Confere as invariantes: ordem das chaves, ocupacao minima, todas as
     * folhas na mesma profundidade e separadores coerentes com os filhos.
     * Preenche depth com a profundidade das folhas (-1 enquanto desconhecida).
     */
    bool validate(bool is_root, const T *low, const T *high, int level, int &depth) const {
        if (!is_root && m_count < m_order)
            return false;
        if (m_count > 2 * m_order - 1)
            return false;
        if (m_is_leaf) {
            if (depth < 0)
                depth = level;
            if (depth != level)
                return false;
            for (std::size_t i = 0; i < m_count; ++i) {
                if (i > 0 && !(m_values[i - 1] < m_values[i]))
                    return false;
                if (low && m_values[i] < *low)
                    return false;
                if (high && !(m_values[i] < *high))
                    return false;
            }
            return true;
        }
        if (m_count < 2 && !is_root)
            return false;
        for (std::size_t i = 0; i < m_count; ++i) {
            const T *child_low = i == 0 ? low : &m_values[i - 1];
            const T *child_high = i + 1 < m_count ? &m_values[i] : high;
            if (!m_nodes[i]->validate(false, child_low, child_high, level + 1, depth))
                return false;
        }
        return true;
    }

private:
    template <typename> friend struct BPTree;

    bool _remove_value(const T &value) {
        T *position = std::lower_bound(m_values, m_values + m_count, value);
        if (position == m_values + m_count || !(*position == value))
            return false;
        std::move(position + 1, m_values + m_count, position);
        --m_count;
        return true;
    }

    void _rebalance_child(std::size_t index) {
        BPNode<T> *child = m_nodes[index];

        if (index > 0 && m_nodes[index - 1]->m_count > m_order) {
            BPNode<T> *left = m_nodes[index - 1];
            if (child->m_is_leaf) {
                const T moved = left->m_values[left->m_count - 1];
                --left->m_count;
                child->_push_value(moved);
            } else {
                BPNode<T> *moved = left->m_nodes[left->m_count - 1];
                left->m_nodes[left->m_count - 1] = nullptr;
                --left->m_count;
                for (std::size_t i = child->m_count; i > 0; --i)
                    child->m_nodes[i] = child->m_nodes[i - 1];
                child->m_nodes[0] = moved;
                ++child->m_count;
                left->_refresh_separators();
                child->_refresh_separators();
            }
        } else if (index + 1 < m_count && m_nodes[index + 1]->m_count > m_order) {
            BPNode<T> *right = m_nodes[index + 1];
            if (child->m_is_leaf) {
                const T moved = right->m_values[0];
                right->_remove_value(moved);
                child->_push_value(moved);
            } else {
                BPNode<T> *moved = right->m_nodes[0];
                for (std::size_t i = 0; i + 1 < right->m_count; ++i)
                    right->m_nodes[i] = right->m_nodes[i + 1];
                right->m_nodes[right->m_count - 1] = nullptr;
                --right->m_count;
                child->m_nodes[child->m_count++] = moved;
                right->_refresh_separators();
                child->_refresh_separators();
            }
        } else if (index > 0) {
            _merge_children(index - 1);
        } else if (index + 1 < m_count) {
            _merge_children(index);
        }
        _refresh_separators();
    }

    // Funde m_nodes[index + 1] em m_nodes[index] e descarta o da direita.
    void _merge_children(std::size_t index) {
        BPNode<T> *left = m_nodes[index];
        BPNode<T> *right = m_nodes[index + 1];

        if (left->m_is_leaf) {
            for (std::size_t i = 0; i < right->m_count; ++i)
                left->_push_value(right->m_values[i]);
            left->m_next = right->m_next;
        } else {
            for (std::size_t i = 0; i < right->m_count; ++i) {
                left->m_nodes[left->m_count++] = right->m_nodes[i];
                right->m_nodes[i] = nullptr;
            }
            left->_refresh_separators();
        }
        right->m_count = 0;
        delete right;

        for (std::size_t i = index + 1; i + 1 < m_count; ++i)
            m_nodes[i] = m_nodes[i + 1];
        m_nodes[m_count - 1] = nullptr;
        --m_count;
    }

    std::size_t _find_appropriate_index(const T &value, std::size_t *comparisons = nullptr) const {
        // Em nos internos, m_values[i] e a menor chave da subarvore a direita
        // de m_nodes[i]. Igualdade segue para a direita.
        // Pesquisa binaria pelo primeiro separador maior que value.
        std::size_t left = 0, right = m_count - 1;
        while (left < right) {
            const std::size_t middle = left + (right - left) / 2;
            if (comparisons) ++(*comparisons);
            if (value < m_values[middle])
                right = middle;
            else
                left = middle + 1;
        }
        return left;
    }

    T _find_smallest_from_right_subtree() const {
        if (m_is_leaf) {
            if (m_count == 0)
                throw std::runtime_error("Empty B+ tree leaf");
            return m_values[0];
        }
        if (m_count == 0 || !m_nodes[0])
            throw std::runtime_error("No pointers in non-leaf node");
        return m_nodes[0]->_find_smallest_from_right_subtree();
    }

    void _push_value(const T &value) {
        if (m_count >= 2 * m_order)
            throw std::runtime_error("No more room to insert values");

        T *position = std::lower_bound(m_values, m_values + m_count, value);
        if (position != m_values + m_count && *position == value)
            throw std::runtime_error("Duplicate key in B+ tree");
        std::move_backward(position, m_values + m_count, m_values + m_count + 1);
        *position = value;
        ++m_count;
    }

    void _insert_pointer_at(std::size_t index, BPNode<T> *pointer) {
        if (m_count >= 2 * m_order || index > m_count)
            throw std::runtime_error("No more room to insert child pointer");
        for (std::size_t i = m_count; i > index; --i)
            m_nodes[i] = m_nodes[i - 1];
        m_nodes[index] = pointer;
        ++m_count;
        _refresh_separators();
    }

    void _refresh_separators() {
        if (m_is_leaf)
            return;
        for (std::size_t i = 0; i + 1 < m_count; ++i)
            m_values[i] = m_nodes[i + 1]->_find_smallest_from_right_subtree();
    }
};

template <typename T>
struct BPTree {
private:
    std::size_t m_order;
    BPNode<T> *m_root;

public:
    explicit BPTree(std::size_t order) : m_order(order), m_root(nullptr) {
        if (order == 0)
            throw std::runtime_error("BPTree cannot have order zero");
    }

    ~BPTree() { delete m_root; }

    BPTree(const BPTree &) = delete;
    BPTree &operator=(const BPTree &) = delete;

    template <typename Visitor>
    void visit(Visitor visitor) const {
        if (m_root)
            m_root->visit(visitor);
    }

    void insert(const T &value) {
        // chave repetida: _push_value lanca excecao antes de alterar a folha
        if (!m_root)
            m_root = new BPNode<T>(m_order, true);

        m_root->insert(value);
        if (m_root->is_overflowing()) {
            BPNode<T> *old_root = m_root;
            BPNode<T> *right = old_root->split();
            BPNode<T> *new_root = new BPNode<T>(m_order, false);
            new_root->m_nodes[0] = old_root;
            new_root->m_nodes[1] = right;
            new_root->m_count = 2;
            new_root->m_values[0] = right->_find_smallest_from_right_subtree();
            m_root = new_root;
        }
    }

    // Retorna false se a chave nao existe.
    bool erase(const T &value) {
        if (!m_root)
            return false;
        const bool removed = m_root->erase(value);
        if (!m_root->m_is_leaf && m_root->m_count == 1) {
            BPNode<T> *only_child = m_root->m_nodes[0];
            m_root->m_nodes[0] = nullptr;
            m_root->m_count = 0;
            delete m_root;
            m_root = only_child;
        }
        return removed;
    }

    bool validate() const {
        int depth = -1;
        return !m_root || m_root->validate(true, nullptr, nullptr, 0, depth);
    }

    const T *search(const T &value, std::size_t *comparisons = nullptr) const {
        if (comparisons) *comparisons = 0;
        return m_root ? m_root->search(value, comparisons) : nullptr;
    }

    std::size_t height() const { return m_root ? m_root->height() + 1 : 0; }
    std::size_t order() const { return m_order; }
    std::size_t degree() const { return 2 * m_order; }
};
