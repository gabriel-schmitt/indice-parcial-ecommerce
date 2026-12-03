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

private:
    template <typename> friend struct BPTree;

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

    const T *search(const T &value, std::size_t *comparisons = nullptr) const {
        if (comparisons) *comparisons = 0;
        return m_root ? m_root->search(value, comparisons) : nullptr;
    }

    std::size_t height() const { return m_root ? m_root->height() + 1 : 0; }
    std::size_t order() const { return m_order; }
    std::size_t degree() const { return 2 * m_order; }
};
