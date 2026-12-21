// A recorded batch never spans two frames. Each native call keeps its own
// reader lifetime. Nothing in this file moves an actor or changes world state.
constexpr unsigned timingStart = 6, actorStart = timingStart + 36, stageCount = actorStart + 24;
constexpr V up{0, 1, 0}, east{1, 0, 0}, north{0, 0, 1};
struct Frame {
    Request& q;
    const Player& p;
    Ptr context;
    Actors actors{};
    Record* query(const char* test, Descriptor d) {
        if (q.stop || q.error[0]) return nullptr;
        if (q.used >= Request::capacity || !moving(d)) {
            reason(q, "invalid shape or batch capacity");
            return nullptr;
        }
        if (contextFor(p) != context) {
            reason(q, "world changed");
            return nullptr;
        }
        Record& r = q.layers[q.used++];
        r.desc = d;
        r.test = test;
        nativeCast(context, r);
        if (r.result == Result::Invalid || r.result == Result::Unconfirmed) {
            q.stop = true;
            reason(q, r.result == Result::Invalid ? "unexpected result format"
                                                  : "could not confirm one WorldCastShape entry");
            return nullptr;
        }
        if (r.count) {
            if (r.hit.bodyToken && r.hit.bodyToken != UINT64_MAX) {
                r.bodyGroup = q.used;
                for (unsigned j = 0; j + 1 < q.used; ++j)
                    if (q.layers[j].hit.bodyToken == r.hit.bodyToken) {
                        r.bodyGroup = q.layers[j].bodyGroup;
                        break;
                    }
            }
            identify(r, p, q.service, actors);
        }
        return &r;
    }
    Record* path(const char* test, V a, V b, U32 layer = terrain, float radius = .36f, float height = 1.8f,
                 V axis = up) {
        Descriptor d{};
        if (!segment(d, a, b, axis, radius, height, layer)) {
            reason(q, "bad path or dimensions");
            return nullptr;
        }
        return query(test, d);
    }
    Record* ground() { return query("ground", make(Kind::Down, q.player, {}, Config{}, terrain)); }
    void overlap(unsigned n) {
        const auto* base = ground();
        if (!base || base->result != Result::Hit || base->hit.normal.y < .65f) return;
        const V normal = base->hit.normal;
        const V center = base->desc.start - up * base->hit.distance;
        const V origin = center - normal * .12f;
        const V motion = (n == 1 ? east : n == 2 ? up : north);
        for (const float reach : {1.f, 3.f, 8.f})
            path("inside", origin, origin + motion * reach);
        const auto* inward = path("inward", origin, origin - normal * .5f);
        if (!inward || inward->result != Result::Overlap) return;
        const V corrected = origin + contactCorrection(inward->hit);
        path("recovered", corrected, corrected + up);
        path("recheck", corrected, corrected - normal * .5f);
        auto noInitial = inward->desc;
        noInitial.initial = 0;
        query("no-initial", noInitial);
    }
    void dimensions() {
        const V a = q.player + up * 4, b = q.player - up * 3;
        path("narrow", a, b, terrain, .18f, 1.8f);
        path("upright", a, b, terrain, .36f, 1.8f);
        path("wide", a, b, terrain, .55f, 1.8f);
        path("tall", a, b, terrain, .36f, 2.8f);
        path("side-x", a, b, terrain, .36f, 1.8f, east);
        path("side-z", a, b, terrain, .36f, 1.8f, north);
        path("tilted", a, b, terrain, .36f, 1.8f, {1, 1, 0});
        path("sky", a, a + up * 4);
    }
    void filters(V center, V dir) {
        const V a = center - dir * 2.5f, b = center + dir * 2.5f;
        for (const U32 l :
             {terrain, characters, onlyCharacter, allObjects, excludeCharacter, vehicle, pushable, barriers})
            path("filter", a, b, l, .18f, .52f);
    }
    // Opposing casts sample a cross-section of one body. The last two
    // calls compare the same line with and without a single borrowed source.
    void spans(V center) {
        for (V axis : {east, north, up}) {
            path(axis.x ? "x+" : axis.z ? "z+" : "y+", center + axis * 4, center, onlyCharacter, .10f, .24f);
            path(axis.x ? "x-" : axis.z ? "z-" : "y-", center - axis * 4, center, onlyCharacter, .10f, .24f);
        }
        const auto* r =
            path("before-ignore", center + east * 3.f, center - east * 3.f, onlyCharacter, .18f, .52f);
        // Only a positively identified owner in this frame may supply the borrowed
        // source. The collector compares it against its candidate body data.
        if (r && r->result == Result::Hit && r->actorKey && r->actorKey == q.targetKey &&
            validAddress(r->hit.source)) {
            auto d = r->desc;
            d.ignoreSource = r->hit.source;
            query("ignore-source", d);
        }
    }
    void pick(unsigned index) {
        actors.snapshot(q.service);
        q.actorCount = static_cast<unsigned>(actors.count);
        struct Target {
            float distance;
            U32 key, row;
            V pos;
        } list[256]{};
        for (size_t j = 0; j < actors.count; ++j) {
            const auto& row = actors.rows[j];
            if (!row.actor || !row.key || row.key == p.controlled_key || row.controlled ||
                !row.has_position || row.dead)
                continue;
            const V pos = {float(row.position[0]), float(row.position[1]), float(row.position[2])};
            if (!sane(pos)) continue;
            float dist = len(q.player - pos);
            if (dist < .25f || dist > 30.f || std::fabs(q.player.y - pos.y) > 6) continue;
            list[q.nearby++] = {dist, row.key, row.has_character_row ? row.character_row : 0, pos};
        }
        std::sort(list, list + q.nearby, [](const Target& a, const Target& b) {
            return a.distance == b.distance ? a.key < b.key : a.distance < b.distance;
        });
        if (index >= q.nearby) return;
        const Target& t = list[index];
        q.targetKey = t.key;
        q.targetRow = t.row;
        q.target = t.pos;
    }
    void study() {
        const unsigned n = q.stage;
        if (n == 0) {
            dimensions();
            return;
        }
        if (n <= 3) {
            overlap(n);
            return;
        }
        if (n <= 5) {
            q.target = q.player;
            q.targetKey = q.playerKey;
            if (n == 4)
                filters(q.player + up * .9f, east);
            else
                spans(q.player + up * .9f);
            return;
        }
        if (n < actorStart) {
            const unsigned count = (n - timingStart) % 3 == 0 ? 1u : (n - timingStart) % 3 == 1 ? 4u : 8u;
            for (unsigned i = 0; i < count && !q.error[0]; ++i)
                ground();
            return;
        }
        const unsigned slot = (n - actorStart) / 2;
        pick(slot);
        if (q.targetKey) {
            if ((n - actorStart) % 2 == 0)
                filters(q.target + up * .8f, east);
            else
                spans(q.target + up * .8f);
        }
    }
};
// Group numbers are only meaningful inside one frame. Two bodies can
// share an actor key, e.g. a team or a vehicle with several colliders.
float surfaceSpan(const Record& positive, const Record& negative, U32 target, V axis) {
    if (!target || positive.result != Result::Hit || negative.result != Result::Hit ||
        positive.actorKey != target || negative.actorKey != target || !positive.bodyGroup ||
        positive.bodyGroup != negative.bodyGroup)
        return 0;
    const float width = dot(positive.hit.point - negative.hit.point, axis);
    return width > 0 && width < 8 ? width : 0;
}
void footprint(const Request& q) {
    if (q.kind != Kind::Study || q.error[0] || !q.targetKey || q.used < 6 ||
        !(q.stage == 5 || (q.stage >= actorStart && (q.stage - actorStart) % 2 == 1)))
        return;
    const auto& r = q.layers;
    const float span[] = {surfaceSpan(r[0], r[1], q.targetKey, east),
                          surfaceSpan(r[2], r[3], q.targetKey, north),
                          surfaceSpan(r[4], r[5], q.targetKey, up)};
    logLine("SPANS target=%u row=%u x=%.3f z=%.3f y=%.3f (approximate surface samples, 0=unavailable)",
            q.targetKey, q.targetRow, span[0], span[1], span[2]);
}
