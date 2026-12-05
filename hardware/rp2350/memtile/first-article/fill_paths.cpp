#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

// A bounded, reference-plane-preserving routing grid. The inner planes are not used
// for signal copper except a penalised L3 crossover. Geometry and native checks are handled by KiCad/Python.
extern "C" int mt_path(int w, int h, const uint8_t *front, const uint8_t *back,
        const uint8_t *inner, const uint8_t *no_via, const uint8_t *targets, int start, int stop_hint,
        int via_cost, int *result, int capacity) {
    const int n = w*h;
    if (w <= 0 || h <= 0 || start < 0 || start >= 3*n || capacity <= 0) return 0;
    std::vector<int> prev(3*n, -1), dist(3*n, std::numeric_limits<int>::max());
    using Item = std::pair<int, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
    const auto estimate = [&](int node) {
        if (stop_hint < 0) return 0;
        int a = node%n, b = stop_hint%n;
        int dx = std::abs(a/h-b/h), dy = std::abs(a%h-b%h);
        return 10*std::max(dx,dy)+4*std::min(dx,dy);
    };
    const uint8_t *m[3] = {front, back, inner};
    q.push({estimate(start), start});
    dist[start]=0;
    constexpr int dx[] = {-1,0,1,-1,1,-1,0,1};
    constexpr int dy[] = {-1,-1,-1,0,0,1,1,1};
    while (!q.empty()) {
        auto [rank, u] = q.top(); q.pop();
        if (rank != dist[u]+estimate(u)) continue;
        if (targets[u]) {
            int len=0;
            for (int v=u; v>=0; v=prev[v]) {
                if (len == capacity) return -1;
                result[len++] = v;
            }
            std::reverse(result, result+len);
            return len;
        }
        int l=u/n, p=u%n, x=p/h, y=p%h;
        const auto edge = [&](int v, int cost) {
            int next=dist[u]+cost;
            if (next < dist[v]) {
                dist[v]=next; prev[v]=u; q.push({next+estimate(v),v});
            }
        };
        if (!no_via[p])
            for (int j=0; j<3; j++)
                if (j!=l && !m[j][p]) edge(j*n+p, via_cost+(j==2?120:0));
        for (int d=0; d<8; d++) {
            int ax=x+dx[d], ay=y+dy[d];
            if (ax<0 || ax>=w || ay<0 || ay>=h || m[l][ax*h+ay]) continue;
            if (dx[d] && dy[d] && (m[l][ax*h+y] || m[l][x*h+ay])) continue;
            edge(l*n+ax*h+ay, (dx[d] && dy[d]?14:10)+(l==2?12:0));
        }
    }
    return 0;
}
