// Included inside urgl after GeoVertex, dataFor and writeTriangles.
// The stream layout is supplied by the UrGLDrv ABI bridge. Only read owned copies
// of bound resources. No engine pointers or GL calls are needed here.
namespace geometry {
using Bytes = std::vector<std::uint8_t>;
using Func = VertexAttribFunc;
using Type = VertexAttribType;

struct Channel {
    const std::uint8_t* src = nullptr;
    std::size_t step = 0;
    std::size_t bytes = 0;
    Type type{};

    // Keep hot Float3/Float2 reads as fixed-size, unaligned loads.
    // Shorter input channels leave the remaining defaults untouched.
    void read3(void* dst, std::size_t i) const {
        const auto* p = src + i * step;
        if (bytes >= 12) std::memcpy(dst, p, 12);
        else if (bytes == 8) std::memcpy(dst, p, 8);
        else std::memcpy(dst, p, 4);
    }
};

struct Input {
    Channel channels[kMaxVertexAttribs]{};
    std::size_t available = static_cast<std::size_t>(-1);
    unsigned uvCount = 0;

    bool bind(const StreamBinding& stream, const Bytes* buf) {
        if (!stream.attribCount) return true;
        if (!buf || stream.stride <= 0 || stream.baseOffset < 0 ||
            stream.attribCount > kMaxVertexAttribs) return false;
        const auto step = static_cast<std::size_t>(stream.stride);
        for (unsigned a = 0; a < stream.attribCount; ++a) {
            const VertexAttribDesc d = stream.attribs[a];
            if (d.func >= kMaxVertexAttribs || d.type > unsigned(Type::ColorRGBA)) return false;
            if (d.func == unsigned(Func::Specular)) continue; // GeoVertex has only diffuse
            const bool packed = d.type >= unsigned(Type::Color);
            if (packed != (d.func == unsigned(Func::Diffuse))) return false;
            const auto width = packed ? 4u : 4u * (4u - d.type);
            const auto offset = static_cast<std::size_t>(stream.baseOffset) + d.offset;
            if (d.offset + width > step || offset + width > buf->size()) return false;
            const std::size_t count = 1 + (buf->size() - offset - width) / step;
            if (available > count) available = count;
            channels[d.func] = {buf->data() + offset, step, width, Type(d.type)};
            if (d.func >= unsigned(Func::TexCoord0)) {
                const auto n = d.func - unsigned(Func::TexCoord0) + 1;
                if (uvCount < n) uvCount = n;
            }
        }
        return true;
    }

    bool bindAll(UrGLBackend& backend) {
        const auto& layout = backend.State().streams;
        if (layout.streamCount > kMaxVertexStreams) return false;
        for (unsigned i = 0; i < layout.streamCount; ++i) {
            const auto& s = layout.streams[i];
            if (s.attribCount && (!s.vbo || !bind(s, dataFor(backend, s.vbo)))) return false;
        }
        return channels[unsigned(Func::Position)].src != nullptr;
    }

    void read(GeoVertex& v, std::size_t i) const {
        const Channel& pos = channels[unsigned(Func::Position)];
        static_assert(offsetof(GeoVertex, x) == 0 && offsetof(GeoVertex, y) == 4 &&
                      offsetof(GeoVertex, z) == 8, "Position must be the first contiguous float3");
        if (pos.src) pos.read3(&v, i);
        const Channel& normal = channels[unsigned(Func::Normal)];
        if (normal.src) normal.read3(v.normal, i);
        const Channel& color = channels[unsigned(Func::Diffuse)];
        if (color.src) {
            std::uint32_t c;
            std::memcpy(&c, color.src + i * color.step, 4);
            // Vulkan R8G8B8A8_UNORM. Dynamic streams may already be RGBA.
            v.color = color.type == Type::ColorRGBA ? c :
                ((c & 0xff00ff00u) | ((c & 255u) << 16) | ((c >> 16) & 255u));
        }
        for (unsigned n = 0; n < uvCount; ++n) {
            const Channel& uv = channels[unsigned(Func::TexCoord0) + n];
            if (!uv.src) continue;
            const auto* p = uv.src + i * uv.step;
            if (uv.bytes >= 8) std::memcpy(v.uv[n], p, 8);
            else std::memcpy(v.uv[n], p, 4);
            // Static projectors supply homogeneous (u*q, v*q, q) in UV0.
            if (n==0 && uv.bytes>=12)
                std::memcpy(&v.q, p + 8, 4);
        }
    }

    void submit(UrGLBackend& backend, const std::vector<GeoVertex>& out) const {
        writeTriangles(backend, out.data(), out.size(), channels[unsigned(Func::Diffuse)].src != nullptr,
                       channels[unsigned(Func::TexCoord1)].src != nullptr);
    }
};

// Recycle across draws on the render thread. writeTriangles consumes the span synchronously.
static std::vector<GeoVertex>& staging() {
    static thread_local std::vector<GeoVertex> out;
    out.clear();
    return out;
}

// For 16-bit lists the high half tags the current draw, the low half is the
// compact vertex index. Allocate on the rendering thread only. Advancing the
// tag also discards partial remaps left by a rejected draw.
static void indexedList(UrGLBackend& backend, const Input& input, const std::uint8_t* src,
                        std::size_t count, std::int32_t baseIndex, ModelInput* model=nullptr) {
    constexpr std::uint32_t domain = 1u << 16;
    static thread_local std::vector<std::uint32_t> slots(domain);
    static thread_local std::vector<std::uint32_t> remapped;
    static thread_local std::uint32_t tag = 0;
    tag += domain;
    if (!tag) {
        std::memset(slots.data(), 0, domain * sizeof(std::uint32_t));
        tag = domain;
    }

    auto& out = staging();
    out.reserve(count < domain ? count : domain);
    remapped.resize(count); // bounded by DrawPrimitive's triangle limit
    for (std::size_t j = 0; j < count; ++j) {
        std::uint16_t ix;
        std::memcpy(&ix, src + 2 * j, sizeof(ix));
        auto& slot = slots[ix];
        if ((slot & 0xffff0000u) != tag) {
            const auto vertex = std::int64_t(baseIndex) + ix;
            if (vertex < 0 || std::size_t(vertex) >= input.available) return;
            slot = tag | static_cast<std::uint32_t>(out.size());
            input.read(out.emplace_back(), std::size_t(vertex));
        }
        remapped[j] = slot & 0xffffu;
    }
    if(model){
        model->indices=remapped;
        model->vertices=out;
    }
    const bool hasColor = input.channels[unsigned(Func::Diffuse)].src != nullptr;
    const bool secondary = input.channels[unsigned(Func::TexCoord1)].src != nullptr;
    writeTriangles(backend, out.data(), out.size(), hasColor, secondary, remapped.data(), remapped.size());
}

// A large static vertex buffer is shared by many different camera
// positions. Preserve UE2's visible triangles and its exact vertex order.
static void visibleList(UrGLBackend& backend,const Input& input,const uint8_t* src,
                        size_t n,size_t domain,int base){
    const bool color=input.channels[unsigned(Func::Diffuse)].src!=nullptr;
    const bool uv1=input.channels[unsigned(Func::TexCoord1)].src!=nullptr;
    preparedList(backend,src,n,base,color,uv1,[&](){
        static thread_local std::vector<uint32_t> visible;
        visible.resize(n);
        uint32_t last=0;
        for(size_t i=0;i<n;++i){
            uint16_t ix;std::memcpy(&ix,src+i*2,2);
            visible[i]=ix;
            last=std::max(last,uint32_t(ix));
        }
        if(last>=domain)return;
        auto& out=staging();
        out.clear();
        out.resize(domain);
        for(size_t i=0;i<domain;++i)input.read(out[i],i+base);
        writeTriangles(backend,out.data(),domain,color,uv1,visible.data(),n);
    },domain);
}

static void quads(UrGLBackend& backend, const Input& input, int first, int count) {
    if (first < 0 || count <= 0 || unsigned(count) > UrGLBackend::kMaxQuads ||
        std::size_t(first) + 4u * unsigned(count) > input.available) return;
    auto& out = staging();
    out.resize(6u * count);
    auto* dst = out.data();
    for (std::size_t q = 0; q < unsigned(count); ++q, dst += 6) {
        const auto i = std::size_t(first) + q * 4;
        input.read(dst[0], i);
        input.read(dst[1], i + 1);
        input.read(dst[2], i + 2);
        dst[3] = dst[0];
        dst[4] = dst[2];
        input.read(dst[5], i + 3);
    }
    input.submit(backend, out);
}
} // namespace geometry

void UrGLBackend::DrawPrimitive(PrimitiveType type, std::int32_t firstIndex,
                               std::int32_t numPrimitives, std::int32_t, std::int32_t) {
    if (state_.indexBufferInvalid || firstIndex < 0 || numPrimitives <= 0 ||
        numPrimitives > (1 << 19)) return;
    if (type != PrimitiveType::TriangleList && type != PrimitiveType::TriangleStrip &&
        type != PrimitiveType::TriangleFan) return;
    geometry::Input input;
    if (!input.bindAll(*this)) return;
    const auto triangles = std::size_t(numPrimitives);
    const auto n = type == PrimitiveType::TriangleList ? triangles * 3 : triangles + 2;
    const std::uint8_t* indices = nullptr;
    const auto step = std::size_t(state_.indexSize);
    if (state_.indexBufferHandle) {
        if ((step != 2 && step != 4) || state_.indexBufferByteOffset < 0) return;
        const auto* ib = dataFor(*this, state_.indexBufferHandle);
        const auto offset = std::size_t(state_.indexBufferByteOffset) + step * firstIndex;
        if (!ib || offset + n * step > ib->size()) return;
        indices = ib->data() + offset;
        if(type==PrimitiveType::TriangleList&&step==2&&triangles>=2048&&state_.baseIndex>=0&&
           state_.material.mode==MaterialMode::Terrain&&input.available>size_t(state_.baseIndex)&&
           state_.streams.streams[0].vbo>2&&variableTerrain(*this)&&
           (!state_.useDynamicLighting||std::none_of(std::begin(state_.lights),std::end(state_.lights),
                                                     [](const auto& l){return l.enabled;}))){
            const auto domain=std::min<size_t>(65536,input.available-state_.baseIndex);
            if(domain<=n*2)return geometry::visibleList(*this,input,indices,n,domain,state_.baseIndex);
        }
        if(type==PrimitiveType::TriangleList&&step==2&&triangles>=512&&state_.baseIndex>=0&&
           state_.streams.streams[0].vbo>2&&input.available>size_t(state_.baseIndex)&&variableCutouts(*this)){
            const auto domain=std::min<size_t>(65536,input.available-state_.baseIndex);
            if(domain>=128&&domain<=n*3)
                return geometry::visibleList(*this,input,indices,n,domain,state_.baseIndex);
        }
        if (type == PrimitiveType::TriangleList && step == 2 && triangles >= 32)
            return preparedList(*this,indices,n,state_.baseIndex,
                input.channels[unsigned(VertexAttribFunc::Diffuse)].src!=nullptr,
                input.channels[unsigned(VertexAttribFunc::TexCoord1)].src!=nullptr,
                [&](ModelInput* model=nullptr){geometry::indexedList(*this,input,indices,n,state_.baseIndex,model);},
                0,offset);
    } else if (std::size_t(firstIndex) + n > input.available) return;

    auto& out = geometry::staging();
    out.resize(3 * triangles);
    for (std::size_t t = 0; t < triangles; ++t) {
        auto* dst = out.data() + t * 3;
        const bool reuse = t && type != PrimitiveType::TriangleList;
        if (reuse) {
            // Previous triangle is already wound. Advance the strip keeping front faces consistent.
            const auto* prev = dst - 3;
            dst[0] = type == PrimitiveType::TriangleFan ? out[0] : prev[t & 1 ? 2 : 0];
            dst[1] = type == PrimitiveType::TriangleFan ? prev[2] : prev[t & 1 ? 1 : 2];
        }
        for (unsigned k = reuse ? 2u : 0u; k < 3; ++k) {
            const auto j = (type == PrimitiveType::TriangleList ? 3 * t : t) + k;
            std::size_t vertex = firstIndex + j;
            if (indices) {
                std::uint32_t ix = 0;
                std::memcpy(&ix, indices + j * step, step);
                const auto base = std::int64_t(ix) + state_.baseIndex;
                if (base < 0 || std::size_t(base) >= input.available) return;
                vertex = std::size_t(base);
            }
            input.read(dst[k], vertex);
        }
    }
    input.submit(*this, out);
}

void UrGLBackend::DrawQuads(std::int32_t firstVertex, std::int32_t numQuads) {
    geometry::Input input;
    if (input.bindAll(*this)) geometry::quads(*this, input, firstVertex, numQuads);
}

void UrGLBackend::DrawDynQuads(std::int32_t numQuads, std::int32_t vertexStride,
                              std::uint32_t flags, bool rgbaColor) {
    // UE2 beam emitters submit directly after LockDynBuffer. The draw ends
    // that lock even on an empty batch. Explicit UnlockDynBuffer is also OK.
    UnlockScratch();
    if (!(flags & 1u) || vertexStride <= 0 || numQuads <= 0) return;
    StreamBinding s{};
    s.stride = vertexStride;
    std::uint16_t offset = 0;
    // Component bits and semantics follow FOpenGLDynVertStream order.
    for (std::uint8_t f = 0; f < kMaxVertexAttribs; ++f) {
        if (!(flags & (1u << f))) continue;
        const auto color = rgbaColor ? VertexAttribType::ColorRGBA : VertexAttribType::Color;
        const auto type = f < 2 ? VertexAttribType::Float3 : f < 4 ? color : VertexAttribType::Float2;
        s.attribs[s.attribCount++] = {f, static_cast<std::uint8_t>(type), offset};
        offset = std::uint16_t(offset + (f < 2 ? 12 : f < 4 ? 4 : 8));
    }
    geometry::Input input;
    if (offset <= vertexStride && input.bind(s, &scratch_))
        geometry::quads(*this, input, 0, numQuads);
}

int UrGLBackend::LockScratch(std::uint8_t** outBuf, int numVerts, int componentSize) {
    if (!outBuf) return 0;
    *outBuf = nullptr;
    if (scratchLocked_ || numVerts <= 0 || componentSize <= 0) return 0;
    const int granted = numVerts > (1 << 18) ? 1 << 18 : numVerts;
    const std::size_t stride = componentSize < 64 ? 64 : std::size_t(componentSize);
    if (stride > (64u << 20) / unsigned(granted)) return 0;
    auto bytes = stride * granted;
    if (bytes < 65536) bytes = 65536;
    if (scratch_.size() < bytes) scratch_.resize(bytes);
    *outBuf = scratch_.data();
    scratchLocked_ = true;
    return granted;
}

void UrGLBackend::UnlockScratch() { scratchLocked_ = false; }
