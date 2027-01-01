#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

// 構造体のメンバー1個分の情報
struct MemberInfo
{
    const wchar_t* name;
    const wchar_t* typeName;
    std::size_t size;
    std::size_t alignment;
};

// 配置が決まったメンバー
struct PlacedMember
{
    std::size_t member;  // メンバーの番号
    std::size_t end;     // 直前のメンバーの終わり
    std::size_t offset;  // 置いた位置。endとの差がパディングになる
};

struct StructLayout
{
    std::vector<PlacedMember> members;
    std::size_t end = 0;       // 最後のメンバーの終わり。sizeとの差が末尾のパディングになる
    std::size_t size = 0;
    std::size_t alignment = 1;
};

// value以上で、alignmentの倍数になる最小の値
constexpr std::size_t AlignUp(std::size_t value, std::size_t alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

// メンバーをorderの順に先頭から置き、構造体の配置を求める
inline StructLayout ComputeLayout(const std::vector<MemberInfo>& members, const std::vector<std::size_t>& order)
{
    StructLayout layout;
    for (const std::size_t index : order)
    {
        const MemberInfo& member = members[index];
        const std::size_t offset = AlignUp(layout.end, member.alignment);
        layout.members.push_back({ index, layout.end, offset });
        layout.end = offset + member.size;
        layout.alignment = std::max(layout.alignment, member.alignment);
    }
    layout.size = AlignUp(layout.end, layout.alignment);
    return layout;
}
