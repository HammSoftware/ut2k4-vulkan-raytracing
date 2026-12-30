// SPDX-License-Identifier: MPL-2.0
// Included inside urgl. UE2 can render a sky zone (or portal) with a different
// camera, using the same viewport and depth buffer as the main world. Draw
// order and depth clears are not a stable way to identify those cameras.
class ViewHistory {
    struct Camera {
        Mat4 view, vp;
        Vec3 eye;
        Rect bounds;
        float fx, fy;
        int previous;
    };
    struct Frame {
        Camera cameras[16];
        int count = 0;
    } frames[2]{};
    int write = 0;
    int slot = -1;
    bool matched = false;

    // UE2 uses row vectors. For a rigid view matrix, -t * transpose(R)
    // recovers the eye even when a stationary sky camera turns in place.
    static Vec3 eyePoint(const Mat4& view) {
        const auto& m = view.m;
        auto at = [&](int row) { return -(m[row]*m[12]+m[row+1]*m[13]+m[row+2]*m[14]); };
        return {at(0), at(4), at(8)};
    }
    static bool sameViewport(const Rect& a, const Rect& b) {
        return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;
    }
    static int find(const Camera& now, const Frame& before) {
        // Reject teleports and unrelated camera cuts. In particular a newly
        // visible sky must never pick up the player's previous translation.
        float best = 384.f * 384.f;
        int result = -1;
        for (int i=0; i<before.count; ++i) {
            const auto& old = before.cameras[i];
            if (!sameViewport(now.bounds, old.bounds) ||
                now.fx < old.fx*.67f || now.fx > old.fx*1.5f ||
                now.fy < old.fy*.67f || now.fy > old.fy*1.5f) continue;
            const auto& a = now.view.m;
            const auto& b = old.view.m;
            const float facing = a[2]*b[2] + a[6]*b[6] + a[10]*b[10];
            if (!(facing > 0.f)) continue;
            const float x=now.eye.x-old.eye.x, y=now.eye.y-old.eye.y, z=now.eye.z-old.eye.z;
            const float score=x*x+y*y+z*z+4096.f*(1.f-facing);
            if (score < best) { best=score; result=i; }
        }
        return result;
    }
public:
    void begin() { frames[write].count=0; slot=-1; matched=false; }
    void commit() { write ^= 1; }
    bool cameraCut() const { return !matched; }
    int index() const { return slot; }

    const Mat4* previous(const RenderState& s, const Mat4& vp, bool foreground) {
        if (s.offscreenTarget || s.renderTargetCacheId || foreground || std::abs(s.proj.m[15])>=.001f)
            return nullptr;
        auto& current = frames[write];
        const auto& before = frames[write^1];
        const auto lookup = [&](int i) -> const Mat4* {
            const int j = current.cameras[i].previous;
            return j < 0 ? nullptr : &before.cameras[j].vp;
        };
        // Most consecutive draws use the same camera. Compare the already
        // computed, unjittered view-projection, not per-object transforms.
        const auto same = [&](int i) {
            const auto& c = current.cameras[i];
            return sameViewport(s.viewport, c.bounds) && !std::memcmp(vp.m, c.vp.m, sizeof(vp.m));
        };
        if (slot>=0 && same(slot)) return lookup(slot);
        for (int i=0; i<current.count; ++i)
            if (same(i)) { slot=i; return lookup(i); }
        if (current.count>=int(std::size(current.cameras))) { slot=-1; return nullptr; }
        slot=current.count++;
        auto& camera=current.cameras[slot];
        camera={s.view, vp, eyePoint(s.view), s.viewport, s.proj.m[0], s.proj.m[5], -1};
        camera.previous=find(camera,before);
        matched |= camera.previous>=0;
        return lookup(slot);
    }
};
