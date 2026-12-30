// Included inside urgl after GeoVertex. With one terrain layer
// allowed per pass, the UE2 material adapter emits one draw per layer. Its first
// pass writes depth and subsequent passes use ordinary source-alpha blending.
// The diffuse image tiles in world space. Only the weight image uses UV0.
struct TerrainLayer {
    bool active;
    std::uint64_t weight = 0;
    bool world = false;
    Mat4 mapping{};

    explicit TerrainLayer(const RenderState& state)
        : active(state.material.mode == MaterialMode::Terrain) {
        if (!active) return;
        const auto& diffuse = state.material.stages[0];
        const auto& mask = state.material.stages[1];
        if (mask.isValid && !mask.isCubemap) weight = mask.texCacheId;
        // TCS_WorldCoords. Keep the existing UV transform if a material
        // modifier explicitly selects a different channel.
        world = diffuse.coordSource == 8;
        if (world) mapping = Mat4::Multiply(state.model, diffuse.texMatrix);
    }

    void map(const GeoVertex& src, utvk::Vertex& dst) const {
        if (world) {
            // UE2 uses row vectors. All three axes, including elevation,
            // contribute to sloped/rotated layers. Translation is in row 3.
            const auto& m = mapping.m;
            dst.u = src.x*m[0] + src.y*m[4] + src.z*m[8] + m[12];
            dst.v = src.x*m[1] + src.y*m[5] + src.z*m[9] + m[13];
        }
        // Terrain vertex colours encode lighting, not layer opacity. With
        // no weight texture the shader falls back to the diffuse alpha.
        dst.color |= 0xff000000u;
        if (weight) {
            dst.lu = src.uv[0][0];
            dst.lv = src.uv[0][1];
            // Reuse set 1. Negative gain tells world.frag to read the
            // mask's alpha instead of multiplying by a BSP lightmap.
            dst.lightScale = -dst.lightScale;
        }
    }
};
