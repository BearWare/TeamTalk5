/*
 * Copyright (c) 2005-2018, BearWare.dk
 * 
 * Contact Information:
 *
 * Bjoern D. Rasmussen
 * Kirketoften 5
 * DK-8260 Viby J
 * Denmark
 * Email: contact@bearware.dk
 * Phone: +45 20 20 54 59
 * Web: http://www.bearware.dk
 *
 * This source code is part of the TeamTalk SDK owned by
 * BearWare.dk. Use of this file, or its compiled unit, requires a
 * TeamTalk SDK License Key issued by BearWare.dk.
 *
 * The TeamTalk SDK License Agreement along with its Terms and
 * Conditions are outlined in the file License.txt included with the
 * TeamTalk SDK distribution.
 *
 */

#if !defined(MYQUEUE_H)
#define MYQUEUE_H

#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstring>
#include <list>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

// Message block, similar to ACE_Message_Block (base/rd_ptr/wr_ptr semantics).
// Implementation in MyQueue.cpp.
class MsgBlock
{
public:
    explicit MsgBlock(std::size_t capacity);
    MsgBlock(const void* src, std::size_t len);

    MsgBlock() = delete;
    MsgBlock(const MsgBlock&) = delete;

    char* Data();
    const char* Data() const;
    char* RdPtr();
    // ACE semantics: advance read pointer by 'offset' bytes (rd_ptr(n) += n)
    void RdPtr(std::size_t offset);
    char* WrPtr();
    // ACE semantics: advance write pointer by 'offset' bytes (wr_ptr(n) += n)
    void WrPtr(std::size_t offset);
    std::size_t Capacity() const;

    // ACE semantics: unread bytes (wr_ptr - rd_ptr)
    std::size_t Length() const;
    void Length(std::size_t len);

    // ACE semantics (ACE_Message_Block::copy): copy 'len' bytes from 'src'
    // at the write pointer. The block never grows beyond its capacity.
    // Returns 0 on success, -1 if 'len' exceeds the free space after the
    // write pointer.
    int Copy(const void* src, std::size_t len);

private:
    std::vector<char> m_buf;
    std::size_t m_rd = 0; // read offset
    std::size_t m_wr = 0; // write offset
};

using msgblock_t = std::unique_ptr<MsgBlock>;

// A block type that can be queued in BasicMsgQueue must expose its
// allocated size (Capacity) and its unread size (Length) in bytes,
// like MsgBlock. These are used for the water mark and for
// BytesQueued()/LengthQueued().
template <typename T>
concept MsgBlockType = requires(const T& t) {
    { t.Capacity() } -> std::same_as<std::size_t>;
    { t.Length() }   -> std::same_as<std::size_t>;
};

// Blocking MPMC queue of blocks of type 'T' (std::list + std::mutex +
// std::condition_variable), std-library replacement for ACE_Message_Queue,
// with a water mark on the maximum number of queued bytes (like
// ACE_Message_Queue::high_water_mark). Water mark 0 means unlimited.
template <MsgBlockType T>
class BasicMsgQueue
{
public:
    using value_type = T;

    explicit BasicMsgQueue(std::size_t max_bytes = 0);
    // Set maximum number of bytes allowed in queue (0 = unlimited)
    void SetCapacity(std::size_t max_bytes);
    std::size_t GetCapacity() const;

    // Number of bytes currently queued i.e. sum of T::Capacity()
    std::size_t BytesQueued() const;

    // Total length of the queued blocks, i.e. sum of T::Length()
    std::size_t LengthQueued() const;

    // Put to back of queue. Returns false if the water mark would be
    // exceeded or the queue is closed.
    bool Put(std::unique_ptr<T> mb);

    // Get with timeout. Returns false on timeout, or when closed and empty.
    bool Get(std::unique_ptr<T>& out, std::chrono::milliseconds timeout = std::chrono::milliseconds::max());

    // PutFront to front of queue (still checking water mark).
    bool PutFront(std::unique_ptr<T> mb);

    // Flush remove all queued blocks.
    std::list<std::unique_ptr<T>> Flush();

    // Close the queue so no new elements can be added. Flushes and
    // wake up all waiters in Get()
    void Close();

    // Activate: (re)open a closed queue
    void Activate();

    // number of elements in queue
    std::size_t Size() const;

    // Peek at head block without removing it. nullptr if empty.
    // Valid until the next Get/Close.
    T* PeekHead();

private:
    // sum of T::Capacity() of the queued blocks; caller must hold m_mtx
    std::size_t BytesQueuedI() const;

    mutable std::mutex m_mtx;
    std::condition_variable m_cv;
    std::list<std::unique_ptr<T>> m_queue;
    bool m_closed = false;
    std::size_t m_water_mark = 0; // guarded by m_mtx
};

// queue of MsgBlock, used throughout the code base
using MsgQueue = BasicMsgQueue<MsgBlock>;

// implementation (template, so it must be in the header)

template <MsgBlockType T>
BasicMsgQueue<T>::BasicMsgQueue(std::size_t max_bytes)
{
    SetCapacity(max_bytes);
}

template <MsgBlockType T>
void BasicMsgQueue<T>::SetCapacity(std::size_t max_bytes)
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    m_water_mark = max_bytes;
}

template <MsgBlockType T>
std::size_t BasicMsgQueue<T>::GetCapacity() const
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    return m_water_mark;
}

template <MsgBlockType T>
std::size_t BasicMsgQueue<T>::BytesQueuedI() const
{
    std::size_t bytes = 0;
    for (auto const& mb : m_queue)
        bytes += mb->Capacity();
    return bytes;
}

template <MsgBlockType T>
std::size_t BasicMsgQueue<T>::BytesQueued() const
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    return BytesQueuedI();
}

template <MsgBlockType T>
std::size_t BasicMsgQueue<T>::LengthQueued() const
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    std::size_t len = 0;
    for (auto const& mb : m_queue)
        len += mb->Length();
    return len;
}

template <MsgBlockType T>
bool BasicMsgQueue<T>::Put(std::unique_ptr<T> mb)
{
    auto const len = mb->Capacity();
    {
        std::scoped_lock<std::mutex> lk(m_mtx);
        if (m_closed)
            return false; // queue closed
        if (m_water_mark != 0 && BytesQueuedI() + len > m_water_mark)
            return false; // water mark would be exceeded
        m_queue.push_back(std::move(mb));
    }
    m_cv.notify_one();
    return true;
}

template <MsgBlockType T>
bool BasicMsgQueue<T>::Get(std::unique_ptr<T>& out, std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lk(m_mtx);
    //wait without timeout when 'timeout' is max (wait_for with max() overflows the clock)
    if (timeout == std::chrono::milliseconds::max())
        m_cv.wait(lk, [this] { return !m_queue.empty() || m_closed; });
    else if (!m_cv.wait_for(lk, timeout, [this] { return !m_queue.empty() || m_closed; }))
        return false; // timed out
    if (m_queue.empty())
        return false; // closed and drained
    out = std::move(m_queue.front());
    m_queue.pop_front();
    return true;
}

template <MsgBlockType T>
bool BasicMsgQueue<T>::PutFront(std::unique_ptr<T> mb)
{
    {
        std::scoped_lock<std::mutex> lk(m_mtx);
        if (m_closed)
            return false; // queue closed
        if (m_water_mark != 0 && BytesQueuedI() + mb->Length() > m_water_mark)
            return false;
        m_queue.push_front(std::move(mb));
    }
    m_cv.notify_one();
    return true;
}

template <MsgBlockType T>
std::list<std::unique_ptr<T>> BasicMsgQueue<T>::Flush()
{
    std::list<std::unique_ptr<T>> removed;
    {
        std::scoped_lock<std::mutex> lk(m_mtx);
        removed.swap(m_queue);
    }
    return removed;
}

template <MsgBlockType T>
void BasicMsgQueue<T>::Close()
{
    {
        std::scoped_lock<std::mutex> lk(m_mtx);
        m_closed = true;
    }
    Flush(); // discard queued blocks
    m_cv.notify_all();
}

template <MsgBlockType T>
void BasicMsgQueue<T>::Activate()
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    m_closed = false;
}

template <MsgBlockType T>
std::size_t BasicMsgQueue<T>::Size() const
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    return m_queue.size();
}

template <MsgBlockType T>
T* BasicMsgQueue<T>::PeekHead()
{
    std::scoped_lock<std::mutex> lk(m_mtx);
    return m_queue.empty() ? nullptr : m_queue.front().get();
}

template <typename T>
class BlockingQueue
{
public:
    void Put(T e)
    {
        {
            std::scoped_lock<std::mutex> lk(m_mtx);
            m_queue.push_back(std::move(e));
        }
        m_cv.notify_one();
    }

    T Get(std::chrono::milliseconds timeout = std::chrono::milliseconds::max(), T default_value = T())
    {
        std::unique_lock<std::mutex> lk(m_mtx);
        //wait without timeout when 'timeout' is max (wait_for with max() overflows the clock)
        if (timeout == std::chrono::milliseconds::max())
            m_cv.wait(lk, [this] { return !m_queue.empty(); });
        else if (!m_cv.wait_for(lk, timeout, [this] { return !m_queue.empty(); }))
            return default_value; // timed out
        if (m_queue.empty())
            return default_value; // closed and drained
        auto e = std::move(m_queue.front());
        m_queue.pop_front();
        return e;
    }

    void Close()
    {
        Flush();
        m_cv.notify_all();
    }

    std::list<std::unique_ptr<T>> Flush()
    {
        std::list<T> removed;
        {
            std::scoped_lock<std::mutex> lk(m_mtx);
            removed.swap(m_queue);
        }
        return removed;
    }

    // number of elements in queue
    std::size_t Size() const
    {
        std::scoped_lock<std::mutex> lk(m_mtx);
        return m_queue.size();
    }

private:
    mutable std::mutex m_mtx;
    std::condition_variable m_cv;
    std::list<T> m_queue;
};
#endif
