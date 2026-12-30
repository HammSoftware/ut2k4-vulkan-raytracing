// SPDX-License-Identifier: MPL-2.0
// Included inside urgl after GeoVertex. A projected decal is unlit. Its
// otherwise unused lightmap data carries gradient coordinates and Q, so
// the texture lookup can divide *after* raster interpolation.
struct ProjectorLayer {
    bool active=false, dynamic=false, projected=false, gradient=false;
    Mat4 mapping{}, attenuation{};
    explicit ProjectorLayer(const RenderState& s, utvk::Draw& draw) {
        draw.depthBias=float(s.zBias);
        const auto& m=s.material;
        if (m.mode!=MaterialMode::Projector) return;
        active=true;
        const auto& base=m.stages[0];
        const auto& falloff=m.stages[1];
        dynamic=base.coordSource==12; // TCS_ProjectorCoords
        draw.staticProjector=!dynamic;
        projected=base.projected;
        if (dynamic) mapping=Mat4::Multiply(s.model,base.texMatrix);
        gradient=falloff.isValid && !falloff.isCubemap;
        if (gradient) attenuation=Mat4::Multiply(s.model,falloff.texMatrix);
        draw.lightmap=gradient?falloff.texCacheId:0;
        draw.layers|=utvk::Draw::Projector;
        if (m.blendMode==BlendMode::Modulate) draw.layers|=utvk::Draw::ModulateDecal;
        else if (m.blendMode==BlendMode::Additive) draw.layers|=utvk::Draw::AdditiveDecal;
        // Stage 2 carries the receiver's opacity. Keep it on mesh UV0
        // while the projector and its falloff use their world matrices.
        if (dynamic && m.blendMode==BlendMode::Additive && m.stages[2].isValid) {
            draw.layers|=utvk::Draw::ProjectorMask;
            draw.opacity=m.stages[2].texCacheId;
        }
        // Projectors can be exactly coplanar with the receiver even when
        // the engine has not supplied an explicit polygon offset.
        if (!s.zBias) draw.depthBias=1;
    }
    void map(const GeoVertex& v, utvk::Vertex& dst) const {
        auto apply=[&](const Mat4& t,int c) {
            return v.x*t.m[c]+v.y*t.m[4+c]+v.z*t.m[8+c]+t.m[12+c];
        };
        dst.u=dynamic?apply(mapping,0):v.uv[0][0];
        dst.v=dynamic?apply(mapping,1):v.uv[0][1];
        dst.lightScale=projected?(dynamic?apply(mapping,2):v.q):1.f;
        dst.lu=gradient?apply(attenuation,0):.5f;
        dst.lv=gradient?apply(attenuation,1):.5f;
    }
};
