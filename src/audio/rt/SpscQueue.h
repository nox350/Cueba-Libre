#pragma once

// Files sans verrou, un seul producteur et un seul consommateur (SPSC), à capacité fixe allouée
// à la construction. Utilisables depuis un callback audio temps réel : aucune allocation, aucun
// verrou, aucun appel système après la construction. Ce fichier n'inclut rien de Qt.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>

namespace cueba::audio {

// Arrondi à la puissance de deux supérieure (capacité des anneaux).
inline size_t nextPowerOfTwo(size_t n)
{
    size_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

// Anneau d'échantillons (float). Le producteur (décodage) écrit, le consommateur (temps réel) lit.
class SpscRing {
public:
    explicit SpscRing(size_t minCapacity)
        : m_capacity(nextPowerOfTwo(minCapacity)), m_mask(m_capacity - 1), m_data(new float[m_capacity])
    {
    }
    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;

    size_t capacity() const { return m_capacity; }
    // Nombre d'échantillons lisibles (vu du consommateur) / inscriptibles (vu du producteur).
    size_t readable() const
    {
        return m_write.load(std::memory_order_acquire) - m_read.load(std::memory_order_relaxed);
    }
    size_t writable() const
    {
        return m_capacity - (m_write.load(std::memory_order_relaxed) - m_read.load(std::memory_order_acquire));
    }

    // Producteur : copie au plus n échantillons, renvoie le nombre copié.
    size_t write(const float* src, size_t n)
    {
        const size_t w = m_write.load(std::memory_order_relaxed);
        const size_t free = m_capacity - (w - m_read.load(std::memory_order_acquire));
        n = n < free ? n : free;
        copyIn(w, src, n);
        m_write.store(w + n, std::memory_order_release);
        return n;
    }

    // Consommateur : copie au plus n échantillons, renvoie le nombre copié.
    size_t read(float* dst, size_t n)
    {
        const size_t r = m_read.load(std::memory_order_relaxed);
        const size_t avail = m_write.load(std::memory_order_acquire) - r;
        n = n < avail ? n : avail;
        copyOut(r, dst, n);
        m_read.store(r + n, std::memory_order_release);
        return n;
    }

    // Vide l'anneau. À n'appeler que lorsque ni le producteur ni le consommateur ne travaillent.
    void reset()
    {
        m_read.store(0, std::memory_order_relaxed);
        m_write.store(0, std::memory_order_relaxed);
    }

private:
    void copyIn(size_t pos, const float* src, size_t n)
    {
        const size_t i = pos & m_mask;
        const size_t first = n < m_capacity - i ? n : m_capacity - i;
        std::memcpy(m_data.get() + i, src, first * sizeof(float));
        std::memcpy(m_data.get(), src + first, (n - first) * sizeof(float));
    }
    void copyOut(size_t pos, float* dst, size_t n) const
    {
        const size_t i = pos & m_mask;
        const size_t first = n < m_capacity - i ? n : m_capacity - i;
        std::memcpy(dst, m_data.get() + i, first * sizeof(float));
        std::memcpy(dst + first, m_data.get(), (n - first) * sizeof(float));
    }

    const size_t m_capacity;
    const size_t m_mask;
    std::unique_ptr<float[]> m_data;
    // Chaque index sur sa propre ligne de cache (pas de faux partage entre producteur et
    // consommateur). Le remplissage qui en résulte est voulu : MSVC le signale (C4324).
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
    alignas(64) std::atomic<size_t> m_write{0};
    alignas(64) std::atomic<size_t> m_read{0};
#ifdef _MSC_VER
#pragma warning(pop)
#endif
};

// File de messages (commandes vers le temps réel, événements en retour). T est copiable trivialement.
template <typename T>
class SpscQueue {
    static_assert(std::is_trivially_copyable_v<T>, "messages copiables sans allocation");

public:
    explicit SpscQueue(size_t minCapacity)
        : m_capacity(nextPowerOfTwo(minCapacity)), m_mask(m_capacity - 1), m_data(new T[m_capacity])
    {
    }
    SpscQueue(const SpscQueue&) = delete;
    SpscQueue& operator=(const SpscQueue&) = delete;

    // Producteur : faux si la file est pleine (le message n'est pas perdu en silence : l'appelant le sait).
    bool push(const T& item)
    {
        const size_t w = m_write.load(std::memory_order_relaxed);
        if (w - m_read.load(std::memory_order_acquire) >= m_capacity)
            return false;
        m_data[w & m_mask] = item;
        m_write.store(w + 1, std::memory_order_release);
        return true;
    }

    // Consommateur : faux si la file est vide.
    bool pop(T& item)
    {
        const size_t r = m_read.load(std::memory_order_relaxed);
        if (r == m_write.load(std::memory_order_acquire))
            return false;
        item = m_data[r & m_mask];
        m_read.store(r + 1, std::memory_order_release);
        return true;
    }

    size_t capacity() const { return m_capacity; }

private:
    const size_t m_capacity;
    const size_t m_mask;
    std::unique_ptr<T[]> m_data;
    // Chaque index sur sa propre ligne de cache (pas de faux partage entre producteur et
    // consommateur). Le remplissage qui en résulte est voulu : MSVC le signale (C4324).
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
    alignas(64) std::atomic<size_t> m_write{0};
    alignas(64) std::atomic<size_t> m_read{0};
#ifdef _MSC_VER
#pragma warning(pop)
#endif
};

} // namespace cueba::audio
