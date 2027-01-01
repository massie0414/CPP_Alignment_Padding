#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

// 1バイトのメンバーとfloatを交互に宣言した構造体
struct ParticleA
{
    std::uint8_t active;
    float x;
    std::uint8_t kind;
    float y;
};

// 同じメンバーを、floatから先に宣言した構造体
struct ParticleB
{
    float x;
    float y;
    std::uint8_t active;
    std::uint8_t kind;
};

// 16バイトのアラインメントを指定した構造体
struct alignas(16) Vec4
{
    float x, y, z, w;
};

constexpr std::size_t kParticleCount = 100'000;

// 打ち上げ花火。パーティクルの位置を時刻から計算し、構造体の配列に書き込む。
class Fireworks
{
public:
    static constexpr int kKindCount = 4;

    // width x heightの範囲に花火を上げる
    Fireworks(float width, float height)
        : width_(width), height_(height), seeds_(kParticleCount)
    {
        std::mt19937 random(1);
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        for (Seed& seed : seeds_)
        {
            const float angle = unit(random) * 6.2831853f;
            const float speed = std::sqrt(unit(random)) * (0.6f + unit(random) * 0.4f);
            seed.directionX = std::cos(angle) * speed;
            seed.directionY = std::sin(angle) * speed;
            seed.life = 0.35f + unit(random) * 0.65f;
        }
    }

    // ParticleAとParticleBはメンバーの名前が同じなので、同じコードで更新できる
    template <class Particle>
    void Update(std::vector<Particle>& particles, float time) const
    {
        for (std::size_t burst = 0; burst < kBurstCount; ++burst)
        {
            // 花火ごとに時間をずらし、爆発のたびに場所と色を変える
            const float phase = time / kBurstSeconds + static_cast<float>(burst) / static_cast<float>(kBurstCount);
            const float cycle = std::floor(phase);
            const float age = phase - cycle;
            const float id = cycle * static_cast<float>(kBurstCount) + static_cast<float>(burst);
            const float centerX = width_ * (0.15f + 0.7f * Fraction(id * 0.618034f));
            const float centerY = height_ * (0.25f + 0.3f * Fraction(id * 0.754878f));
            const float spread = height_ * 0.42f * (1.0f - std::pow(1.0f - age, 3.0f));
            const float fall = height_ * 0.22f * age * age;
            const auto kind = static_cast<std::uint8_t>(static_cast<int>(id) % kKindCount);

            const std::size_t begin = kParticleCount * burst / kBurstCount;
            const std::size_t end = kParticleCount * (burst + 1) / kBurstCount;
            for (std::size_t i = begin; i < end; ++i)
            {
                const Seed& seed = seeds_[i];
                Particle& p = particles[i];
                p.active = age < seed.life ? 1 : 0;
                p.kind = kind;
                p.x = centerX + seed.directionX * spread;
                p.y = centerY + seed.directionY * spread + fall;
            }
        }
    }

private:
    static constexpr std::size_t kBurstCount = 8;
    static constexpr float kBurstSeconds = 3.2f;

    struct Seed
    {
        float directionX;
        float directionY;
        float life;
    };

    static float Fraction(float value)
    {
        return value - std::floor(value);
    }

    float width_;
    float height_;
    std::vector<Seed> seeds_;
};

// 2つの配列のメンバーの値が、すべて同じかどうか
inline bool IsSame(const std::vector<ParticleA>& a, const std::vector<ParticleB>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const ParticleA& p, const ParticleB& q)
    {
        return p.active == q.active && p.kind == q.kind && p.x == q.x && p.y == q.y;
    });
}
