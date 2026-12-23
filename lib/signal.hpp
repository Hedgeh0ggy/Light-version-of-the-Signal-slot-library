#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include <slot.hpp>

namespace internal
{
    struct Link
    {
        void* signal;
        void (*disconnect)(void* signal, size_t id);
    };
}

class Connection
{
public:
    Connection() noexcept : id_(0) {}

    void disconnect()
    {
        std::shared_ptr<internal::Link> link = link_.lock();
        if (link && link->signal)
            link->disconnect(link->signal, id_);

        link_.reset();
        id_ = 0;
    }

private:
    template<typename...>
    friend class Signal;

    Connection(const std::weak_ptr<internal::Link>& link, size_t id) : link_(link), id_(id) {}

private:
    std::weak_ptr<internal::Link> link_;
    size_t id_;
};

class ScopedConnection
{
public:
    ScopedConnection() noexcept {}
    ScopedConnection(Connection connection) : connection_(std::move(connection)) {}
    ScopedConnection(ScopedConnection&& scopedConnection) noexcept : connection_(std::move(scopedConnection.connection_)) {}
    ScopedConnection(const ScopedConnection&) = delete;
    ScopedConnection& operator=(const ScopedConnection&) = delete;
    ~ScopedConnection() { connection_.disconnect(); }

    ScopedConnection& operator=(ScopedConnection&& scopedConnection) noexcept
    {
        if (this != &scopedConnection)
        {
            connection_.disconnect();
            connection_ = std::move(scopedConnection.connection_);
        }

        return *this;
    }

    void disconnect() { connection_.disconnect(); }

private:
    Connection connection_;
};

template<typename... Args>
class Signal
{
private:
    struct Entry
    {
        size_t id;
        bool isAlive;
        Slot<Args...> slot;
    };

    struct EmitGuard
    {
        explicit EmitGuard(Signal& s) noexcept : s_(s) { ++s_.depth_; }
        ~EmitGuard() { if (--s_.depth_ == 0) s_.cleanup(); }
        
        Signal& s_;
    };

    using Iterator = typename std::vector<Entry>::iterator;

public:
    Signal() noexcept : nextId_(1), depth_(0), dirty_(false) {}
    Signal(const Signal&) = delete;
    ~Signal()
    {
        assert(depth_ == 0 && "Signal destroyed during emit");
        if (link_) link_->signal = nullptr;
    }

    Signal& operator=(const Signal&) = delete;

    template<typename Obj, typename Method>
    Connection connect(Obj* obj, Method method) { return add(Slot<Args...>(obj, method)); }

    template<typename FuncType>
    Connection connect(FuncType function) { return add(Slot<Args...>(std::move(function))); }

    void disconnect(size_t id) noexcept
    {
        Iterator p = find(pending_, id);
        if (p != pending_.end())
        {
            pending_.erase(p);
            return;
        }

        Iterator it = find(entries_, id);
        if (it == entries_.end() || !it->isAlive) return;

        if (depth_ == 0)
            entries_.erase(it);
        else
        {
            it->isAlive = false;
            dirty_ = true;
        }
    }

    void disconnectAll() noexcept
    {
        pending_.clear();
        if (depth_ == 0)
            entries_.clear();
        else
        {
            for (auto& e : entries_) e.isAlive = false;
            dirty_ = true;
        }
    }

    void emit(Args... args)
    {
        if (depth_ == 0 && !pending_.empty()) flush();

        const size_t n = entries_.size();
        if (n == 0) return;

        EmitGuard guard(*this);
        for (size_t i = 0; i < n; ++i)
        {
            Entry& e = entries_[i];
            if (e.isAlive) e.slot(args...);
        }
    }

private:
    static Iterator find(std::vector<Entry>& entries, size_t id)
    {
        Iterator it = std::lower_bound(entries.begin(), entries.end(), id, [] (const Entry& entry, size_t id) { return entry.id < id; });
        return (it != entries.end() && it->id == id) ? it : entries.end();
    }

    static void disconnectThunk(void* signal, size_t id) { static_cast<Signal*>(signal)->disconnect(id); }

    Connection add(Slot<Args...>&& slot)
    {
        if (!link_)
        {
            link_ = std::make_shared<internal::Link>();
            link_->signal = this;
            link_->disconnect = &Signal::disconnectThunk;
        }

        if (depth_ == 0) flush();

        const size_t id = nextId_++;
        Entry e = {id, true, std::move(slot)};
        if (depth_ == 0 && pending_.empty()) entries_.push_back(std::move(e));
        else pending_.push_back(std::move(e));

        return Connection(link_, id);
    }

    void cleanup() noexcept
    {
        if (dirty_)
        {
            entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry& entry) { return !entry.isAlive; }), entries_.end());
            dirty_ = false;
        }
        flush();
    }

    void flush() noexcept
    {
        if (pending_.empty()) return;

        try
        {
            entries_.reserve(entries_.size() + pending_.size());
            for (size_t i = 0; i < pending_.size(); ++i) entries_.push_back(std::move(pending_[i]));
            pending_.clear();
        }
        catch(...)
        {}
    }

    unsigned int depth_;
    bool dirty_;
    std::vector<Entry> entries_;
    std::shared_ptr<internal::Link> link_;
    size_t nextId_;
    std::vector<Entry> pending_;
};