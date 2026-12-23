// Standalone check: g++ -std=c++20 tests/test.cpp -o test && ./test
// Replays the generated triggers the way the game does and compares the result.
#include "../src/Physics.hpp"
#include <cstdio>
#include <map>
#include <random>
using namespace phys;
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

using Obj = std::map<int, std::string>;
static std::vector<Obj> parse(std::string const& s) {
    std::vector<Obj> v; std::stringstream ss(s); std::string o;
    while (std::getline(ss, o, ';')) { std::stringstream os(o); std::string k, x; Obj m;
        while (std::getline(os, k, ',') && std::getline(os, x, ',')) { m[std::stoi(k)] = x; }
        v.push_back(m); }
    return v;
}
static bool in(Obj const& o, int g) { if (!o.count(57)) return false; std::stringstream s(o.at(57)); std::string t; while (std::getline(s, t, '.')) if (std::stoi(t) == g) return true; return false; }
static double f(Obj const& o, int k) { return o.count(k) ? std::stod(o.at(k)) : 0; }
struct Mv { double t0, d, x, y; int ease; };
static void fire(std::vector<Obj> const& os, int g, double t, std::vector<Mv>& mv, int body) {
    for (auto& o : os) if (in(o, g) && f(o, 62)) {
        if (f(o, 1) == SPAWN) fire(os, (int)f(o, 51), t + f(o, 63), mv, body);
        if (f(o, 1) == MOVE) { CHECK(f(o, 51) == body, "move target"); mv.push_back({ t, f(o, 10), f(o, 28), f(o, 29), (int)f(o, 30) }); }
    }
}
static Vec at(std::vector<Mv> const& mv, double t) {
    Vec p; for (auto& m : mv) { if (t < m.t0) continue; double k = m.d > 0 ? std::min(1.0, (t - m.t0) / m.d) : 1; if (m.ease == 2) k *= k; p.x += m.x * k; p.y += m.y * k; } return p;
}
static BodyGroups groups(Motion const& m, bool back) { BodyGroups g { 1, 2, 3, 4, 5, 1, 2, {}, 0 }; for (size_t i = 0; i < m.segments.size(); i++) g.segments.push_back(10 + (int)i); if (back) g.back = 99; return g; }

int main() {
    { // plain drop from 10 blocks: t = sqrt(2h/g)
        Settings s; s.bounce = 0; World w; auto m = simulate({ 0, 300, 30, 330 }, w, s);
        CHECK(m.settled && m.totalY == -300 && m.totalX == 0, "drop %d", m.totalY);
        CHECK(std::abs(m.endTime - std::sqrt(2 * 10 / 30.0)) < 0.003, "time %f", m.endTime); CHECK(m.segments.size() == 1, "segs");
    }
    { // lands on a block; bounces reach e^2 of the height
        Settings s; s.bounce = 50; World w; w.add({ 0, 0, 30, 30 }); auto m = simulate({ 0, 330, 30, 360 }, w, s);
        CHECK(m.settled && m.totalY == -300, "land %d", m.totalY); CHECK(m.segments.size() >= 3, "bounces");
        double T = m.segments[1].duration; CHECK(std::abs(900 * T * T / 8 - 75) < 2, "apex %f", 900 * T * T / 8);
    }
    { Settings s; World w; auto m = simulate({ 0, 0, 30, 30 }, w, s); CHECK(m.settled && m.segments.empty(), "resting"); }
    { // slides off a ledge then falls
        Settings s; s.velX = 6; s.friction = 5; s.bounce = 0; World w; w.add({ 0, 60, 60, 90 }); auto m = simulate({ 0, 90, 30, 120 }, w, s);
        CHECK(m.settled && m.totalY == -90 && m.totalX > 60, "ledge %d %d", m.totalX, m.totalY); }
    { Settings s; s.velX = 20; s.bounce = 50; World w; w.add({ 90, 0, 120, 300 }); auto m = simulate({ 0, 100, 30, 130 }, w, s); CHECK(m.settled && m.totalX < 60, "wall %d", m.totalX); }
    { Settings s; s.direction = Direction::Up; s.bounce = 0; World w; w.add({ 0, 300, 30, 330 }); auto m = simulate({ 0, 0, 30, 30 }, w, s); CHECK(m.settled && m.totalY == 270, "up %d", m.totalY); }
    { Settings s; s.direction = Direction::Right; s.bounce = 0; World w; w.add({ 300, 0, 330, 90 }); auto m = simulate({ 0, 0, 30, 30 }, w, s); CHECK(m.settled && m.totalX == 270, "right %d", m.totalX); }
    { Settings s; s.gravity = 0; s.velX = 2; World w; auto m = simulate({ 0, 100, 30, 130 }, w, s); CHECK(!m.settled && m.totalX == 300 && !m.totalY, "float"); }

    std::mt19937 rng(7); auto U = [&](double a, double b) { return std::uniform_real_distribution<>(a, b)(rng); };
    size_t maxSeg = 0; double worst = 0;
    for (int n = 0; n < 1500; n++) {
        World w; std::vector<Rect> rs; Rect b { 600, 450, 630 + 30 * std::floor(U(0, 3)), 480 };
        for (int i = 0; i < 40; i++) { double x = 30 * std::floor(U(0, 45)), y = 30 * std::floor(U(0, 28)); Rect r { x, y, x + 30, y + 30 }; if (r.overlaps(b)) continue; rs.push_back(r); w.add(r); }
        Settings s; s.start = (Start)(n % 5); s.effect = (PlayerEffect)(n / 5 % 5); s.direction = (Direction)(n / 25 % 4); s.spawnGroup = 77;
        s.gravity = U(5, 120); s.bounce = U(0, 95); s.friction = U(0, 100); s.velX = U(-20, 20); s.velY = U(-20, 20); s.delay = U(0, 2); s.returnAfter = n % 2 ? 1 : 0; s.sanitize();
        auto m = simulate(b, w, s); maxSeg = std::max(maxSeg, m.segments.size());
        auto g = groups(m, s.returnAfter > 0); TriggerWriter tw; writeTriggers(tw, b, m, s, g, 1200); auto os = parse(tw.str());
        CHECK((int)os.size() == tw.count(), "count");
        std::vector<Mv> mv; fire(os, s.start == Start::Spawned ? 77 : g.chain, 0, mv, 1);
        double end = s.delay + m.endTime; auto e = at(mv, end + 0.01);
        CHECK(std::abs(e.x - m.totalX) < .01 && std::abs(e.y - m.totalY) < .01, "end %f %f vs %d %d", e.x, e.y, m.totalX, m.totalY);
        for (double t = 0; t <= end; t += 1 / 240.0) { auto p = at(mv, t); auto r = b.moved(p); double pen = -r.minY; for (auto& o : rs) if (r.overlaps(o)) pen = std::max(pen, std::min({ r.maxX - o.minX, o.maxX - r.minX, r.maxY - o.minY, o.maxY - r.minY })); worst = std::max(worst, pen); }
        if (s.returnAfter > 0) { auto z = at(mv, end + 2); CHECK(std::abs(z.x) < .01 && std::abs(z.y) < .01, "return"); }
    }
    CHECK(worst < 3, "clipping %.2f units", worst);
    printf("%d checks, %d failed. Most segments: %zu. Deepest clip: %.2f units (30 = 1 block)\n", checks, fails, maxSeg, worst);
    return fails != 0;
}
