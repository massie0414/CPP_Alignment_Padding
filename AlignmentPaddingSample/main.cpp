#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "Allocators.h"
#include "Canvas.h"
#include "LayoutModel.h"
#include "Particles.h"

#pragma comment(lib, "dwmapi.lib")

namespace
{
    constexpr float kCanvasWidth = 1280.0f;
    constexpr float kCanvasHeight = 720.0f;

    constexpr Color kBackgroundColor = Rgb(25, 27, 36);
    constexpr Color kPanelColor = Rgb(36, 41, 53);
    constexpr Color kEmptyColor = Rgb(25, 27, 36);
    constexpr Color kGridColor = Rgb(62, 69, 86);
    constexpr Color kTextColor = Rgb(238, 241, 250);
    constexpr Color kSubTextColor = Rgb(160, 166, 184);
    constexpr Color kDarkTextColor = Rgb(25, 27, 36);
    constexpr Color kYellow = Rgb(255, 214, 92);
    constexpr Color kGreen = Rgb(126, 217, 140);
    constexpr Color kRed = Rgb(255, 107, 107);
    constexpr Color kPaddingColor = Rgb(112, 62, 72);
    constexpr Color kPaddingTextColor = Rgb(240, 170, 178);
    constexpr Color kVec4Color = Rgb(190, 150, 255);

    // active、x、kind、yの色
    constexpr std::array<Color, 4> kMemberColors = { Rgb(255, 196, 84), Rgb(86, 188, 255), Rgb(140, 214, 120), Rgb(255, 150, 110) };

    enum class Page
    {
        Layout,  // 2つの構造体の配置
        Reorder, // メンバーの並べ替え
        Array,   // 配列と末尾のパディング
        Alignas, // alignasとメモリの払い出し
    };
    constexpr std::array<const wchar_t*, 4> kPageNames = { L"1 構造体の配置", L"2 並べ替え", L"3 配列", L"4 alignas" };

    // メンバーの番号は、ParticleAの宣言順
    const std::vector<MemberInfo> kMembers = {
        { L"active", L"uint8_t", sizeof(std::uint8_t), alignof(std::uint8_t) },
        { L"x", L"float", sizeof(float), alignof(float) },
        { L"kind", L"uint8_t", sizeof(std::uint8_t), alignof(std::uint8_t) },
        { L"y", L"float", sizeof(float), alignof(float) },
    };
    const std::vector<std::size_t> kOrderA = { 0, 1, 2, 3 };
    const std::vector<std::size_t> kOrderB = { 1, 3, 0, 2 };

    // コンパイラが決めた配置。番号はkMembersと同じ。
    constexpr std::array<std::size_t, 4> kOffsetsA = {
        offsetof(ParticleA, active), offsetof(ParticleA, x), offsetof(ParticleA, kind), offsetof(ParticleA, y) };
    constexpr std::array<std::size_t, 4> kOffsetsB = {
        offsetof(ParticleB, active), offsetof(ParticleB, x), offsetof(ParticleB, kind), offsetof(ParticleB, y) };

    constexpr int kFieldWidth = 366;
    constexpr int kFieldHeight = 180;

    constexpr std::size_t kMemoryBytes = 64;
    constexpr int kArrayCount = 4;
    constexpr int kRequestCount = 4;

    constexpr float kStepSeconds = 2.0f;
    constexpr float kHoldSeconds = 4.0f;
    constexpr float kMoveSeconds = 0.4f;

    Canvas g_canvas(kCanvasWidth, kCanvasHeight);
    Page g_page = Page::Layout;
    int g_step = 0;            // 図を何段階まで進めたか
    float g_stepTime = 0.0f;   // 今の段階になってからの秒数
    bool g_isPaused = false;

    Fireworks g_fireworks(static_cast<float>(kFieldWidth), static_cast<float>(kFieldHeight));
    float g_fireworksTime = 0.0f;
    std::vector<ParticleA> g_particlesA(kParticleCount);
    std::vector<ParticleB> g_particlesB(kParticleCount);
    std::vector<std::uint32_t> g_fieldPixels(static_cast<std::size_t>(kFieldWidth) * kFieldHeight * 2); // 上がA、下がB

    std::vector<std::size_t> g_order = kOrderA;      // 並べ替えの画面での宣言順
    std::size_t g_selected = 0;                      // 選んでいる位置
    std::array<float, 4> g_shownOffsets = {};        // 表示中のメンバーの位置（なめらかに動かす）

    template <class... Args>
    std::wstring Format(const wchar_t* format, Args... args)
    {
        wchar_t buffer[256];
        swprintf_s(buffer, format, args...);
        return buffer;
    }

    std::wstring WithCommas(std::size_t value)
    {
        std::wstring text = std::to_wstring(value);
        for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3)
        {
            text.insert(static_cast<std::size_t>(i), L",");
        }
        return text;
    }

    Color WithAlpha(Color color, float alpha)
    {
        color.a = alpha;
        return color;
    }

    // ------------------------------------------------------------
    // 更新
    // ------------------------------------------------------------
    int GetMaxStep(Page page)
    {
        switch (page)
        {
        case Page::Layout: return static_cast<int>(kMembers.size()) + 1; // メンバーを置いたあと、末尾を揃える
        case Page::Array: return kArrayCount;
        case Page::Alignas: return kRequestCount;
        default: return 0;
        }
    }

    void SetStep(int step)
    {
        g_step = step;
        g_stepTime = 0.0f;
    }

    void Restart()
    {
        SetStep(0);
        g_isPaused = false;
        g_order = kOrderA;
        g_selected = 0;
        const StructLayout layout = ComputeLayout(kMembers, g_order);
        for (const PlacedMember& placed : layout.members)
        {
            g_shownOffsets[placed.member] = static_cast<float>(placed.offset);
        }
    }

    template <class Particle>
    void PlotParticles(const std::vector<Particle>& particles, int top)
    {
        constexpr std::array<std::uint32_t, Fireworks::kKindCount> kColors = { 0xFFFFC454, 0xFF56BCFF, 0xFF8CD678, 0xFFFF8FA8 };
        for (const Particle& p : particles)
        {
            const int x = static_cast<int>(p.x);
            const int y = static_cast<int>(p.y);
            if (p.active && p.x >= 0.0f && p.y >= 0.0f && x < kFieldWidth && y < kFieldHeight)
            {
                g_fieldPixels[static_cast<std::size_t>(top + y) * kFieldWidth + x] = kColors[p.kind];
            }
        }
    }

    void Update(float deltaTime)
    {
        g_stepTime += deltaTime;
        const int maxStep = GetMaxStep(g_page);
        if (!g_isPaused && maxStep > 0)
        {
            if (g_step < maxStep && g_stepTime >= kStepSeconds)
            {
                SetStep(g_step + 1);
            }
            else if (g_step == maxStep && g_stepTime >= kHoldSeconds)
            {
                SetStep(0);
            }
        }

        if (g_page == Page::Layout)
        {
            g_fireworksTime += deltaTime;
            g_fireworks.Update(g_particlesA, g_fireworksTime);
            g_fireworks.Update(g_particlesB, g_fireworksTime);
            std::fill(g_fieldPixels.begin(), g_fieldPixels.end(), 0xFF10121A);
            PlotParticles(g_particlesA, 0);
            PlotParticles(g_particlesB, kFieldHeight);
        }

        const StructLayout layout = ComputeLayout(kMembers, g_order);
        const float rate = 1.0f - std::exp(-deltaTime * 12.0f);
        for (const PlacedMember& placed : layout.members)
        {
            float& shown = g_shownOffsets[placed.member];
            shown += (static_cast<float>(placed.offset) - shown) * rate;
        }
    }

    void OnKeyDown(HWND hwnd, WPARAM key)
    {
        switch (key)
        {
        case '1':
        case '2':
        case '3':
        case '4':
            g_page = static_cast<Page>(key - '1');
            SetStep(0);
            break;
        case VK_SPACE:
            g_isPaused = !g_isPaused;
            break;
        case VK_LEFT:
            if (g_page == Page::Reorder)
            {
                g_selected = (g_selected + g_order.size() - 1) % g_order.size();
            }
            break;
        case VK_RIGHT:
            if (g_page == Page::Reorder)
            {
                g_selected = (g_selected + 1) % g_order.size();
            }
            else
            {
                g_isPaused = true;
                SetStep(g_step < GetMaxStep(g_page) ? g_step + 1 : 0);
            }
            break;
        case VK_RETURN:
            // 右隣と入れ替える。選んだメンバーを選んだままにする。
            if (g_page == Page::Reorder && g_selected + 1 < g_order.size())
            {
                std::swap(g_order[g_selected], g_order[g_selected + 1]);
                ++g_selected;
            }
            break;
        case 'R':
            Restart();
            break;
        case VK_ESCAPE:
            DestroyWindow(hwnd);
            break;
        }
    }

    // ------------------------------------------------------------
    // 1行に並べたバイトの図
    // ------------------------------------------------------------
    constexpr std::size_t kStripBytes = 16;
    constexpr float kStripCell = 48.0f;
    constexpr float kStripHeight = 54.0f;

    void DrawStripBackground(Canvas& g, float left, float top)
    {
        const float width = kStripCell * static_cast<float>(kStripBytes);
        g.FillRect(kEmptyColor, { left, top, width, kStripHeight });
        for (std::size_t i = 0; i <= kStripBytes; ++i)
        {
            const float x = left + kStripCell * static_cast<float>(i);
            const bool isBoundary = i % alignof(float) == 0;
            g.DrawLine(isBoundary ? kSubTextColor : kGridColor, x, isBoundary ? top - 6.0f : top, x, top + kStripHeight, isBoundary ? 2.0f : 1.0f);
            g.DrawText(std::to_wstring(i), x, top - 27.0f, 14.0f, isBoundary ? kTextColor : kSubTextColor, Align::Center, isBoundary);
        }
    }

    void DrawStripMember(Canvas& g, float left, float top, std::size_t index, float offset, float alpha)
    {
        const MemberInfo& member = kMembers[index];
        const float x = left + kStripCell * offset;
        const float width = kStripCell * static_cast<float>(member.size);
        g.FillRect(WithAlpha(kMemberColors[index], alpha), { x + 1.5f, top + 1.5f, width - 3.0f, kStripHeight - 3.0f });
        const float textSize = member.size == 1 ? 14.0f : 20.0f;
        g.DrawText(member.name, x + width * 0.5f, top + (kStripHeight - textSize * 1.35f) * 0.5f, textSize,
            WithAlpha(kDarkTextColor, alpha), Align::Center, true);
    }

    void DrawStripPadding(Canvas& g, float left, float top, std::size_t begin, std::size_t end, float alpha)
    {
        for (std::size_t i = begin; i < end; ++i)
        {
            const float x = left + kStripCell * static_cast<float>(i);
            g.FillRect(WithAlpha(kPaddingColor, alpha), { x + 1.5f, top + 1.5f, kStripCell - 3.0f, kStripHeight - 3.0f });
            g.DrawText(L"空き", x + kStripCell * 0.5f, top + 17.0f, 14.0f, WithAlpha(kPaddingTextColor, alpha), Align::Center);
        }
    }

    // ------------------------------------------------------------
    // 1: 構造体の配置
    // ------------------------------------------------------------
    std::wstring DescribeStep(const StructLayout& layout, int step)
    {
        if (step == 0)
        {
            return L"メンバーを宣言した順に、先頭から置いていきます。";
        }
        if (step <= static_cast<int>(layout.members.size()))
        {
            const PlacedMember& placed = layout.members[static_cast<std::size_t>(step) - 1];
            const MemberInfo& member = kMembers[placed.member];
            if (placed.offset == placed.end)
            {
                return Format(L"%s: %zuは%zuの倍数なので、そのまま%zuに置く。", member.name, placed.end, member.alignment, placed.offset);
            }
            return Format(L"%s: %zuは%zuの倍数ではないので、%zuバイト空けて%zuに置く。",
                member.name, placed.end, member.alignment, placed.offset - placed.end, placed.offset);
        }
        if (layout.size == layout.end)
        {
            return Format(L"末尾: %zuは%zuの倍数なので、このまま%zuバイト。", layout.end, layout.alignment, layout.size);
        }
        return Format(L"末尾: %zuは%zuの倍数ではないので、%zuバイト加えて%zuバイト。",
            layout.end, layout.alignment, layout.size - layout.end, layout.size);
    }

    void DrawStructPanel(Canvas& g, float top, const wchar_t* name, const std::vector<std::size_t>& order,
        const std::array<std::size_t, 4>& offsets, std::size_t size, std::size_t alignment, float imageTop)
    {
        constexpr float kLeft = 60.0f;
        const StructLayout layout = ComputeLayout(kMembers, order);
        g.FillRect(kPanelColor, { 40.0f, top, 1200.0f, 236.0f });
        g.DrawText(name, kLeft, top + 10.0f, 22.0f, kTextColor, Align::Left, true);

        // 宣言順
        float x = 190.0f;
        for (const std::size_t index : order)
        {
            g.FillRect(kMemberColors[index], { x, top + 20.0f, 10.0f, 14.0f });
            g.DrawText(Format(L"%s %s", kMembers[index].typeName, kMembers[index].name), x + 16.0f, top + 14.0f, 16.0f, kSubTextColor);
            x += kMembers[index].size == 1 ? 128.0f : 84.0f;
        }

        // バイトの図
        const float stripTop = top + 82.0f;
        DrawStripBackground(g, kLeft, stripTop);
        const float move = std::min(g_stepTime / kMoveSeconds, 1.0f);
        const float ease = 1.0f - (1.0f - move) * (1.0f - move);
        const int memberCount = static_cast<int>(layout.members.size());
        for (int i = 0; i < std::min(g_step, memberCount); ++i)
        {
            const PlacedMember& placed = layout.members[static_cast<std::size_t>(i)];
            const float t = i == g_step - 1 ? ease : 1.0f;
            DrawStripPadding(g, kLeft, stripTop, placed.end, placed.offset, t);
            DrawStripMember(g, kLeft, stripTop - (1.0f - t) * 40.0f, placed.member, static_cast<float>(placed.offset), t);
        }
        if (g_step > memberCount)
        {
            DrawStripPadding(g, kLeft, stripTop, layout.end, layout.size, ease);
            g.DrawRect(kYellow, { kLeft, stripTop, kStripCell * static_cast<float>(layout.size), kStripHeight }, 3.0f);
            g.DrawText(Format(L"sizeof = %zu", size), 828.0f, top + 9.0f, 22.0f, kYellow, Align::Right, true);
        }
        g.DrawText(DescribeStep(layout, g_step), kLeft, top + 150.0f, 19.0f, kTextColor);

        // コンパイラが決めた配置との照合
        bool isSame = layout.size == size && layout.alignment == alignment;
        std::wstring text = L"コンパイラの配置: ";
        for (const PlacedMember& placed : layout.members)
        {
            isSame = isSame && placed.offset == offsets[placed.member];
            text += Format(L"%s=%zu　", kMembers[placed.member].name, offsets[placed.member]);
        }
        text += Format(L"sizeof=%zu　alignof=%zu", size, alignment);
        g.DrawText(text, kLeft, top + 184.0f, 16.0f, kSubTextColor);
        g.DrawText(isSame ? L"図と一致" : L"図と不一致", 828.0f, top + 184.0f, 16.0f, isSame ? kGreen : kRed, Align::Right);

        // 花火
        const Rect field = { 860.0f, top + 14.0f, static_cast<float>(kFieldWidth), static_cast<float>(kFieldHeight) };
        g.DrawImage({ 0.0f, imageTop, field.width, field.height }, field);
        g.DrawText(WithCommas(kParticleCount) + L"個の配列", field.x, top + 202.0f, 16.0f, kSubTextColor);
        g.DrawText(WithCommas(size * kParticleCount) + L" バイト", field.x + field.width, top + 199.0f, 19.0f, kTextColor, Align::Right, true);
    }

    void DrawLayoutPage(Canvas& g)
    {
        g.UpdateImage(g_fieldPixels.data(), kFieldWidth, kFieldHeight * 2);
        DrawStructPanel(g, 100.0f, L"ParticleA", kOrderA, kOffsetsA, sizeof(ParticleA), alignof(ParticleA), 0.0f);
        DrawStructPanel(g, 346.0f, L"ParticleB", kOrderB, kOffsetsB, sizeof(ParticleB), alignof(ParticleB), static_cast<float>(kFieldHeight));

        // 配列全体の大きさ
        constexpr float kTop = 592.0f;
        constexpr float kBarLeft = 190.0f;
        constexpr float kBarWidth = 638.0f;
        constexpr std::size_t kTotalA = sizeof(ParticleA) * kParticleCount;
        constexpr std::size_t kTotalB = sizeof(ParticleB) * kParticleCount;
        constexpr float kScale = kBarWidth / static_cast<float>(std::max(kTotalA, kTotalB));
        g.FillRect(kPanelColor, { 40.0f, kTop, 1200.0f, 58.0f });
        g.DrawText(L"配列の大きさ", 60.0f, kTop + 16.0f, 17.0f, kTextColor, Align::Left, true);
        g.FillRect(kMemberColors[3], { kBarLeft, kTop + 9.0f, static_cast<float>(kTotalA) * kScale, 18.0f });
        g.FillRect(kMemberColors[1], { kBarLeft, kTop + 31.0f, static_cast<float>(kTotalB) * kScale, 18.0f });
        g.DrawText(L"A", kBarLeft + 8.0f, kTop + 8.0f, 14.0f, kDarkTextColor, Align::Left, true);
        g.DrawText(L"B", kBarLeft + 8.0f, kTop + 30.0f, 14.0f, kDarkTextColor, Align::Left, true);
        g.DrawText(L"差 " + WithCommas(kTotalA - kTotalB) + L" バイト", 860.0f, kTop + 13.0f, 20.0f, kYellow, Align::Left, true);
        const bool isSame = IsSame(g_particlesA, g_particlesB);
        g.DrawText(isSame ? L"中身の値は同じ" : L"中身の値が違う", 1226.0f, kTop + 17.0f, 16.0f, isSame ? kGreen : kRed, Align::Right);
    }

    // ------------------------------------------------------------
    // 2: 並べ替え
    // ------------------------------------------------------------
    void DrawReorderPage(Canvas& g)
    {
        const StructLayout layout = ComputeLayout(kMembers, g_order);

        // 宣言順のカード
        g.FillRect(kPanelColor, { 40.0f, 100.0f, 1200.0f, 140.0f });
        g.DrawText(L"宣言する順番", 60.0f, 112.0f, 20.0f, kTextColor, Align::Left, true);
        g.DrawText(L"←→で選び、Enterで右隣と入れ替えます。", 204.0f, 115.0f, 16.0f, kSubTextColor);
        for (std::size_t i = 0; i < g_order.size(); ++i)
        {
            const Rect card = { 60.0f + 200.0f * static_cast<float>(i), 156.0f, 168.0f, 66.0f };
            const MemberInfo& member = kMembers[g_order[i]];
            g.FillRect(kMemberColors[g_order[i]], card);
            g.DrawText(member.name, card.x + card.width * 0.5f, card.y + 6.0f, 22.0f, kDarkTextColor, Align::Center, true);
            g.DrawText(Format(L"%s (%zuバイト)", member.typeName, member.size), card.x + card.width * 0.5f, card.y + 38.0f, 14.0f, kDarkTextColor, Align::Center);
            if (i == g_selected)
            {
                g.DrawRect(kTextColor, { card.x - 5.0f, card.y - 5.0f, card.width + 10.0f, card.height + 10.0f }, 3.0f);
            }
            if (i + 1 < g_order.size())
            {
                g.DrawText(L"→", card.x + 184.0f, card.y + 18.0f, 20.0f, kSubTextColor, Align::Center);
            }
        }

        // バイトの図
        constexpr float kLeft = 60.0f;
        constexpr float kStripTop = 296.0f;
        g.FillRect(kPanelColor, { 40.0f, 250.0f, 1200.0f, 150.0f });
        DrawStripBackground(g, kLeft, kStripTop);
        std::size_t paddingBytes = layout.size - layout.end;
        for (const PlacedMember& placed : layout.members)
        {
            DrawStripPadding(g, kLeft, kStripTop, placed.end, placed.offset, 1.0f);
            paddingBytes += placed.offset - placed.end;
        }
        DrawStripPadding(g, kLeft, kStripTop, layout.end, layout.size, 1.0f);
        for (std::size_t i = 0; i < kMembers.size(); ++i)
        {
            DrawStripMember(g, kLeft, kStripTop, i, g_shownOffsets[i], 1.0f);
        }
        g.DrawRect(kYellow, { kLeft, kStripTop, kStripCell * static_cast<float>(layout.size), kStripHeight }, 3.0f);
        g.DrawText(Format(L"データ %zuバイト ＋ 空き %zuバイト", layout.size - paddingBytes, paddingBytes), kLeft, 362.0f, 17.0f, kSubTextColor);
        g.DrawText(Format(L"%zuバイト", layout.size), 880.0f, 284.0f, 38.0f, kYellow, Align::Left, true);
        g.DrawText(WithCommas(kParticleCount) + L"個で " + WithCommas(layout.size * kParticleCount) + L" バイト", 880.0f, 346.0f, 18.0f, kTextColor);

        // すべての並べ方
        g.FillRect(kPanelColor, { 40.0f, 410.0f, 1200.0f, 240.0f });
        std::vector<std::size_t> order(kMembers.size());
        std::iota(order.begin(), order.end(), std::size_t{ 0 });
        constexpr float kMiniCell = 7.5f;
        int count = 0;
        int smallCount = 0;
        do
        {
            const StructLayout candidate = ComputeLayout(kMembers, order);
            const float x = 60.0f + 196.0f * static_cast<float>(count % 6);
            const float y = 458.0f + 46.0f * static_cast<float>(count / 6);
            const float width = kMiniCell * static_cast<float>(candidate.size);
            const bool isSmall = candidate.size == sizeof(ParticleB);
            g.FillRect(kPaddingColor, { x, y, width, 26.0f });
            for (const PlacedMember& placed : candidate.members)
            {
                g.FillRect(kMemberColors[placed.member], { x + kMiniCell * static_cast<float>(placed.offset) + 0.5f, y,
                    kMiniCell * static_cast<float>(kMembers[placed.member].size) - 1.0f, 26.0f });
            }
            g.DrawText(std::to_wstring(candidate.size), x + 128.0f, y + 1.0f, 17.0f, isSmall ? kGreen : kSubTextColor, Align::Left, isSmall);
            if (order == g_order)
            {
                g.DrawRect(kYellow, { x - 7.0f, y - 7.0f, 168.0f, 40.0f }, 2.5f);
            }
            smallCount += isSmall ? 1 : 0;
            ++count;
        } while (std::next_permutation(order.begin(), order.end()));
        g.DrawText(Format(L"%d通りの並べ方", count), 60.0f, 420.0f, 18.0f, kTextColor, Align::Left, true);
        g.DrawText(Format(L"%zuバイトになるのは%d通り。1バイトのメンバーが隣り合っています。", sizeof(ParticleB), smallCount),
            216.0f, 422.0f, 16.0f, kSubTextColor);
    }

    // ------------------------------------------------------------
    // 3と4: 16バイトずつ折り返したメモリの図
    // ------------------------------------------------------------
    constexpr float kMemoryPanelWidth = 592.0f;
    constexpr float kMemoryCell = 33.0f;
    constexpr float kMemoryRowHeight = 38.0f;
    constexpr float kMemoryRowPitch = 70.0f;
    constexpr float kMemoryTop = 218.0f;
    constexpr std::size_t kMemoryColumns = 16;

    float GetMemoryLeft(float panelLeft)
    {
        return panelLeft + 46.0f;
    }

    void DrawMemoryPanel(Canvas& g, float left, const wchar_t* title, const Color& titleColor, const wchar_t* description, std::size_t boundary)
    {
        g.FillRect(kPanelColor, { left, 100.0f, kMemoryPanelWidth, 420.0f });
        g.DrawText(title, left + 18.0f, 110.0f, 22.0f, titleColor, Align::Left, true);
        g.DrawText(description, left + 18.0f, 146.0f, 16.0f, kSubTextColor);

        const float memoryLeft = GetMemoryLeft(left);
        for (std::size_t column = 0; column < kMemoryColumns; ++column)
        {
            g.DrawText(std::to_wstring(column), memoryLeft + kMemoryCell * (static_cast<float>(column) + 0.5f), 188.0f, 13.0f,
                column % boundary == 0 ? kTextColor : kSubTextColor, Align::Center, column % boundary == 0);
        }
        for (std::size_t row = 0; row < kMemoryBytes / kMemoryColumns; ++row)
        {
            const float y = kMemoryTop + kMemoryRowPitch * static_cast<float>(row);
            g.FillRect(kEmptyColor, { memoryLeft, y, kMemoryCell * static_cast<float>(kMemoryColumns), kMemoryRowHeight });
            g.DrawText(std::to_wstring(row * kMemoryColumns), memoryLeft - 10.0f, y + 8.0f, 15.0f, kSubTextColor, Align::Right);
            for (std::size_t column = 0; column <= kMemoryColumns; ++column)
            {
                const float x = memoryLeft + kMemoryCell * static_cast<float>(column);
                const bool isBoundary = column % boundary == 0;
                g.DrawLine(isBoundary ? kSubTextColor : kGridColor, x, isBoundary ? y - 5.0f : y, x, y + kMemoryRowHeight, isBoundary ? 2.0f : 1.0f);
            }
        }
    }

    // [offset, offset + size) を、行ごとに分けて処理する。drawには、範囲と、先頭の部分かどうかを渡す。
    template <class Draw>
    void ForEachMemoryRow(float panelLeft, std::size_t offset, std::size_t size, Draw draw)
    {
        const std::size_t end = std::min(offset + size, kMemoryBytes);
        bool isFirst = true;
        while (offset < end)
        {
            const std::size_t row = offset / kMemoryColumns;
            const std::size_t rowEnd = std::min(end, (row + 1) * kMemoryColumns);
            draw(Rect{ GetMemoryLeft(panelLeft) + kMemoryCell * static_cast<float>(offset % kMemoryColumns),
                kMemoryTop + kMemoryRowPitch * static_cast<float>(row),
                kMemoryCell * static_cast<float>(rowEnd - offset), kMemoryRowHeight }, isFirst);
            isFirst = false;
            offset = rowEnd;
        }
    }

    void DrawMemoryBlock(Canvas& g, float panelLeft, std::size_t offset, std::size_t size, const std::wstring& label,
        const Color& color, const Color& textColor, bool isMisaligned, float alpha)
    {
        ForEachMemoryRow(panelLeft, offset, size, [&](const Rect& rect, bool isFirst)
        {
            const Rect inner = { rect.x + 1.0f, rect.y + 1.0f, rect.width - 2.0f, rect.height - 2.0f };
            g.FillRect(WithAlpha(color, alpha), inner);
            if (isMisaligned)
            {
                g.DrawRect(WithAlpha(kRed, alpha), { rect.x + 2.0f, rect.y + 2.0f, rect.width - 4.0f, rect.height - 4.0f }, 4.0f);
            }
            if (isFirst)
            {
                g.DrawText(label, rect.x + rect.width * 0.5f, rect.y + 7.0f, 16.0f, WithAlpha(textColor, alpha), Align::Center, true);
            }
        });
    }

    // 範囲の下に、線と名前を付ける
    void DrawMemoryCaption(Canvas& g, float panelLeft, std::size_t offset, std::size_t size, const std::wstring& label, const Color& color)
    {
        ForEachMemoryRow(panelLeft, offset, size, [&](const Rect& rect, bool isFirst)
        {
            g.FillRect(color, { rect.x + 2.0f, rect.y + rect.height + 3.0f, rect.width - 4.0f, 3.0f });
            if (isFirst)
            {
                g.DrawText(label, rect.x + 2.0f, rect.y + rect.height + 6.0f, 13.0f, color);
            }
        });
    }

    // 図の下の説明
    void DrawMemoryNote(Canvas& g, float left, const std::wstring& line1, const std::wstring& line2, const Color& line2Color)
    {
        g.FillRect(kPanelColor, { left, 530.0f, kMemoryPanelWidth, 120.0f });
        g.DrawText(line1, left + 18.0f, 546.0f, 18.0f, kTextColor);
        g.DrawText(line2, left + 18.0f, 590.0f, 22.0f, line2Color, Align::Left, true);
    }

    // ------------------------------------------------------------
    // 3: 配列と末尾のパディング
    // ------------------------------------------------------------
    void DrawArrayPanel(Canvas& g, float left, std::size_t stride)
    {
        const StructLayout layout = ComputeLayout(kMembers, kOrderB);
        const float ease = std::min(g_stepTime / kMoveSeconds, 1.0f);
        for (int i = 0; i < g_step; ++i)
        {
            const std::size_t base = stride * static_cast<std::size_t>(i);
            const bool isCurrent = i == g_step - 1;
            const float alpha = isCurrent ? ease : 1.0f;
            for (const PlacedMember& placed : layout.members)
            {
                const MemberInfo& member = kMembers[placed.member];
                const std::size_t offset = base + placed.offset;
                DrawMemoryBlock(g, left, offset, member.size, std::wstring(member.name).substr(0, 1), kMemberColors[placed.member],
                    kDarkTextColor, offset % member.alignment != 0, alpha);
            }
            for (std::size_t offset = base + layout.end; offset < base + stride; ++offset)
            {
                DrawMemoryBlock(g, left, offset, 1, L"空", kPaddingColor, kPaddingTextColor, false, alpha);
            }
            DrawMemoryCaption(g, left, base, stride, Format(L"[%d]", i), isCurrent ? kYellow : kSubTextColor);
        }

        if (g_step == 0)
        {
            DrawMemoryNote(g, left, L"ParticleBを、配列の先頭から順に並べます。", L"", kTextColor);
            return;
        }
        const std::size_t index = static_cast<std::size_t>(g_step) - 1;
        const std::size_t offset = stride * index;
        const std::size_t remainder = offset % alignof(float);
        DrawMemoryNote(g, left,
            Format(L"[%zu]のx: %zuバイト × %zu = %zu。%zuで割った余りは%zu。", index, stride, index, offset, alignof(float), remainder),
            remainder == 0 ? L"4バイト境界に揃っている" : L"4バイト境界からずれている", remainder == 0 ? kGreen : kRed);
    }

    void DrawArrayPage(Canvas& g)
    {
        const StructLayout layout = ComputeLayout(kMembers, kOrderB);
        constexpr float kRight = 648.0f;
        DrawMemoryPanel(g, 40.0f, L"末尾のPaddingあり（12バイト間隔）", kGreen, L"実際のParticleBの配列。どの要素のxとyも、4の倍数から始まります。", alignof(float));
        DrawArrayPanel(g, 40.0f, sizeof(ParticleB));
        DrawMemoryPanel(g, kRight, L"もし末尾のPaddingがなければ（10バイト間隔）", kRed, L"データだけを詰めて並べた場合。赤い枠は、4の倍数から始まらないfloat。", alignof(float));
        DrawArrayPanel(g, kRight, layout.end);
    }

    // ------------------------------------------------------------
    // 4: alignasとメモリの払い出し
    // ------------------------------------------------------------
    alignas(Vec4) std::array<std::byte, kMemoryBytes> g_buffer;

    template <class Allocator>
    void DrawAllocatorPanel(Canvas& g, float left, Allocator allocator)
    {
        const float ease = std::min(g_stepTime / kMoveSeconds, 1.0f);
        std::wstring line1 = L"ParticleBとVec4を、交互に払い出します。";
        std::wstring line2;
        Color line2Color = kTextColor;
        std::size_t end = 0;
        for (int i = 0; i < g_step; ++i)
        {
            const bool isVec4 = i % 2 == 1;
            const wchar_t* const name = isVec4 ? L"Vec4" : L"ParticleB";
            const std::size_t size = isVec4 ? sizeof(Vec4) : sizeof(ParticleB);
            const std::size_t alignment = isVec4 ? alignof(Vec4) : alignof(ParticleB);
            const std::size_t offset = allocator.Allocate(size, alignment);
            if (offset == kFailed)
            {
                break;
            }

            const float alpha = i == g_step - 1 ? ease : 1.0f;
            const std::size_t remainder = offset % alignment;
            for (std::size_t skipped = end; skipped < offset; ++skipped)
            {
                DrawMemoryBlock(g, left, skipped, 1, L"空", kPaddingColor, kPaddingTextColor, false, alpha);
            }
            DrawMemoryBlock(g, left, offset, size, name, isVec4 ? kVec4Color : kMemberColors[1], kDarkTextColor, remainder != 0, alpha);
            end = offset + size;

            line1 = Format(L"%s (alignof = %zu): 先頭は%zu。%zuで割った余りは%zu。", name, alignment, offset, alignment, remainder);
            line2 = Format(remainder == 0 ? L"%zuバイト境界に揃っている" : L"%zuバイト境界からずれている", alignment);
            line2Color = remainder == 0 ? kGreen : kRed;
        }
        DrawMemoryNote(g, left, line1, line2, line2Color);
    }

    void DrawAlignasPage(Canvas& g)
    {
        constexpr float kRight = 648.0f;
        DrawMemoryPanel(g, 40.0f, L"sizeofだけを見て払い出す", kRed, L"空いている所から詰めて渡します。Vec4が16バイト境界からずれます。", alignof(Vec4));
        DrawAllocatorPanel(g, 40.0f, SizeOnlyAllocator(g_buffer.size()));
        DrawMemoryPanel(g, kRight, L"alignofも見て払い出す", kGreen, L"std::alignで先頭を揃えてから渡します。飛ばした分は空きになります。", alignof(Vec4));
        DrawAllocatorPanel(g, kRight, AlignedAllocator(g_buffer.data(), g_buffer.size()));
    }

    // ------------------------------------------------------------
    // 画面全体
    // ------------------------------------------------------------
    void DrawScene(Canvas& g)
    {
        constexpr std::array<const wchar_t*, 4> kDescriptions = {
            L"メンバーの型と数は同じです。宣言する順番だけで、構造体の大きさが変わります。",
            L"メンバーを並べ替えて、空きバイトがどう変わるかを確かめます。",
            L"末尾のPaddingは、配列の次の要素を揃えるために入ります。",
            L"alignas(16)を付けたVec4は、16の倍数のアドレスに置く必要があります。",
        };
        const std::size_t page = static_cast<std::size_t>(g_page);
        g.DrawText(L"Alignment / Paddingのサンプル", 40.0f, 14.0f, 28.0f, kTextColor, Align::Left, true);
        g.DrawText(kDescriptions[page], 40.0f, 60.0f, 17.0f, kSubTextColor);
        for (std::size_t i = 0; i < kPageNames.size(); ++i)
        {
            const Rect tab = { 640.0f + 152.0f * static_cast<float>(i), 20.0f, 144.0f, 32.0f };
            g.FillRect(i == page ? kYellow : kPanelColor, tab);
            g.DrawText(kPageNames[i], tab.x + tab.width * 0.5f, tab.y + 5.0f, 16.0f, i == page ? kDarkTextColor : kSubTextColor, Align::Center, i == page);
        }

        switch (g_page)
        {
        case Page::Layout: DrawLayoutPage(g); break;
        case Page::Reorder: DrawReorderPage(g); break;
        case Page::Array: DrawArrayPage(g); break;
        case Page::Alignas: DrawAlignasPage(g); break;
        }

        g.DrawText(L"1～4: 画面の切り替え　　R: 最初から　　Esc: 終了", 40.0f, 662.0f, 16.0f, kSubTextColor);
        g.DrawText(g_page == Page::Reorder ? L"← / →: メンバーを選ぶ　　Enter: 右隣と入れ替える" : L"Space: 図の一時停止と再開　　→: 図を1段階ずつ進める",
            40.0f, 686.0f, 16.0f, kSubTextColor);
        if (g_isPaused && g_page != Page::Reorder)
        {
            g.DrawText(L"一時停止中", 1240.0f, 684.0f, 18.0f, kYellow, Align::Right, true);
        }
    }

    void OnPaint(HWND hwnd)
    {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        if (g_canvas.Begin(hwnd, kBackgroundColor))
        {
            DrawScene(g_canvas);
            g_canvas.End();
        }
        EndPaint(hwnd, &ps);
    }

    // ------------------------------------------------------------
    // ウィンドウ
    // ------------------------------------------------------------
    LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_KEYDOWN:
            if ((HIWORD(lParam) & KF_REPEAT) == 0)
            {
                OnKeyDown(hwnd, wParam);
            }
            return 0;
        case WM_PAINT:
            OnPaint(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1; // 背景もDirect2Dで描くので消去しない
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    HWND CreateMainWindow(HINSTANCE instance)
    {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"AlignmentPaddingSampleWindow";
        if (!RegisterClassExW(&wc))
        {
            return nullptr;
        }

        // 描画領域が1280x720 (画面の拡大率を考慮) になるウィンドウサイズを求める
        const UINT dpi = GetDpiForSystem();
        RECT rect = { 0, 0,
            MulDiv(static_cast<int>(kCanvasWidth), dpi, 96),
            MulDiv(static_cast<int>(kCanvasHeight), dpi, 96) };
        AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);

        return CreateWindowExW(0, wc.lpszClassName, L"Alignment / Paddingのサンプル", WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
            nullptr, nullptr, instance, nullptr);
    }

    int RunMainLoop(HWND hwnd)
    {
        using Clock = std::chrono::steady_clock;
        auto previousTime = Clock::now();

        while (true)
        {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                {
                    return static_cast<int>(msg.wParam);
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            // 前のフレームからの経過秒数
            const auto currentTime = Clock::now();
            const float deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
            previousTime = currentTime;

            Update(deltaTime);
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);

            // 画面の更新タイミングまで待つ。更新が速い画面では、約60 FPSになるまで続けて待つ。
            do
            {
                if (FAILED(DwmFlush()))
                {
                    Sleep(1);
                }
            } while (std::chrono::duration<double, std::milli>(Clock::now() - currentTime).count() < 1000.0 / 60.0 * 0.8);
        }
    }
}

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int showCommand)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (!g_canvas.Initialize())
    {
        return 1;
    }

    Restart();

    int result = 1;
    if (const HWND hwnd = CreateMainWindow(instance))
    {
        ShowWindow(hwnd, showCommand);
        result = RunMainLoop(hwnd);
    }

    return result;
}
