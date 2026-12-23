#pragma once
// Pure physics + trigger generation. No Geode or Geometry Dash code in here, so
// this file can be compiled and tested on its own (see tests/test.cpp).
//
// Units: 30 units = 1 grid block. Coordinates are the ones used in level data
// (the ground is at y = 0).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <locale>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace phys {
    constexpr double BLOCK = 30.0;

    enum class Start { Reached, LevelStart, JumpedOn, Touched, Spawned, COUNT };
    enum class PlayerEffect { None, Sink, BounceSmall, BounceMedium, BounceBig, COUNT };
    enum class Direction { Down, Up, Left, Right, COUNT };

    struct Settings {
        Start start = Start::Reached;
        PlayerEffect effect = PlayerEffect::None;
        Direction direction = Direction::Down;
        double gravity = 30;      // blocks per second squared
        double bounce = 40;       // percent of speed kept on impact
        double friction = 30;     // percent
        double velX = 0;          // blocks per second
        double velY = 0;          // blocks per second
        double delay = 0;         // seconds between the event and the motion
        double maxTime = 5;       // seconds
        double returnAfter = 0;   // seconds, 0 = never comes back
        double lead = 5;          // blocks before the object (Start::Reached)
        double sink = 0.3;        // blocks (PlayerEffect::Sink)
        int spawnGroup = 0;       // Start::Spawned
        bool separate = true;     // simulate every object on its own

        void sanitize() {
            auto fix = [](double& v, double lo, double hi, double def) {
                v = std::isfinite(v) ? std::clamp(v, lo, hi) : def;
            };
            fix(gravity, 0, 300, 30);
            fix(bounce, 0, 95, 40);
            fix(friction, 0, 100, 30);
            fix(velX, -100, 100, 0);
            fix(velY, -100, 100, 0);
            fix(delay, 0, 60, 0);
            fix(maxTime, 0.1, 20, 5);
            fix(returnAfter, 0, 60, 0);
            fix(lead, 0, 100, 5);
            fix(sink, 0.05, 3, 0.3);
        }
    };

    struct Vec { double x = 0, y = 0; };

    struct Rect {
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
        double width() const { return maxX - minX; }
        double height() const { return maxY - minY; }
        Rect moved(Vec d) const { return { minX + d.x, minY + d.y, maxX + d.x, maxY + d.y }; }
        Rect shrunk(double m) const {
            double mx = std::min(m, width() / 2), my = std::min(m, height() / 2);
            return { minX + mx, minY + my, maxX - mx, maxY - my };
        }
        bool overlaps(Rect const& o) const {
            return minX < o.maxX && maxX > o.minX && minY < o.maxY && maxY > o.minY;
        }
        void merge(Rect const& o) {
            minX = std::min(minX, o.minX); minY = std::min(minY, o.minY);
            maxX = std::max(maxX, o.maxX); maxY = std::max(maxY, o.maxY);
        }
    };

    // A stretch of motion with constant acceleration. Two stacked Move triggers
    // reproduce it exactly: a linear one, and an "Ease In, rate 2" (= t^2) one.
    struct Segment {
        double start = 0, duration = 0;
        int linearX = 0, linearY = 0;
        int accelX = 0, accelY = 0;
    };

    struct Motion {
        std::vector<Segment> segments;
        int totalX = 0, totalY = 0;
        double endTime = 0;
        bool settled = false; // false = ran out of time while still moving
    };

    class World {
        static constexpr double CELL = 120;
        std::vector<Rect> m_rects;
        std::unordered_map<int64_t, std::vector<int>> m_cells;

        static int cell(double v) { return static_cast<int>(std::floor(v / CELL)); }
        static int64_t key(int x, int y) {
            return static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y));
        }
    public:
        void add(Rect const& r) {
            int id = static_cast<int>(m_rects.size());
            m_rects.push_back(r);
            for (int x = cell(r.minX); x <= cell(r.maxX); x++)
                for (int y = cell(r.minY); y <= cell(r.maxY); y++)
                    m_cells[key(x, y)].push_back(id);
        }
        // Returns the first solid that overlaps, skipping ignored ones.
        Rect const* hit(Rect const& r, std::vector<Rect const*> const& ignored) const {
            for (int x = cell(r.minX); x <= cell(r.maxX); x++) {
                for (int y = cell(r.minY); y <= cell(r.maxY); y++) {
                    auto it = m_cells.find(key(x, y));
                    if (it == m_cells.end()) continue;
                    for (int id : it->second) {
                        auto const& o = m_rects[id];
                        if (!r.overlaps(o)) continue;
                        if (std::find(ignored.begin(), ignored.end(), &o) == ignored.end()) return &o;
                    }
                }
            }
            return nullptr;
        }
        std::vector<Rect const*> all(Rect const& r) const {
            std::vector<Rect const*> out;
            while (auto o = hit(r, out)) out.push_back(o);
            return out;
        }
    };

    inline Motion simulate(Rect const& body, World const& world, Settings const& s) {
        constexpr double DT = 1.0 / 960.0;
        constexpr double SKIN = 0.5;          // tolerance for touching objects
        constexpr double REST_HEIGHT = 3.0;   // bounces lower than this stop
        constexpr size_t MAX_SEGMENTS = 24;

        // Axis 0 = x, axis 1 = y.
        int const ga = (s.direction == Direction::Down || s.direction == Direction::Up) ? 1 : 0;
        int const ta = 1 - ga;
        double const sign = (s.direction == Direction::Up || s.direction == Direction::Right) ? 1 : -1;
        double const g = s.gravity * BLOCK;
        double const e = s.bounce / 100.0;
        double const mu = s.friction / 100.0;
        double const restSpeed = std::sqrt(2 * g * REST_HEIGHT);

        using V = std::array<double, 2>;
        auto rectAt = [&](V const& p) { return body.moved({ p[0], p[1] }); };
        // Objects that already overlap at the start must not block the motion.
        auto const ignored = world.all(body.shrunk(SKIN));

        // The ground behaves like one more solid.
        Rect const ground { -1e9, -1e6, 1e9, 0 };
        bool const useGround = body.minY > -SKIN;
        auto collide = [&](Rect const& r) -> Rect const* {
            if (useGround && r.overlaps(ground)) return &ground;
            return world.hit(r, ignored);
        };
        auto supported = [&](V p) {
            p[ga] += sign * (SKIN + 0.6);
            return collide(rectAt(p).shrunk(SKIN)) != nullptr;
        };

        Motion out;
        V p { 0, 0 };
        V v { s.velX * BLOCK, s.velY * BLOCK };
        double time = 0;
        bool sliding = g > 0 && v[ga] * sign >= 0 && supported(p);
        if (sliding) v[ga] = 0;

        auto emit = [&](V const& end, V const& v0, double duration) {
            Segment seg;
            seg.start = time;
            seg.duration = duration;
            // Round the running total, not each piece, so errors never add up.
            int const ex = static_cast<int>(std::lround(end[0])), ey = static_cast<int>(std::lround(end[1]));
            int const dx = ex - out.totalX, dy = ey - out.totalY;
            seg.linearX = static_cast<int>(std::lround(v0[0] * duration));
            seg.linearY = static_cast<int>(std::lround(v0[1] * duration));
            seg.accelX = dx - seg.linearX;
            seg.accelY = dy - seg.linearY;
            // A one unit leftover is rounding, not acceleration.
            if (std::abs(seg.accelX) <= 1) { seg.linearX = dx; seg.accelX = 0; }
            if (std::abs(seg.accelY) <= 1) { seg.linearY = dy; seg.accelY = 0; }
            out.totalX = ex; out.totalY = ey;
            if (seg.linearX || seg.linearY || seg.accelX || seg.accelY) out.segments.push_back(seg);
            time += duration;
            out.endTime = time;
        };

        while (true) {
            if (sliding && std::abs(v[ta]) < 1) { out.settled = true; break; }
            double const left = s.maxTime - time;
            if (left <= DT) break;

            V const p0 = p, v0 = v;
            V a { 0, 0 };
            double limit = left;
            bool stopsBySliding = false;
            if (sliding) {
                a[ta] = -mu * g * (v0[ta] > 0 ? 1 : -1);
                if (mu > 0) {
                    double const stop = std::abs(v0[ta]) / (mu * g);
                    if (stop <= limit) { limit = stop; stopsBySliding = true; }
                }
            }
            else {
                a[ga] = sign * g;
            }
            auto posAt = [&](double t) {
                return V { p0[0] + v0[0] * t + a[0] * t * t / 2, p0[1] + v0[1] * t + a[1] * t * t / 2 };
            };

            double t = 0;
            bool hitTa = false, hitGa = false, fellOff = false;
            V prev = p0;
            while (t < limit) {
                double const nt = std::min(t + DT, limit);
                V q = posAt(nt);
                for (int tries = 0; tries < 4; tries++) {
                    auto o = collide(rectAt(q).shrunk(SKIN));
                    if (!o) break;
                    Rect const was = rectAt(prev).shrunk(SKIN);
                    bool const xOver = was.minX < o->maxX && was.maxX > o->minX;
                    bool const yOver = was.minY < o->maxY && was.maxY > o->minY;
                    int axis = ga;
                    if (yOver && !xOver) axis = 0;
                    else if (xOver && !yOver) axis = 1;
                    double const lo = axis ? body.minY : body.minX, hi = axis ? body.maxY : body.maxX;
                    double const oLo = axis ? o->minY : o->minX, oHi = axis ? o->maxY : o->maxX;
                    // Snap so that both edges touch exactly.
                    q[axis] = (prev[axis] + (lo + hi) / 2 < (oLo + oHi) / 2) ? oLo - hi : oHi - lo;
                    (axis == ga ? hitGa : hitTa) = true;
                }
                prev = q;
                t = nt;
                if (hitGa || hitTa) break;
                if (sliding && !supported(q)) { fellOff = true; break; }
            }
            p = prev;
            v = { v0[0] + a[0] * t, v0[1] + a[1] * t };
            emit(p, v0, t);

            bool const lastOne = out.segments.size() >= MAX_SEGMENTS;
            if (hitTa) {
                v[ta] *= -e;
                if (lastOne || std::abs(v[ta]) < 15) v[ta] = 0;
            }
            if (hitGa) {
                bool const landed = v[ga] * sign > 0;
                v[ga] *= -e;
                v[ta] *= 1 - mu;
                if (landed && (lastOne || std::abs(v[ga]) < restSpeed)) { v[ga] = 0; sliding = true; }
                if (landed && lastOne) v[ta] = 0;
            }
            if (fellOff) sliding = false;
            if (sliding && stopsBySliding && !hitTa && !hitGa && !fellOff) v[ta] = 0;
            if (g == 0 && std::abs(v[0]) < 1 && std::abs(v[1]) < 1) { out.settled = true; break; }
            if (out.segments.size() >= MAX_SEGMENTS * 2) break;
        }
        return out;
    }

    struct BodyGroups {
        int body = 0;                 // on the objects themselves
        int chain = 0;                // everything that runs when the event fires
        int sensor = 0;               // sensor block, toggled off while moving
        int sinkIn = 0, sinkOut = 0;
        int sensorBlock = 0, sinkBlock = 0; // collision block IDs
        std::vector<int> segments;
        int back = 0;
    };

    class TriggerWriter {
        std::ostringstream m_out;
        int m_count = 0;
        int m_layer = 0;

        static std::string num(double v) {
            std::ostringstream s;
            s.imbue(std::locale::classic());
            s.precision(4);
            s << std::fixed << v;
            auto str = s.str();
            str.erase(str.find_last_not_of('0') + 1);
            if (str.back() == '.') str.pop_back();
            return str == "-0" ? "0" : str;
        }
    public:
        explicit TriggerWriter(int editorLayer = 0) : m_layer(editorLayer) { m_out.imbue(std::locale::classic()); }

        void object(int id, double x, double y, std::vector<int> const& groups, std::vector<std::pair<int, double>> const& props) {
            m_out << "1," << id << ",2," << num(x) << ",3," << num(y);
            if (!groups.empty()) {
                m_out << ",57,";
                for (size_t i = 0; i < groups.size(); i++) m_out << (i ? "." : "") << groups[i];
            }
            for (auto const& [k, v] : props) m_out << "," << k << "," << num(v);
            if (m_layer > 0) m_out << ",20," << m_layer;
            m_out << ";";
            m_count++;
        }
        // Spawn-triggered + multi-trigger, member of `group`.
        void spawned(int id, double x, double y, int group, std::vector<std::pair<int, double>> props) {
            props.insert(props.begin(), { { 36, 1 }, { 62, 1 }, { 87, 1 } });
            object(id, x, y, { group }, props);
        }
        std::string str() const { return m_out.str(); }
        int count() const { return m_count; }
    };

    constexpr int SPAWN = 1268, MOVE = 901, TOGGLE = 1049, COLLISION = 1815, COLLISION_BLOCK = 1816;

    // Writes everything one body needs, using ROW_HEIGHT units above rowY.
    inline void writeTriggers(TriggerWriter& w, Rect const& r, Motion const& m, Settings const& s, BodyGroups const& g, double rowY) {
        double const cx = (r.minX + r.maxX) / 2, cy = (r.minY + r.maxY) / 2;
        double x = std::max(0.0, r.minX);
        double const y0 = rowY, y1 = rowY + 30, y2 = rowY + 60;
        bool const sensor = s.start == Start::JumpedOn || s.start == Start::Touched;

        // 1. The event that starts it all (not needed if the body never moves).
        if (!m.segments.empty()) switch (s.start) {
            case Start::Reached:
                w.object(SPAWN, std::max(0.0, r.minX - s.lead * BLOCK), y0, {}, { { 36, 1 }, { 51, g.chain } });
                break;
            case Start::LevelStart:
                w.object(SPAWN, 0, y0, {}, { { 36, 1 }, { 51, g.chain } });
                break;
            case Start::Spawned:
                w.spawned(SPAWN, x, y0, s.spawnGroup, { { 51, g.chain } });
                x += 30;
                break;
            default: {
                // An invisible collision block that travels with the body.
                double const bw = s.start == Start::JumpedOn ? r.width() * 0.9 : r.width() + 6;
                double const bh = s.start == Start::JumpedOn ? 8 : r.height() + 6;
                double const by = s.start == Start::JumpedOn ? r.maxY + 2 : cy;
                w.object(COLLISION_BLOCK, cx, by, { g.body, g.sensor }, { { 80, g.sensorBlock }, { 128, bw / 30 }, { 129, bh / 30 } });
                w.object(COLLISION, 0, y0, {}, { { 36, 1 }, { 51, g.chain }, { 56, 1 }, { 80, g.sensorBlock }, { 95, g.sensorBlock }, { 138, 1 }, { 87, 1 } });
            } break;
        }
        // The sensor goes off while the body moves, so it can't fire twice.
        if (sensor && !m.segments.empty()) {
            w.spawned(TOGGLE, x, y0, g.chain, { { 51, g.sensor }, { 56, 0 } });
            x += 30;
        }

        // 2. One timed Spawn trigger per stretch of motion, and its Move triggers.
        for (size_t i = 0; i < m.segments.size(); i++) {
            auto const& seg = m.segments[i];
            w.spawned(SPAWN, x, y0, g.chain, { { 51, g.segments[i] }, { 63, s.delay + seg.start } });
            if (seg.linearX || seg.linearY)
                w.spawned(MOVE, x, y1, g.segments[i], { { 51, g.body }, { 10, seg.duration }, { 28, seg.linearX }, { 29, seg.linearY }, { 30, 0 } });
            if (seg.accelX || seg.accelY)
                w.spawned(MOVE, x, y2, g.segments[i], { { 51, g.body }, { 10, seg.duration }, { 28, seg.accelX }, { 29, seg.accelY }, { 30, 2 }, { 85, 2 } });
            x += 30;
        }

        // 3. Go back to the starting position.
        if (g.back) {
            w.spawned(SPAWN, x, y0, g.chain, { { 51, g.back }, { 63, s.delay + m.endTime + s.returnAfter } });
            w.spawned(MOVE, x, y1, g.back, { { 51, g.body }, { 10, 0 }, { 28, -m.totalX }, { 29, -m.totalY } });
            if (sensor) w.spawned(TOGGLE, x, y2, g.back, { { 51, g.sensor }, { 56, 1 } });
        }

        // 4. What the body does to the player.
        if (s.effect == PlayerEffect::Sink) {
            int const d = std::max(1, static_cast<int>(std::lround(s.sink * BLOCK)));
            w.object(COLLISION_BLOCK, cx, r.maxY + 4, { g.body }, { { 80, g.sinkBlock }, { 128, r.width() * 0.95 / 30 }, { 129, 12.0 / 30 } });
            for (bool exit : { false, true }) {
                int const grp = exit ? g.sinkOut : g.sinkIn;
                w.object(COLLISION, 0, exit ? y2 : y1, {}, { { 36, 1 }, { 51, grp }, { 56, 1 }, { 80, g.sinkBlock }, { 95, g.sinkBlock }, { 93, exit ? 1 : 0 }, { 138, 1 }, { 87, 1 } });
                w.spawned(MOVE, std::max(0.0, r.minX), rowY + (exit ? 120 : 90), grp,
                    { { 51, g.body }, { 10, exit ? 0.35 : 0.25 }, { 28, 0 }, { 29, exit ? d : -d }, { 30, 3 }, { 85, 2 } });
            }
        }
        else if (s.effect != PlayerEffect::None) {
            // Pink, yellow and red jump pads, hidden and reusable.
            int const pad = s.effect == PlayerEffect::BounceSmall ? 140 : s.effect == PlayerEffect::BounceMedium ? 35 : 1332;
            w.object(pad, cx, r.maxY + 2, { g.body }, { { 128, r.width() * 0.9 / 30 }, { 135, 1 }, { 99, 1 } });
        }
    }
    constexpr double ROW_HEIGHT = 150;
}
