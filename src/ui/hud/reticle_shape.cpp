#include "ui/hud/reticle_shape.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::hud {
namespace {

constexpr float tau = 6.28318530717958647692f;

std::uint64_t key_of(int x, int y, int width) {
    return static_cast<std::uint64_t>(y) *
               static_cast<std::uint64_t>(width) +
           static_cast<std::uint64_t>(x);
}

float wrap_angle(float a) {
    a = std::fmod(a, tau);
    return a < 0.0f ? a + tau : a;
}

RectF unite(const RectF& a, const RectF& b) {
    if (a.width <= 0.0f || a.height <= 0.0f) {
        return b;
    }
    if (b.width <= 0.0f || b.height <= 0.0f) {
        return a;
    }
    const float left = std::min(a.left(), b.left());
    const float top = std::min(a.top(), b.top());
    const float right = std::max(a.right(), b.right());
    const float bottom = std::max(a.bottom(), b.bottom());
    return RectF{left, top, right - left, bottom - top};
}

RectF inflate(const RectF& r, float dx, float dy) {
    return RectF{r.x - dx, r.y - dy, r.width + 2.0f * dx,
                 r.height + 2.0f * dy};
}

bool intersects(const RectF& a, const RectF& b) {
    return b.left() < a.right() && a.left() < b.right() &&
           b.top() < a.bottom() && a.top() < b.bottom();
}

struct RingPoint {
    float angle = 0.0f;
    int x = 0;
    int y = 0;
};

}  // namespace

ReticleShape ReticleShape::from(int width, int height,
                                const std::uint8_t* pixels,
                                std::size_t count) {
    const retroeng::Vec2 centre{static_cast<float>(width) * 0.5f,
                                static_cast<float>(height) * 0.5f};
    const std::size_t total = static_cast<std::size_t>(width) *
                              static_cast<std::size_t>(height);
    if (total > count) {
        return ReticleShape({}, {});
    }

    std::unordered_set<std::uint64_t> on;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (pixels[static_cast<std::size_t>(y) *
                           static_cast<std::size_t>(width) +
                       static_cast<std::size_t>(x)] != 0) {
                on.insert(key_of(x, y, width));
            }
        }
    }

    const auto offset = [centre](int x, int y) {
        return retroeng::Vec2{static_cast<float>(x) + 0.5f - centre.x,
                              static_cast<float>(y) + 0.5f - centre.y};
    };

    // The circle: the radius most pixels share (1-pixel bins).
    std::map<int, int> bins;
    for (const std::uint64_t key : on) {
        const int x = static_cast<int>(key % static_cast<std::uint64_t>(width));
        const int y = static_cast<int>(key / static_cast<std::uint64_t>(width));
        const int k = static_cast<int>(std::nearbyint(offset(x, y).length()));
        ++bins[k];
    }

    int r0 = -1;
    for (const auto& [k, n] : bins) {
        if (k >= 8 && n >= 24 && (r0 < 0 || n > bins[r0])) {
            r0 = k;
        }
    }

    std::vector<ReticleArc> arcs;
    std::unordered_set<std::uint64_t> rest = on;
    if (r0 > 0) {
        std::vector<RingPoint> ring;
        float sum = 0.0f;
        for (const std::uint64_t key : on) {
            const int x =
                static_cast<int>(key % static_cast<std::uint64_t>(width));
            const int y =
                static_cast<int>(key / static_cast<std::uint64_t>(width));
            const retroeng::Vec2 v = offset(x, y);
            if (std::fabs(v.length() - static_cast<float>(r0)) <= 1.0f) {
                ring.push_back(RingPoint{std::atan2(v.y, v.x), x, y});
                sum += v.length();
            }
        }

        const float rad =
            sum / static_cast<float>(std::max<std::size_t>(1, ring.size()));
        std::sort(ring.begin(), ring.end(),
                  [](const RingPoint& a, const RingPoint& b) {
                      return a.angle < b.angle;
                  });
        const int n = static_cast<int>(ring.size());
        // Start after the widest gap, so no run straddles +-pi.
        int start = 0;
        float widest = -1.0f;
        for (int i = 0; i < n; ++i) {
            const float gap =
                n > 1 ? wrap_angle(
                            ring[static_cast<std::size_t>((i + 1) % n)].angle -
                            ring[static_cast<std::size_t>(i)].angle)
                      : 2.0f * tau;
            if (gap > widest) {
                widest = gap;
                start = (i + 1) % n;
            }
        }

        std::vector<std::vector<RingPoint>> runs;
        std::vector<RingPoint> current;
        for (int j = 0; j < n; ++j) {
            const RingPoint& e =
                ring[static_cast<std::size_t>((start + j) % n)];
            if (!current.empty() &&
                wrap_angle(e.angle - current.back().angle) * rad > 2.0f) {
                runs.push_back(current);
                current.clear();
            }
            current.push_back(e);
        }
        if (!current.empty()) {
            runs.push_back(current);
        }

        for (const std::vector<RingPoint>& run : runs) {
            const float a0 = run.front().angle;
            const float span = wrap_angle(run.back().angle - a0);
            // A few pixels touching the ring are a bar's end or a cap: they
            // stay rects.
            if (span * rad < 4.0f) {
                continue;
            }

            const float pad = 0.5f / rad;
            arcs.push_back(ReticleArc{rad, a0 - pad, a0 + span + pad});
            for (const RingPoint& e : run) {
                rest.erase(key_of(e.x, e.y, width));
            }
        }
    }

    // Everything else: row runs, merged down while the next row repeats them.
    std::vector<RectF> rects;
    std::map<std::pair<int, int>, RectF> growing;
    for (int y = 0; y < height; ++y) {
        std::set<std::pair<int, int>> row;
        int x = 0;
        while (x < width) {
            if (rest.count(key_of(x, y, width)) == 0) {
                ++x;
                continue;
            }

            const int x0 = x;
            while (x < width && rest.count(key_of(x, y, width)) != 0) {
                ++x;
            }
            row.insert({x0, x});
        }

        for (auto it = growing.begin(); it != growing.end();) {
            if (row.erase(it->first) != 0) {
                it->second.height += 1.0f;
                ++it;
            } else {
                rects.push_back(it->second);
                it = growing.erase(it);
            }
        }

        for (const std::pair<int, int>& key : row) {
            growing[key] = RectF{static_cast<float>(key.first),
                                 static_cast<float>(y),
                                 static_cast<float>(key.second - key.first),
                                 1.0f};
        }
    }

    for (const auto& [key, rect] : growing) {
        (void)key;
        rects.push_back(rect);
    }

    // Connected pieces (a bar and its cap move together); centre those on the
    // centre pixel.
    std::vector<int> piece(rects.size(), -1);
    std::vector<RectF> boxes;
    for (std::size_t i = 0; i < rects.size(); ++i) {
        if (piece[i] >= 0) {
            continue;
        }

        std::vector<std::size_t> stack{i};
        piece[i] = static_cast<int>(boxes.size());
        RectF box = rects[i];
        while (!stack.empty()) {
            const std::size_t at = stack.back();
            stack.pop_back();
            const RectF a = rects[at];
            box = unite(box, a);
            const RectF grown = inflate(a, 0.5f, 0.5f);
            for (std::size_t j = 0; j < rects.size(); ++j) {
                if (piece[j] < 0 && intersects(grown, rects[j])) {
                    piece[j] = static_cast<int>(boxes.size());
                    stack.push_back(j);
                }
            }
        }

        boxes.push_back(box);
    }

    std::vector<RectF> out_rects;
    out_rects.reserve(rects.size());
    for (std::size_t i = 0; i < rects.size(); ++i) {
        const RectF& box = boxes[static_cast<std::size_t>(piece[i])];
        retroeng::Vec2 shift{};
        if (std::fabs(box.x + box.width * 0.5f - (centre.x + 0.5f)) < 1e-3f) {
            shift.x = -0.5f;
        }
        if (std::fabs(box.y + box.height * 0.5f - (centre.y + 0.5f)) < 1e-3f) {
            shift.y = -0.5f;
        }

        const RectF r = rects[i];
        out_rects.push_back(RectF{r.x - centre.x + shift.x,
                                  r.y - centre.y + shift.y, r.width,
                                  r.height});
    }

    return ReticleShape(std::move(arcs), std::move(out_rects));
}

}  // namespace skynet::hud
