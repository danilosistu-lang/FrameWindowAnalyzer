#pragma once

// Cache-friendly containers for the deterministic simulator & search workers.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <algorithm>
#include <utility>

namespace sim {

// ---------------------------------------------------------------------------
// SmallVec<T, N> : inline storage for the first N elements.
// ---------------------------------------------------------------------------
template <class T, size_t N>
class SmallVec {
public:
    using value_type = T;
    using iterator = T*;
    using const_iterator = const T*;

    SmallVec() = default;

    SmallVec(const SmallVec& o) { assign(o.begin(), o.end()); }

    SmallVec& operator=(const SmallVec& o) {
        if (this != &o) {
            clear();
            assign(o.begin(), o.end());
        }
        return *this;
    }

    ~SmallVec() { clear(); }

    // Element storage is either fully inline (size_ <= N) or fully spilled
    // (size_ > N, spill_.size() == size_). Never mixed, so data() + size_ is
    // always a valid range.
    void clear() noexcept {
        if (size_ <= N) {
            for (size_t i = 0; i < size_; ++i) ptr()[i].~T();
        } else {
            spill_.clear(); // destroys every element
        }
        size_ = 0;
    }

    void push_back(const T& v) {
        if (size_ < N) {
            new (&ptr()[size_]) T(v);
            ++size_;
            return;
        }
        if (size_ == N) {
            // Transition inline -> spilled: destroy inline copies, move all.
            spill_.reserve(N * 2);
            for (size_t i = 0; i < N; ++i) {
                spill_.push_back(std::move(ptr()[i]));
                ptr()[i].~T();
            }
        }
        spill_.push_back(v);
        ++size_;
    }

    template <class It>
    void assign(It first, It last) {
        clear();
        for (; first != last; ++first) push_back(*first);
    }

    [[nodiscard]] size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    T& operator[](size_t i) noexcept { return data()[i]; }
    const T& operator[](size_t i) const noexcept { return data()[i]; }

    [[nodiscard]] T* data() noexcept {
        return size_ <= N ? ptr() : spill_.data();
    }
    [[nodiscard]] const T* data() const noexcept {
        return size_ <= N ? ptr() : spill_.data();
    }

    [[nodiscard]] iterator begin() noexcept { return data(); }
    [[nodiscard]] iterator end() noexcept { return data() + size_; }
    [[nodiscard]] const_iterator begin() const noexcept { return data(); }
    [[nodiscard]] const_iterator end() const noexcept { return data() + size_; }

    void reserve(size_t n) {
        if (n > N) spill_.reserve(n);
    }

private:
    T* ptr() noexcept { return reinterpret_cast<T*>(inline_); }
    const T* ptr() const noexcept { return reinterpret_cast<const T*>(inline_); }

    alignas(T) unsigned char inline_[sizeof(T) * N]{};
    std::vector<T> spill_;
    size_t size_ = 0;
};

// ---------------------------------------------------------------------------
// FlatMap<K, V> : sorted-vector map, cache friendly for small maps.
// ---------------------------------------------------------------------------
template <class K, class V>
class FlatMap {
public:
    using Pair = std::pair<K, V>;
    using iterator = typename std::vector<Pair>::iterator;
    using const_iterator = typename std::vector<Pair>::const_iterator;

    [[nodiscard]] iterator find(const K& k) {
        auto it = std::lower_bound(v_.begin(), v_.end(), k,
            [](const Pair& p, const K& kk) { return p.first < kk; });
        return (it != v_.end() && !(k < it->first)) ? it : v_.end();
    }
    [[nodiscard]] const_iterator find(const K& k) const {
        auto it = std::lower_bound(v_.begin(), v_.end(), k,
            [](const Pair& p, const K& kk) { return p.first < kk; });
        return (it != v_.end() && !(k < it->first)) ? it : v_.end();
    }

    V& operator[](const K& k) {
        auto it = std::lower_bound(v_.begin(), v_.end(), k,
            [](const Pair& p, const K& kk) { return p.first < kk; });
        if (it != v_.end() && !(k < it->first)) return it->second;
        it = v_.insert(it, Pair{k, V{}});
        return it->second;
    }

    [[nodiscard]] bool contains(const K& k) const { return find(k) != v_.end(); }
    size_t erase(const K& k) {
        auto it = find(k);
        if (it == v_.end()) return 0;
        v_.erase(it);
        return 1;
    }

    void clear() noexcept { v_.clear(); }
    [[nodiscard]] size_t size() const noexcept { return v_.size(); }
    [[nodiscard]] bool empty() const noexcept { return v_.empty(); }

    iterator begin() noexcept { return v_.begin(); }
    iterator end() noexcept { return v_.end(); }
    const_iterator begin() const noexcept { return v_.begin(); }
    const_iterator end() const noexcept { return v_.end(); }

    void reserve(size_t n) { v_.reserve(n); }

private:
    std::vector<Pair> v_;
};

// ---------------------------------------------------------------------------
// FlatSet<K>
// ---------------------------------------------------------------------------
template <class K>
class FlatSet {
public:
    void insert(const K& k) {
        auto it = std::lower_bound(v_.begin(), v_.end(), k);
        if (it == v_.end() || *it != k) v_.insert(it, k);
    }
    [[nodiscard]] bool contains(const K& k) const {
        auto it = std::lower_bound(v_.begin(), v_.end(), k);
        return it != v_.end() && *it == k;
    }
    [[nodiscard]] bool empty() const noexcept { return v_.empty(); }
    [[nodiscard]] size_t size() const noexcept { return v_.size(); }
    void clear() noexcept { v_.clear(); }
    auto begin() const noexcept { return v_.begin(); }
    auto end() const noexcept { return v_.end(); }

private:
    std::vector<K> v_;
};

// ---------------------------------------------------------------------------
// ArenaAllocator : monotonic arena, zero-contention per search worker.
// ---------------------------------------------------------------------------
class ArenaAllocator {
public:
    explicit ArenaAllocator(size_t blockSize = 64 * 1024) : blockSize_(blockSize) {}
    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    ~ArenaAllocator() {
        for (auto& b : blocks_) ::operator delete(b.data, std::align_val_t{16});
    }

    [[nodiscard]] void* allocate(size_t bytes) {
        bytes = (bytes + 15u) & ~size_t(15u);
        if (blocks_.empty() || blocks_.back().used + bytes > blocks_.back().size) {
            const size_t want = bytes > blockSize_ ? bytes : blockSize_;
            Block b;
            b.data = static_cast<unsigned char*>(::operator new(want, std::align_val_t{16}));
            b.size = want;
            b.used = 0;
            blocks_.push_back(b);
        }
        Block& b = blocks_.back();
        void* p = b.data + b.used;
        b.used += bytes;
        return p;
    }

    template <class T, class... Args>
    T* make(Args&&... args) {
        void* mem = allocate(sizeof(T));
        return new (mem) T(std::forward<Args>(args)...);
    }

    void reset() noexcept {
        for (auto& b : blocks_) b.used = 0;
    }

    [[nodiscard]] size_t bytesUsed() const noexcept {
        size_t total = 0;
        for (const auto& b : blocks_) total += b.used;
        return total;
    }

private:
    struct Block {
        unsigned char* data = nullptr;
        size_t size = 0;
        size_t used = 0;
    };

    std::vector<Block> blocks_;
    size_t blockSize_;
};

} // namespace sim
