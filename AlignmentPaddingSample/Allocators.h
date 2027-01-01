#pragma once

#include <cstddef>
#include <memory>

// 先頭から順にメモリを払い出す。払い出した位置を、バッファの先頭からのバイト数で返す。
// 空きが足りないときはkFailedを返す。
constexpr std::size_t kFailed = static_cast<std::size_t>(-1);

// sizeof(T)だけを見て、空いている先頭をそのまま払い出す（誤った例）
class SizeOnlyAllocator
{
public:
    explicit SizeOnlyAllocator(std::size_t capacity)
        : capacity_(capacity)
    {
    }

    std::size_t Allocate(std::size_t size, std::size_t /*alignment*/)
    {
        if (capacity_ - used_ < size)
        {
            return kFailed;
        }
        const std::size_t offset = used_;
        used_ += size;
        return offset;
    }

private:
    std::size_t capacity_;
    std::size_t used_ = 0;
};

// alignof(T)も見て、先頭アドレスを揃えてから払い出す
class AlignedAllocator
{
public:
    AlignedAllocator(std::byte* buffer, std::size_t capacity)
        : buffer_(buffer), current_(buffer), space_(capacity)
    {
    }

    std::size_t Allocate(std::size_t size, std::size_t alignment)
    {
        // std::alignは、currentを条件に合うアドレスまで進め、その分だけspaceを減らす
        if (!std::align(alignment, size, current_, space_))
        {
            return kFailed;
        }
        std::byte* const address = static_cast<std::byte*>(current_);
        current_ = address + size;
        space_ -= size;
        return static_cast<std::size_t>(address - buffer_);
    }

private:
    std::byte* buffer_;
    void* current_;
    std::size_t space_;
};
