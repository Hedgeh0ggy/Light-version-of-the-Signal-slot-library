#pragma once

#include <cassert>
#include <cstddef>
#include <cstring>
#include <new>
#include <type_traits>
#include <utility>

namespace internal
{
    template<typename FuncType, typename... Args>
    struct is_callable
    {
    private:
        template<typename AnotherFuncType>
        static auto test(int) -> decltype(std::declval<AnotherFuncType>()(std::declval<Args>()...), std::true_type());
        
        template<typename>
        static std::false_type test(...);

    public:
        static constexpr bool value = decltype(test<FuncType>(0))::value;
    };

    template<typename Obj, typename Method, typename... Args>
    struct is_method_callable
    {
    private:
        template<typename AnotherObj, typename AnotherMethod>
        static auto test(int) -> decltype((std::declval<AnotherObj*>()->*std::declval<AnotherMethod>())(std::declval<Args>()...), std::true_type());

        template<typename, typename>
        static std::false_type test(...);
    
    public:
        static constexpr bool value = decltype(test<Obj, Method>(0))::value;
    };
}

template<typename... Args>
class Slot
{
private:
    static constexpr std::size_t BUFFER_SIZE = 3 * sizeof(void*);

private:
    struct Operations
    {
        void (*invoke)(const void* buffer, Args... args);
        void (*copy)(void* destination, const void* source);
        void (*move)(void* destination, void* source);
        void (*destroy)(void* object);
    };

    template<typename T>
    struct is_fits_buffer : std::integral_constant<bool, sizeof(T) <= BUFFER_SIZE && alignof(T) <= alignof(void*) && std::is_nothrow_move_constructible<T>::value>
    {};

    template<typename T, bool isFitsBuffer = is_fits_buffer<T>::value>
    struct Implementation;

    template<typename T>
    struct Implementation<T, true>
    {
        static constexpr bool isTriviallyCopyable = std::is_trivially_copyable<T>::value;

        static void create(void* buffer, T&& value)             { new (buffer) T(std::move(value)); }
        static void invoke(const void* buffer, Args... args)    { (*static_cast<const T*>(buffer))(std::forward<Args>(args)...); }
        static void copy(void* destination, const void* source) { new (destination) T(*static_cast<const T*>(source)); }
        static void move(void* destination, void* source)       { new (destination) T(std::move(*static_cast<T*>(source))); }
        static void destroy(void* buffer)                       { static_cast<T*>(buffer)->~T(); }
    };

    template<typename T>
    struct Implementation<T, false>
    {
        using Ptr = T*;
        static constexpr bool isTriviallyCopyable = false;

        static void create(void* buffer, T&& value)             { new (buffer) Ptr(new T(std::move(value))); }
        static void invoke(const void* buffer, Args... args)    { (*static_cast<const T*>(buffer))(std::forward<Args>(args)...); }
        static void copy(void* destination, const void* source) { new (destination) Ptr(new T(*static_cast<const T*>(source))); }

        static void move(void* destination, void* source)
        {
            Ptr& sourcePtr = *static_cast<Ptr*>(source);
            new (destination) Ptr(sourcePtr);
            sourcePtr = nullptr;
        }

        static void destroy(void* buffer)
        {
            delete *static_cast<Ptr*>(buffer);
        }
    };

    template<typename Obj, typename Method>
    struct MethodCaller
    {
        Obj* obj;
        Method method;

        void operator()(Args... args) const { (obj->*method)(std::forward<Args>(args)...); }
    };

public:
    Slot() noexcept : operations_(nullptr) {}

    template<typename Obj, typename Method>
    Slot(Obj* obj, Method method) : operations_(nullptr)
    {
        static_assert(std::is_member_function_pointer<Method>::value, "Second argument must be a member function pointer");
        static_assert(internal::is_method_callable<Obj, Method, Args...>::value, "Method is not callable with the signal's arguments");
        init(MethodCaller<Obj, Method>{obj, method});
    }

    template<typename FuncType, typename = typename std::enable_if<!std::is_same<typename std::decay<FuncType>::type, Slot>::value>::type>
    Slot(FuncType function) : operations_(nullptr)
    {
        static_assert(internal::is_callable<const FuncType&, Args...>::value, "Callable is not invocable with the signal's arguments");
        init(std::move(function));
    }

    Slot(const Slot& other) : operations_(nullptr)
    {
        if (!other.operations_) return;

        if (other.operations_->copy) other.operations_->copy(buffer_, other.buffer_);
        else std::memcpy(buffer_, other.buffer_, BUFFER_SIZE);
        
        operations_ = other.operations_;
    }

    Slot(Slot&& other) noexcept : operations_(nullptr) { moveFrom(other); }

    ~Slot() { reset(); }

    Slot& operator=(const Slot& other)
    {
        if (this != &other)
        {
            Slot tmp(other);
            *this = std::move(tmp);
        }
        return *this;
    }

    Slot& operator=(Slot&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            moveFrom(other);
        }

        return *this;
    }

    explicit operator bool() const noexcept { return operations_ != nullptr; }

    void operator()(Args... args) const
    {
        assert(operations_);
        operations_->invoke(buffer_, std::forward<Args>(args)...);
    }

private:
    template<typename T>
    static const Operations* operationsFor() noexcept
    {
        using Impl = Implementation<T>;

        static const Operations operations = {
            &Impl::invoke,
            Impl::isTriviallyCopyable ? nullptr : &Impl::copy,
            Impl::isTriviallyCopyable ? nullptr : &Impl::move,
            Impl::isTriviallyCopyable ? nullptr : &Impl::destroy
        };

        return &operations;
    }

    template<typename T>
    void init(T value)
    {
        static_assert(std::is_copy_constructible<T>::value, "Callable must be copy constructible");
        static_assert(alignof(T) <= alignof(std::max_align_t), "Over-aligned callables are not supported");
        Implementation<T>::create(buffer_, std::move(value));
        operations_ = operationsFor<T>();
    }

    void reset() noexcept
    {
        if (operations_ && operations_->destroy) operations_->destroy(buffer_);
        operations_ = nullptr;
    }

    void moveFrom(Slot& other) noexcept
    {
        operations_ = other.operations_;
        if (!operations_) return;

        if (operations_->move)
        {
            operations_->move(buffer_, other.buffer_);
            operations_->destroy(other.buffer_);
        }
        else
            std::memcpy(buffer_, other.buffer_, BUFFER_SIZE);

        other.operations_ = nullptr;
    }

private:
    alignas(void*) unsigned char buffer_[BUFFER_SIZE];
    const Operations* operations_;
};